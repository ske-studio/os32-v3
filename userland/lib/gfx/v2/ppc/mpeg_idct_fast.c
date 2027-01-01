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

static inline __attribute__((always_inline)) void columns(const s16x8 high[8], const s16x8 low[8],
                                                          s32x4 result[2][8], int full)
{
    const s32x4 zero = vec_splats(0), round = vec_splats(16384);
    const vector unsigned int shift = vec_splats(15u);
    /* 左右 4 列ずつ、行の組を交互に並べて同じ係数を掛ける。 */
    for (int side = 0; side < 2; side++) {
#define JOIN(r, i) (side ? vec_mergel(r[i], r[i+2]) : vec_mergeh(r[i], r[i+2]))
        s16x8 h0 = JOIN(high, 0), h4 = JOIN(high, 4);
        s16x8 h1 = JOIN(high, 1), h5 = JOIN(high, 5);
        s16x8 l0 = JOIN(low, 0), l4 = JOIN(low, 4);
        s16x8 l1 = JOIN(low, 1), l5 = JOIN(low, 5);
#undef JOIN
#define COL(a, b, c, d) (full ? DOT(a, b, c, d) : vec_msum(a, b, zero))
#define ROWS(y) do { \
    s16x8 a = PAIR(basis[0], y), b = PAIR(basis[1], y); \
    s16x8 c = PAIR(basis[2], y), d = PAIR(basis[3], y); \
    s32x4 he = COL(h0, a, h4, b), ho = COL(h1, c, h5, d); \
    s32x4 le = COL(l0, a, l4, b), lo = COL(l1, c, l5, d); \
    result[side][y] = vec_sra(he + ho + vec_sra(le + lo, shift) + round, shift); \
    result[side][7-y] = vec_sra(he - ho + vec_sra(le - lo, shift) + round, shift); \
} while (0)
        ROWS(0);
        ROWS(1);
        ROWS(2);
        ROWS(3);
#undef ROWS
#undef COL
    }
}

/* レジスタの退避も能力判定より後に置く。 */
static __attribute__((noinline)) int idct_altivec(const short in[64], short out[64], u32 rows)
{
    const s32x4 zero = vec_splats(0), round = vec_splats(16384);
    const vector unsigned int shift = vec_splats(15u);
    const mask pair02 = {0,1,4,5,0,1,4,5,0,1,4,5,0,1,4,5};
    const mask pair46 = {8,9,12,13,8,9,12,13,8,9,12,13,8,9,12,13};
    const mask pair13 = {2,3,6,7,2,3,6,7,2,3,6,7,2,3,6,7};
    const mask pair57 = {10,11,14,15,10,11,14,15,10,11,14,15,10,11,14,15};
    const mask reverse = {12,13,14,15,8,9,10,11,4,5,6,7,0,1,2,3};
    s16x8 high[8], low[8];
    s32x4 result[2][8];
    /* 最後に端数を直す行 7 の load までに、先頭から他の行を処理する。 */
    for (int v = 0; v < 8; v++) {
        if (!(rows & (1u << v))) {
            high[v] = low[v] = (s16x8)zero;
            continue;
        }
        s16x8 r = vec_ld(v * 16, in);
        if ((u32)in & 8)
            r = vec_perm(r, vec_ld(v * 16 + 15, in), vec_lvsl(0, in));
        s32x4 e = DOT(vec_perm(r, r, pair02), basis[0], vec_perm(r, r, pair46), basis[1]);
        s32x4 o = DOT(vec_perm(r, r, pair13), basis[2], vec_perm(r, r, pair57), basis[3]);
        s32x4 a = e + o, b = vec_perm(e - o, e - o, reverse);
        s32x4 h = vec_sra(a + round, shift), k = vec_sra(b + round, shift);
        high[v] = vec_packs(h, k);
        low[v] = vec_packs(a - vec_sl(h, shift), b - vec_sl(k, shift));
    }

    if (rows & 0xf0) columns(high, low, result, 1);
    else columns(high, low, result, 0);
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
    return idct_altivec(in, out, 0xff);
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

static __attribute__((noinline)) int residual_altivec(const GFX2_MpegHead *head,
    const GFX2_MpegItem *c, u32 b, const u32 *level, short residual[64])
{
    short coeff[64] __attribute__((aligned(16)));
#pragma GCC unroll 8
    for (int y = 0; y < 8; ++y) vec_st(vec_splats((short)0), y * 16, coeff);

    int intra = c->pred ? 0 : 8 >> head->dc_precision;
    const u8 *matrix = head->matrix[!intra];
    int scale = c->scale, odd = head->flags & GFX2_MPEG_HEAD_MPEG1;
    int sign_mask = intra ? 0 : -1;
    u32 n = c->n[b], rows = 0;
    int sum = 0;
    if (intra) {
        sum = ((int)*level++ >> 16) * intra;
        coeff[0] = sum;
        --n;
    }
    /* mpeg_iq_words と同じ順で奇数化・飽和。両端の行印は端数合わせ後に足す。 */
    while (n--) {
        u32 word = *level++;
        u32 i = (word >> 1) & 63;
        int q = (int)word >> 16;
        int sign = (q > 0) - (q < 0);
        int v = (2*q + (sign & sign_mask)) * matrix[i] * scale;
        v = (v + ((v >> 31) & 31)) >> 5;
        if (!v) continue;
        v -= sign & -(~v & odd);
        if ((u32)(v + 2048) >= 4096) v = (v >> 31) ^ 2047;
        sum += v;
        coeff[i] = v;
        if (i - 1 < 62) rows |= 1u << (i >> 3);
    }
    if (!odd && !(sum & 1)) coeff[63] ^= 1;
    int dc = coeff[0], tail = coeff[63];
    if (!rows && tail >= -2 && tail <= 2) return flat_altivec(dc, tail, residual);
    if (dc) rows |= 1;
    if (tail) rows |= 0x80;
    return idct_altivec(coeff, residual, rows);
}

int mpeg_residual_fast(const GFX2_MpegHead *head, const GFX2_MpegItem *c, u32 b,
                       const u32 *level, short residual[64])
{
    if (((u32)residual & 7) || !mpeg_fast_have()) return 0;
    return residual_altivec(head, c, b, level, residual);
}
#else
int mpeg_residual_fast(const GFX2_MpegHead *head, const GFX2_MpegItem *c, u32 b,
                       const u32 *level, short residual[64])
{
    (void)head; (void)c; (void)b; (void)level; (void)residual;
    return 0;
}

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
