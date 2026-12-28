#include "../mpeg_int.h"

typedef short v4[4] __attribute__((aligned(8)));

static int cpu_mmx(void)
{
    unsigned a, d, f, g;
    __asm__("pushfl; popl %0; movl %0,%1; xorl $0x200000,%1; pushl %1; popfl;"
            "pushfl; popl %1; pushl %0; popfl" : "=&r"(f), "=&r"(g) : : "cc");
    if (!((f ^ g) & 0x200000)) return 0;
    __asm__("cpuid" : "=a"(a), "=d"(d) : "a"(1) : "ebx", "ecx");
    return d >> 23 & 1;
}

/* MMX で 4 項ずつ。level が契約の -2047〜2047 なら結果は mpeg_iq と同じ。CPU に MMX が無ければ 0 を返し、何も書かない。 */
int mpeg_iq_fast(const GFX2_MpegMacroblock *cmd, unsigned b, const short *level, short out[64])
{
    static int mmx = -1;
    static const v4 bias = {30720, 30720, 30720, 30720};
    int intra = cmd->pred == GFX2_MPEG_PRED_INTRA;
    v4 scale, sign, odd;
    if (mmx < 0) mmx = cpu_mmx();
    if (!mmx) return 0;
    for (int i = 0; i < 4; ++i) scale[i] = cmd->scale, sign[i] = intra ? 0 : -1;
    const unsigned char *matrix = cmd->matrix[b >= 4];
    int i = -128;
    __asm__ volatile(
        "pxor %%mm7,%%mm7\n"
        "1:\n"
        "movq 128(%[q],%[i]),%%mm0\n"
        "pxor %%mm1,%%mm1\n"
        "movq %%mm0,%%mm2\n"
        "pcmpgtw %%mm1,%%mm2\n"          /* 正なら -1 */
        "pcmpgtw %%mm0,%%mm1\n"          /* 負なら -1 */
        "psubw %%mm2,%%mm1\n"
        "pand %[sign],%%mm1\n"
        "paddw %%mm0,%%mm0\n"
        "paddw %%mm1,%%mm0\n"            /* 2q + sign(q) */
        "movd (%[m]),%%mm3\n"
        "pxor %%mm1,%%mm1\n"
        "punpcklbw %%mm1,%%mm3\n"
        "pmullw %[scale],%%mm3\n"        /* 255 * 112 は 16 bit に収まる */
        "movq %%mm0,%%mm1\n"
        "pmullw %%mm3,%%mm0\n"
        "pmulhw %%mm3,%%mm1\n"
        "movq %%mm0,%%mm2\n"
        "punpcklwd %%mm1,%%mm0\n"
        "punpckhwd %%mm1,%%mm2\n"
        "movq %%mm0,%%mm1\n"
        "movq %%mm2,%%mm3\n"
        "psrad $31,%%mm1\n"
        "psrad $31,%%mm3\n"
        "psrld $27,%%mm1\n"
        "psrld $27,%%mm3\n"
        "paddd %%mm1,%%mm0\n"
        "paddd %%mm3,%%mm2\n"
        "psrad $5,%%mm0\n"               /* / 32 (ゼロへ) */
        "psrad $5,%%mm2\n"
        "packssdw %%mm2,%%mm0\n"
        "paddsw %[bias],%%mm0\n"         /* -2048..2047 */
        "psubsw %[bias],%%mm0\n"
        "psubsw %[bias],%%mm0\n"
        "paddsw %[bias],%%mm0\n"
        "movq %%mm0,128(%[o],%[i])\n"
        "pxor %%mm0,%%mm7\n"
        "addl $4,%[m]\n"
        "addl $8,%[i]\n"
        "jnz 1b\n"
        "movq %%mm7,%[odd]\n"
        "emms\n"
        : [i] "+&r"(i), [m] "+&r"(matrix), [odd] "=m"(odd)
        : [q] "r"(level), [o] "r"(out), [sign] "m"(sign), [scale] "m"(scale), [bias] "m"(bias)
        : "cc", "memory", "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)");
    int sum = odd[0] ^ odd[1] ^ odd[2] ^ odd[3];
    if (intra) {                         /* DC は復元済み */
        int dc = level[0] < -2048 ? -2048 : level[0] > 2047 ? 2047 : level[0];
        sum ^= out[0] ^ dc;
        out[0] = dc;
    }
    if (!(sum & 1)) out[63] ^= 1;
    return 1;
}
