#ifndef GFX_V2_GFX2_3D_H
#define GFX_V2_GFX2_3D_H
#include "gfx2_sw.h"

/* V/gfx2_3d.h: 全部 static inline (部品の import を増やさない) */
struct gfx2_3d_state {                    /* NULL は既定 (全部 0 の記録と同じ意味) */
    const GFX2_3dTarget *target; const GFX2_3dRaster *raster; const GFX2_3dVertex *vertex;
    const GFX2_3dTexture *tex[16]; const GFX2_3dProgram *program[2];
    const GFX2_3dDepthStencil *depth; const GFX2_3dBlend *blend; };
static inline const GFX2_ExtHeader *gfx2_ext_next(const struct gfx2_ext *x, const GFX2_ExtHeader *p);   /* p = NULL で最初。無ければ NULL */
static inline void gfx2_3d_apply(struct gfx2_3d_state *, const GFX2_ExtHeader *);   /* 33〜36・38 (op 0)・40・41 を差し替える */
static inline struct gfx2_surf *gfx2_ext_surf(const struct gfx2_ext *x, u32 index) { return index ? x->ref[index - 1].s : 0; }
static inline u32 gfx2_ext_index(const struct gfx2_ext_ref *r, u32 off, u32 bits);  /* LE の 16・32 bit。kva か、頁ごとに P2V(pfn) */

#endif
