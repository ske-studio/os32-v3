/* GFX3D_GEFORCE §4.8 */
#include "gf_v2.h"
#include "gf3d.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

void gf3d_copy_caps(GFX2_Caps *o)
{
    o->max_tex_d = 512;
}

int gf3d_layout_swizzle(const struct gfx2_surf *s, struct gfx2_surf_layout *l)
{
    u32 w = s->w, h = s->h, total = 0;
    if (s->pool != GFX2_POOL_VRAM || s->samples != 1 || (s->usage & GFX2_USE_SCANOUT) ||
        (s->shape != GFX2_SHAPE_2D && s->shape != GFX2_SHAPE_CUBE) ||
        !w || !h || w > 2048 || h > 2048 || (w & (w - 1)) || (h & (h - 1)))
        return OS32_ERR_NOSYS;
    u32 cpp = gf3d_format_bytes(s->fmt);
    if (!cpp || cpp > 4) return OS32_ERR_NOSYS;
    for (u32 i = 0; i < s->levels; ++i) {
        if (w > 2 && h > 1 && (total & 63)) return OS32_ERR_NOSYS;
        u32 pitch = w * cpp;
        l->level[i] = (GFX2_SurfaceLevel){total, pitch, pitch * h};
        total += pitch * h;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    if (s->shape == GFX2_SHAPE_CUBE) {
        l->face_bytes = (total + 127) & ~127u;
        total = 6 * l->face_bytes;
    }
    l->bytes = total;
    l->flags = GFX2_LAYOUT_RAW;
    return 0;
}

struct image {
    const struct gfx2_surf *s;
    u32 off, pitch, w, h;
    bool swz;
};

static int image_level(struct gf_v2 *g, const struct gfx2_ext *x, const GFX2_3dRef *ref,
                       struct image *im)
{
    const struct gfx2_surf *s = gfx2_ext_surf(x, ref->sid);
    u32 linear;
    int rc = gf3d_level(g, s, ref, &im->off, &im->pitch, &linear);
    if (rc) return rc;
    im->s = s;
    im->off += s->gpu_off;
    gfx2_3d_ref_size(x, ref, &im->w, &im->h);
    im->swz = !linear && !(s->fmt >= GFX2_FMT_DXT1 && s->fmt <= GFX2_FMT_DXT5);
    return 0;
}

static u32 dimensions(const struct image *im)
{
    return (u32)__builtin_ctz(im->w) << 16 | (u32)__builtin_ctz(im->h) << 24;
}

static struct gf3_surface scale_surface(const struct image *im, u32 cpp, struct gf3_rect *r)
{
    const struct gfx2_surf *s = im->s;
    struct gf3_surface surface = {
        .fmt = cpp == 4 ? GF3_ARGB8888 : cpp == 2 ? GF3_RGB565 : GF3_Y8,
        .reservation_id = s->priv[0], .generation = s->priv[1],
        .dma = s->pool == GFX2_POOL_GART ? GF3_HANDLE_GART_DMA : 0
    };
    if (im->swz) {
        surface.off = im->off;
        surface.bytes = im->pitch * im->h;
        surface.pitch = 64;
        surface.width = im->w;
        surface.height = im->h;
        surface.swz = 1 | dimensions(im);
    } else {
        surface.off = s->gpu_off;
        surface.bytes = s->bytes;
        surface.pitch = s->pitch;
        surface.width = s->w * (s->samples > 1 ? 2 : 1);
        surface.height = s->bytes / s->pitch;
        r->y += (im->off - s->gpu_off) / s->pitch;
    }
    return surface;
}

/* Mesa nv30_transfer.c, method order and values from §4.8, route 5. */
static int copy_quad(struct gf_v2 *g, const struct image *s, const struct image *d,
                     const GFX2_3dCopy *c, u32 cpp, u32 dl)
{
    static const u32 fp[] = {
        0x17009e00, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
        0x01401e81, 0x1c9dc800, 0x0001c800, 0x0001c800
    };
    if (!gf3d.blit_fp) {
        if (gf3d_slot_upload(g, GF3D_FRAG_BLIT, fp, 8, dl)) return OS32_ERR_IO;
        gf3d.blit_fp = 1;
    }
    struct gf2_chan *ch = g->ch;
    if (gf3d_room(ch, 140, 140 + GF3D_GROUP_WORDS, dl)) return OS32_ERR_IO;
    u32 w = d->w, h = d->h, one = 0x3f800000;
    u32 fmt = (cpp == 4 ? 0x48 : cpp == 2 ? 0x23 : 0x29) |
              (d->swz ? 0x200 | dimensions(d) : 0x100);
    u32 tex = (cpp == 4 ? 0x500 : cpp == 2 ? 0x400 : 0x100) | 0x1c028 |
              (s->s->pool == GFX2_POOL_VRAM ? 1 : 2);
    GF3D_EMIT(ch, dl, 0x1e9c, 510);
    GF3D_EMIT(ch, dl, 0x0b80, 0x401f9c6c, 0x0040000d, 0x8106c083, 0x6041ff80);
    GF3D_EMIT(ch, dl, 0x0b80, 0x401f9c6c, 0x0040080d, 0x8106c083, 0x6041ff9d);
    GF3D_EMIT(ch, dl, 0x0a00, w << 16, h << 16);
    GF3D_EMIT(ch, dl, 0x0200, w << 16, h << 16, fmt, d->swz ? 64 : d->pitch, d->off);
    GF3D_EMIT(ch, dl, 0x02b8, 0, 0, (w - 1) << 16, (h - 1) << 16);
    GF3D_EMIT(ch, dl, 0x0220, 1);
    GF3D_EMIT(ch, dl, 0x0a20, 0, 0, 0, 0, one, one, one, one);
    GF3D_EMIT(ch, dl, 0x0394, 0, one);
    GF3D_EMIT(ch, dl, 0x0374, 0);
    GF3D_EMIT(ch, dl, 0x0300, 0);
    GF3D_EMIT(ch, dl, 0x0310, 0);
    GF3D_EMIT(ch, dl, 0x0324, 0x01010101);
    GF3D_EMIT(ch, dl, 0x0a70, 0, 0);
    GF3D_EMIT(ch, dl, 0x0328, 0);
    GF3D_EMIT(ch, dl, 0x0348, 0);
    GF3D_EMIT(ch, dl, 0x0304, 0);
    GF3D_EMIT(ch, dl, 0x0368, 0x1d00);
    GF3D_EMIT(ch, dl, 0x183c, 0);
    GF3D_EMIT(ch, dl, 0x1828, 0x1b02, 0x1b02);
    GF3D_EMIT(ch, dl, 0x0a68, 0);
    GF3D_EMIT(ch, dl, 0x147c, 0);
    GF3D_EMIT(ch, dl, 0x1ea0, 510);
    GF3D_EMIT(ch, dl, 0x1ff0, 0x101, 0x4000);
    GF3D_EMIT(ch, dl, 0x1e94, 0x103);
    GF3D_EMIT(ch, dl, 0x1478, 0);
    GF3D_EMIT(ch, dl, 0x08e4, (gf3d.base + GF3D_FRAG_BLIT * GF3D_FRAG_BYTES) | 1);
    GF3D_EMIT(ch, dl, 0x1d60, 0x02000000);
    GF3D_EMIT(ch, dl, 0x1a00, s->off, tex, 0x00030303, 0x80000000,
              cpp == 4 ? 0xaae4 : cpp == 2 ? 0xa9e4 : 0xaaff,
              c->filter ? 0x02022000 : 0x01012000, s->w << 16 | s->h, 0);
    GF3D_EMIT(ch, dl, 0x1840, 0x00100000);
    GF3D_EMIT(ch, dl, 0x0b40, 1);
    GF3D_EMIT(ch, dl, 0x1fd8, 1);
    GF3D_EMIT(ch, dl, 0x08c0, c->dw << 16 | c->dx, c->dh << 16 | c->dy);
    GF3D_EMIT(ch, dl, 0x1808, 8);
    for (u32 i = 0; i < 4; ++i) {
        u32 x = i == 1 || i == 2, y = i >= 2;
        GF3D_EMIT(ch, dl, 0x1580, gf3d_f32(c->sx + x*c->sw, 1),
                  gf3d_f32(c->sy + y*c->sh, 1), 0);
        GF3D_EMIT(ch, dl, 0x1900, ((c->dy + y*c->dh) << 16) | (c->dx + x*c->dw));
    }
    GF3D_EMIT(ch, dl, 0x1808, 0);
    return 0;
}

static struct gf3_rect physical(const struct gfx2_surf *s, struct gf3_rect r)
{
    if (s->fmt >= GFX2_FMT_DXT1 && s->fmt <= GFX2_FMT_DXT5)
        return (struct gf3_rect){r.x / 4, r.y / 4, (r.w + 3) / 4, (r.h + 3) / 4};
    if (s->samples > 1) { r.x *= 2; r.w *= 2; }
    if (s->samples == 4) { r.y *= 2; r.h *= 2; }
    return r;
}

static bool rows(const struct image *im)
{
    return !im->swz || im->w <= 2 || im->h == 1;
}

/* Only 1:1 copies and resolves have integral, independent input tiles. */
static int scale_copy(struct gf_v2 *g, const struct gf3_surface *src,
                      const struct gf3_surface *dst, struct gf3_rect sr,
                      struct gf3_rect dr, u32 cpp, bool equal, u32 filter,
                      struct gf3d_need *need, u32 dl)
{
    u32 prefix = (sr.x * cpp & (SIFM_ALIGN - 1)) / cpp;
    bool split = equal && (prefix + sr.w >= SIFM_MAX || sr.h > SIFM_MAX);
    u32 step_x = split ? SCALE_TILE : sr.w, step_y = split ? SCALE_TILE : sr.h;
    u32 rx = sr.w / dr.w, ry = sr.h / dr.h;
    for (u32 y = 0; y < sr.h; y += step_y) {
        u32 h = sr.h - y < step_y ? sr.h - y : step_y;
        for (u32 x = 0; x < sr.w; x += step_x) {
            u32 w = sr.w - x < step_x ? sr.w - x : step_x;
            struct gf3_rect from = {sr.x + x, sr.y + y, w, h};
            struct gf3_rect to = dr;
            if (split)
                to = (struct gf3_rect){dr.x + x / rx, dr.y + y / ry, w / rx, h / ry};
            if (need) {
                if (gf3_scale_check(g->g3, src, dst, from, to, to, filter))
                    return OS32_ERR_NOSYS;
                /* Surface, three bindings, format, optional truncate pair.
                 * Each output tile adds GDI, clip/ratio and input (2+7+5). */
                u32 cols = (to.w + SCALE_TILE - 1) / SCALE_TILE;
                u32 rows = (to.h + SCALE_TILE - 1) / SCALE_TILE;
                need->words += (dst->swz ? 7 : 8) + 6 + 3 +
                               (dst->swz || filter == 2 ? 4 : 0) + 14 * cols * rows;
            } else {
                int rc = gf3_scale_emit(g->g3, src, dst, from, to, to, filter, dl);
                if (rc) return rc;
            }
        }
    }
    return 0;
}

static int copy_image(struct gf_v2 *g, const struct gfx2_ext *x, const GFX2_3dCopy *c,
                      struct gf3d_need *need, u32 dl)
{
    struct image s, d;
    int rc = image_level(g, x, &c->src, &s);
    if (!rc) rc = image_level(g, x, &c->dst, &d);
    if (rc) return rc;
    bool equal = c->sw == c->dw && c->sh == c->dh;
    bool resolve = s.s->samples != d.s->samples;
    u32 fmt = s.s->fmt, cpp = gf3d_format_bytes(fmt);
    if ((equal && s.s == d.s && s.off == d.off) ||
        ((fmt == GFX2_FMT_Z16 || fmt == GFX2_FMT_Z24S8) && (!equal || c->filter)))
        return OS32_ERR_NOSYS;
    struct gf3_rect sr = physical(s.s, (struct gf3_rect){c->sx, c->sy, c->sw, c->sh});
    struct gf3_rect dr = physical(d.s, (struct gf3_rect){c->dx, c->dy, c->dw, c->dh});
    /* 1: rows, including packed blocks. 2: identical whole swizzled levels. */
    if (equal && !resolve && ((rows(&s) && rows(&d)) ||
        (s.swz && d.swz && s.w == d.w && s.h == d.h && c->sw == s.w && c->sh == s.h))) {
        u32 in = s.s->pool == GFX2_POOL_GART ? GF3_HANDLE_GART_DMA : GF3_HANDLE_VRAM_DMA;
        if (need) {
            need->words += 16 * ((sr.h + GF3_M2MF_MAX_ROWS - 1) / GF3_M2MF_MAX_ROWS);
            if (in == GF3_HANDLE_GART_DMA) need->words += 2; /* reference */
            return 0;
        }
        return gf3_m2mf(g->g3, in, GF3_HANDLE_VRAM_DMA,
                        s.off + sr.y * s.pitch + sr.x * cpp,
                        d.off + dr.y * d.pitch + dr.x * cpp,
                        s.pitch, d.pitch, sr.w * cpp, sr.h, dl);
    }
    /* 3: write SWZSURF. 4: stretch or resolve to SURFACE2D. */
    bool scale = fmt == GFX2_FMT_RGB565 || fmt == GFX2_FMT_XRGB8888 ||
                 fmt == GFX2_FMT_ARGB8888 || fmt == GFX2_FMT_L8;
    if (!s.swz && cpp <= 4 && s.w >= 2 && s.h >= 2 &&
        (d.swz ? !(d.off & 63) && d.w >= 2 && d.h >= 2 : scale && (!equal || resolve))) {
        struct gf3_surface src = scale_surface(&s, cpp, &sr);
        struct gf3_surface dst = scale_surface(&d, cpp, &dr);
        u32 filter = resolve || c->filter ? 2 : 0;
        return scale_copy(g, &src, &dst, sr, dr, cpp, equal, filter, need, dl);
    }
    /* 5: read the swizzled level as a texture. */
    if (s.swz && !(d.off & 63) && (d.swz || !(d.pitch & 63)) && d.w >= 2 && d.h >= 2 &&
        (!d.swz || cpp != 1)) {
        if (!need) return copy_quad(g, &s, &d, c, cpp, dl);
        need->words += 140 + GF3D_GROUP_WORDS;
        return 0;
    }
    return OS32_ERR_NOSYS;
}

int gf3d_copy_check(struct gf_v2 *g, const struct gfx2_ext *x, const GFX2_3dCopy *c,
                    struct gf3d_need *need)
{
    return copy_image(g, x, c, need, 0);
}

int gf3d_copy(struct gf_v2 *g, const struct gfx2_ext *x, const GFX2_3dCopy *c, u32 dl)
{
    return copy_image(g, x, c, NULL, dl);
}
