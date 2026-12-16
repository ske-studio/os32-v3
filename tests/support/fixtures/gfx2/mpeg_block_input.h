#ifndef GFX2_FIXTURE_MPEG_BLOCK_INPUT_H
#define GFX2_FIXTURE_MPEG_BLOCK_INPUT_H

#include "os32_gfx2_mpeg.h"

/* Independent wire input for raw gfx2_extended only. */
struct mpeg_frame_input {
    u32 fmt, w, h, refs[3][2];
};
struct mpeg_block_input {
    GFX2_ExtHeader header;
    u32 check;
    struct mpeg_frame_input dst, src[2];
    u32 mbx, mby, component, block, picture, dct, pred, stage, scale;
    struct { u32 ref, parity; i32 dx, dy; } tap[2][2];
    i16 coeff[64];
    u8 matrix[64];
};
_Static_assert(sizeof(struct mpeg_block_input) == 412, "MPEG block wire size");

_Static_assert(sizeof(struct mpeg_block_input) == sizeof(GFX2_MpegBlock), "MPEG block size");
_Static_assert(sizeof(struct mpeg_frame_input) == sizeof(GFX2_VideoFrame), "MPEG frame size");
_Static_assert(sizeof(((struct mpeg_block_input *)0)->tap[0][0]) == sizeof(GFX2_MpegTap),
               "MPEG tap size");
#define MPEG_OFFSET(raw, sdk) \
    _Static_assert(__builtin_offsetof(struct mpeg_block_input, raw) == \
                   __builtin_offsetof(GFX2_MpegBlock, sdk), #raw)
MPEG_OFFSET(header, h);
MPEG_OFFSET(check, check);
MPEG_OFFSET(dst, dst);
MPEG_OFFSET(src, src);
MPEG_OFFSET(mbx, mbx);
MPEG_OFFSET(mby, mby);
MPEG_OFFSET(component, component);
MPEG_OFFSET(block, block);
MPEG_OFFSET(picture, picture);
MPEG_OFFSET(dct, dct);
MPEG_OFFSET(pred, pred);
MPEG_OFFSET(stage, stage);
MPEG_OFFSET(scale, scale);
MPEG_OFFSET(tap, tap);
MPEG_OFFSET(coeff, coeff);
MPEG_OFFSET(matrix, matrix);
MPEG_OFFSET(dst.fmt, dst.fmt);
MPEG_OFFSET(dst.w, dst.w);
MPEG_OFFSET(dst.h, dst.h);
MPEG_OFFSET(tap[0][0].ref, tap[0][0].ref);
MPEG_OFFSET(tap[0][0].parity, tap[0][0].parity);
MPEG_OFFSET(tap[0][0].dx, tap[0][0].dx);
MPEG_OFFSET(tap[0][0].dy, tap[0][0].dy);
MPEG_OFFSET(dst.refs[0][0], dst.p[0].sid);
MPEG_OFFSET(dst.refs[0][1], dst.p[0].gen);
#undef MPEG_OFFSET

static struct mpeg_block_input mpeg_zero(const u32 dst[3], const u32 src[3], u32 w, u32 h)
{
    struct mpeg_block_input cmd = {
        .header = {GFX2_EXT_MPEG_BLOCK, sizeof(cmd)},
        .dst = {.fmt = 3, .w = w, .h = h},
        .src = {{.fmt = 3, .w = w, .h = h}},
        .pred = 1, .stage = 2, .tap = {{{.ref = 1}}}
    };
    for (u32 i = 0; i < 3; i++) {
        cmd.dst.refs[i][0] = dst[i];
        cmd.src[0].refs[i][0] = src[i];
        cmd.dst.refs[i][1] = cmd.src[0].refs[i][1] = 1;
    }
    return cmd;
}

#endif
