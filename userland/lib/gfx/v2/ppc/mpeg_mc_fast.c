#include "../mpeg_int.h"

#ifdef __ALTIVEC__
#include <altivec.h>
#include <os32/os32_cpu.h>

typedef vector unsigned char bytes;
typedef vector unsigned short halves;

int mpeg_fast_have(void)
{
    static int have = -1;
    if (have < 0) have = (os32_cpu_caps() & OS32_CPU_ALTIVEC) != 0;
    return have;
}

/* stvewx は番地に応じた語を選ぶ。上下に同じ 8 B を置く。 */
#define STORE8(v, p) do { \
    vec_ste((vector unsigned int)(v), 0, (unsigned int *)(p)); \
    vec_ste((vector unsigned int)(v), 4, (unsigned int *)(p)); \
} while (0)

int mpeg_mc_fast(u8 *d, u32 ds, const u8 *s, u32 ss, u32 w, u32 h, u32 mode, u32 step)
{
    if (!mpeg_fast_have() || (((u32)d | ds) & 7)) return 0;
    const bytes zero = vec_splats((u8)0);
    const halves two = vec_splats((unsigned short)2);
    u32 right = mode & 1 ? step : 0, down = (mode >> 1) & 1;
    for (u32 x = 0; x < w; x += 16) {
        u32 n = w - x < 16 ? 8 : 16;
        const u8 *src = s + x;
        u8 *dst = d + x;
        bytes prev = zero;
        halves ph = (halves)zero, pl = ph;
        for (u32 y = 0; y < h + down; y++, src += ss) {
            /* THROWAWAY: bit 0 = next source line, bit 1 = next destination line */
            if (mbox_v & 1) __asm__ volatile("dcbt 0,%0" : : "r"(src + 32));
            if (mbox_v & 2) __asm__ volatile("dcbtst 0,%0" : : "r"(dst + 32));
            /* 幅 16、開始位置 15、step 2 の時だけ 3 枠にまたがる。 */
            u32 offset = ((u32)src & 15) + right;
            bytes a = vec_ld(0, src), last = vec_ld(n - 1 + right, src);
            bytes b = offset > 16 && n == 16 ? vec_ld(n - 1, src) : last;
            bytes p = vec_perm(a, b, vec_lvsl(0, src));
            if (right) {
                /* 右隣が次の枠から始まる時だけ、先頭の枠も替える。 */
                bytes first = offset < 16 ? a : b;
                bytes q = vec_perm(first, last, vec_lvsl(right, src));
                if (down) {
                    halves hi = (halves)vec_mergeh(zero, p) + (halves)vec_mergeh(zero, q);
                    halves lo = (halves)vec_mergel(zero, p) + (halves)vec_mergel(zero, q);
                    p = vec_packsu(vec_sr(ph + hi + two, two), vec_sr(pl + lo + two, two));
                    ph = hi;
                    pl = lo;
                } else p = vec_avg(p, q);
            } else if (down) {
                bytes cur = p;
                p = vec_avg(prev, cur);
                prev = cur;
            }
            if (y < down) continue;
            if (mode & 4) {
                bytes dst_first = vec_ld(0, dst);
                bytes dst_last = n == 16 ? vec_ld(15, dst) : dst_first;
                p = vec_avg(p, vec_perm(dst_first, dst_last, vec_lvsl(0, dst)));
            }
            if (n == 16 && !((u32)dst & 15)) {
                vec_st(p, 0, dst);
            } else {
                bytes top = vec_perm(p, p, ((bytes){0,1,2,3,4,5,6,7,0,1,2,3,4,5,6,7}));
                STORE8(top, dst);
                if (n == 16) {
                    bytes bottom = vec_perm(p, p, ((bytes){8,9,10,11,12,13,14,15,8,9,10,11,12,13,14,15}));
                    STORE8(bottom, dst + 8);
                }
            }
            dst += ds;
        }
    }
    return 1;
}

int mpeg_add_fast(u8 *d, u32 ds, const short res[64], u32 pred)
{
    if (!mpeg_fast_have() || ((u32)res & 7)) return 0;
    /* 行末の枠を次の行頭に使う。最後は 128 B の末尾を含む枠まで。 */
    const vector unsigned char align = vec_lvsl(0, res);
    vector signed short first = vec_ld(0, res);
    for (u32 j = 0; j < 8; j++, d += ds) {
        vector signed short last = vec_ld(j * 16 + 15, res);
        vector signed short r = ((u32)res & 8) ? vec_perm(first, last, align) : last;
        first = last;
        if (pred) {
            bytes p = vec_ld(0, d);
            p = vec_perm(p, p, vec_lvsl(0, d));
            r = vec_adds(r, (vector signed short)vec_mergeh(vec_splats((u8)0), p));
        }
        bytes result = vec_packsu(r, r);
        STORE8(result, d);
    }
    return 1;
}
void mbox_copy(u32 how, u8 *d, const u8 *s, u32 n)
{
    u32 x = 0;
    if (how == 1) {
        for (; x + 8 <= n; x += 8)
            __asm__ volatile("lfd 0,0(%0); stfd 0,0(%1)" : : "b"(s + x), "b"(d + x) : "fr0", "memory");
    } else {
        bytes align = vec_lvsl(0, s);
        for (; x + 16 <= n; x += 16) {
            if (how == 3 && !(x & 31)) __asm__ volatile("dcbt 0,%0" : : "r"(s + x + 96));
            vec_st(vec_perm(vec_ld(x, s), vec_ld(x + 15, s), align), x, d);
        }
    }
    for (; x < n; x++) d[x] = s[x];
}
#else
int mpeg_fast_have(void)
{
    return 0;
}

int mpeg_mc_fast(u8 *d, u32 ds, const u8 *s, u32 ss, u32 w, u32 h, u32 mode, u32 step)
{
    (void)d; (void)ds; (void)s; (void)ss;
    (void)w; (void)h; (void)mode; (void)step;
    return 0;
}

int mpeg_add_fast(u8 *d, u32 ds, const short res[64], u32 pred)
{
    (void)d; (void)ds; (void)res; (void)pred;
    return 0;
}
#endif
