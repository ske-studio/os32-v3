#ifndef OS32_GFX2_SESSION_H
#define OS32_GFX2_SESSION_H

#include "types.h"
#include "os32_gfx2_draw.h"

/* The provider owns the representation of a suspended display. The session
 * retains it across the child's lifetime, including changes of child mode. */
struct gfx2_session_ops {
    int (*capture)(void **image);
    int (*stop)(void);
    int (*start)(u32 mode);
    int (*restore)(void *image);
    void (*drop)(void *image);
    void (*console)(void);
    int (*rebind)(u32 mode); /* 1 requests stop/start, negative restores the parent. */
};
struct gfx2_binding;
struct gfx2_surf;
struct gfx2_adapter;
void gfx2_windows_to_ram(struct gfx2_adapter *a);
int gfx2_commit_bound(struct gfx2_binding *draw, GXRect dst);
int gfx2_copy_bound_rect(struct gfx2_surf *s, GXRect src, struct gfx2_binding *draw, GXRect dst);
int gfx2_bind_window(u32 window, u32 a, u32 ag, u32 sid, u32 sg, u32 w, u32 h);
int gfx2_unbind_window(u32 window);
int gfx2_copy_window(u32 window, GXRect src, int dx, int dy);
void gfx2_wm_enter(int active);
int gfx2_session_start(const struct gfx2_session_ops *ops, int parent, int child,
                       u32 generation, u32 mode);
int gfx_resume_parent(int parent, int child, u32 generation);
int gfx2_session_child(int child, u32 generation);
int gfx2_session_stop(int child, u32 generation);
int gfx_exit_stop(int id, u32 gen);
int gfx_enter_for(int id, u32 mode, u32 *adapter, u32 *gen);
int gfx_leave_for(int id, u32 adapter);
#endif
