#include "../fail.h"
#include "userland/lib/gfx/v2/mpeg_int.h"

static int probe(int fast)
{
    static const short ac[8] = {11, 9, 6, 2, -2, -6, -9, -11};
    static const short negative[8] = {-11, -10, -6, -2, 2, 6, 10, 11};
    /* §2 with every coefficient 2047. Before rounding, S is 2047 times
       the outer product of the row sums of T. */
    static const short dense[64] = {
         255,-256, 255,-256, 255,-163, 255, 255,
        -256, 255,-256, 255,-256,  44,-256,-116,
         255,-256, 255,-235, 255, -35, 210,  92,
        -256, 255,-235,  83,-127,  12, -74, -32,
         255,-256, 255,-127, 195, -19, 113,  50,
        -163,  44, -35,  12, -19,   2, -11,  -5,
         255,-256, 210, -74, 113, -11,  66,  29,
         255,-116,  92, -32,  50,  -5,  29,  13,
    };
    short in[64] = {0}, out[64];

    for (int dc = -1; dc <= 1; ++dc) {
        in[0] = dc * 8;
        if (!fast || !mpeg_idct_fast(in, out)) mpeg_idct(in, out);
        for (int i = 0; i < 64; ++i)
            if (out[i] != dc) FAIL("DC");
    }
    in[0] = 0;
    for (int step = 1; step <= 8; step *= 8) {
        in[step] = 64;
        if (!fast || !mpeg_idct_fast(in, out)) mpeg_idct(in, out);
        for (int i = 0; i < 64; ++i)
            if (out[i] != ac[(i / step) % 8]) FAIL("AC");
        in[step] = 0;
    }
    in[1] = -65;
    if (!fast || !mpeg_idct_fast(in, out)) mpeg_idct(in, out);
    for (int i = 0; i < 64; ++i)
        if (out[i] != negative[i % 8]) FAIL("AC negative");

    for (int i = 0; i < 64; ++i)
        in[i] = 2047;
    if (!fast || !mpeg_idct_fast(in, out)) mpeg_idct(in, out);
    for (int i = 0; i < 64; ++i)
        if (out[i] != dense[i]) FAIL("dense");
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" : : "a"(1), "b"(probe(0) || probe(1)));
}
