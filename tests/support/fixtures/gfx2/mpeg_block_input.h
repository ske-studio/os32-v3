#ifndef GFX2_FIXTURE_MPEG_BLOCK_INPUT_H
#define GFX2_FIXTURE_MPEG_BLOCK_INPUT_H

/* D6 wire layout, independently encoded until the public header is introduced. */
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
