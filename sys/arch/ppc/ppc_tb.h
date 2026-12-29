#ifndef OS32_PPC_TB_H
#define OS32_PPC_TB_H
#include "types.h"

#ifndef PM_CLOCK_FAKE
static inline u32 tb_upper(void)
{
    u32 value;
    __asm__ volatile("mftbu %0" : "=r"(value) :: "memory");
    return value;
}
static inline u32 tb_lower(void)
{
    u32 value;
    __asm__ volatile("mftb %0" : "=r"(value) :: "memory");
    return value;
}
#endif

static inline unsigned long long ppc_read_tb64(void)
{
    u32 upper, lower, again;
    do {
        upper = tb_upper();
        lower = tb_lower();
        again = tb_upper();
    } while (upper != again);
    return ((unsigned long long)upper << 32) | lower;
}

#endif
