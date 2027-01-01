#include "mpeg_int.h"

/* GFX_LIB2_D6_DESIGN §2: T[position][frequency], scaled by 2^14. */
const short mpeg_basis[8][8] = {
    {11585,  16069,  15137,  13623,  11585,   9102,   6270,   3196},
    {11585,  13623,   6270,  -3196, -11585, -16069, -15137,  -9102},
    {11585,   9102,  -6270, -16069, -11585,   3196,  15137,  13623},
    {11585,   3196, -15137,  -9102,  11585,  13623,  -6270, -16069},
    {11585,  -3196, -15137,   9102,  11585, -13623,  -6270,  16069},
    {11585,  -9102,  -6270,  16069, -11585,  -3196,  15137, -13623},
    {11585, -13623,   6270,   3196, -11585,  16069, -15137,   9102},
    {11585, -16069,  15137, -13623,  11585,  -9102,   6270,  -3196},
};

/* q = 32768 H + L. Keep L signed so both vertical sums fit in int. */
static short residual(int high, int low)
{
    int value = (high + (low >> 15) + 16384) >> 15;
    return value < -256 ? -256 : value > 255 ? 255 : value;
}

void mpeg_idct_flat(int dc, int tail, short out[64])
{
    if (mpeg_flat_fast(dc, tail, out)) return;
    int q = dc * mpeg_basis[0][0];
    int h = (q + 16384) >> 15;
    int high = h * mpeg_basis[0][0];
    int low = (q - h * 32768) * mpeg_basis[0][0];
    /* T[7-x][7] = -T[x][7]。片方の軸を反転するたびに積の符号が変わる。 */
    for (int y = 0; y < 4; ++y) {
        int t = tail * mpeg_basis[y][7];
        for (int x = 0; x < 4; ++x) {
            int p = t * mpeg_basis[x][7];
            short plus = residual(high, low + p);
            short minus = residual(high, low - p);
            out[y*8+x] = out[(7-y)*8+7-x] = plus;
            out[y*8+7-x] = out[(7-y)*8+x] = minus;
        }
    }
}

void mpeg_idct(const short in[64], short out[64])
{
    short high[8][8], low[8][8];
    for (int v = 0; v < 8; ++v) {
        const short *row = in + v * 8;
        int any = 0;
        for (int u = 0; u < 8; ++u) any |= row[u];
        if (!any) {
            for (int x = 0; x < 8; ++x) high[x][v] = low[x][v] = 0;
            continue;
        }
        /* Mirroring the position flips only odd frequencies. */
        for (int x = 0; x < 4; ++x) {
            int even = 0, odd = 0;
            for (int u = 0; u < 8; u += 2) {
                even += row[u] * mpeg_basis[x][u];
                odd += row[u+1] * mpeg_basis[x][u+1];
            }
            int a = even + odd, b = even - odd;
            high[x][v] = (a + 16384) >> 15;
            low[x][v] = a - high[x][v] * 32768;
            high[7-x][v] = (b + 16384) >> 15;
            low[7-x][v] = b - high[7-x][v] * 32768;
        }
    }
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 4; ++y) {
            int he = 0, ho = 0, le = 0, lo = 0;
            for (int v = 0; v < 8; v += 2) {
                he += high[x][v] * mpeg_basis[y][v];
                ho += high[x][v+1] * mpeg_basis[y][v+1];
                le += low[x][v] * mpeg_basis[y][v];
                lo += low[x][v+1] * mpeg_basis[y][v+1];
            }
            out[y*8+x] = residual(he + ho, le + lo);
            out[(7-y)*8+x] = residual(he - ho, le - lo);
        }
    }
}
