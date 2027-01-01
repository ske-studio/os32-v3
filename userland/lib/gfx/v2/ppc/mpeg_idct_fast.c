#include "../mpeg_int.h"

#ifdef __ALTIVEC__
#include <altivec.h>

typedef vector signed short s16x8;
typedef vector signed int s32x4;
typedef vector unsigned char mask;

/* mpeg_basis の先頭 4 行を周波数 (0,2), (4,6), (1,3), (5,7) の組で並べる。 */
static const s16x8 basis[4] __attribute__((aligned(16))) = {
    {11585,15137, 11585,6270, 11585,-6270, 11585,-15137},
    {11585,6270, -11585,-15137, -11585,15137, 11585,-6270},
    {16069,13623, 13623,-3196, 9102,-16069, 3196,-9102},
    {9102,3196, -16069,-9102, 3196,13623, 13623,-16069},
};

#define PAIR(v, i) ((s16x8)vec_splat((s32x4)(v), i))
#define DOT(a, b, c, d) vec_msum(c, d, vec_msum(a, b, zero))

static inline void store_row(short *out, int y, s16x8 r)
{
    if (!((u32)out & 15)) {
        vec_st(r, y * 16, out);
    } else {
        /* stvewx が選ぶ語に合わせて上下を入れ替える。 */
        vector signed int words = (vector signed int)vec_sld(r, r, 8);
        int *dst = (int *)(out + y * 8);
        vec_ste(words, 0, dst);
        vec_ste(words, 4, dst);
        vec_ste(words, 8, dst);
        vec_ste(words, 12, dst);
    }
}

/* レジスタの退避も能力判定より後に置く。 */
static __attribute__((noinline)) int idct_altivec(const short in[64], short out[64])
{
    const s32x4 zero = vec_splats(0), round = vec_splats(16384);
    const vector unsigned int shift = vec_splats(15u);
    const mask pair02 = {0,1,4,5,0,1,4,5,0,1,4,5,0,1,4,5};
    const mask pair46 = {8,9,12,13,8,9,12,13,8,9,12,13,8,9,12,13};
    const mask pair13 = {2,3,6,7,2,3,6,7,2,3,6,7,2,3,6,7};
    const mask pair57 = {10,11,14,15,10,11,14,15,10,11,14,15,10,11,14,15};
    const mask reverse = {12,13,14,15,8,9,10,11,4,5,6,7,0,1,2,3};
    s16x8 high[8], low[8];
    /* 行末の枠を次の行頭に使う。最後は 128 B の末尾を含む枠まで。 */
    const vector unsigned char align = vec_lvsl(0, in);
    s16x8 first = vec_ld(0, in);
    for (int v = 0; v < 8; v++) {
        s16x8 last = vec_ld(v * 16 + 15, in);
        s16x8 r = ((u32)in & 8) ? vec_perm(first, last, align) : last;
        first = last;
        s32x4 e = DOT(vec_perm(r, r, pair02), basis[0], vec_perm(r, r, pair46), basis[1]);
        s32x4 o = DOT(vec_perm(r, r, pair13), basis[2], vec_perm(r, r, pair57), basis[3]);
        s32x4 a = e + o, b = vec_perm(e - o, e - o, reverse);
        s32x4 h = vec_sra(a + round, shift), k = vec_sra(b + round, shift);
        high[v] = vec_packs(h, k);
        low[v] = vec_packs(a - vec_sl(h, shift), b - vec_sl(k, shift));
    }

    /* 左右 4 列ずつ、行の組を交互に並べて同じ係数を掛ける。 */
    s32x4 result[2][8];
    for (int side = 0; side < 2; side++) {
#define JOIN(r, i) (side ? vec_mergel(r[i], r[i+2]) : vec_mergeh(r[i], r[i+2]))
        s16x8 h0 = JOIN(high, 0), h4 = JOIN(high, 4);
        s16x8 h1 = JOIN(high, 1), h5 = JOIN(high, 5);
        s16x8 l0 = JOIN(low, 0), l4 = JOIN(low, 4);
        s16x8 l1 = JOIN(low, 1), l5 = JOIN(low, 5);
#undef JOIN
#define ROWS(y) do { \
    s16x8 a = PAIR(basis[0], y), b = PAIR(basis[1], y); \
    s16x8 c = PAIR(basis[2], y), d = PAIR(basis[3], y); \
    s32x4 he = DOT(h0, a, h4, b), ho = DOT(h1, c, h5, d); \
    s32x4 le = DOT(l0, a, l4, b), lo = DOT(l1, c, l5, d); \
    result[side][y] = vec_sra(he + ho + vec_sra(le + lo, shift) + round, shift); \
    result[side][7-y] = vec_sra(he - ho + vec_sra(le - lo, shift) + round, shift); \
} while (0)
        ROWS(0);
        ROWS(1);
        ROWS(2);
        ROWS(3);
#undef ROWS
    }
    for (int y = 0; y < 8; y++) {
        s16x8 r = vec_packs(result[0][y], result[1][y]);
        r = vec_max(vec_splats((short)-256), vec_min(r, vec_splats((short)255)));
        store_row(out, y, r);
    }
    return 1;
}

