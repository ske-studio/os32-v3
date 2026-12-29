/* DVD_SHADER_DESIGN §3-4 */
#include "gf_v2.h"
#include "gf_vdec.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

static bool vd_plane(const struct gfx2_surf *s)
{
    return s->pool == GFX2_POOL_VRAM && !s->raw && s->samples == 1 && !s->tiling &&
           !((s->gpu_off | s->pitch) & 63) && s->w <= 4096 && s->h <= 4096;
}

static struct gf3d_view vd_whole(const struct gfx2_surf *s)
{
    return (struct gf3d_view){s->gpu_off, s->pitch, s->w, s->h};
}

static struct gf3d_view vd_field(struct gf3d_view v, u32 p)
{
    v.pos += p * v.pitch;
    v.pitch *= 2;
    v.h /= 2;
    return v;
}

static inline struct gf3d_view vd_band(const struct gfx2_surf *map, u32 band)
{
    struct gf3d_view v = vd_whole(map);
    v.h /= 16;
    v.pos += band * v.h * v.pitch;
    return v;
}

enum vd_kind { VD_Y, VD_PAIR, VD_WORD };

static int vd_tex(struct gf_v2 *g, u32 unit, const struct gf3d_view *v, enum vd_kind kind, u32 dl)
{
    static const u32 fmt[] = {0x0001e129, 0x0001eb29, 0x0001e529};
    static const u32 swz[] = {0xaaff, 0xaa1b, 0xaae4};
    GF3D_EMIT(g->ch, dl, 0x1a00 + 32 * unit, v->pos, fmt[kind], 0x00030303,
              0x80000000, swz[kind], 0x01013fd6, v->w << 16 | v->h, 0);
    GF3D_EMIT(g->ch, dl, 0x1840 + 4 * unit, 0x00100000 | v->pitch);
    return 0;
}

static int vd_quad(struct gf_v2 *g, u32 comp, u32 w, u32 h, u32 dl)
{
    struct { GFX2_3dVertex v; GFX2_3dAttr extra[4]; u32 data[40]; } vertex = {0};
    struct gfx2_3d_state st = {.vertex = &vertex.v};
    GFX2_3dDraw draw = {.prim = 6, .count = 4};
    u32 *p = gf3d_quad_attrs(&vertex.v, 40, 4);
    for (u32 i = 0; i < 4; ++i, p += 10) {
        u32 x = (i & 1) * w, y = (i >> 1) * h;
        p[0] = gf3d_f32(x, 4);
        p[1] = gf3d_f32(y, 2 << comp);
        p[3] = 0x3f800000;
        p[4] = 0xffffffff;
        p[5] = 0xff000000;
        p[6] = gf3d_f32(x, 1 << comp);
        p[7] = p[1];
        p[8] = gf3d_f32(x, 16);
        p[9] = gf3d_f32(y, 16);
    }
    if (gf3d_vertex_fixed(g, dl) || gf3d_vertex(g, NULL, &st, dl) ||
        gf3d_draw(g, NULL, &st, &draw, dl)) return OS32_ERR_IO;
    return 0;
}

int gf_vdec_picture_check(struct gf_v2 *g, const struct gfx2_ext *x,
                          const GFX2_MpegPicture *pic, struct gf3d_need *need)
{
    for (u32 i = 0; i < pic->refs; ++i) {
        if (!vd_plane(gfx2_ext_surf(x, pic->src[i].p[0].sid)) ||
            !vd_plane(gfx2_ext_surf(x, pic->src[i].p[1].sid))) return OS32_ERR_NOSYS;
    }
    if (!vd_plane(gfx2_ext_surf(x, pic->dst.p[0].sid)) ||
        !vd_plane(gfx2_ext_surf(x, pic->dst.p[1].sid)) ||
        !vd_plane(gfx2_ext_surf(x, pic->res_y.sid)) ||
        !vd_plane(gfx2_ext_surf(x, pic->res_c.sid)) ||
        !vd_plane(gfx2_ext_surf(x, pic->map.sid))) return OS32_ERR_NOSYS;
    need->words += 1200;
    return 0;
}

int gf_vdec_picture(struct gf_v2 *g, const struct gfx2_ext *x,
                    const GFX2_MpegPicture *pic, u32 dl)
{
    for (u32 c = 0; c < 2; ++c) {
        if (gf_vdec_program(g, c, pic->refs, dl)) return OS32_ERR_IO;
        for (u32 i = 0; i < pic->refs; ++i) {
            struct gf3d_view ref = vd_whole(gfx2_ext_surf(x, pic->src[i].p[c].sid));
            if (vd_tex(g, i, &ref, c ? VD_PAIR : VD_Y, dl)) return OS32_ERR_IO;
        }
        struct gf3d_view dst = vd_whole(gfx2_ext_surf(x, pic->dst.p[c].sid));
        dst.w = pic->dst.w / 4;
        struct gf3d_view res = vd_whole(gfx2_ext_surf(x, c ? pic->res_c.sid : pic->res_y.sid));
        for (u32 p = 0; p < 2; ++p) {
            if (pic->picture && pic->picture != p + 1) continue;
            struct gf3d_view src = vd_field(res, p), target = vd_field(dst, p);
            if (vd_tex(g, 2, &src, c ? VD_WORD : VD_PAIR, dl)) return OS32_ERR_IO;
            for (u32 i = 0; i < pic->refs; ++i) {
                const struct gfx2_surf *map = gfx2_ext_surf(x, pic->map.sid);
                u32 band = 8*c + 4*p + 2*i;
                struct gf3d_view a = vd_band(map, band), b = vd_band(map, band + 1);
                if (vd_tex(g, 3 + 2*i, &a, VD_WORD, dl) ||
                    vd_tex(g, 4 + 2*i, &b, VD_WORD, dl))
                    return OS32_ERR_IO;
            }
            if (gf3d_target_view(g, &target, dl)) return OS32_ERR_IO;
            GF3D_EMIT(g->ch, dl, 0x0110, 0);
            if (flush_texture(g, dl) || vd_quad(g, c, pic->dst.w, pic->dst.h, dl))
                return OS32_ERR_IO;
        }
    }
    return 0;
}
