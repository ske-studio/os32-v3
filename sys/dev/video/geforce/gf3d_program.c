/* GFX3D_GEFORCE §4.5. Native programs and vertex constants. */
#include "gf_v2.h"
#include "gf3d.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

/* Both walks start with vp_loaded == NULL. A long program overlaps the
 * fixed instructions, so it cannot be reused across program switches. */
static const GFX2_3dProgram *cached(const GFX2_3dProgram *vp)
{
    return vp->words / 4 <= GF3D_VP_FIXED ? vp : NULL;
}

int gf3d_program_check(struct gf_v2 *g, const struct gfx2_ext *x,
                       const struct gfx2_3d_state *st, struct gf3d_need *need)
{
    const GFX2_3dProgram *vp = st->program[1], *fp = st->program[0];
    if (fp && fp->lang) {
        if (st->tex[0] && (st->tex[0]->flags & GFX2_TX_KEY)) return OS32_ERR_NOSYS;
        need->words += 6;
    }
    if (vp && vp->lang) {
        if (vp != gf3d.vp_loaded) {
            need->words += 2 + 5 * (vp->words / 4);
            gf3d.vp_loaded = cached(vp);
        }
        need->words += 7;
    }
    return 0;
}

int gf3d_program(struct gf_v2 *g, const struct gfx2_ext *x,
                 const struct gfx2_3d_state *st, u32 dl)
{
    const GFX2_3dProgram *vp = st->program[1], *fp = st->program[0];
    if (vp && vp->lang) {
        if (vp != gf3d.vp_loaded) {
            GF3D_EMIT(g->ch, dl, 0x1e9c, 0);
            for (u32 i = 0; i < vp->words; i += 4) {
                const unsigned long *v = vp->code + i;
                GF3D_EMIT(g->ch, dl, 0x0b80, v[0], v[1], v[2], v[3]);
            }
            gf3d.vp_loaded = cached(vp);
            if (!gf3d.vp_loaded) gf3d.vp_fixed = 0;
        }
        u32 inputs = fp && fp->lang ? fp->in_mask : 0xc003;
        GF3D_EMIT(g->ch, dl, 0x1ea0, 0);
        GF3D_EMIT(g->ch, dl, 0x1ff0, vp->in_mask, vp->out_mask | inputs);
        /* 33 に変換があれば clip 座標、無ければ画面の座標と rhw */
        GF3D_EMIT(g->ch, dl, 0x1e94, st->raster && st->raster->scale[0] ? 0x11 : 0x103);
    }
    if (fp && fp->lang) {
        const struct gfx2_surf *s = gfx2_ext_surf(x, fp->sid);
        u32 addr = s->gpu_off + fp->offset;
        GF3D_EMIT(g->ch, dl, 0x08e4, addr | (s->pool == GFX2_POOL_GART ? 2 : 1));
        GF3D_EMIT(g->ch, dl, 0x1d60, fp->control);
        GF3D_EMIT(g->ch, dl, 0x0b40, 0);
    }
    return 0;
}

int gf3d_constant_check(struct gf_v2 *g, const struct gfx2_ext *x,
                        const GFX2_3dConstant *c, struct gf3d_need *need)
{
    need->words += 6 * c->count;
    return 0;
}

int gf3d_constant(struct gf_v2 *g, const struct gfx2_ext *x,
                  const GFX2_3dConstant *c, u32 dl)
{
    for (u32 i = 0; i < c->count; ++i) {
        const GFX2_F32 *v = c->v + 4 * i;
        GF3D_EMIT(g->ch, dl, 0x1efc, c->first + i, v[0], v[1], v[2], v[3]);
    }
    return 0;
}

void gf3d_program_caps(GFX2_Caps *o)
{
    o->vs_version = o->ps_version = 1;
    o->max_tex_stages = 16;
    o->max_vp_const = 468;
}
