#ifndef OS32_KERNEL_START_H
#define OS32_KERNEL_START_H
#include "types.h"

/* Each machine has installed vectors and paging, with interrupts disabled. */
void kernel_start(u32 mem_kb) __attribute__((noreturn));
void boot_stop(const char *why) __attribute__((noreturn));
#endif
