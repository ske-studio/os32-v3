#include "../mpeg_int.h"
#include <os32/os32_cpu.h>
#include <mmintrin.h>

int mpeg_fast_have(void)
{
    static int mmx = -1;
    if (mmx < 0) mmx = (os32_cpu_caps() & OS32_CPU_MMX) != 0;
    return mmx;
}

__attribute__((target("mmx"), noinline))
int mpeg_mc_fast(u8 *d, u32 ds, const u8 *s, u32 ss, u32 w, u32 h, u32 mode, u32 step)
{
    if (!mpeg_fast_have()) return 0;
    const __m64 fe = _mm_set1_pi8((char)0xfe), zero = _mm_setzero_si64(), two = _mm_set1_pi16(2);
#define LD(p) (*(const __m64 *)(p))
#define AVG8(a, b) _mm_sub_pi8(_mm_or_si64(a, b), _mm_srli_si64(_mm_and_si64(_mm_xor_si64(a, b), fe), 1))
#define OUT(p) do { __m64 v_ = (p); if (avg) { __m64 q_ = LD(d + x); v_ = AVG8(v_, q_); } *(__m64 *)(d + x) = v_; } while (0)
    u32 avg = mode & 4;
    switch (mode & 3) {
    case 0:
        for (; h; h--, d += ds, s += ss)
            for (u32 x = 0; x < w; x += 8) OUT(LD(s + x));
        break;
    case 1: case 2: {
        u32 off = (mode & 3) == 1 ? step : ss;
        for (; h; h--, d += ds, s += ss)
            for (u32 x = 0; x < w; x += 8) { __m64 a = LD(s + x), b = LD(s + x + off); OUT(AVG8(a, b)); }
        break;
    }
    default:
        for (; h; h--, d += ds, s += ss)
            for (u32 x = 0; x < w; x += 8) {
                __m64 a = LD(s + x), b = LD(s + x + step), c = LD(s + x + ss), e = LD(s + x + ss + step);
                __m64 lo = _mm_add_pi16(_mm_add_pi16(_mm_unpacklo_pi8(a, zero), _mm_unpacklo_pi8(b, zero)),
                                        _mm_add_pi16(_mm_unpacklo_pi8(c, zero), _mm_unpacklo_pi8(e, zero)));
                __m64 hi = _mm_add_pi16(_mm_add_pi16(_mm_unpackhi_pi8(a, zero), _mm_unpackhi_pi8(b, zero)),
                                        _mm_add_pi16(_mm_unpackhi_pi8(c, zero), _mm_unpackhi_pi8(e, zero)));
                lo = _mm_srli_pi16(_mm_add_pi16(lo, two), 2);
                hi = _mm_srli_pi16(_mm_add_pi16(hi, two), 2);
                OUT(_mm_packs_pu16(lo, hi));
            }
    }
    _mm_empty();
    return 1;
}

__attribute__((target("mmx"), noinline))
int mpeg_add_fast(u8 *d, u32 ds, const short res[64], u32 pred)
{
    if (!mpeg_fast_have()) return 0;
    const __m64 zero = _mm_setzero_si64();
    const short *r = res;
    for (u32 j = 0; j < 8; j++, d += ds, r += 8) {
        __m64 p = pred ? LD(d) : _mm_setzero_si64();
        __m64 lo = _mm_add_pi16(LD(r), _mm_unpacklo_pi8(p, zero));
        __m64 hi = _mm_add_pi16(LD(r + 4), _mm_unpackhi_pi8(p, zero));
        *(__m64 *)d = _mm_packs_pu16(lo, hi);
    }
    _mm_empty();
    return 1;
}

int mpeg_row_fast(u8 *d, const u8 *s, u32 n)
{
    (void)d; (void)s; (void)n;
    return 0;
}
