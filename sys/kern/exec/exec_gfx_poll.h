#ifndef OS32_EXEC_GFX_POLL_H
#define OS32_EXEC_GFX_POLL_H
#include "exec_hooks.h"
#if OS32_HOOK_GFX_POLL
#include "gfx_lifecycle.h"
static inline bool exec_gfx_poll_due(u32 now) { return gfx_foreground_due(now); }
static inline void exec_gfx_poll(void) { gfx_foreground_poll(); }
#else
#include "types.h"
#include <stdbool.h>
bool exec_gfx_poll_due(u32 now);
void exec_gfx_poll(void);
#endif

static inline void exec_gfx_poll_if_due(u32 now)
{
    if (exec_gfx_poll_due(now)) exec_gfx_poll();
}
#endif
