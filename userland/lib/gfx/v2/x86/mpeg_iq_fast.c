#include "../mpeg_int.h"
#include <mmintrin.h>

#define MMX __attribute__((target("mmx"), noinline))

MMX void mpeg_iq_matrix(const u8 matrix[64], u32 scale, i16 weight[64])
{
    __m64 factor = _mm_set1_pi16(scale);
    __m64 zero = _mm_setzero_si64();
    for (int i = 0; i < 64; i += 8) {
        __m64 m = *(const __m64_u *)(matrix + i);
        *(__m64_u *)(weight + i) = _mm_mullo_pi16(_mm_unpacklo_pi8(m, zero), factor);
        *(__m64_u *)(weight + i + 4) = _mm_mullo_pi16(_mm_unpackhi_pi8(m, zero), factor);
    }
}

/* 4 個の積を上下に分けてから 32 bit に戻す。負の積は 0 の向きに丸める。 */
static inline __attribute__((target("mmx"), always_inline)) __m64 divide32(__m64 p)
{
    __m64 bias = _mm_srli_pi32(_mm_srai_pi32(p, 31), 27);
    return _mm_srai_pi32(_mm_add_pi32(p, bias), 5);
}

/* 0 の穴を詰める時と 63 番の所在を記録する時だけ個別に置く。 */
static inline u32 emit(u32 *out, u32 count, u32 word, u32 **tail)
{
    if (word >> 16) {
        if ((word & 126) == 126) *tail = out + count;
        out[count++] = word;
    }
    return count;
}

/* スタックへ小分けに書いてから 8 byte で読む形 (P6 で待ちが出る) を避け、レジスタで 2 個ずつ組む。 */
static inline __attribute__((target("mmx"), always_inline)) __m64 pair(const i16 weight[64], const u32 *level)
{
    u32 low = weight[(level[0] >> 1) & 63], high = weight[(level[1] >> 1) & 63];
    return _mm_cvtsi32_si64(low | high << 16);
}

static inline __attribute__((target("mmx"), always_inline))
u32 iq_groups(const i16 weight[64], int intra, int odd, const u32 *level,
              u32 n, u32 *out, int *sum, u32 **tail, int flat)
{
    const __m64 zero = _mm_setzero_si64();
    const __m64 limit = _mm_set1_pi16(30720);
    __m64 parity = zero;
    u32 count = 0;
    for (; n >= 4; n -= 4, level += 4) {
        __m64 a = *(const __m64_u *)level;
        __m64 b = *(const __m64_u *)(level + 2);
        __m64 q = _mm_packs_pi32(_mm_srai_pi32(a, 16), _mm_srai_pi32(b, 16));
        __m64 x = _mm_add_pi16(q, q);
        if (!intra) {
            __m64 sign = _mm_sub_pi16(_mm_cmpgt_pi16(zero, q), _mm_cmpgt_pi16(q, zero));
            x = _mm_add_pi16(x, sign);
        }
        __m64 w = flat ? *(const __m64_u *)weight :
            _mm_or_si64(pair(weight, level), _mm_slli_si64(pair(weight, level + 2), 32));
        __m64 lo = _mm_mullo_pi16(x, w), hi = _mm_mulhi_pi16(x, w);
        __m64 v = _mm_packs_pi32(divide32(_mm_unpacklo_pi16(lo, hi)),
                                  divide32(_mm_unpackhi_pi16(lo, hi)));
        if (odd) {
            __m64 sign = _mm_sub_pi16(_mm_cmpgt_pi16(zero, v), _mm_cmpgt_pi16(v, zero));
            __m64 even = _mm_cmpeq_pi16(_mm_and_si64(v, _mm_set1_pi16(1)), zero);
            v = _mm_sub_pi16(v, _mm_and_si64(sign, even));
        }
        /* 飽和加減算で上下の限界を 32767 - 30720 と -32768 + 30720 にする。 */
        v = _mm_sub_pi16(_mm_adds_pi16(v, limit), limit);
        v = _mm_add_pi16(_mm_subs_pi16(v, limit), limit);
        parity = _mm_xor_si64(parity, v);
        __m64 pos = _mm_set1_pi32(126);
        a = _mm_and_si64(a, pos);
        b = _mm_and_si64(b, pos);
        __m64 first = _mm_or_si64(a, _mm_unpacklo_pi16(zero, v));
        __m64 last = _mm_or_si64(b, _mm_unpackhi_pi16(zero, v));
        __m64 empty = _mm_cmpeq_pi16(v, zero);
        __m64 end = _mm_cmpeq_pi16(_mm_packs_pi32(a, b), _mm_set1_pi16(126));
        __m64 special = _mm_or_si64(empty, end);
        if (!_mm_cvtsi64_si32(_mm_or_si64(special, _mm_srli_si64(special, 32)))) {
            *(__m64_u *)(out + count) = first;
            *(__m64_u *)(out + count + 2) = last;
            count += 4;
        } else {
            count = emit(out, count, _mm_cvtsi64_si32(first), tail);
            count = emit(out, count, _mm_cvtsi64_si32(_mm_srli_si64(first, 32)), tail);
            count = emit(out, count, _mm_cvtsi64_si32(last), tail);
            count = emit(out, count, _mm_cvtsi64_si32(_mm_srli_si64(last, 32)), tail);
        }
    }
    parity = _mm_xor_si64(parity, _mm_srli_si64(parity, 32));
    *sum ^= _mm_cvtsi64_si32(_mm_xor_si64(parity, _mm_srli_si64(parity, 16))) & 1;
    return count;
}

MMX u32 mpeg_iq_fast(const i16 weight[64], int intra, int odd, const u32 *level,
                     u32 n, u32 *out, int *sum, u32 **tail, int flat)
{
    if (flat) return iq_groups(weight, 0, odd, level, n, out, sum, tail, 1);
    return iq_groups(weight, intra, odd, level, n, out, sum, tail, 0);
}

MMX void mpeg_iq_end(void)
{
    _mm_empty();
}
