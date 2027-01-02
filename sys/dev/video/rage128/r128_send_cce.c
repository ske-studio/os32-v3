/* RAGE128_DRV_DESIGN §8.6, FreeBSD stable/12 r128_cce.c and KDrive PIO. */
#include "r128_send.h"
#include "r128_reg.h"
#include "r128_microcode.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
#include "kstring.h"
#include "kprintf.h"
#include "endian_le.h"

void r128_cce_microcode(void)
{
    reg_write(0x07d4, 0);
    for (u32 i = 0; i < 256; i++) {
        reg_write(0x07dc, cce_code[2*i]);
        reg_write(0x07e0, cce_code[2*i + 1]);
    }
}

int r128_cce_start(void)
{
    if (r128_mmio_idle(50000)) return OS32_ERR_NOSYS;
    r128_cce_microcode();
    r128_engine_pulse();
    reg_write(0x15e4, 0);
    reg_write(0x0704, 0x18000000);
    (void)mmio_rd32_le(r128->mmio + 0x07f0);
    reg_write(0x07fc, 0x40000000);

    /* The sender is selected only after the scratch write comes back. */
    u32 words[2], *p = words;
    r128_put(&p, 0x15e4, 0x52313238);
    if (!r128_cce_send(words, 2)) {
        u32 start = r128->now_us();
        do {
            if (mmio_rd32_le(r128->mmio + 0x15e4) == words[1]) {
                kprintf(KLOG_ATTR, "[rage128] cce pio ok\n");
                return 0;
            }
        } while (!r128_expired(start, R128_WAIT_US));
    }
    r128_cce_halt();
    kprintf(KLOG_ATTR, "[rage128] cce pio none\n");
    return OS32_ERR_NOSYS;
}

int r128_cce_send(const u32 *words, u32 n)
{
    u32 free_slots = 0;
    for (u32 i = 0; i < n; i += 2) {
        if (free_slots < 2) {
            u32 start = r128->now_us();
            while ((free_slots = mmio_rd32_le(r128->mmio + 0x07b8) & 0xfff) < 2)
                if (r128_expired(start, R128_WAIT_US)) return OS32_ERR_TIMEOUT;
        }
        free_slots -= 2;
        mmio_wr32_le_next(r128->mmio + 0x1000, words[i]);
        mmio_wr32_le_next(r128->mmio + 0x1004, i + 1 < n ? words[i + 1] : 0x80000000);
    }
    return 0;
}

int r128_cce_idle(u32 dl_us)
{
    u32 start = r128->now_us();
    u32 fifo = r128_send_kind() == 3 ? 64 : 192; /* FreeBSD r128_cce.c cce_fifo_size */
    for (;;) {
        u32 status = mmio_rd32_le(r128->mmio + 0x07b8);
        if ((status & 0xfff) >= fifo && !(status & 0x80010000)) break;
        if (!dl_us) return OS32_ERR_BUSY;
        if (r128_expired(start, dl_us)) return OS32_ERR_TIMEOUT;
    }
    if (!dl_us) return r128_flush(r128->now_us(), 1000) ? OS32_ERR_BUSY : 0;
    return r128_flush(start, dl_us);
}

int r128_cce_halt(void)
{
    reg_write(0x07fc, 0);
    reg_write(0x0704, 0x08000000);
    r128_engine_pulse();
    return 0;
}

static int cache_control(u32 value)
{
    u32 words[2], *p = words;
    r128_put(&p, 0x1748, value);
    return r128_send(words, 2);
}

int r128_cce_hostdata(const struct gfx2_exec *ex)
{
    const GFX2_Op *op = ex->op;
    struct gfx2_rect c = ex->clip;
    bool mono = op->op == GFX2_OP_MONO;
    u32 cpp = r128_cpp(ex->dst->fmt);
    i32 x = c.x;
    u32 width = c.w, skip = (x - op->dx) * cpp;
    u32 bytes = width * cpp, stride = bytes;
    u32 gmc = mono ? 0x33cc00fa : 0x73cc30f2;
    if (mono) {
        x -= (x - op->dx) & 7;
        skip = (x - op->dx) >> 3;
        bytes = (c.x + c.w - x + 7) >> 3;
        width = (c.x + c.w - x + 31) & ~31u;
        stride = width / 8;
        if (op->bg.x & GFX2_CX_TRANSPARENT) gmc |= 0x1000;
    }
    u32 max_rows = mono ? 4087 / (width / 32) : 16352 / stride;
    for (int y = c.y; y < c.y + c.h;) {
        u32 rows = c.y + c.h - y;
        if (rows > max_rows) rows = max_rows;
        u32 count = (rows * stride + 3) / 4;
        u32 *p = r128_words;
        r128_pkt3(p++, 0x9400, count + (mono ? 9 : 7));
        *p++ = gmc | (r128_datatype(ex->dst->fmt) << 8);
        *p++ = r128_pitch_offset(ex->dst);
        if (mono) {
            *p++ = r128_xy(y, c.x);
            *p++ = r128_xy(y + rows - 1, c.x + c.w - 1);
            *p++ = op->fg.v;
            *p++ = op->bg.v;
        } else {
            *p++ = ~0u;
            *p++ = ~0u;
        }
        *p++ = r128_xy(y, x);
        *p++ = r128_xy(rows, width);
        *p++ = count;
        int rc = mono ? 0 : cache_control(7);
        if (rc) return rc;
        if (!mono && r128_send_kind() == 3) {
            const u8 *src = ex->cpu + (y - op->dy) * ex->cpu_pitch + skip;
            rc = r128_ring_color(r128_words, p - r128_words, src, ex->cpu_pitch, stride, rows);
        } else {
            u8 *data = (u8 *)p;
            p[count - 1] = 0;
            for (u32 i = 0; i < rows; i++) {
                const u8 *src = ex->cpu + (y + i - op->dy) * ex->cpu_pitch;
                kmemcpy(data + i * stride, src + skip, bytes);
                if (bytes < stride) kmemset(data + i * stride + bytes, 0, stride - bytes);
            }
            for (u32 i = 0; i < count; i++) p[i] = le32_rd(p + i);
            rc = r128_send(r128_words, p + count - r128_words);
        }
        if (!rc && !mono) rc = cache_control(3);
        if (rc) return rc;
        y += rows;
    }
    return 0;
}

const struct r128_sender r128_cce = {
    .start = r128_cce_start,
    .send = r128_cce_send,
    .idle = r128_cce_idle,
    .halt = r128_cce_halt,
    .hostdata = r128_cce_hostdata,
};
