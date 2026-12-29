#include "kstring.h"
#include "r128.h"
#include "r128_reg.h"
#include "r128_clock.h"
#include "endian_dma.h"
#include "kprintf.h"

#define LOG(fmt, ...) kprintf(KLOG_ATTR, "[rage128] " fmt "\n", __VA_ARGS__)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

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

static void palette(const struct rage128_context *ctx, u32 dac)
{
    volatile u8 *base = ctx->mmio;
    u32 saved = mmio_rd32_le(base + PALETTE_INDEX);
    unsigned diff = 0;
    int first = -1;
    mmio_wr32_le(base + PALETTE_INDEX, 0);
    for (int i = 0; i < 256; i++) {
        u32 rgb = mmio_rd32_le(base + PALETTE_DATA) & 0xffffff;
        if (!ctx->clut) continue;
        const u8 *c = ctx->clut[i];
        if (rgb != (u32)(c[0] << 16 | c[1] << 8 | c[2])) {
            if (!diff) first = i;
            diff++;
        }
    }
    mmio_wr32_le(base + PALETTE_INDEX, saved);
    LOG("00b0=%08x bank=%u diff=%d first=%d", saved, (dac >> 5) & 1,
        ctx->clut ? (int)diff : -1, first);
}

static u32 measure(const struct rage128_context *ctx)
{
    u32 start = ctx->now_us(), now, first = 0, last = 0, wraps = 0, prev = 0, max = 0;
    do {
        u32 line = (mmio_rd32_le(ctx->mmio + CRTC_VLINE) >> 16) & 0x7ff;
        now = ctx->now_us() - start;
        if (line > max) max = line;
        if (line < prev) {
            if (!wraps) first = now;
            last = now;
            wraps++;
        }
        prev = line;
    } while (now < 500000);
    /* Split the quotient to keep the hundredths of Hz in 32 bits. */
    u32 span = last - first, rate = 0;
    if (span) {
        u32 cycles = (wraps - 1) * 1000000;
        rate = cycles / span * 100 + (cycles % span * 100 + span/2) / span;
    }
    LOG("wraps=%u max=%u elapsed_us=%u v_cHz=%u", wraps, max, last-first, rate);
    return rate;
}

static void compare(u32 addr, u32 want, u32 got)
{
    if (want == got) LOG("%04x ok", addr);
    else LOG("%04x want=%08x got=%08x", addr, want, got);
}

