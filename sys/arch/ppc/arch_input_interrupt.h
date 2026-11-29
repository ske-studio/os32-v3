#ifndef OS32_ARCH_INPUT_INTERRUPT_H
#define OS32_ARCH_INPUT_INTERRUPT_H
#include "types.h"

static inline int arch_input_child_interrupted(u32 owner, u32 gen)
{
    (void)owner;
    (void)gen;
    return 0;
}
#endif
