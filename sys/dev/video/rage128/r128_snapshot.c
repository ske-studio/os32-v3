#include "kstring.h"
#include "r128.h"
#include "r128_reg.h"
#include "r128_clock.h"
#include "endian_dma.h"
#include "kprintf.h"

#define LOG(fmt, ...) kprintf(KLOG_ATTR, "[rage128] " fmt "\n", __VA_ARGS__)

static struct r128_regs native;
static int valid;
static u32 reference, memory_clock, ram;
u32 r128_rd;

int r128_saved_regs(struct r128_regs *out)
{
    if (valid) kmemcpy(out, &native, sizeof(native));
    return valid;
}

int r128_calculate(const struct r128_mode *m, u32 bpp, struct r128_regs *out)
{
    return r128_clock(m, bpp, r128_rd, reference, memory_clock, ram, out);
}

/* STUB(rage-cold): rd・XCLK・メモリの種類を、書かれていないカードでも得る */
void r128_snapshot(const struct rage128_context *ctx)
{
    volatile u8 *base = ctx->mmio;
    u32 saved = mmio_rd32_le(base + CLOCK_CNTL_INDEX), sel = (saved >> 8) & 3;
    u32 rd = r128_pll_read(base, 3) & 0x3ff;
    u32 div = r128_pll_read(base, 4 + sel);
    u32 mpll = r128_pll_read(base, 10);
    u32 xsrc = r128_pll_read(base, 13);
    mmio_wr32_le(base + CLOCK_CNTL_INDEX, saved);

    static const u8 post[] = {1, 2, 4, 8, 3, 0, 6, 12};
    static const u8 xpost[] = {0, 1, 2, 4, 8, 3, 6, 12};
    u32 fb = div & 0x7ff;
    u32 pd = post[(div >> 16) & 7], ref = (ctx->ref_khz + 5) / 10;
    u32 nx = (mpll >> 8) & 255, m = mpll & 255, xp = xpost[xsrc & 7];
    valid = 0;
    r128_rd = 0;
    if (!pd || !rd || !fb || !ref || !nx || !m || !xp) {
        LOG("clock not usable: pd=%u rd=%u fb=%u ref=%u nx=%u m=%u xp=%u", pd, rd, fb, ref, nx, m, xp);
        return;
    }
    u32 xclk = (2 * nx * ref + m*xp/2) / (m*xp);
    u32 mem = mmio_rd32_le(base + MEM_CNTL);
    u32 gen = mmio_rd32_le(base + CRTC_GEN_CNTL);
    u32 ht = mmio_rd32_le(base + H_TOTAL_DISP);
    u32 vt = mmio_rd32_le(base + V_TOTAL_DISP);
    u32 dda = mmio_rd32_le(base + DDA_CONFIG);
    u32 on_off = mmio_rd32_le(base + DDA_ON_OFF);
    reference = ref;
    r128_rd = rd;
    memory_clock = xclk;
    ram = mem & 3;
    struct r128_regs r, wide;
    kmemset(&r, 0, sizeof(r));
    kmemset(&wide, 0, sizeof(wide));
    int match = (gen & (1u << 25)) &&
            ((ht >> 16 & 255) + 1) * 8 == r128_native.width &&
            ((vt >> 16 & 2047) + 1) == r128_native.height;
    if (match && r128_clock(&r128_native, 8, rd, ref, xclk, 4, &wide) &&
        wide.dda == dda && wide.on_off == on_off)
        ram = 4;
    if (!r128_calculate(&r128_native, 8, &r)) {
        LOG("clock not usable: rd=%u XCLK_10kHz=%u mem=%08x", rd, xclk, mem);
        return;
    }
    valid = match;
    kmemcpy(&native, &r, sizeof(r));
    native.div = div;
    native.dda = dda;
    native.on_off = on_off;
    native.htotal = ht;
    native.hsync = mmio_rd32_le(base + H_SYNC);
    native.vtotal = vt;
    native.vsync = mmio_rd32_le(base + V_SYNC);
}