/* STUB(rage-cold): rd・XCLK・メモリの種類を、書かれていないカードでも得る */
static void check(const struct rage128_context *ctx, u32 sel, const u32 *pll,
                  const u32 *reg, u32 measured)
{
    static const u8 post[] = {1, 2, 4, 8, 3, 0, 6, 12};
    static const u8 xpost[] = {0, 1, 2, 4, 8, 3, 6, 12};
    u32 div = pll[4 + sel], rd = pll[3] & 0x3ff, fb = div & 0x7ff;
    u32 pd = post[(div >> 16) & 7], ref = (ctx->ref_khz + 5) / 10;
    u32 nx = (pll[10] >> 8) & 255, m = pll[10] & 255, xp = xpost[pll[13] & 7];
    valid = 0;
    r128_rd = 0;
    if (!pd || !rd || !fb || !ref || !nx || !m || !xp) {
        LOG("compare skipped: pd=%u rd=%u fb=%u ref=%u nx=%u m=%u xp=%u", pd, rd, fb, ref, nx, m, xp);
        return;
    }
    u32 xclk = (2 * nx * ref + m*xp/2) / (m*xp);
    u32 ht = ((reg[H_TOTAL_DISP/4] & 0x1ff) + 1) * 8;
    u32 vt = (reg[V_TOTAL_DISP/4] & 0x7ff) + 1;
    u32 denom = rd * pd, num = ref * fb;
    u32 khz = (num * 10 + denom/2) / denom;
    u32 h = (khz * 1000 + ht/2) / ht;
    u32 v = (h * 100 + vt/2) / vt;
    u32 delta = measured > v ? measured-v : v-measured;
    LOG("rd=%u XCLK_10kHz=%u ht=%u vt=%u", rd, xclk, ht, vt);
    LOG("pixel_kHz=%u h_Hz=%u v_cHz=%u match=%d", khz, h, v, delta * 200 <= v);
    for (unsigned i = 54; i + 18 <= ctx->edid_bytes && i < 126; i += 18) {
        const u8 *d = ctx->edid + i;
        u32 clk = d[0] | d[1] << 8;
        if (clk) LOG("DTD=%u pixel_kHz=%u ht=%u vt=%u", (i-54)/18, clk*10,
            d[2]+d[3]+((d[4]>>4)+(d[4]&15))*256,
            d[5]+d[6]+((d[7]>>4)+(d[7]&15))*256);
    }
    reference = ref;
    r128_rd = rd;
    memory_clock = xclk;
    ram = reg[MEM_CNTL/4] & 3;
    struct r128_regs r, wide;
    kmemset(&r, 0, sizeof(r));
    kmemset(&wide, 0, sizeof(wide));
    int match = (reg[0x50/4] & (1u << 25)) &&
            ((reg[H_TOTAL_DISP/4] >> 16 & 255) + 1) * 8 == r128_native.width &&
            ((reg[V_TOTAL_DISP/4] >> 16 & 2047) + 1) == r128_native.height;
    if (match && r128_clock(&r128_native, 8, rd, ref, xclk, 4, &wide) &&
        wide.dda == reg[DDA_CONFIG/4] && wide.on_off == reg[DDA_ON_OFF/4])
        ram = 4;
    if (!r128_calculate(&r128_native, 8, &r)) {
        LOG("compare skipped: clock rd=%u XCLK_10kHz=%u mem=%08x", rd, xclk, reg[MEM_CNTL/4]);
        return;
    }
    valid = match;
    kmemcpy(&native, &r, sizeof(r));
    native.div = div;
    native.dda = reg[DDA_CONFIG/4];
    native.on_off = reg[DDA_ON_OFF/4];
    native.htotal = reg[H_TOTAL_DISP/4];
    native.hsync = reg[H_SYNC/4];
    native.vtotal = reg[V_TOTAL_DISP/4];
    native.vsync = reg[V_SYNC/4];
    compare(4 + sel, r.div, div);
    compare(DDA_CONFIG, r.dda, reg[DDA_CONFIG/4]);
    compare(DDA_ON_OFF, r.on_off, reg[DDA_ON_OFF/4]);
    compare(H_TOTAL_DISP, r.htotal, reg[H_TOTAL_DISP/4]);
    compare(H_SYNC, r.hsync, reg[H_SYNC/4]);
    compare(V_TOTAL_DISP, r.vtotal, reg[V_TOTAL_DISP/4]);
    compare(V_SYNC, r.vsync, reg[V_SYNC/4]);
}

void r128_snapshot(const struct rage128_context *ctx)
{
    volatile u8 *base = ctx->mmio;
    u32 saved = mmio_rd32_le(base + CLOCK_CNTL_INDEX), sel = (saved >> 8) & 3;
    u32 pll[0x2e];
    for (unsigned i = 0; i < COUNT(pll_indices); i++)
        pll[pll_indices[i]] = r128_pll_read(base, pll_indices[i]);
    mmio_wr32_le(base + CLOCK_CNTL_INDEX, saved);

    LOG("command=%04x bar0=%08x bar2=%08x ref_kHz=%u", ctx->pci_command,
        ctx->bar0, ctx->bar2, ctx->ref_khz);
    LOG("width=%u height=%u stride=%u EDID=%u", ctx->of_width, ctx->of_height,
        ctx->of_stride, ctx->edid_bytes);
    LOG("0008=%08x DIV_SEL=%u", saved, sel);
    for (unsigned i = 0; i < COUNT(pll_indices); i += 3) {
        unsigned a = pll_indices[i], b = pll_indices[i+1], c = pll_indices[i+2];
        LOG("PLL %02x=%08x %02x=%08x %02x=%08x", a, pll[a], b, pll[b], c, pll[c]);
    }
    u32 reg[DDA_ON_OFF/4 + 1];
    STATIC_ASSERT(COUNT(registers) % 3 == 0, register_groups);
    STATIC_ASSERT(COUNT(pll_indices) % 3 == 0, pll_groups);
    for (unsigned i = 0; i < COUNT(registers); i += 3) {
        unsigned a = registers[i], b = registers[i+1], c = registers[i+2];
        u32 x = mmio_rd32_le(base+a), y = mmio_rd32_le(base+b), z = mmio_rd32_le(base+c);
        if (a <= DDA_ON_OFF) reg[a/4] = x;
        if (b <= DDA_ON_OFF) reg[b/4] = y;
        if (c <= DDA_ON_OFF) reg[c/4] = z;
        LOG("%04x=%08x %04x=%08x %04x=%08x", a, x, b, y, c, z);
    }
    palette(ctx, reg[DAC_CNTL/4]);
    u32 measured = measure(ctx);
    check(ctx, sel, pll, reg, measured);
}
