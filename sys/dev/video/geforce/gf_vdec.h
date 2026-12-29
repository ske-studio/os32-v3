#ifndef GF_VDEC_H
#define GF_VDEC_H
#include "gf3d.h"
#include "os32_gfx2_mpeg.h"

int gf_vdec_picture_check(struct gf_v2 *, const struct gfx2_ext *, const GFX2_MpegPicture *,
                          struct gf3d_need *);
int gf_vdec_picture(struct gf_v2 *, const struct gfx2_ext *, const GFX2_MpegPicture *, u32 dl);
int gf_vdec_program(struct gf_v2 *, u32 comp, u32 refs, u32 dl);
#endif
