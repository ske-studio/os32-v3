/* GFX3D_GEFORCE §4.1, §4.3. Check and issue share the same state transitions. */
#include "gf_v2.h"
#include "gf3d.h"
#include "gf_mpeg.h"
#include "gf_vdec.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

static bool ready(const struct gf_v2 *g)
{
    return gf3d.ready && g->ch && gf3d.epoch == g->ch->epoch;
}

void gf3d_caps(const struct gf_v2 *g, GFX2_Caps *o)
{
    if (!ready(g)) return;
    gf3d_target_caps(o);
    gf3d_draw_caps(o);
    gf3d_texture_caps(o);
    gf3d_fragment_caps(o);
    gf3d_program_caps(o);
    gf3d_copy_caps(o);
    gf3d_query_caps(o);
}

static int word(struct gf_v2 *g, u16 method, u32 value, u32 dl)
{
    return gf2_emit(g->ch, GF3D_SUBC, method, false, &value, 1, dl);
}

int flush_texture(struct gf_v2 *g, u32 dl)
{
    int rc = word(g, 0x1710, 0, dl);
    if (!rc) rc = word(g, 0x1fd8, 2, dl);
    return rc ? rc : word(g, 0x1fd8, 1, dl);
}

int gf3d_defaults(struct gf_v2 *g, u32 dl)
{
    static const struct { u16 method; u32 value; } defaults[] = {
        {0x1dac, 0}, {0x147c, 0}, {0x1ee8, 0}, {0x1d7c, 0xffff0000},
        {0x1478, 0}, {0x1e98, 0x01000000}
    };
    struct gfx2_3d_state st = {0};
    int rc = gf3d_room(g->ch, GF3D_DEFAULT_WORDS, GF3D_DEFAULT_WORDS, dl);
    for (u32 i = 0; !rc && i < 16; ++i) rc = word(g, 0x1a0c + 32 * i, 0, dl);
    for (u32 i = 0; !rc && i < sizeof(defaults) / sizeof(defaults[0]); ++i)
        rc = word(g, defaults[i].method, defaults[i].value, dl);
    if (!rc) rc = gf3d_state(g, NULL, &st, dl);
    if (!rc) rc = flush_texture(g, dl);
    for (u32 i = 0; !rc && i < 3; ++i) rc = word(g, 0x1718, 0, dl);
    return rc;
}

static bool raster_ext(const GFX2_3dRaster *r)
{
    return r && (r->sprite || r->sample_off || r->clip_planes ||
        (r->flags & (GFX2_RS_STIPPLE | GFX2_RS_MULTISAMPLE |
                     GFX2_RS_ALPHA_COVERAGE | GFX2_RS_ALPHA_ONE)));
}

enum {
    TARGET = 1, RASTER = 2, STATE = 4, VERTEX = 8, VPROG = 16, FRAG = 32
};
#define TEX(u) (64U << (u))

/* Each pair takes the same arguments except for the deadline / estimate. */
#define RUN(fn, ...) do { \
    int rc = emit ? fn(g, x, __VA_ARGS__, dl) : fn##_check(g, x, __VA_ARGS__, need); \
    if (rc) return rc; \
} while (0)

