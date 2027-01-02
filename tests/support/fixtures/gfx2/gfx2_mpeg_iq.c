#include "../fail.h"
#include "userland/lib/gfx/v2/mpeg_int.h"

struct vector {
    u8 matrix[64];
    u32 scale;
    int intra, odd;
    short q[64];
};

static int mismatch(const struct vector *cmd, const short expected[64])
{
    // 直流の後は逆順にして、63 番を消す時の末尾の移動も見る。
    int intra = cmd->intra;
    u32 level[64], words[65], n = 0;
    for (int j = 0; j < 64; ++j) {
        int i = j ? 64-j : 0;
        if (cmd->q[i] || (intra && !i))
            level[n++] = GFX2_MPEG_WORD(i, cmd->q[i]);
    }
    u32 count = mpeg_iq_words(cmd->matrix, cmd->scale, intra, cmd->odd, level, n, words);
    GFX2_MpegHead head = {.flags = cmd->odd, .dc_precision = intra == 1 ? 3 : 0};
    GFX2_MpegItem item = {.pred = !intra, .scale = cmd->scale, .cbp = 32, .n = {n}};
    u32 picture[6 * 65];
    __builtin_memcpy(head.matrix[!intra], cmd->matrix, 64);
    if (!mpeg_fast_have() || mpeg_iq_picture(&head, &item, 1, level, picture, 6 * 65) != count) return 1;
    for (u32 i = 0; i < count; ++i)
        if (picture[i] != words[i]) return 1;
    if (!count || count > 64 || count > n + 1) return 1;
    short expanded[64] = {0};
    for (u32 j = 0; j < count; ++j) {
        u32 i = (words[j] & 0xffff) >> 1;
        short v = words[j] >> 16;
        if (i >= 64 || (words[j] & 1) != (j + 1 == count) || expanded[i] ||
            (!v && !(cmd->odd && count == 1 && !i))) return 1;
        expanded[i] = v;
    }
    if (intra) expanded[0] += 1024;
    for (int i = 0; i < 64; ++i)
        if (expanded[i] != expected[i]) return 1;
    return 0;
}

static int vectors(void)
{
    struct vector c = {.scale = 4, .intra = 8, .q = {128}};
    for (int i = 0; i < 64; ++i) c.matrix[i] = 16;
    if (mismatch(&c, (short[64]){1024, [63] = 1})) FAIL("intra DC");

    c.intra = 0;
    c.q[0] = 3;
    c.q[1] = -3;
    if (mismatch(&c, (short[64]){14, -14, [63] = 1})) FAIL("inter sign");

    c.intra = 1;
    c.q[0] = 1;
    c.q[1] = 0;
    c.q[63] = 2047;
    if (mismatch(&c, (short[64]){1, [63] = 2046})) FAIL("saturation order");

    c.intra = 0;
    c.scale = 112;
    c.matrix[0] = c.matrix[63] = 255;
    c.q[0] = -2047;
    if (mismatch(&c, (short[64]){-2048, [63] = 2047})) FAIL("extremes");

    c.q[0] = 0;
    c.q[63] = -2047;
    if (mismatch(&c, (short[64]){[63] = -2047})) FAIL("negative even tail");

    c.scale = 3;
    c.matrix[63] = 17;
    c.q[63] = -3; /* -357 / 32 truncates to -11 */
    c.q[5] = 2;
    if (mismatch(&c, (short[64]){[5] = 7, [63] = -12})) FAIL("negative odd tail");

    c.scale = 1;
    c.matrix[63] = 16;
    c.q[63] = 1;
    c.q[5] = -1;
    if (mismatch(&c, (short[64]){[5] = -1})) FAIL("remove tail");

    c.intra = 1;
    c.matrix[5] = 8;
    c.q[63] = 0;
    if (mismatch(&c, (short[64]){[63] = 1})) FAIL("zero DC and dropped AC");

    short full[64];
    for (int i = 0; i < 64; ++i) {
        c.matrix[i] = 16;
        c.q[i] = full[i] = 2;
    }
    full[63] = 3;
    if (mismatch(&c, full)) FAIL("64 words");

    c = (struct vector){.odd = 1, .scale = 4, .matrix = {16}, .q = {3}};
    if (mismatch(&c, (short[64]){13})) FAIL("MPEG-1 positive even");
    c.q[0] = -3;
    if (mismatch(&c, (short[64]){-13})) FAIL("MPEG-1 negative even");
    c.matrix[0] = 1;
    if (mismatch(&c, (short[64]){0})) FAIL("MPEG-1 zero");
    c.intra = 8;
    c.q[0] = 128;
    if (mismatch(&c, (short[64]){1024})) FAIL("MPEG-1 gray");
    return 0;
}

void _start(void)
{
    int rc = vectors();
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
}
