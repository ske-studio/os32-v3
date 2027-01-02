/* RAGE128_DRV_DESIGN §8.5. X.Org r128_reg.h, NetBSD r128fb.c 1.51. */
#include "r128_send.h"
#include "r128_reg.h"
#include "endian_le.h"
#include "memmap.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
#include "../of_fb/index8_store.h"

u32 r128_role;
static u32 emitted, done, failed;

u32 r128_datatype(u32 fmt)
{
    switch (fmt) {
    case GFX2_FMT_INDEX8: return 2;
    case GFX2_FMT_XRGB1555:
    case GFX2_FMT_ARGB1555: return 3;
    case GFX2_FMT_RGB565: return 4;
    case GFX2_FMT_XRGB8888:
    case GFX2_FMT_ARGB8888: return 6;
    default: return 0;
    }
}

static bool usable(const struct gfx2_surf *s)
{
    return s && s->pool == GFX2_POOL_VRAM && !(s->gpu_off & 31) &&
           r128_datatype(s->fmt) && !(s->pitch % (8 * r128_cpp(s->fmt)));
}

static u32 full_mask(const struct gfx2_surf *s)
{
    return ~0u >> (32 - 8 * r128_cpp(s->fmt));
}

/* FreeBSD DRM r128_state.c: HOSTDATA_BLT と間接バッファ。
 * 行の頭と余白を使い、画素は復元先から直接読ませる。 */
static u32 *gart_at(u32 off)
{
    u32 page = le32_rd(r128->gart + (off >> 12)) & ~4095u;
    return (u32 *)((u8 *)P2V(page) + (off & 4095));
}

static void pull_heads(const struct gfx2_surf *s)
{
    u32 n = s->w / 4;
    for (u32 y = 0; y < s->h; y++) {
        u32 off = s->gpu_off + y * s->pitch;
        /* 16 B 境界の半分ずつなら頁をまたがない。 */
        u32 *p = gart_at(off);
        le32_wr(p, 0xc0009400u | ((n + 6) << 16));
        le32_wr(p + 1, 0x73cc32f2);
        le32_wr(p + 2, 0);
        le32_wr(p + 3, ~0u);
        r128->dma_sync(p, 16, 1);
        p = gart_at(off + 16);
        le32_wr(p, ~0u);
        le32_wr(p + 1, y << 16);
        le32_wr(p + 2, 0x10000 | s->w);
        le32_wr(p + 3, n);
        r128->dma_sync(p, 16, 1);
        u32 pad = s->pitch - 32 - s->w;
        if (pad) {
            p = gart_at(off + 32 + s->w);
            for (u32 k = 0; k < pad / 4; k++) le32_wr(p + k, 0x80000000u);
            r128->dma_sync(p, pad, 1);
        }
    }
}

static bool pulls(const struct gfx2_exec *ex)
{
    const GFX2_Op *o = ex->op;
    const struct gfx2_surf *s = ex->src;
    struct gfx2_rect c = ex->clip;
    return o->op == GFX2_OP_COPY && s && s->pool == GFX2_POOL_GART &&
           s->lead == 32 && s->fmt == GFX2_FMT_INDEX8 && !(s->w & 3) &&
           usable(ex->dst) && ex->dst->fmt == GFX2_FMT_INDEX8 &&
           o->rop == 0xcc && !o->flags && !o->sx && !o->sy && !o->dx && !o->dy &&
           o->dw == s->w && o->dh && o->dh <= s->h &&
           !c.x && !c.y && c.w == s->w && c.h == o->dh &&
           (ex->planemask & 255) == 255 && r128_send_kind() == 3 &&
           o->dh <= (4097 - 6) / 3 * (16384 / s->pitch);
}

static int pull(const struct gfx2_exec *ex)
{
    const struct gfx2_surf *s = ex->src;
    u32 h = ex->op->dh, rows = 16384 / s->pitch;
    u32 dst = r128_pitch_offset(ex->dst);
    r128_engine_use(0);
    if (s->last_read) {
        int rc = r128_fence_wait(s->last_read, R128_WAIT_US);
        if (rc) return rc;
    }
    u32 *p = r128_words;
    r128_put(&p, 0x1748, 7);
    r128_put(&p, DP_CNTL, 3);
    for (u32 y = 0; y < h; y++) {
        u32 off = s->gpu_off + y * s->pitch;
        u32 *word = gart_at(off + 8);
        le32_wr(word, dst);
        r128->dma_sync(word, 4, 1);
        if (!(y % rows)) {
            u32 count = h - y < rows ? h - y : rows;
            r128_pkt0(p++, 0x0738, 2);
            *p++ = off;
            *p++ = count * s->pitch / 4;
        }
    }
    r128_put(&p, 0x1748, 3);
    return r128_send(r128_words, p - r128_words);
}