int mpeg_idct_fast(const short in[64], short out[64])
{
    if (!mpeg_fast_have() || (((u32)in | (u32)out) & 7)) return 0;
    return idct_altivec(in, out);
}

/* T[y][7] * T[x][7]。下半分は上半分の行を左右反転する。 */
#define PRODUCT(t) {{(t)*3196, (t)*-9102, (t)*13623, (t)*-16069}, \
                    {(t)*16069, (t)*-13623, (t)*9102, (t)*-3196}}
static const s32x4 product[4][2] __attribute__((aligned(16))) = {
    PRODUCT(3196), PRODUCT(-9102), PRODUCT(13623), PRODUCT(-16069)
};
#undef PRODUCT

static __attribute__((noinline)) int flat_altivec(int dc, int tail, short out[64])
{
    int q = dc * 11585, h = (q + 16384) >> 15;
    int high = h * 11585 + 16384, low = (q - h * 32768) * 11585;
    const s16x8 minval = vec_splats((short)-256), maxval = vec_splats((short)255);
    if (!tail) {
        s16x8 r = vec_splats((short)((high + (low >> 15)) >> 15));
        r = vec_min(maxval, vec_max(minval, r));
        for (int y = 0; y < 8; y++) store_row(out, y, r);
        return 1;
    }
    const mask reverse = {14,15,12,13,10,11,8,9,6,7,4,5,2,3,0,1};
    const vector unsigned int shift = vec_splats(15u);
    s32x4 hi = vec_splats(high), lo = vec_splats(low);
    for (int y = 0; y < 4; y++) {
        s32x4 a = product[y][0], b = product[y][1];
        if (tail == 2 || tail == -2) { a += a; b += b; }
        if (tail < 0) { a = lo - a; b = lo - b; }
        else { a = lo + a; b = lo + b; }
        a = vec_sra(hi + vec_sra(a, shift), shift);
        b = vec_sra(hi + vec_sra(b, shift), shift);
        s16x8 r = vec_min(maxval, vec_max(minval, vec_packs(a, b)));
        store_row(out, y, r);
        store_row(out, 7-y, vec_perm(r, r, reverse));
    }
    return 1;
}

int mpeg_flat_fast(int dc, int tail, short out[64])
{
    if (((u32)out & 7) || !mpeg_fast_have()) return 0;
    return flat_altivec(dc, tail, out);
}
#else
int mpeg_flat_fast(int dc, int tail, short out[64])
{
    (void)dc; (void)tail; (void)out;
    return 0;
}

int mpeg_idct_fast(const short in[64], short out[64])
{
    (void)in; (void)out;
    return 0;
}
#endif
