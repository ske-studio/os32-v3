/* The 2D host models have no Curie channel or property provider. */
#include "sys/dev/video/geforce/gf3d.h"
#include "sys/dev/video/geforce/gf_prop.h"
#include "os32_kapi_shared.h"

int gf3d_init(struct gf3_ctx *, struct gf2_chan *, u32) { return OS32_ERR_NOSYS; }
void gf3d_caps(const struct gf_v2 *, GFX2_Caps *) {}
int gf3d_layout(void *, const struct gfx2_surf *, struct gfx2_surf_layout *) { return OS32_ERR_NOSYS; }
int gf3d_check(struct gf_v2 *, const struct gfx2_ext *) { return OS32_ERR_NOSYS; }
int gf3d_emit(struct gf_v2 *, const struct gfx2_ext *) { return OS32_ERR_IO; }
int gf3d_query_read(struct gf_v2 *, const struct gfx2_ext *, u8 *) { return OS32_ERR_NOSYS; }
int gf3d_quad_check(struct gf_v2 *, const struct gfx2_exec *) { return OS32_ERR_NOSYS; }
int gf3d_quad_emit(struct gf_v2 *, const struct gfx2_exec *, u32) { return OS32_ERR_IO; }
int gf_prop_check(struct gf_v2 *, const GFX2_Prop *) { return OS32_ERR_NOSYS; }
int gf_prop_set(struct gf_v2 *, const GFX2_Prop *) { return OS32_ERR_IO; }
int gf_prop_get(struct gf_v2 *, const GFX2_Prop *, i32 *) { return OS32_ERR_NOSYS; }
