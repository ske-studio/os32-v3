/* SIFM sequence: xf86-video-nouveau/src/nv04_xv_blit.c:74-154 (MIT). */
#include "accel.h"
#include "gf3d.h"

/* xf86-video-nouveau/src/nv04_xv_blit.c:74-154; hwdefs/nv01_2d.xml.h:890-934. */
enum { SCALE_FRAC_BITS = 20,
       SIFM_BIND = 0x0000, SIFM_DMA_IMAGE = 0x0184,
       SIFM_COLOR_FORMAT = 0x0300, GDI_COLOR1_A = 0x03fc,
       SIFM_CLIP_POINT = 0x0308, SIFM_SIZE = 0x0400,
       SIFM_SRCCOPY = 3, SIFM_ORIGIN_CENTER = 0x00010000,
       SIFM_ORIGIN_CORNER = 0x00020000, SIFM_FILTER_BILINEAR = 0x01000000 };

/* The quotient has 20 fractional bits. Long division avoids a runtime
 * 64-bit division dependency while computing floor((u64)n << 20)/d. */
static u32 scale_ratio(u32 n, u32 d)
{
    u32 whole = n / d, rem = n % d, fraction = 0;
    for (unsigned i = 0; i < SCALE_FRAC_BITS; ++i) {
        rem <<= 1;
        fraction <<= 1;
        if (rem >= d) { rem -= d; fraction |= 1; }
    }
    return (whole << SCALE_FRAC_BITS) | fraction;
}

/* envytools hwtest/pgraph_class_sifm.cc:255-286 (11 bits, even width).
 * rnndb/graph/nv1_ifm.xml:82-98 gives no OFFSET alignment. Use the
 * 64-byte linear pitch granularity passed to SIFM by Mesa nv30_miptree.c:
 * 185-215,450-451 and nv30_transfer.c:498-502. */

/* diag/gf_accel_test.c:filtered (gf-accept4): CENTER rounds 2.5 to 3.
 * For point sampling use CORNER and half a step for the destination
 * pixel center (gfx2_px_nearest). Keep the Xv CENTER convention for
 * bilinear (nv04_xv_blit.c:151-152). CORNER = 2 per nv1_ifm.xml:87
 * and nv30_transfer.c:457. Convert absolute displacement once per tile. */
static u32 scale_start(u32 delta, u32 count, u32 extent, u32 step, bool direct)
{
    const u32 unit = 1U << (SCALE_FRAC_BITS - 4);
    u64 pos = (u64)delta * step;
    if (direct) return (u32)(pos / unit);

    /* Round the half-step up to preserve ties such as 2 -> 3. Limit it
     * so neither end of the tile advances into the next pixel or padding. */
    pos += step >> 1;
    u32 start = (u32)((pos + unit - 1U) / unit);
    u32 last = (extent << SCALE_FRAC_BITS) - 1U - (count - 1U) * step;
    if (start > last / unit || (start >> 4) > (pos >> SCALE_FRAC_BITS))
        --start;
    return start;
}

/* scale_start has 1/16 steps: from 11 times on, a tile can start one
 * source pixel too far, which is a wrong palette index. */
#define GF3_INDEX8_SCALE_MAX 10U

struct gf3_scale_input {
    struct gf3_format fmt;
    u32 off, size, x, du, dv;
};

