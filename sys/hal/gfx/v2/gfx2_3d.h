#ifndef GFX_V2_GFX2_3D_H
#define GFX_V2_GFX2_3D_H
#include "gfx2_sw.h"
#include "os32_gfx2_mpeg.h"
#include "memmap.h"

/* V/gfx2_3d.h: 全部 static inline (部品の import を増やさない) */
struct gfx2_3d_state {                    /* NULL は既定 (全部 0 の記録と同じ意味) */
    const GFX2_3dTarget *target; const GFX2_3dRaster *raster; const GFX2_3dVertex *vertex;
    const GFX2_3dTexture *tex[16]; const GFX2_3dProgram *program[2];
    const GFX2_3dDepthStencil *depth; const GFX2_3dBlend *blend; };

static inline const GFX2_MpegItem *gfx2_mpeg_run_items(const struct gfx2_ext *x, const GFX2_MpegRun *m)
{
    const struct gfx2_ext_ref *r = &x->ref[m->data.sid - 1];
    return (const GFX2_MpegItem *)(r->kva + r->s->bytes) - m->count;
}

static inline const GFX2_ExtHeader *gfx2_ext_next(const struct gfx2_ext *x,
                                                 const GFX2_ExtHeader *p)
{
    const u8 *next = p ? (const u8 *)p + p->bytes : (const u8 *)x->rec + sizeof(GFX2_ExtList);
    return next < (const u8 *)x->rec + x->bytes ? (const void *)next : NULL;
}

static inline void gfx2_3d_apply(struct gfx2_3d_state *st, const GFX2_ExtHeader *p)
{
    const void *rec = p;
    switch (p->code) {
    case GFX2_EXT_3D_RASTER: st->raster = rec; break;
    case GFX2_EXT_3D_VERTEX: st->vertex = rec; break;
    case GFX2_EXT_3D_TEXTURE: {
        const GFX2_3dTexture *t = rec;
        st->tex[t->unit] = t->sid ? t : NULL;
        break;
    }
    case GFX2_EXT_3D_PROGRAM: st->program[((const GFX2_3dProgram *)rec)->stage] = rec; break;
    case GFX2_EXT_3D_TARGET:
        if (!((const GFX2_3dTarget *)rec)->op) st->target = rec;
        break;
    case GFX2_EXT_3D_DEPTH_STENCIL: st->depth = rec; break;
    case GFX2_EXT_3D_BLEND: st->blend = rec; break;
    }
}

static inline struct gfx2_surf *gfx2_ext_surf(const struct gfx2_ext *x, u32 index)
{
    return index ? x->ref[index - 1].s : NULL;
}

static inline const u8 *gfx2_ext_run(const struct gfx2_ext_ref *r, u32 off, u32 *bytes)
{
    if (r->kva) return r->kva + off;
    u32 left = 4096 - (off & 4095);
    if (*bytes > left) *bytes = left;
    return P2V((r->pfn[off >> 12] << 12) + (off & 4095));
}

static inline u32 gfx2_ext_index(const struct gfx2_ext_ref *r, u32 off, u32 bits)
{
    /* 幅で整列しているので 1 個の index は頁をまたがない。 */
    const u8 *p = r->kva ? r->kva + off : P2V((r->pfn[off >> 12] << 12) + (off & 4095));
    u32 v = p[0] | (p[1] << 8);
    return bits == 16 ? v : v | (p[2] << 16) | ((u32)p[3] << 24);
}

static inline void gfx2_3d_ref_size(const struct gfx2_ext *x, const GFX2_3dRef *r,
                                    u32 *w, u32 *h)
{
    const struct gfx2_surf *s = gfx2_ext_surf(x, r->sid);
    *w = s->w >> r->level;
    *h = s->h >> r->level;
    if (!*w) *w = 1;
    if (!*h) *h = 1;
}

static inline void gfx2_3d_clip(i64 *lo, i64 *hi, i64 start, u32 size)
{
    if (*lo < start) *lo = start;
    if (*hi > start + size) *hi = start + size;
}

static inline int gfx2_3d_rect(const struct gfx2_ext *x, const struct gfx2_3d_state *st,
                               int clear, struct gfx2_rect *out)
{
    const GFX2_3dTarget *t = st->target;
    const GFX2_3dRaster *r = st->raster;
    u32 w, h;
    gfx2_3d_ref_size(x, t->ncolor ? t->color : &t->depth, &w, &h);
    i64 x0 = 0, y0 = 0, x1 = w, y1 = h;
    if (r && !clear && r->vw) {
        gfx2_3d_clip(&x0, &x1, r->vx, r->vw);
        gfx2_3d_clip(&y0, &y1, r->vy, r->vh);
    }
    if (r && (r->flags & GFX2_RS_SCISSOR)) {
        gfx2_3d_clip(&x0, &x1, r->sx, r->sw);
        gfx2_3d_clip(&y0, &y1, r->sy, r->sh);
    }
    if (x1 <= x0 || y1 <= y0) return 0;
    *out = (struct gfx2_rect){x0, y0, x1 - x0, y1 - y0};
    return 1;
}
#endif
