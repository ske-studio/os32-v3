#include "../fail.h"
#include "userland/lib/gfx/v2/mpeg_int.h"

static int mismatch(const Block *cmd, const short expected[64])
{
    short out[64];
    for (int i = 0; i < 64; ++i) out[i] = 4096;
    mpeg_iq(cmd, out);
    for (int i = 0; i < 64; ++i)
        if (out[i] != expected[i]) return 1;
    return 0;
}

static int vectors(void)
{
    Block c = {.stage = GFX2_MPEG_STAGE_LEVEL, .scale = 4,
               .pred = GFX2_MPEG_PRED_INTRA, .coeff = {1024}};
    for (int i = 0; i < 64; ++i) c.matrix[i] = 16;
    if (mismatch(&c, (short[64]){1024, [63] = 1})) FAIL("intra DC");

    c.pred = GFX2_MPEG_PRED_FRAME;
    c.coeff[0] = 3;
    c.coeff[1] = -3;
    if (mismatch(&c, (short[64]){14, -14, [63] = 1})) FAIL("inter sign");

    c.pred = GFX2_MPEG_PRED_INTRA;
    c.coeff[0] = 1;
    c.coeff[1] = 0;
    c.coeff[63] = 2047;
    if (mismatch(&c, (short[64]){1, [63] = 2046})) FAIL("saturation order");

    c.pred = GFX2_MPEG_PRED_FRAME;
    c.scale = 112;
    c.matrix[0] = c.matrix[63] = 255;
    c.coeff[0] = -2047;
    if (mismatch(&c, (short[64]){-2048, [63] = 2047})) FAIL("extremes");

    c.coeff[0] = 0;
    c.coeff[63] = -2047;
    if (mismatch(&c, (short[64]){[63] = -2047})) FAIL("negative even tail");

    c.scale = 3;
    c.matrix[63] = 17;
    c.coeff[63] = -3; /* -357 / 32 truncates to -11 */
    c.coeff[5] = 2;
    if (mismatch(&c, (short[64]){[5] = 7, [63] = -12})) FAIL("negative odd tail");
    return 0;
}

void _start(void)
{
    int rc = vectors();
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
}