static int scale_plan(struct gf3_ctx *c, const struct gf3_surface *src,
                    const struct gf3_surface *dst, const struct gf3_rect *sr,
                    const struct gf3_rect *dr, const struct gf3_rect *clip, u32 filter,
                    struct gf3_scale_input *in)
{
    struct gf3_format *sf = &in->fmt;
    struct gf3_format df, cf;
    struct gf3_span ss, ds, cs;
    int rc;
    rc = gf3_surface_check(c, src, *sr, GF3_USE_SIFM_SRC, sf, &ss); if (rc) return rc;
    /* AY8 to Y8: Mesa nv30_transfer.c:400-420,498-502 (MIT). */
    if (src->fmt == GF3_INDEX8 || dst->fmt == GF3_INDEX8) {
        if (src->fmt != dst->fmt || src->dma || dst->dma || src->swz || dst->swz ||
            filter)
            return GF3_EFORMAT;
        if (sr->w < 2 || sr->h < 2 || sr->h > 1024 ||
            dr->w % sr->w || dr->h % sr->h ||
            dr->w / sr->w < 2 || dr->w / sr->w > GF3_INDEX8_SCALE_MAX ||
            dr->h / sr->h < 2 || dr->h / sr->h > GF3_INDEX8_SCALE_MAX)
            return GF3_ERANGE;
    }
    if (dst->swz) {
        struct gf_vram_reservation key;
        u32 w = dst->width, h = dst->height;
        if (dst->dma || (dst->off & 63) || w < 2 || w > 2048 || (w & (w - 1)) ||
            h < 2 || h > 2048 || (h & (h - 1)) || dr->x > w || dr->w > w - dr->x ||
            dr->y > h || dr->h > h - dr->y) return GF3_ERANGE;
        rc = gf_vram_match(c->ch, NULL, dst->reservation_id, dst->generation,
                           dst->off, dst->bytes, &key);
        if (rc) return rc;
    } else {
        rc = gf3_surface_check(c, dst, *dr, GF3_USE_2D, &df, &ds); if (rc) return rc;
        rc = gf3_surface_check(c, dst, *clip, GF3_USE_2D, &cf, &cs); if (rc) return rc;
        rc = gf3_surface_check(c, dst, (struct gf3_rect){0,0,dst->width,dst->height},
                               GF3_USE_2D, &df, &cs);
        if (rc) return rc;
    }
    if ((src->dma ? src->dma : GF3_HANDLE_VRAM_DMA) ==
        (dst->dma ? dst->dma : GF3_HANDLE_VRAM_DMA) &&
        ((src->off <= dst->off && dst->off - src->off < src->bytes) ||
         (dst->off < src->off && src->off - dst->off < dst->bytes))) {
        /* Different linear mip levels of one allocation have disjoint rows. */
        if (filter != 2 || dst->swz ||
            (ss.off < ds.off + ds.bytes && ds.off < ss.off + ss.bytes))
            return GF3_EUNSUPPORTED;
    }
    if (!dr->w || !dr->h || clip->x < dr->x || clip->y < dr->y ||
        clip->x + clip->w > dr->x + dr->w || clip->y + clip->h > dr->y + dr->h)
        return GF3_ERANGE;
    /* ss starts at the rectangle. Keep the same right and bottom clamp
     * for every output tile, including tiles crossing a filter footprint. */
    u32 prefix = ss.off & (SIFM_ALIGN - 1U);
    in->x = prefix / sf->cpp;
    u32 width = in->x + sr->w;
    if (width >= SIFM_MAX || sr->h > SIFM_MAX || !sr->w || !sr->h)
        return GF3_ERANGE;
    if (width & 1U) {
        if (filter || src->bytes - (ss.off - src->off) - ss.bytes < sf->cpp)
            return GF3_ERANGE;
        ++width;
    }
    if (src->fmt == GF3_INDEX8 && width > 1024) return GF3_ERANGE;
    in->off = ss.off - prefix;
    in->size = (sr->h << 16) | width;
    /* Both extents fit in 11 bits, hence both ratios fit in 12.20. */
    in->du = scale_ratio(sr->w, dr->w);
    in->dv = scale_ratio(sr->h, dr->h);
    return 0;
}

int gf3_scale_check(struct gf3_ctx *c, const struct gf3_surface *src,
                    const struct gf3_surface *dst, struct gf3_rect sr,
                    struct gf3_rect dr, struct gf3_rect clip, u32 filter)
{
    struct gf3_scale_input in;
    return scale_plan(c, src, dst, &sr, &dr, &clip, filter, &in);
}

