#ifndef OS32_EXEC_SHLIB_H
#define OS32_EXEC_SHLIB_H
#include "exec_hooks.h"
#include "shlib.h"
#if OS32_HOOK_SHLIB
#define exec_shlib_acquire shlib_acquire
#define exec_shlib_attach shlib_attach
#define exec_shlib_addrspace_detach shlib_addrspace_detach
#define exec_shlib_release_unused shlib_release_unused
#define exec_shlib_read_page shlib_read_page
#else
int exec_shlib_acquire(const char *, u32, int (*)(void), struct shlib **, const char **);
int exec_shlib_attach(struct addrspace *, struct shlib *);
void exec_shlib_addrspace_detach(struct addrspace *as);
void exec_shlib_release_unused(void);
int exec_shlib_read_page(u32 va, u32 frame);
#endif
#endif
