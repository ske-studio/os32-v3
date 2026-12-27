/* GeForce gf_mpeg declarations. */
#ifndef GF_MPEG_H
#define GF_MPEG_H
#include "types.h"
#include "os32_gfx2_3d.h"

struct gf_v2;
struct gf3_ctx;
struct gf2_chan;
struct gf2_object;
struct gf_foundation;
struct gfx2_ext;
struct gf3d_need;

int gf_mpeg_object_new(struct gf2_chan *, u32 handle, struct gf2_object *out);
int gf_mpeg_init(struct gf3_ctx *, struct gf2_chan *, u32 dl);
void gf_mpeg_irq(struct gf_foundation *);
int gf_mpeg_check(struct gf_v2 *, const struct gfx2_ext *, const GFX2_ExtHeader *first, struct gf3d_need *);
int gf_mpeg_emit(struct gf_v2 *, const struct gfx2_ext *, const GFX2_ExtHeader *first, u32 dl);

#endif
