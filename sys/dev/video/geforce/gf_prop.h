/* GeForce gf_prop declarations. */
#ifndef GF_PROP_H
#define GF_PROP_H
#include "types.h"
#include "os32_gfx2_3d.h"

struct gf_v2;

int gf_prop_check(struct gf_v2 *, const GFX2_Prop *);
int gf_prop_set(struct gf_v2 *, const GFX2_Prop *);
int gf_prop_get(struct gf_v2 *, const GFX2_Prop *, i32 *value);

#endif