int gf3_scale_emit(struct gf3_ctx *c, const struct gf3_surface *src,
              const struct gf3_surface *dst, struct gf3_rect sr,
              struct gf3_rect dr, struct gf3_rect clip, u32 filter, u32 dl)
{
    struct gf3_scale_input in;
    u32 v[6];
    int rc;
    if (!c) return GF3_EINVAL;
    if (!c->ch || !src || !dst) { rc = GF3_EINVAL; goto done; }
    rc = gf2_fault_check(c->ch); if (rc) goto done;
    if (!c->ready || c->epoch != c->ch->epoch || c->ch->state != GF2_RUN) {
        rc = GF3_ESTATE; goto done;
    }
    if (!sr.w || !sr.h || !dr.w || !dr.h || !clip.w || !clip.h) { rc = 0; goto done; }
    rc = scale_plan(c, src, dst, &sr, &dr, &clip, filter, &in);
    if (rc) goto done;
    if (dst->swz) {
        v[0] = GF3D_HANDLE(GF3D_OBJ_SWZSURF);
        rc = gf2_emit(c->ch, GF3_SUBC_MISC, SIFM_BIND, false, v, 1, dl); if (rc) goto done;
        v[0] = GF3_HANDLE_VRAM_DMA;
        rc = gf2_emit(c->ch, GF3_SUBC_MISC, SIFM_DMA_IMAGE, false, v, 1, dl); if (rc) goto done;
        v[0] = (dst->swz & ~1u) | (dst->fmt == GF3_ARGB8888 ? 10 : dst->fmt == GF3_RGB565 ? 4 : 1);
        v[1] = dst->off;
        rc = gf2_emit(c->ch, GF3_SUBC_MISC, 0x0300, false, v, 2, dl); if (rc) goto done;
    } else {
        rc = gf3_surface_set(c, dst, dst, false, dl); if (rc) goto done;
    }
    v[0] = c->obj[GF3_OBJ_SIFM].handle;
    rc = gf2_emit(c->ch, GF3_SUBC_MISC, SIFM_BIND, false, v, 1, dl); if (rc) goto done;
    v[0] = src->dma ? src->dma : GF3_HANDLE_VRAM_DMA;
    rc = gf2_emit(c->ch, GF3_SUBC_MISC, SIFM_DMA_IMAGE, false, v, 1, dl); if (rc) goto done;
    v[0] = dst->swz ? GF3D_HANDLE(GF3D_OBJ_SWZSURF) : GF3_HANDLE_SURFACE2D;
    rc = gf2_emit(c->ch, GF3_SUBC_MISC, 0x0198, false, v, 1, dl); if (rc) goto done;
    bool truncate = dst->swz || filter == 2 || dst->fmt == GF3_INDEX8;
    if (truncate) {
        v[0] = 1;
        rc = gf2_emit(c->ch, GF3_SUBC_MISC, 0x02fc, false, v, 1, dl); if (rc) goto done;
    }
    v[0] = in.fmt.sifm; v[1] = SIFM_SRCCOPY; /* nv04_xv_blit.c:115-117 SRCCOPY */
    rc = gf2_emit(c->ch, GF3_SUBC_MISC, SIFM_COLOR_FORMAT, false, v, 2, dl); if (rc) goto done;
    /* 2D point sampling retains the measured CORNER + half-step.
     * SWZSURF uses CENTER without the extra displacement (§4.8). */
    bool point2d = !filter && !dst->swz;
    u32 origin = point2d || filter == 2 ? SIFM_ORIGIN_CORNER : SIFM_ORIGIN_CENTER;
    for (u32 y = 0; y < dr.h; y += SCALE_TILE) {
        u32 top = dr.y + y, h = dr.h - y < SCALE_TILE ? dr.h - y : SCALE_TILE;
        if (top >= clip.y + clip.h || top + h <= clip.y) continue;
        for (u32 x = 0; x < dr.w; x += SCALE_TILE) {
            u32 left = dr.x + x, w = dr.w - x < SCALE_TILE ? dr.w - x : SCALE_TILE;
            if (left >= clip.x + clip.w || left + w <= clip.x) continue;
            v[0] = 0;
            rc = gf2_emit(c->ch, GF3_SUBC_GDI, GDI_COLOR1_A, false, v, 1, dl);
            if (rc) goto done;
            v[0] = (clip.y << 16) | clip.x; v[1] = (clip.h << 16) | clip.w;
            v[2] = (top << 16) | left; v[3] = (h << 16) | w;
            v[4] = in.du; v[5] = in.dv;
            rc = gf2_emit(c->ch, GF3_SUBC_MISC, SIFM_CLIP_POINT, false, v, 6, dl);
            if (rc) goto done;
            v[0] = in.size;
            v[1] = src->pitch | origin | (filter ? SIFM_FILTER_BILINEAR : 0);
            v[2] = in.off;
            u32 u = (in.x << 4) + scale_start(x, w, sr.w, in.du, !point2d);
            u32 v_start = scale_start(y, h, sr.h, in.dv, !point2d);
            v[3] = (v_start << 16) | u;
            rc = gf2_emit(c->ch, GF3_SUBC_MISC, SIFM_SIZE, false, v, 4, dl);
            if (rc) goto done;
        }
    }
    if (truncate) {
        v[0] = 0;
        rc = gf2_emit(c->ch, GF3_SUBC_MISC, 0x02fc, false, v, 1, dl);
    }
done:
    c->last_rc = rc;
    return rc;
}

int gf3_scale(struct gf3_ctx *c, const struct gf3_surface *src,
              const struct gf3_surface *dst, struct gf3_rect sr,
              struct gf3_rect dr, struct gf3_rect clip, bool bilinear, u32 dl)
{
    int rc = gf3_scale_emit(c, src, dst, sr, dr, clip, bilinear, dl);
    struct gf2_fence fence;
    if (rc || !sr.w || !sr.h || !dr.w || !dr.h || !clip.w || !clip.h) return rc;
    rc = gf2_fence_emit(c->ch, &fence, dl);
    if (!rc) rc = gf2_fence_wait(c->ch, fence, dl);
    return c->last_rc = rc;
}
