/* GFX3D_GEFORCE §4.8 */
#include "gf_v2.h"
#include "feature5.h"
#include "gf3d.h"

static bool power_of_two(u32 n)
{
    return n && !(n & (n - 1));
}

u32 gf3d_format_bytes(u32 fmt)
{
    static const u8 bytes[] = {
        0, 1, 2, 4, 4, 2, 2, 1, 1, 2, 2,
        [GFX2_FMT_Z16] = 2, 4, 2, 2, 8, 16, 16, 8, 16, 4, 4
    };
    return bytes[fmt];
}

/* layout と level で同じ判定を使い、swizzle の並びも一度だけ求める。 */
static int surface_layout(struct gf_v2 *g, const struct gfx2_surf *s,
                          struct gfx2_surf_layout *l, u32 *linear)
{
    bool volume = s->shape == GFX2_SHAPE_VOLUME, cube = s->shape == GFX2_SHAPE_CUBE;
    bool scan = s->usage & GFX2_USE_SCANOUT, multi = s->samples > 1;
    bool pot = power_of_two(s->w) && power_of_two(s->h) && power_of_two(s->d);
    bool compressed = s->fmt >= GFX2_FMT_DXT1 && s->fmt <= GFX2_FMT_DXT5;
    *linear = 1;
    if (s->shape == GFX2_SHAPE_BUFFER) {
        if (s->bytes > ~0u - 255) return OS32_ERR_INVAL;
        l->bytes = (s->bytes + 255) & ~255u;
        return 0;
    }
    if (s->pool == GFX2_POOL_SYSMEM || s->levels > (volume ? 10 : 13) ||
        s->w > 4096 || s->h > 4096 || s->d > 512 ||
        (multi && (compressed || s->levels != 1 || s->shape != GFX2_SHAPE_2D || scan)) ||
        ((cube || volume) && !pot) ||
        ((s->usage & GFX2_USE_TARGET) && !gf3d_target_format(s->fmt)))
        return OS32_ERR_NOSYS;
    if (s->tiling) return gf3d_layout_tiled(g, s, l);
    if (compressed) {
        *linear = scan || !pot || s->pool == GFX2_POOL_GART;
    } else {
        int rc = gf3d_layout_swizzle(s, l);
        if (rc != OS32_ERR_NOSYS) {
            *linear = 0;
            return rc;
        }
    }

    u32 w = s->w * (multi ? 2 : 1), h = s->h * (s->samples == 4 ? 2 : 1);
    u32 d = volume ? s->d : 1, block = compressed ? 4 : 1;
    u32 pitch = 0;
    unsigned long long total = 0;
    for (u32 i = 0; i < s->levels; ++i) {
        if (!i || !*linear) {
            pitch = (w + block - 1) / block * gf3d_format_bytes(s->fmt);
            if (*linear) pitch = (pitch + 63) & ~63u;
            if (scan) {
                u32 align = 1024;
                while (align <= pitch / 8) align *= 2;
                pitch = (pitch + align - 1) & ~(align - 1);
            }
            if (*linear && pitch > 0xffff) return OS32_ERR_NOSYS; /* 装置の pitch の欄は 16 bit */
        }
        unsigned long long slice = (unsigned long long)pitch * ((h + block - 1) / block);
        l->level[i] = (GFX2_SurfaceLevel){total, pitch, slice};
        total += slice * d;
        if (total > ~0u) return OS32_ERR_INVAL;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
        if (d > 1) d >>= 1;
    }
    if (cube) {
        if (!*linear) total = (total + 127) & ~127ULL;
        l->face_bytes = total;
        total *= 6;
        if (total > ~0u) return OS32_ERR_INVAL;
    }
    l->bytes = total;
    if (multi) l->flags = GFX2_LAYOUT_RAW;
    return 0;
}

static bool simple(const struct gfx2_surf *s)
{
    return s->shape == GFX2_SHAPE_2D && s->levels == 1 && s->samples == 1 &&
           !s->tiling && s->fmt < GFX2_FMT_Z16 && !(s->usage & GFX2_USE_TARGET);
}

int gf3d_layout(void *ctx, const struct gfx2_surf *s, struct gfx2_surf_layout *l)
{
    if (simple(s)) return OS32_ERR_NOSYS;
    u32 linear;
    return surface_layout(ctx, s, l, &linear);
}

int gf3d_level(struct gf_v2 *g, const struct gfx2_surf *s, const GFX2_3dRef *ref,
               u32 *off, u32 *pitch, u32 *linear)
{
    /* 検査済みの 2D 面は先頭段の pitch と配置を作成時に保存してある。
     * 多重標本の RAW は線形。圧縮面は RAW だけでは並びが決まらない。 */
    if (s->shape == GFX2_SHAPE_2D && s->levels == 1 &&
        !(s->fmt >= GFX2_FMT_DXT1 && s->fmt <= GFX2_FMT_DXT5)) {
        *off = 0;
        *pitch = s->pitch;
        *linear = !s->raw || s->samples > 1;
        return 0;
    }
    struct gfx2_surf_layout l = {.levels = s->levels};
    int rc = surface_layout(g, s, &l, linear);
    if (rc) return rc;
    const GFX2_SurfaceLevel *level = &l.level[ref->level];
    *off = level->off + ref->face * l.face_bytes;
    if (s->shape != GFX2_SHAPE_VOLUME || !(l.flags & GFX2_LAYOUT_RAW))
        *off += ref->slice * level->slice_bytes;
    *pitch = level->pitch;
    return 0;
}

int gf3d_layout_tiled(struct gf_v2 *g, const struct gfx2_surf *s, struct gfx2_surf_layout *l)
{
    if (s->pool != GFX2_POOL_VRAM || s->shape != GFX2_SHAPE_2D ||
        s->levels != 1 || s->samples != 1 ||
        (s->fmt >= GFX2_FMT_DXT1 && s->fmt <= GFX2_FMT_DXT5))
        return OS32_ERR_NOSYS;
    u32 pitch = gf5_tile_pitch(s->w * gf3d_format_bytes(s->fmt));
    if (pitch > 0xffff) return OS32_ERR_NOSYS;
    l->bytes = pitch * ((s->h + 63) & ~63u);
    l->level[0] = (GFX2_SurfaceLevel){0, pitch, l->bytes};
    l->align = 65536;
    l->flags = 0;
    return 0;
}
