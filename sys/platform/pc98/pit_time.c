#include "pit_time.h"
#include "time_units.h"
#include "types.h"

/* 退役した私有 import の保存領域。判定経路では増分しない。 */
unsigned int time_branch_hits[TIME_BR_COUNT];

void time_branch_reset(void)
{
    int i;
    for (i = 0; i < TIME_BR_COUNT; i++) time_branch_hits[i] = 0;
}

int time_decide(int p1, int p2, unsigned int t, unsigned int count,
                struct time_snapshot *out)
{
    if (out == 0) return TIME_DECIDE_RETRY;

    if (p1) {
        /* 再ロードはラッチ**より前**に済んでいる。count は新しい周期のもの
         * なので、古い tick と組ませると時刻が 1 周期ぶん戻る。 */
        out->tick  = t + 1;
        out->count = count;
        return TIME_DECIDE_OK;
    }
    if (p2) {
        /* ラッチの前後どちらで再ロードが起きたか分からない。
         * **採用しない** (どちらに寄せても最大 1 周期ずれる)。 */
        return TIME_DECIDE_RETRY;
    }
    out->tick  = t;
    out->count = count;
    return TIME_DECIDE_OK;
}

/* The caller reduces the high word below clk_hz so DIV's quotient fits. */
static unsigned int pit_div_word(unsigned int hi, unsigned int lo,
                                 unsigned int clk_hz, unsigned int *remainder)
{
    __asm__("divl %2" : "+a"(lo), "+d"(hi) : "rm"(clk_hz) : "cc");
    *remainder = hi;
    return lo;
}

void time_us_from64(unsigned int raw_lo, unsigned int raw_hi,
                    unsigned int count, unsigned int reload,
                    unsigned int clk_hz, unsigned int *lo, unsigned int *hi)
{
    unsigned long long raw = ((unsigned long long)raw_hi << BITS_PER_U32) | raw_lo;
    unsigned int elapsed = (count <= reload) ? (reload - count) : 0;
    unsigned long long cycles = raw * reload + elapsed;
    unsigned long long us = 0;

    /* Convert whole seconds and the fractional part separately to avoid
     * overflowing cycles * USEC_PER_SEC. Use i386 DIV for the word-sized
     * quotients so neither calibration nor PIT fallback runs bitwise division. */
    if (clk_hz != 0) {
        unsigned int high = (unsigned int)(cycles >> BITS_PER_U32);
        unsigned int remainder;
        unsigned long long seconds = (unsigned long long)(high / clk_hz) << BITS_PER_U32;
        seconds |= pit_div_word(high % clk_hz, (unsigned int)cycles, clk_hz, &remainder);
        unsigned long long fraction = (unsigned long long)remainder * USEC_PER_SEC;
        us = seconds * USEC_PER_SEC +
             pit_div_word((unsigned int)(fraction >> BITS_PER_U32),
                          (unsigned int)fraction, clk_hz, &remainder);
    }
    if (lo) *lo = (unsigned int)(us & (unsigned long long)U32_MAX);
    if (hi) *hi = (unsigned int)(us >> BITS_PER_U32);
}
