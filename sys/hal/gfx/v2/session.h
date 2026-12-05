#ifndef OS32_GFX2_SESSION_H
#define OS32_GFX2_SESSION_H

#include "types.h"

/* The provider owns the representation of a suspended display. The session
 * retains it across the child's lifetime, including changes of child mode. */
struct gfx2_session_ops {
    int (*capture)(void **image);
    int (*stop)(void);
    int (*start)(u32 mode);
    int (*restore)(void *image);
    void (*drop)(void *image);
    void (*console)(void);
};
int gfx2_session_start(const struct gfx2_session_ops *ops, int parent, int child,
                       u32 generation, u32 mode);
int gfx_resume_parent(int parent, int child, u32 generation);
int gfx2_session_stop(int child, u32 generation);
int gfx_exit_stop(int id, u32 gen);
int gfx_enter_for(int id, u32 mode, u32 *adapter, u32 *gen);
int gfx_leave_for(int id, u32 adapter);
#endif
