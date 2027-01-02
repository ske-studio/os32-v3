/* NetBSD r128fb.c 1.51 (FIFO, HOST_DATA0), X.Org r128_accel.c (idle). */
#include "r128_send.h"
#include "r128_reg.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
#include "idle_work.h"
#include "endian_le.h"
#include "kstring.h"

int r128_mmio_start(void)
{
    r128_2d_defaults();
    return 0;
}

bool r128_expired(u32 start, u32 limit)
{
    u32 elapsed = r128->now_us() - start;
    if (elapsed >= limit) return true;
    if (elapsed >= 200) idle_wait_step();
    return false;
}

int r128_mmio_send(const u32 *words, u32 n)
{
    u32 free_slots = 0;
    while (n) {
        u32 header = *words++;
        u32 count = (header >> 16) + 1;
        if ((header >> 30) || count >= n) return OS32_ERR_IO;
        n -= count + 1;
        u32 reg = (header & 0x7fff) << 2;
        while (count) {
            u32 batch = count > 32 ? 32 : count;
            if (free_slots <= batch) {
                u32 start = r128->now_us();
                while ((free_slots = mmio_rd32_le(r128->mmio + GUI_STAT) & 0xfff) <= batch)
                    if (r128_expired(start, R128_WAIT_US)) return OS32_ERR_TIMEOUT;
            }
            free_slots -= batch;
            count -= batch;
            while (batch--) {
                mmio_wr32_le_next(r128->mmio + reg, *words++);
                if (!(header & 0x8000)) reg += 4;
            }
        }
    }
    return 0;
}

int r128_flush(u32 start, u32 limit)
{
    reg_update(PC_NGUI_CTLSTAT, 0, 0xff);
    while (mmio_rd32_le(r128->mmio + PC_NGUI_CTLSTAT) & 0x80000000)
        if (r128_expired(start, limit)) return OS32_ERR_TIMEOUT;
    return 0;
}

int r128_mmio_idle(u32 dl_us)
{
    u32 start = r128->now_us();
    while ((mmio_rd32_le(r128->mmio + GUI_STAT) & 0x80000fff) != 64) {
        if (!dl_us) return OS32_ERR_BUSY;
        if (r128_expired(start, dl_us)) return OS32_ERR_TIMEOUT;
    }
    if (!dl_us) return r128_flush(r128->now_us(), 1000) ? OS32_ERR_BUSY : 0;
    return r128_flush(start, dl_us);
}

int r128_mmio_halt(void)
{
    return 0;
}

static int pixels(u32 bytes)
{
    u32 n = (bytes + 3) / 4;
    r128_pkt0_same(r128_words, HOST_DATA0, n);
    for (u32 i = 1; i <= n; i++) r128_words[i] = le32_rd(&r128_words[i]);
    return r128_send(r128_words, n + 1);
}

int r128_mmio_hostdata(const struct gfx2_exec *ex)
{
    const GFX2_Op *op = ex->op;
    struct gfx2_rect c = ex->clip;
    bool mono = op->op == GFX2_OP_MONO;
    i32 x = c.x;
    u32 width = c.w, cpp = r128_cpp(ex->dst->fmt);
    u32 skip = (x - op->dx) * cpp, bytes = width * cpp, stride = bytes;
    u32 gmc = mono ? 0x33cc00da : 0x33cc30d2;
    if (mono) {
        x -= (x - op->dx) & 7;
        skip = (x - op->dx) >> 3;
        bytes = (c.x + c.w - x + 7) >> 3;
        width = (c.x + c.w - x + 31) & ~31u;
        stride = width / 8;
        if (op->bg.x & GFX2_CX_TRANSPARENT) gmc |= 0x1000;
    }
    u32 *p = r128_words;
    r128_put(&p, DST_PITCH_OFFSET, r128_pitch_offset(ex->dst));
    r128_put(&p, DP_GUI_MASTER_CNTL, gmc | (r128_datatype(ex->dst->fmt) << 8));
    if (mono) {
        r128_put(&p, DP_SRC_FRGD_CLR, op->fg.v);
        r128_put(&p, DP_SRC_BKGD_CLR, op->bg.v);
        r128_put(&p, SC_TOP_LEFT, r128_xy(c.y, c.x));
        r128_put(&p, SC_BOTTOM_RIGHT, r128_xy(c.y + c.h - 1, c.x + c.w - 1));
    }
    r128_put(&p, DP_CNTL, 3);
    r128_put(&p, SRC_X_Y, 0);
    r128_put(&p, DST_X_Y, r128_xy(x, c.y));
    r128_put(&p, DST_WIDTH_HEIGHT, r128_xy(width, c.h));
    int rc = r128_send(r128_words, p - r128_words);
    if (rc) return rc;

    /* Only mono pads each row. A color word can straddle two rows. */
    u8 *buf = (u8 *)(r128_words + 1);
    u32 used = 0, capacity = sizeof(r128_words) - 4;
    for (i32 y = 0; y < c.h; y++) {
        const u8 *src = ex->cpu + (c.y + y - op->dy) * ex->cpu_pitch + skip;
        for (u32 pos = 0; pos < stride;) {
            u32 take = stride - pos;
            if (take > capacity - used) take = capacity - used;
            u32 copy = pos < bytes ? bytes - pos : 0;
            if (copy > take) copy = take;
            if (copy) kmemcpy(buf + used, src + pos, copy);
            if (take > copy) kmemset(buf + used + copy, 0, take - copy);
            pos += take;
            used += take;
            if (used == capacity) {
                rc = pixels(used);
                if (rc) return rc;
                used = 0;
            }
        }
    }
    if (!used) return 0;
    kmemset(buf + used, 0, -used & 3);
    return pixels(used);
}

const struct r128_sender r128_mmio = {
    .start = r128_mmio_start,
    .send = r128_mmio_send,
    .idle = r128_mmio_idle,
    .halt = r128_mmio_halt,
    .hostdata = r128_mmio_hostdata,
};