int r128_2d_check(const struct gfx2_exec *ex)
{
    const GFX2_Op *o = ex->op;
    if (o->op == GFX2_OP_READBACK) return usable(ex->src) ? 0 : OS32_ERR_NOSYS;
    if (!usable(ex->dst)) return OS32_ERR_NOSYS;
    u32 rop = o->rop;
    switch (o->op) {
    case GFX2_OP_FILL:
        if (!(o->flags & GFX2_F_PAT) && rop < 256 && ((rop >> 2) & 0x33) == (rop & 0x33))
            return 0;
        break;
    case GFX2_OP_COPY:
        if (pulls(ex)) return 0;
        if (usable(ex->src) && ex->src->fmt == ex->dst->fmt &&
            rop < 256 && (rop >> 4) == (rop & 15) &&
            !(o->flags & ~(GFX2_F_CLIP | GFX2_F_SRCKEY)) &&
            (!(o->flags & GFX2_F_SRCKEY) || o->skey.v == o->skey.x)) return 0;
        break;
    case GFX2_OP_HOSTDATA:
        if ((ex->planemask & full_mask(ex->dst)) != full_mask(ex->dst)) break;
        /* fall through */
    case GFX2_OP_MONO:
        if (!(o->flags & ~GFX2_F_CLIP)) return 0;
        break;
    }
    return OS32_ERR_NOSYS;
}

static void upload_row(volatile u8 *dst, const u8 *p, u32 n)
{
    while (n && ((uptr)dst & 3)) {
        *dst++ = *p++;
        n--;
    }
    index8_store((volatile u32 *)dst, p, n / 4);
    for (u32 i = n & ~3u; i < n; i++) dst[i] = p[i];
}

static void readback_row(u8 *dst, const volatile u8 *src, u32 n)
{
    while (n && ((uptr)src & 3)) {
        *dst++ = *src++;
        n--;
    }
    const volatile u32 *words = (const volatile u32 *)src;
    if (!((uptr)dst & 3)) {
        u32 *aligned = (u32 *)dst;
        for (u32 i = 0; i < n / 4; i++) aligned[i] = words[i];
    } else {
        for (u32 i = 0; i < n / 4; i++) {
            u32 word = words[i];
            __builtin_memcpy(dst + i * sizeof(word), &word, sizeof(word));
        }
    }
    for (u32 i = n & ~3u; i < n; i++) dst[i] = src[i];
}

int r128_upload_begin(const struct gfx2_exec *ex, u8 **dst)
{
    r128_engine_use(0);
    *dst = NULL;
    if (r128_send_kind() == 3 && ex->clip.w * ex->clip.h * r128_cpp(ex->dst->fmt) > 256)
        return 0;
    if (r128_surf_kva(ex->dst, dst)) return 0;
    return r128_idle(R128_WAIT_US);
}

int r128_upload_data(const struct gfx2_exec *ex, u8 *dst)
{
    if (!dst) return r128_hostdata(ex);
    struct gfx2_rect c = ex->clip;
    u32 cpp = r128_cpp(ex->dst->fmt);
    for (i32 y = c.y; y < c.y + c.h; y++)
        upload_row(dst + y * ex->dst->pitch + c.x * cpp,
                ex->cpu + (y - ex->op->dy) * ex->cpu_pitch + (c.x - ex->op->dx) * cpp,
                c.w * cpp);
    __sync_synchronize();
    return 0;
}