static int gf3d_walk(struct gf_v2 *g, const struct gfx2_ext *x, int emit, u32 dl,
                     struct gf3d_need *need)
{
    struct gfx2_3d_state st = {0};
    const GFX2_ExtHeader *p = NULL;
    u32 dirty = VPROG | FRAG;
    bool flush = false, ext_on = false;
    gf3d.vp_loaded = NULL;
    while ((p = gfx2_ext_next(x, p))) {
        const void *rec = p;
        if (emit && gf_v2_mpeg_wait(g)) return OS32_ERR_IO;
        gfx2_3d_apply(&st, p);
        switch (p->code) {
        case GFX2_EXT_MPEG_PICTURE: RUN(gf_vdec_picture, rec); continue;
        case GFX2_EXT_3D_RASTER:
            dirty |= RASTER | STATE | FRAG;
            if (st.program[1] && st.program[1]->lang) dirty |= VPROG;
            continue;
        case GFX2_EXT_3D_VERTEX: dirty |= VERTEX; continue;
        case GFX2_EXT_3D_TEXTURE: {
            u32 u = ((const GFX2_3dTexture *)rec)->unit;
            dirty |= TEX(u);
            if (u < 2) dirty |= FRAG;
            continue;
        }
        case GFX2_EXT_3D_PROGRAM:
            if (((const GFX2_3dProgram *)rec)->stage) dirty |= VPROG | RASTER | VERTEX;
            else {
                dirty |= FRAG;
                if (st.program[1] && st.program[1]->lang) dirty |= VPROG;
            }
            continue;
        case GFX2_EXT_3D_TARGET:
            if (!((const GFX2_3dTarget *)rec)->op) dirty |= TARGET | STATE;
            else {
                RUN(gf3d_copy, rec);
                if (emit && gf_v2_deadline(g->ch, GF3_TIMEOUT_US, &dl)) return OS32_ERR_IO;
                dirty = TEX(16) - 1;
                flush = true;
            }
            continue;
        case GFX2_EXT_3D_DEPTH_STENCIL:
        case GFX2_EXT_3D_BLEND: dirty |= STATE; continue;
        case GFX2_EXT_3D_CONSTANT: RUN(gf3d_constant, rec); continue;
        case GFX2_EXT_3D_QUERY: RUN(gf3d_query, rec); continue;
        case GFX2_EXT_3D_CLEAR:
        case GFX2_EXT_3D_DRAW: break;
        default: return emit ? OS32_ERR_IO : OS32_ERR_NOSYS;
        }

        bool clear = p->code == GFX2_EXT_3D_CLEAR;
        struct gfx2_rect r;
        if (!gfx2_3d_rect(x, &st, clear, &r)) continue;
        if (emit) {
            int rc = gf3d_room(g->ch, GF3D_GROUP_WORDS, need->words, dl);
            if (rc) return rc;
        }
        if (dirty & (TARGET | RASTER | VPROG)) {
            RUN(gf3d_target, &st);
            if (dirty & TARGET) flush = true;
            dirty &= ~(TARGET | RASTER);
        }
        if (clear) {
            RUN(gf3d_clear, &st, rec);
            dirty |= RASTER;
            if (((const GFX2_3dClear *)rec)->mask & 2) dirty |= STATE;
            continue;
        }
        if (dirty & STATE) {
            RUN(gf3d_state, &st);
            bool ext = raster_ext(st.raster);
            if (ext || ext_on) RUN(gf3d_raster_ext, &st);
            ext_on = ext;
        }
        bool vp = st.program[1] && st.program[1]->lang;
        bool programmed = vp && (dirty & VPROG);
        if (programmed) RUN(gf3d_program, &st);
        if (emit && !vp && ((dirty & VPROG) || !gf3d.vp_fixed)) {
            int rc = gf3d_vertex_fixed(g, dl);
            if (rc) return rc;
        }
        if (dirty & VERTEX) RUN(gf3d_vertex, &st);
        for (u32 u = 0; u < 16; ++u) {
            if (!(dirty & TEX(u))) continue;
            if (st.tex[u]) RUN(gf3d_texture, &st, u);
            else if (emit) {
                int rc = word(g, 0x1a0c + 32 * u, 0, dl);
                if (rc) return rc;
            }
        }
        if (dirty & FRAG) {
            if (!st.program[0] || !st.program[0]->lang) RUN(gf3d_fragment, &st);
            else if (!programmed) RUN(gf3d_program, &st);
        }
        dirty = 0;
        if (emit && flush) {
            int rc = word(g, 0x0110, 0, dl);
            if (!rc) rc = flush_texture(g, dl);
            if (rc) return rc;
            flush = false;
        }
        RUN(gf3d_draw, &st, rec);
    }
    return emit ? word(g, 0x0110, 0, dl) : 0;
}
#undef RUN

int gf3d_check(struct gf_v2 *g, const struct gfx2_ext *x)
{
    if (!ready(g)) return OS32_ERR_NOSYS;
    const GFX2_ExtHeader *p = gfx2_ext_next(x, NULL);
    if (p && p->code == GFX2_EXT_MPEG_BLOCK) return gf_mpeg_run_check(g, x, p);
    struct gf3d_need need = {0};
    return gf3d_walk(g, x, 0, 0, &need);
}

int gf3d_emit(struct gf_v2 *g, const struct gfx2_ext *x)
{
    u32 dl;
    if (!ready(g) || gf_v2_deadline(g->ch, GF3_TIMEOUT_US, &dl)) return OS32_ERR_IO;
    // HAL は記録 6 だけの束を検査済み。3D の状態は使わない。
    const GFX2_ExtHeader *p = gfx2_ext_next(x, NULL);
    if (p && p->code == GFX2_EXT_MPEG_BLOCK) return gf_mpeg_run_emit(g, x, p, dl);
    struct gf3d_need need = {0};
    if (gf3d_walk(g, x, 0, 0, &need)) return OS32_ERR_IO;
    if (need.frags && gf3d_fragment_upload(g, x, dl)) return OS32_ERR_IO;
    u32 words = need.words + GF3D_GROUP_WORDS;
    if (gf2_reserve(g->ch, words > GF2_RESERVE_MAX ? GF2_RESERVE_MAX : words, dl) ||
        gf3d_defaults(g, dl) || gf3d_walk(g, x, 1, dl, &need)) return OS32_ERR_IO;
    return 0;
}
