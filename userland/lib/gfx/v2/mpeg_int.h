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

struct mpeg_view {
    u8 *base;
    u32 pitch;   /* bytes per physical row */
    u32 w, h;    /* component samples in frame coordinates */
    u32 step, byte;  /* bytes per cell and component offset */
};

struct mpeg_tap {
    struct mpeg_view src;
    u32 parity;
    int dx, dy;  /* half samples in the reference grid */
};

struct mpeg_part {
    u32 count;
    struct mpeg_tap tap[2];
};

struct mpeg_plan {
    const Block *cmd;
    struct mpeg_view dst;
    struct mpeg_part part[2];
    u32 rows;    /* component macroblock height */
};

u8 mpeg_predict(const struct mpeg_plan *plan, u32 x, u32 y);
void mpeg_idct(const short in[64], short out[64]);
void mpeg_iq(const Block *cmd, short out[64]);
#endif