static void copy_rect(u32 **p, const struct gfx2_surf *src, u32 dst, bool same,
                      i32 sx, i32 sy, struct gfx2_rect c, u32 rop, const GFX2_Color *key)
{
    u32 dir = 3;
    if (same && c.y > sy) {
        dir &= ~2u;
        sy += c.h - 1;
        c.y += c.h - 1;
    }
    if (same && c.x > sx) {
        dir &= ~1u;
        sx += c.w - 1;
        c.x += c.w - 1;
    }
    r128_put(p, SRC_PITCH_OFFSET, r128_pitch_offset(src));
    r128_put(p, DST_PITCH_OFFSET, dst);
    if (key) {
        r128_put(p, CLR_CMP_CLR_SRC, key->v);
        r128_put(p, CLR_CMP_MASK, ~0u);
        r128_put(p, CLR_CMP_CNTL, 0x01000005);
    }
    r128_put(p, DP_GUI_MASTER_CNTL, (key ? 0x220030d3 : 0x320030d3) |
             (r128_datatype(src->fmt) << 8) | (rop << 16));
    r128_put(p, DP_CNTL, dir);
    r128_put(p, SRC_X_Y, r128_xy(sx, sy));
    r128_put(p, DST_X_Y, r128_xy(c.x, c.y));
    r128_put(p, DST_WIDTH_HEIGHT, r128_xy(c.w, c.h));
}

int r128_2d_emit(const struct gfx2_exec *ex)
{
    const GFX2_Op *o = ex->op;
    struct gfx2_rect c = ex->clip;
    if (c.w <= 0 || c.h <= 0) return 0;
    if (pulls(ex)) return pull(ex);
    if (o->op == GFX2_OP_HOSTDATA) {
        u8 *dst;
        int rc = r128_upload_begin(ex, &dst);
        return rc ? rc : r128_upload_data(ex, dst);
    }
    r128_engine_use(0);
    u32 full = full_mask(ex->dst), mask = ex->planemask & full;
    u32 words[24], *p = words;
    if (mask != full) r128_put(&p, DP_WRITE_MASK, mask);
    if (o->op == GFX2_OP_MONO) {
        if (mask == full) return r128_hostdata(ex);
        int rc = r128_send(words, p - words);
        if (rc) return rc;
        rc = r128_hostdata(ex);
        if (rc) return rc;
        p = words;
    } else if (o->op == GFX2_OP_FILL) {
        r128_put(&p, DST_PITCH_OFFSET, r128_pitch_offset(ex->dst));
        r128_put(&p, DP_GUI_MASTER_CNTL, 0x300030d2 |
                 (r128_datatype(ex->dst->fmt) << 8) | ((u32)o->rop << 16));
        r128_put(&p, DP_BRUSH_FRGD_CLR, o->fg.v);
        r128_put(&p, DP_CNTL, 3);
        r128_put(&p, DST_X_Y, r128_xy(c.x, c.y));
        r128_put(&p, DST_WIDTH_HEIGHT, r128_xy(c.w, c.h));
    } else {
        copy_rect(&p, ex->src, r128_pitch_offset(ex->dst), ex->src == ex->dst,
                  o->sx + c.x - o->dx, o->sy + c.y - o->dy, c, o->rop,
                  o->flags & GFX2_F_SRCKEY ? &o->skey : NULL);
    }
    if (mask != full) r128_put(&p, DP_WRITE_MASK, ~0u);
    return r128_send(words, p - words);
}

int r128_2d_readback(const struct gfx2_exec *ex, u8 *kbuf)
{
    const GFX2_Op *o = ex->op;
    const struct gfx2_surf *s = ex->src;
    u32 cpp = r128_cpp(s->fmt);
    u8 *base;
    bool band = r128_surf_kva(s, &base) != 0;
    if (band) {
        r128_engine_use(0);
        base = (u8 *)r128->vram + r128_work_base();
    } else base += o->sy * s->pitch + o->sx * cpp;
    for (u32 y = 0; y < o->sh;) {
        u32 rows = o->sh - y;
        if (band) {
            u32 max = R128_WORK_BYTES / s->pitch;
            if (rows > max) rows = max;
            u32 words[14], *p = words;
            u32 dst = ((s->pitch / cpp / 8) << 21) | (r128_work_base() >> 5);
            copy_rect(&p, s, dst, false, o->sx, o->sy + y,
                      (struct gfx2_rect){0, 0, o->sw, rows}, 0xcc, NULL);
            int rc = r128_send(words, p - words);
            if (rc) return rc;
        }
        int rc = r128_idle(R128_WAIT_US);
        if (rc) return rc;
        for (u32 row = 0; row < rows; row++)
            readback_row(kbuf + (y + row) * o->pitch, base + row * s->pitch, o->sw * cpp);
        y += rows;
    }
    return 0;
}

void r128_2d_defaults(void)
{
    reg_write(SCALE_3D_CNTL, 0);
    reg_write(AUX_SC_CNTL, 0);
    reg_write(DEFAULT_SC_BOTTOM_RIGHT, 0x1fff1fff);
    reg_write(SC_TOP_LEFT, 0);
    reg_write(SC_BOTTOM_RIGHT, 0x1fff1fff);
    reg_write(DP_WRITE_MASK, ~0u);
    reg_write(DP_DATATYPE, 0);
    reg_write(CLR_CMP_CNTL, 0);
    r128_role = 0;
}

