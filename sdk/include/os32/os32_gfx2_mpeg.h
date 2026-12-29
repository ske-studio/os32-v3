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
    GFX2_VideoFrame dst, src[2];
    unsigned long mbx, mby, picture, dct, pred, stage, scale, cbp;
    GFX2_MpegTap tap[2][2];
    unsigned char matrix[2][64];
    signed short coeff[6][64];  /* Packed in cbp order, bit 5 first. */
} GFX2_MpegMacroblock;

/* One frame or field, alone in an extension list. */
typedef struct {
    GFX2_ExtHeader h;
    GFX2_VideoFrame dst, src[2];  /* Sources in prediction slot order. */
    unsigned long picture, refs;  /* GFX2_MPEG_PICTURE_*, 0..2 sources */
    GFX2_VideoRef res_y, res_c, map;
} GFX2_MpegPicture;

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

typedef char gfx2_chk_MpegMacroblock[sizeof(unsigned long) != 4 || sizeof(GFX2_MpegMacroblock) == 1108 ? 1 : -1];

typedef char gfx2_chk_MpegPicture[sizeof(unsigned long) != 4 || sizeof(GFX2_MpegPicture) == 148 ? 1 : -1];

void gfx2_mpeg_route(unsigned long allow);
int gfx2_mpeg_macroblocks(GX *g, const GFX2_MpegMacroblock *const *mb, unsigned long n);

#endif
