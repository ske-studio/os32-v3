/* GFX3D_GEFORCE §4.8 */
#include "gf_v2.h"
#include "gf3d.h"
#include "memmap.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

void gf3d_copy_caps(GFX2_Caps *o)
{
    o->max_tex_d = 512;
}

int gf3d_layout_swizzle(const struct gfx2_surf *s, struct gfx2_surf_layout *l)
{
    u32 w = s->w, h = s->h, total = 0;
    bool volume = s->shape == GFX2_SHAPE_VOLUME;
    u32 d = volume ? s->d : 1;
    if (volume && ((s->usage & GFX2_USE_TARGET) || w > 512 || h > 512 || d > 512 ||
                   !d || (d & (d - 1))))
        return OS32_ERR_NOSYS;
    if (s->pool != GFX2_POOL_VRAM || s->samples != 1 || (s->usage & GFX2_USE_SCANOUT) ||
        (!volume && s->shape != GFX2_SHAPE_2D && s->shape != GFX2_SHAPE_CUBE) ||
        !w || !h || w > 2048 || h > 2048 || (w & (w - 1)) || (h & (h - 1)))
        return OS32_ERR_NOSYS;
    u32 cpp = gf3d_format_bytes(s->fmt);
    if (!cpp || cpp > 4) return OS32_ERR_NOSYS;
    for (u32 i = 0; i < s->levels; ++i) {
        if (!volume && w > 2 && h > 1 && (total & 63)) return OS32_ERR_NOSYS;
        u32 pitch = w * cpp;
        l->level[i] = (GFX2_SurfaceLevel){total, pitch, pitch * h};
        total += pitch * h * d;
        if (d > 1) d >>= 1;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    if (s->shape == GFX2_SHAPE_CUBE) {
        l->face_bytes = (total + 127) & ~127u;
        total = 6 * l->face_bytes;
    }
    l->bytes = (total + 3) & ~3u;
    l->flags = GFX2_LAYOUT_RAW;
    return 0;
}

struct image {
    const struct gfx2_surf *s;
    u32 off, pitch, w, h, d, z;
    bool swz, vol;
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
    bool raw = !linear && !(s->fmt >= GFX2_FMT_DXT1 && s->fmt <= GFX2_FMT_DXT5);
    im->vol = raw && s->shape == GFX2_SHAPE_VOLUME;
    im->swz = raw && !im->vol;
    im->d = im->vol ? s->d >> ref->level : 1;
    if (!im->d) im->d = 1;
    im->z = im->vol ? ref->slice : 0;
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

/* Mesa nv30_transfer.c の swizzle3d_ptr。d = 1 なら swizzle2d_ptr と同じ番号。 */
static u32 spread(const struct image *im, u32 v, u32 axis)
{
    const u32 size[] = {im->w, im->h, im->d};
    u32 out = 0, bit = 0;
    for (u32 r = 1; r < 4096; r <<= 1)
        for (u32 i = 0; i < 3; ++i) {
            if (r >= size[i]) continue;
            if (i == axis && (v & r)) out |= 1u << bit;
            ++bit;
        }
    return out;
}

static struct gf_vram_view copy_view[2];   /* 前景 1 本。閉じ損ねた窓を持ち続けるため静的 */

static i32 copy_view_close(void *owner, struct gf_vram_view *view)
{
    (void)owner;
    if (!view->mapped) return 0;
    __sync_synchronize();
    (void)view->va[0];                     /* WC は直前の LOCK 付き命令で吐き出す */
    return gf_vram_view_unmap(view);
}

/* 道 6。Mesa nv30_transfer.c の nv30_transfer_rect_cpu。 */
static int copy_cpu(struct gf_v2 *g, const struct gfx2_ext *x, const GFX2_3dCopy *c,
                    const struct image *s, const struct image *d, u32 cpp, u32 dl)
{
    const struct image *im[] = {s, d};
    const u32 left[] = {c->sx, c->dx}, top[] = {c->sy, c->dy};
    const u32 *pfn = s->s->pool == GFX2_POOL_GART ? x->ref[c->src.sid - 1].pfn : NULL;
    volatile u8 *va[2] = {NULL, NULL};
    u32 first[2], mask[2];
    struct gf2_fence f;
    int rc = 0;
    GF3D_EMIT(g->ch, dl, 0x0110, 0);
    if (gf2_fence_emit(g->ch, &f, dl) || gf2_fence_wait(g->ch, f, dl)) return OS32_ERR_IO;
    for (int i = 0; i < 2 && !rc; ++i) {
        bool raw = im[i]->swz || im[i]->vol;
        mask[i] = raw ? spread(im[i], im[i]->w - 1, 0) : ~0u;
        first[i] = raw ? spread(im[i], left[i], 0) : left[i];
        if (!i && pfn) continue;
        if (i && s->s == d->s) { va[1] = va[0]; continue; }
        copy_view[i].close = copy_view_close;
        rc = gf_vram_view_map(&copy_view[i], g->ch, im[i]->s->gpu_off, im[i]->s->bytes, &va[i]);
    }
    for (u32 y = 0; !rc && y < c->sh; ++y) {
        u32 row[2], at[2] = {first[0], first[1]};
        for (int i = 0; i < 2; ++i) {
            const struct image *p = im[i];
            row[i] = p->off - p->s->gpu_off + (p->swz || p->vol ?
                     (spread(p, top[i] + y, 1) | spread(p, p->z, 2)) * cpp :
                     (top[i] + y) * p->pitch);
        }
        for (u32 n = 0; n < c->sw; ++n) {
            u32 so = row[0] + at[0] * cpp;
            const volatile u8 *from = pfn ? (const volatile u8 *)P2V((pfn[so >> 12] << 12) + (so & 4095)) : va[0] + so;
            volatile u8 *to = va[1] + row[1] + at[1] * cpp;
            if (cpp == 4) *(volatile u32 *)to = *(const volatile u32 *)from;
            else if (cpp == 2) *(volatile u16 *)to = *(const volatile u16 *)from;
            else *to = *from;
            for (int i = 0; i < 2; ++i) at[i] = (at[i] - mask[i]) & mask[i];
        }
    }
    for (int i = 0; i < 2; ++i)
        if (copy_view_close(NULL, &copy_view[i])) rc = OS32_ERR_IO;
    return rc;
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
    if ((equal && s.s == d.s && s.off == d.off && s.z == d.z) ||
        ((fmt == GFX2_FMT_Z16 || fmt == GFX2_FMT_Z24S8) && (!equal || c->filter)))
        return OS32_ERR_NOSYS;
    if (s.vol || d.vol) {
        if (!equal || resolve) return OS32_ERR_NOSYS;
        if (!need) return copy_cpu(g, x, c, &s, &d, cpp, dl);
        need->words += 2;
        return 0;
    }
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