void r128_engine_pulse(void)
{
    r128_flush(r128->now_us(), R128_WAIT_US);
    u32 index = mmio_rd32_le(r128->mmio + CLOCK_CNTL_INDEX);
    u32 mclk = r128_pll_read(r128->mmio, 0x0f);
    r128_pll_store(0x0f, mclk | 0x30000);
    u32 reset = mmio_rd32_le(r128->mmio + GEN_RESET_CNTL);
    reg_write(GEN_RESET_CNTL, reset | 1);
    mmio_rd32_le(r128->mmio + GEN_RESET_CNTL);
    reg_write(GEN_RESET_CNTL, reset & ~1u);
    mmio_rd32_le(r128->mmio + GEN_RESET_CNTL);
    r128_pll_store(0x0f, mclk);
    reg_write(CLOCK_CNTL_INDEX, index);
    reg_write(GEN_RESET_CNTL, reset);
    r128_2d_defaults();
}

int r128_engine_reset(void)
{
    r128_sender_reset();
    failed = emitted;
    return r128_send_start() ? OS32_ERR_IO : 0;
}

int r128_fence_emit(u32 v2, u32 dl_us)
{
    (void)dl_us;
    u32 words[2] = {0, v2};
    r128_pkt0(words, GUI_SCRATCH_REG0, 1);
    int rc = r128_send(words, 2);
    if (!rc) emitted = v2;
    return rc;
}

int r128_fence_state(u32 *completed, u32 *failed_upto)
{
    if (done != emitted && failed != emitted &&
        mmio_rd32_le(r128->mmio + GUI_SCRATCH_REG0) == emitted && !r128_idle(0))
        done = emitted;
    *completed = done;
    *failed_upto = failed;
    return 0;
}

int r128_fence_wait(u32 v2, u32 dl_us)
{
    if ((i32)(done - v2) >= 0) return 0;
    if ((i32)(failed - v2) >= 0) return OS32_ERR_IO;
    int rc = r128_idle(dl_us);
    if (!rc) done = emitted;
    return rc;
}

void r128_2d_caps(GFX2_Caps *out)
{
    out->caps2d_hw |= GFX2_CAP2D(GFX2_OP_FILL) | GFX2_CAP2D(GFX2_OP_COPY) |
        GFX2_CAP2D(GFX2_OP_MONO) | GFX2_CAP2D(GFX2_OP_HOSTDATA) | GFX2_CAP2D(GFX2_OP_READBACK);
    for (u32 fmt = GFX2_FMT_INDEX8; fmt <= GFX2_FMT_ARGB1555; fmt++) {
        if (!r128_datatype(fmt)) continue;
        out->fmt_surface |= 1u << fmt;
        out->fmt_render2d |= 1u << fmt;
    }
    out->pitch_align = out->offset_align = out->scanout_align = 32;
    out->max_w = r128->of_width;
    out->max_h = r128->of_height * 2;
    out->vram_bytes = mmio_rd32_le(r128->mmio + CONFIG_MEMSIZE);
    out->fence_hw = 1;
}

int r128_heap_range(u32 *base, u32 *size, u32 *phys)
{
    u32 bytes = mmio_rd32_le(r128->mmio + CONFIG_MEMSIZE);
    u32 heap = r128_work_base() + R128_WORK_BYTES;
    if (bytes <= heap + 4096) return OS32_ERR_NOSYS;
    *base = heap;
    *size = bytes - heap - 4096;
    *phys = r128->bar0;
    return 0;
}

int r128_surf_alloc(struct gfx2_surf *s)
{
    if (s->pool == GFX2_POOL_GART) {
        if (s->lead == 32) pull_heads(s);
        return 0;
    }
    return s->pool == GFX2_POOL_VRAM && !(s->gpu_off & 31) ? 0 : OS32_ERR_INVAL;
}

int r128_surf_kva(const struct gfx2_surf *s, u8 **va)
{
    if (s->pool != GFX2_POOL_VRAM || s->gpu_off + s->bytes > r128->window_bytes - 4096)
        return OS32_ERR_NOSYS;
    *va = (u8 *)r128->vram + s->gpu_off;
    return 0;
}
