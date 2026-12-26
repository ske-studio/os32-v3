#ifndef IO_KAPI_H
#define IO_KAPI_H
#include "types.h"
int kapi_io_pump(unsigned int budget_us);
#ifdef WORK_TIME_DIAG
/* P2: per-app syscall accounting, including nonlocal park/exit. */
void io_syscall_begin(int owner);
void io_syscall_end(int owner);
/* Suspend all nested entries across a child; resume the saved depth, if any. */
u32 io_syscall_suspend(int owner);
void io_syscall_resume(int owner, u32 depth);
extern u32 io_syscall_max_count;
#endif
#endif
