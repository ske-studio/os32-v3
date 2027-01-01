#include "../mpeg_int.h"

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

static inline __attribute__((always_inline)) int dot(const short *a, const short *b)
{
    int sum;
    __asm__ volatile(
        "movq (%1),%%mm0\n"
        "movq 8(%1),%%mm1\n"
        "pmaddwd (%2),%%mm0\n"
        "pmaddwd 8(%2),%%mm1\n"
        "paddd %%mm1,%%mm0\n"
        "movq %%mm0,%%mm1\n"
        "psrlq $32,%%mm1\n"
        "paddd %%mm1,%%mm0\n"
        "movd %%mm0,%0\n"
        : "=r"(sum) : "r"(a), "r"(b) : "memory", "st", "st(1)");
    return sum;
}

/* 呼び元のスタック境界によらず、縦の movq を 8 byte に揃える。 */
__attribute__((force_align_arg_pointer))
int mpeg_idct_fast(const short in[64], short out[64])
{
    short high[8][8] __attribute__((aligned(8)));
    short low[8][8] __attribute__((aligned(8)));
    if (!mpeg_fast_have()) return 0;
    /* Transpose while splitting so each vertical dot reads eight adjacent words. */
    for (int v = 0; v < 8; ++v) {
        const short *row = in + v*8;
        int any;
        __asm__ volatile(
            "movq (%1),%%mm0\n"
            "por 8(%1),%%mm0\n"
            "movq %%mm0,%%mm1\n"
            "psrlq $32,%%mm1\n"
            "por %%mm1,%%mm0\n"
            "movd %%mm0,%0\n"
            : "=r"(any) : "r"(row) : "memory", "st", "st(1)");
        if (!any) {
            for (int x = 0; x < 8; ++x) high[x][v] = low[x][v] = 0;
            continue;
        }
        for (int x = 0; x < 8; ++x) {
            int q = dot(row, mpeg_basis[x]);
            high[x][v] = (q + 16384) >> 15;
            low[x][v] = q - high[x][v] * 32768;
        }
    }
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 8; ++y) {
            int h = dot(high[x], mpeg_basis[y]);
            int l = dot(low[x], mpeg_basis[y]);
            int value = (h + (l >> 15) + 16384) >> 15;
            out[y*8+x] = value < -256 ? -256 : value > 255 ? 255 : value;
        }
    }
    __asm__ volatile("emms" : : : "memory", "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)");
    return 1;
}
