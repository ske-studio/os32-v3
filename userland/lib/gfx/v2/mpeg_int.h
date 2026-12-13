#ifndef OS32_MPEG_INT_H
#define OS32_MPEG_INT_H
#include "gx_internal.h"
#include "os32_gfx2_mpeg.h"

typedef GFX2_MpegBlock Block;

struct mpeg_shape {
    u32 nw, nh;  /* macroblock in component samples */
    u32 cw, ch;  /* component grid in frame coordinates */
    u32 count;   /* valid samples, including intra */
    u32 need;    /* required prediction partitions */
    u32 use_src; /* referenced source mask */
};

int mpeg_shape(const Block *cmd, struct mpeg_shape *out);
#endif
