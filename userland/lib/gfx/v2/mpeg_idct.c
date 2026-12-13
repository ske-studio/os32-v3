#include "mpeg_int.h"

/* GFX_LIB2_D6_DESIGN §2: T[position][frequency], scaled by 2^14. */
static const short basis[8][8] = {
    {11585,  16069,  15137,  13623,  11585,   9102,   6270,   3196},
    {11585,  13623,   6270,  -3196, -11585, -16069, -15137,  -9102},
    {11585,   9102,  -6270, -16069, -11585,   3196,  15137,  13623},
    {11585,   3196, -15137,  -9102,  11585,  13623,  -6270, -16069},
    {11585,  -3196, -15137,   9102,  11585, -13623,  -6270,  16069},
    {11585,  -9102,  -6270,  16069, -11585,  -3196,  15137, -13623},
    {11585, -13623,   6270,   3196, -11585,  16069, -15137,   9102},
    {11585, -16069,  15137, -13623,  11585,  -9102,   6270,  -3196},
};

static short residual(long long sum)
{
    const long long scale = 1LL << 30;
    long long n = sum + scale / 2;
    /* Floor division even when n is negative and C truncates toward zero. */
    int value = n >= 0 ? n / scale : -1 - ((-1 - n) / scale);
    return value < -256 ? -256 : value > 255 ? 255 : value;
}

void mpeg_idct(const short in[64], short out[64])
{
    int rows[8][8];

    for (int v = 0; v < 8; ++v) {
        for (int x = 0; x < 8; ++x) {
            int sum = 0;
            for (int u = 0; u < 8; ++u)
                sum += in[v * 8 + u] * basis[x][u];
            rows[v][x] = sum;
        }
    }
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            long long sum = 0;
            for (int v = 0; v < 8; ++v)
                sum += (long long)rows[v][x] * basis[y][v];
            out[y * 8 + x] = residual(sum);
        }
    }
}
