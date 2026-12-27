/* GFX3D_RECORDS §5.1, RAGE128_HW2 §7.4 */
#include "r128_send.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

static u32 texture_format(u32 fmt)
{
    if (fmt == GFX2_FMT_L8) return 8;
    if (fmt == GFX2_FMT_ARGB4444) return 15;
    u32 type = r128_datatype(fmt);
    return type >= 3 ? type : 0;
}

static bool texture_size(u32 n)
{
    return n && n <= 1024 && !(n & (n - 1));
}

int r128_3d_tex_layout(const struct gfx2_surf *s, struct gfx2_surf_layout *out)
{
    u32 w = s->w, h = s->h, type = texture_format(s->fmt);
    if (!type || s->shape != GFX2_SHAPE_2D || s->samples != 1 || s->tiling ||
        s->usage & GFX2_USE_SCANOUT || !texture_size(w) || !texture_size(h) ||
        !s->levels || s->levels > 11) return OS32_ERR_NOSYS;
    u32 cpp = type == 8 ? 1 : type == 6 ? 4 : 2;
    out->align = 32;
    out->flags = 0;
    out->bytes = 0;
    out->levels = s->levels;
    for (u32 i = 0; i < s->levels; i++) {
        u32 pitch = w * cpp;
        out->level[i] = (GFX2_SurfaceLevel){out->bytes, pitch, pitch * h};
        out->bytes += (pitch * h + 31) & ~31u;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    return 0;
}

int r128_3d_tex_check(const struct gfx2_ext *x, const struct gfx2_3d_state *st, u32 unit)
{
    const GFX2_3dTexture *t = st->tex[unit];
    const struct gfx2_surf *s = gfx2_ext_surf(x, t->sid);
    struct gfx2_surf_layout l;
    if (r128_3d_tex_layout(s, &l) || l.level[0].pitch != s->pitch ||
        t->wrap_s > 3 || t->wrap_t > 3 || t->wrap_r > 3 || t->aniso > 1 ||
        t->flags & ~GFX2_TX_KEY || t->lod_min ||
        (t->lod_max && t->lod_max < (s->levels - 1u) * 256)) return OS32_ERR_NOSYS;
    if ((t->flags & GFX2_TX_KEY) && (unit || t->min || t->mag || t->mip))
        return OS32_ERR_NOSYS;
    if (unit && (t->env_color != st->tex[0]->env_color ||
                 t->lod_bias != st->tex[0]->lod_bias)) return OS32_ERR_NOSYS;
    return 0;
}

/* mip を使わない時は 1 段の面として渡す。 */
static u32 used_levels(const struct gfx2_surf *s, const GFX2_3dTexture *t)
{
    return t->mip ? s->levels : 1;
}

static u32 size_word(const struct gfx2_surf *s, u32 levels)
{
    u32 w = __builtin_ctz(s->w), h = __builtin_ctz(s->h);
    u32 max = w > h ? w : h;
    u32 min = max >= levels ? max + 1 - levels : 0;
    return w | max << 4 | h << 8 | min << 12;
}

static u32 combine(u32 unit, u32 fmt, u32 env)
{
    static const u32 rgb[] = {0x00188043, 0, 0x00188040, 0x00188104, 0x00188046};
    static const u32 rgba[] = {0x0018c043, 0x00180040, 0x00188049, 0x0018c104, 0x0018c046};
    bool alpha = fmt == GFX2_FMT_ARGB1555 || fmt == GFX2_FMT_ARGB8888 ||
                 fmt == GFX2_FMT_ARGB4444;
    if (!alpha && env == 1) return unit ? 0x0218a040 : 0x02189040;
    return (unit ? 0x08002000 : 0x04001000) | (alpha ? rgba[env] : rgb[env]);
}

int r128_3d_tex(const struct gfx2_ext *x, const struct gfx2_3d_state *st, u32 unit)
{
    const GFX2_3dTexture *t = st->tex[unit];
    const struct gfx2_surf *s = gfx2_ext_surf(x, t->sid);
    struct gfx2_surf_layout l;
    int rc = r128_3d_tex_layout(s, &l);
    if (rc) return rc;
    u32 *p = r128_words;
    u32 min = 2 * t->mip + t->min, levels = used_levels(s, t);
    r128_pkt0(p++, unit ? 0x1d00 : 0x1cb0, unit ? 13 : 14);
    *p++ = unit | min << 1 | t->mag << 4 | (levels == 1 ? 0x80 : 0) |
           t->wrap_s << 8 | t->wrap_t << 11 | texture_format(s->fmt) << 16;
    *p++ = combine(unit, s->fmt, t->env);
    if (!unit) {
        u32 size = size_word(s, levels);
        if (st->tex[1]) size |= size_word(gfx2_ext_surf(x, st->tex[1]->sid),
                                            used_levels(gfx2_ext_surf(x, st->tex[1]->sid), st->tex[1])) << 16;
        *p++ = size;
    }
    u32 addr = r128_card_addr(s);
    for (u32 j = 0; j < 11; j++) {
        u32 level = j < levels ? levels - 1 - j : 0;
        *p++ = addr + l.level[level].off;
    }
    r128_pkt0(p++, unit ? 0x1d3c : 0x1d34, unit ? 1 : 2);
    if (!unit) *p++ = 0xff000000 | (t->env_color & 0xffffff);
    *p++ = t->border;
    return r128_send(r128_words, p - r128_words);
}

void r128_3d_caps(GFX2_Caps *out)
{
    out->tier3d_hw = 1;
    out->tier3d_now = r128_send_kind() >= 2;
    out->max_tex_w = out->max_tex_h = 1024;
    out->max_tex_stages = 2;
    out->max_rt = out->max_streams = out->max_samples = 1;
    out->max_prim = out->max_index = 65535;
    out->max_inline_words = 4092;
    out->y_bias_256 = 32;
}
