#ifndef GFX2_FIXTURE_WM_ENDPOINT_H
#define GFX2_FIXTURE_WM_ENDPOINT_H

#include "sys/kern/exec/appslot.h"
#include "sys/kern/exec/exec_font_guard.h"
#include "sys/kern/exec/exec_font_lease.h"
#include "sys/kern/exec/shell_service.h"
#include "sys/kern/mm/paging.h"
#ifndef GFX2_FIXTURE_REAL_DISPLAY
/* Length and reservation probes have no attached head. */
#include "layer_private.h"
int gfx2_binding_get(struct gfx2_adapter *a, u32 head, struct gfx2_binding **out)
{ __builtin_trap(); }
void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r) { __builtin_trap(); }
i32 gfx_screen_owner(void) { __builtin_trap(); }
int appslot_gui_present_ok(void) { __builtin_trap(); }
void *kzalloc(u32 bytes) { __builtin_trap(); }
void kfree(void *p) { __builtin_trap(); }
void *kmemcpy(void *dst, const void *src, u32 n) { __builtin_trap(); }
int memcmp(const void *a, const void *b, __SIZE_TYPE__ n) { __builtin_trap(); }
int layer_set(struct layer_head *h, u32 k, const struct layer_candidate *c, u32 dl)
{ __builtin_trap(); }
GXRect layer_clip(const struct layer_head *h, GXRect box) { __builtin_trap(); }
#endif


int gfx2_ext_video_decode(const struct gfx2_ext_caller *c, struct gfx2_adapter *a,
                          const GFX2_ExtHeader *cmd) { __builtin_trap(); }
int gfx2_ext_video_upload(const struct gfx2_ext_caller *c, struct gfx2_adapter *a,
                          const GFX2_ExtHeader *cmd)
{ __builtin_trap(); }

int gfx2_ext_video_blit(const struct gfx2_ext_caller *c, struct gfx2_adapter *a,
                          const GFX2_ExtHeader *cmd)
{ __builtin_trap(); }

static const WmGfx *fixture_wm;
volatile int ring3_in_syscall, ring3_wm_depth;

int appslot_cur(void) { return APP_ID_SHELL; }
AppSlot *appslot_get(int id) { __builtin_trap(); }
int res_owner_get(void) { __builtin_trap(); }
u32 paging_kernel_pd_phys(void) { return 0x123000; }

#if OS32_HOOK_FONT_LEASE
#define FIXTURE_FONT_ENTRY(name) font_lease_##name
#else
#define FIXTURE_FONT_ENTRY(name) exec_font_lease_##name
#endif
void boot_settled(void) { __builtin_trap(); }
int boot_rescue(void) { __builtin_trap(); }
#if OS32_HOOK_FONT_GUARD
#define FIXTURE_GUARD font_guard_run
#else
#define FIXTURE_GUARD exec_font_guard_run
#endif

/* The real table also retains entries outside the reserved-extension probes. */
int appslot_gfx_arm(u32 enable) { __builtin_trap(); }
#ifndef GFX2_FIXTURE_REAL_DISPLAY
/* The extension-only fixtures acquire the complete table and call slots 23 and 24. */
int gfx2_plan_actual(struct gfx2_adapter *a, const GFX2_Op *o,
                     const struct gfx2_caller *caller, int user,
                     const struct gfx2_pattern *active_pat, struct gfx2_exec *e)
{ __builtin_trap(); }
int gfx2_bind_window(u32 window, u32 a, u32 ag, u32 sid, u32 sg, u32 w, u32 h)
{ __builtin_trap(); }
int gfx2_copy_window(u32 window, GXRect src, int dx, int dy) { __builtin_trap(); }
int gfx2_unbind_window(u32 window) { __builtin_trap(); }
int gfx2_palette_apply(u32 a, u32 first, u32 count, const u32 *rgb) { __builtin_trap(); }
int gfx2_palette_get(u32 a, u32 first, u32 count, u32 *rgb) { __builtin_trap(); }
int gfx2_session_info(u32 a, GFX2_SessionInfo *out) { __builtin_trap(); }
int gfx2_present_draw(u32 a, u32 head, i16 x, i16 y, u16 w, u16 h) { __builtin_trap(); }
int gfx2_head_info(u32 a, u32 head, GFX2_HeadInfo *info) { __builtin_trap(); }
#endif
int gfx_enter_for(int id, u32 mode, u32 *a, u32 *gen) { __builtin_trap(); }
int gfx_leave_for(int id, u32 a) { __builtin_trap(); }

i32 FIXTURE_FONT_ENTRY(shell_open)(const char *p, u32 gen, u32 *id, u32 *size) { __builtin_trap(); }
i32 FIXTURE_FONT_ENTRY(shell_read_at)(u32 id, u32 gen, u32 off, void *dst, u32 size) { __builtin_trap(); }
i32 FIXTURE_FONT_ENTRY(shell_validate)(u32 id, u32 gen) { __builtin_trap(); }
i32 FIXTURE_FONT_ENTRY(shell_close)(u32 id, u32 gen) { __builtin_trap(); }
int FIXTURE_GUARD(int (*call)(void *), void *ctx) { __builtin_trap(); }

#undef FIXTURE_FONT_ENTRY
#undef FIXTURE_GUARD

static int wm_identity(const struct caller_access *c)
{
    return c->origin == CALLER_TRUSTED && c->app_id == APP_ID_SHELL && !c->as &&
           c->pd_phys == paging_kernel_pd_phys() && c->owner == LEDGER_OWNER_GSHELL;
}

static int wm_table_copy(const struct caller_access *c, void *dst, const void *src, u32 n)
{
    if (dst != &fixture_wm || n != sizeof(fixture_wm) || !wm_identity(c)) return 0;
    fixture_wm = *(const WmGfx *const *)src;
    return 1;
}

static int open_wm(void)
{
    shell_service_publish(1, 1);
    shell_service_wm_mark();
    ring3_wm_depth = 1;
    int rc = g_shell_service.gfx_table_get(1, sizeof(*fixture_wm), &fixture_wm);
    ring3_wm_depth = 0;
    return rc;
}

static int extension_call(u32 origin, u32 a, u32 gen, const GFX2_ExtHeader *cmd)
{
    if (origin == CALLER_USER) return gfx2_extended(a, gen, cmd);
    ring3_wm_depth = 1;
    int rc = fixture_wm->extended(a, gen, cmd);
    ring3_wm_depth = 0;
    return rc;
}

#endif
