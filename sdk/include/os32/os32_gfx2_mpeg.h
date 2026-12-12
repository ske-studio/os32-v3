#ifndef OS32_GFX2_MPEG_H
#define OS32_GFX2_MPEG_H

#include "os32_gfx2.h"
#include "os32_gfx2_draw.h"
#include "os32_gfx2_video.h"

typedef struct {
    unsigned long ref, parity;  /* ref: 0 unused, 1/2 select src[0/1] */
    int dx, dy;
} GFX2_MpegTap;

typedef struct {
    GFX2_ExtHeader h;
    unsigned long check;
    GFX2_VideoFrame dst, src[2];
    unsigned long mbx, mby, component, block, picture, dct, pred, stage, scale;
    GFX2_MpegTap tap[2][2];
    signed short coeff[64];
    unsigned char matrix[64];
} GFX2_MpegBlock;

#define GFX2_MPEG_COMPONENT_Y 0u
#define GFX2_MPEG_COMPONENT_CB 1u
#define GFX2_MPEG_COMPONENT_CR 2u
#define GFX2_MPEG_PICTURE_FRAME 0u
#define GFX2_MPEG_PICTURE_TOP 1u
#define GFX2_MPEG_PICTURE_BOTTOM 2u
#define GFX2_MPEG_DCT_FRAME 0u
#define GFX2_MPEG_DCT_FIELD 1u
#define GFX2_MPEG_PRED_INTRA 0u
#define GFX2_MPEG_PRED_FRAME 1u
#define GFX2_MPEG_PRED_FIELD 2u
#define GFX2_MPEG_PRED_SPLIT16X8 3u
#define GFX2_MPEG_PRED_DUAL_PRIME 4u
#define GFX2_MPEG_STAGE_LEVEL 0u
#define GFX2_MPEG_STAGE_DEQUANT 1u
#define GFX2_MPEG_STAGE_ZERO 2u

#define GFX2_MPEG_CAPS_FORMAT(F) (0x10500ul + ((unsigned long)(F) << 4))
#define GFX2_MPEG_CAPS_STAGE(F, S) (GFX2_MPEG_CAPS_FORMAT(F) + (((unsigned long)(S) + 1ul) << 16))

int gfx2_mpeg_block(GX *g, const GFX2_MpegBlock *cmd);

#endif
