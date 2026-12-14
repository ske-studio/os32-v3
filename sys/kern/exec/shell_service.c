/* ========================================================================
 *  shell_service.c — 常駐 shell の内部入口 (T7b-b2、設計 §3)
 *
 *  表 g_shell_service の登録 (publish / retire) と、表に載せる入口 wrapper
 *  5 本の段 A (戻り番地) / 段 B (文脈)。段 C (shell lease の registry) と
 *  段 D (VFS) は sys/kern/console/font_source.c の shell 側実体が持つ。version 2 の
 *  font_guard_run (T7b-b3 S2) は段 A/B の後に sys/kern/console/font_guard.c へ。
 *
 *  wrapper は noinline で、このファイルは -fno-optimize-sibling-calls で
 *  組む (build/kernel.mk)。戻り値は volatile に受けてから返し、尾呼出しに
 *  しない — __builtin_return_address(0) が「表を呼んだ shell の番地」で
 *  あり続けるための約束 (設計 §3-2)。
 *
 *  結線 (publish / retire / wm_mark の呼出し、frame[5]) は S3b で
 *  sys/kern/exec/exec.c に入る。ホスト試験は shell_service_host.c (旧版 9520172b43c3)。
 * ======================================================================== */
#include "shell_service.h"
#include "sys/hal/gfx/v2/session.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "sys/hal/gfx/v2/extended.h"
#include "sys/hal/gfx/v2/gfx2_exec.h"
#include "pgalloc.h"
#include "paging.h"
#include "appslot.h"        /* appslot_cur / appslot_get / APP_ID_SHELL / APP_STATE_RUNNING */
#include "exec.h"           /* ring3_wm_depth / ring3_call_from_user / OS32_ERR_* */
#include "gui.h"            /* GUI_SHELL_OWNER */
#include "fd_redirect.h"    /* res_owner_get */
#include "exec_font_lease.h"    /* font_lease_shell_* / exec_font_lease_close_shell (段 C / D) */
#include "exec_font_guard.h"     /* font_guard_run (version 2) */

/* sys/kern/exec/exec.c の実体 (int 0x80 のディスパッチ中だけ 1)。 */
extern volatile int ring3_in_syscall;

/* 段 C / 段 D の実体と署名は sys/kern/console/font_source.h (font_lease_shell_* /
 * exec_font_lease_close_shell)。 */

ShellService g_shell_service;
volatile u32 ring3_wm_shell_gen = 0;
volatile u32 shell_service_reject_count = 0;
volatile u32 shell_service_reject_last = 0;

static u32 g_shell_text_lo, g_shell_text_hi;   /* [lo, hi) */
static int g_shell_active;

static i32 shell_service_reject(u32 reason)
{
    shell_service_reject_count++;
    shell_service_reject_last = reason;
    return OS32_ERR_INVAL;
}

/* 段 A: 戻り番地 (呼び手の申告番地は使わない) が現行 shell text の中。 */
static int shell_caller_ok(u32 ret_addr, u32 *reason)
{
    if (!g_shell_active) {
        *reason = SHELL_SVC_REJ_INACTIVE;
        return 0;
    }
    if (ret_addr < g_shell_text_lo || ret_addr >= g_shell_text_hi) {
        *reason = SHELL_SVC_REJ_TEXT;
        return 0;
    }
    return 1;
}

/* 段 B (open/close): 常駐 shell の通常文脈 — int 0x80 の外、WM の外、
 * 走っているのが CPL=0 の shell (sys/kern/exec/exec.c の exec_disk_write_allowed と
 * 同じイディオム)。WM op の中・遅延 open は不可 (票)。 */
static int shell_plain_context(void)
{
    AppSlot *slot;
    if (ring3_in_syscall != 0 || ring3_wm_depth != 0) return 0;
    if (appslot_cur() != APP_ID_SHELL) return 0;
    slot = appslot_get(APP_ID_SHELL);
    return slot && !slot->cpl3 && res_owner_get() == GUI_SHELL_OWNER &&
           slot->state == APP_STATE_RUNNING;
}

/* 段 B (read_at/validate): CPL=3 由来でなく、通常文脈か、登録済み shell の
 * WM 区間 (handler / pump / owner_exit — 印の世代が現 generation)。
 * WM 中は res_owner_get() が app のままだが見ない (shell lease は owner 固定)。 */
static int shell_read_context(void)
{
    if (ring3_call_from_user() != 0) return 0;
    if (shell_plain_context()) return 1;
    return ring3_wm_depth > 0 &&
           ring3_wm_shell_gen == g_shell_service.generation;
}

static __attribute__((noinline)) i32 __cdecl
shell_svc_font_source_open(const char *path, u32 *out_id, u32 *out_size)
{
    volatile i32 r;
    u32 reason = 0;
    if (!shell_caller_ok((u32)(uptr)__builtin_return_address(0), &reason))
        return shell_service_reject(reason);
    if (!shell_plain_context()) return shell_service_reject(SHELL_SVC_REJ_CTX_OPEN);
    r = exec_font_lease_shell_open(path, g_shell_service.generation, out_id, out_size);
    return r;
}

static __attribute__((noinline)) i32 __cdecl
shell_svc_font_source_read_at(u32 id, u32 offset, void *dst, u32 len)
{
    volatile i32 r;
    u32 reason = 0;
    if (!shell_caller_ok((u32)(uptr)__builtin_return_address(0), &reason))
        return shell_service_reject(reason);
    if (!shell_read_context()) return shell_service_reject(SHELL_SVC_REJ_CTX_READ);
    r = exec_font_lease_shell_read_at(id, g_shell_service.generation, offset, dst, len);
    return r;
}

static __attribute__((noinline)) i32 __cdecl
shell_svc_font_source_validate(u32 id)
{
    volatile i32 r;
    u32 reason = 0;
    if (!shell_caller_ok((u32)(uptr)__builtin_return_address(0), &reason))
        return shell_service_reject(reason);
    if (!shell_read_context()) return shell_service_reject(SHELL_SVC_REJ_CTX_READ);
    r = exec_font_lease_shell_validate(id, g_shell_service.generation);
    return r;
}

static __attribute__((noinline)) i32 __cdecl
shell_svc_font_source_close(u32 id)
{
    volatile i32 r;
    u32 reason = 0;
    if (!shell_caller_ok((u32)(uptr)__builtin_return_address(0), &reason))
        return shell_service_reject(reason);
    if (!shell_plain_context()) return shell_service_reject(SHELL_SVC_REJ_CTX_OPEN);
    r = exec_font_lease_shell_close(id, g_shell_service.generation);
    return r;
}

/* version 2: guard 区間 (sys/kern/console/font_guard.c、x87 の保存は F6 で撤去) の中で
 * call(ctx)。段 B は read_at と同じ (callback の
 * 中で read_at を呼ぶので、read_at が通る文脈でだけ通す)。 */
static __attribute__((noinline)) i32 __cdecl
shell_svc_font_guard_run(int (*call)(void *), void *ctx)
{
    volatile i32 r;
    u32 reason = 0;
    if (!shell_caller_ok((u32)(uptr)__builtin_return_address(0), &reason))
        return shell_service_reject(reason);
    if (!shell_read_context()) return shell_service_reject(SHELL_SVC_REJ_CTX_GUARD);
    r = exec_font_guard_run(call, ctx);
    return r;
}

static int wm_context(u32 ret_addr)
{
    u32 reason;
    if (ring3_wm_depth > 0)
        return g_shell_active && ring3_wm_shell_gen == g_shell_service.generation;
    return shell_caller_ok(ret_addr, &reason) && shell_plain_context();
}

static int wm_caller(struct gfx2_ext_caller *caller, u32 ret_addr)
{
    if (!wm_context(ret_addr)) return 0;
    caller->access = (struct caller_access){
        .origin = CALLER_TRUSTED, .app_id = APP_ID_SHELL,
        .pd_phys = paging_kernel_pd_phys(), .owner = LEDGER_OWNER_GSHELL
    };
    return 1;
}

static __attribute__((noinline)) int wm_reserved(u32 slot, u32 ret_addr)
{
    (void)slot; /* All reserved slots currently return the same status. */
    return wm_context(ret_addr) ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
}

/* Keep each reservation callable through its declared prototype. */
#define WM_RESERVED(slot, name, args) \
    static __attribute__((noinline)) int wm_##name args \
    { \
        return wm_reserved(slot, (u32)__builtin_return_address(0)); \
    }

static __attribute__((noinline)) int wm_display_enter(u32 mode, u32 *adapter, u32 *gen)
{
    if (!wm_context((u32)__builtin_return_address(0))) return OS32_ERR_INVAL;
    return gfx_enter_for(APP_ID_SHELL, mode, adapter, gen);
}

static __attribute__((noinline)) int wm_display_leave(u32 adapter)
{
    if (!wm_context((u32)__builtin_return_address(0))) return OS32_ERR_INVAL;
    return gfx_leave_for(APP_ID_SHELL, adapter);
}

#define WM_THUNK(name, args, call) \
    static int wm_##name args \
    { \
        gfx2_wm_enter(1); \
        int rc = gfx2_##name call; \
        gfx2_wm_enter(0); \
        return rc; \
    }

WM_THUNK(adapter_gen, (u32 a, u32 *gen), (a, gen))
WM_THUNK(caps, (u32 a, GFX2_Caps *out, u32 size), (a, out, size))
WM_THUNK(session_info, (u32 a, GFX2_SessionInfo *out), (a, out))
WM_THUNK(mode_count, (u32 a, u32 head, u32 fmt), (a, head, fmt))
WM_THUNK(mode_get, (u32 a, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out), (a, head, fmt, index, out))
WM_THUNK(mode_set, (u32 a, u32 head, u32 mask, u32 mode, u32 sid), (a, head, mask, mode, sid))
WM_THUNK(screen_surface, (u32 a, u32 head, u32 role, u32 *sid), (a, head, role, sid))
WM_THUNK(surface_create, (u32 a, u16 w, u16 h, u8 fmt, u8 pool, u8 usage, u32 *sid), (a, w, h, fmt, pool, usage, sid))
WM_THUNK(surface_desc, (u32 sid, GFX2_SurfaceDesc *out), (sid, out))
WM_THUNK(surface_free, (u32 sid), (sid))
WM_THUNK(lock, (u32 sid, u32 flags, void **va, u32 *pitch), (sid, flags, va, pitch))
WM_THUNK(unlock, (u32 sid), (sid))
WM_THUNK(check_op, (u32 a, const GFX2_Op *op, u32 sf, u32 df, u32 sp, u32 dp, u32 *how), (a, op, sf, df, sp, dp, how))
WM_THUNK(check_actual, (u32 a, u32 gen, const GFX2_Op *op, u32 *how), (a, gen, op, how))
WM_THUNK(submit, (u32 a, const GFX2_Op *ops, u32 n, u32 gen, u32 *done, u32 *fence), (a, ops, n, gen, done, fence))
WM_THUNK(fence_wait, (u32 a, u32 fence, u32 deadline), (a, fence, deadline))
WM_THUNK(fence_query, (u32 a, u32 *issued, u32 *completed), (a, issued, completed))
WM_THUNK(palette_get, (u32 a, u32 first, u32 count, u32 *rgb), (a, first, count, rgb))
WM_THUNK(palette, (u32 a, u32 first, u32 count, const u32 *rgb), (a, first, count, rgb))
WM_THUNK(present, (u32 a, u32 head, i16 x, i16 y, u16 w, u16 h), (a, head, x, y, w, h))
WM_THUNK(present_draw, (u32 a, u32 head, i16 x, i16 y, u16 w, u16 h), (a, head, x, y, w, h))

static __attribute__((noinline)) int wm_extended(u32 a, u32 gen, const GFX2_ExtHeader *cmd)
{
    struct gfx2_ext_caller caller;
    if (!wm_caller(&caller, (u32)__builtin_return_address(0))) return OS32_ERR_INVAL;
    gfx2_wm_enter(1);
    int rc = gfx2_extended_for(&caller, a, gen, cmd);
    gfx2_wm_enter(0);
    return rc;
}

static __attribute__((noinline)) int wm_ext_caps(u32 a, u32 gen, u32 code, GFX2_ExtCaps *out)
{
    struct gfx2_ext_caller caller;
    if (!wm_caller(&caller, (u32)__builtin_return_address(0))) return OS32_ERR_INVAL;
    return gfx2_ext_caps_for(&caller, a, gen, code, out);
}

WM_RESERVED(25, cursor_image, (u32, u32, u32))
WM_RESERVED(26, cursor_move, (u32, u32, i32, i32))
WM_RESERVED(27, cursor_show, (u32, u32, u32))
WM_THUNK(bind_window, (u32 window, u32 a, u32 ag, u32 sid, u32 sg, u32 w, u32 h),
         (window, a, ag, sid, sg, w, h))
WM_THUNK(copy_window, (u32 window, GXRect src, int dx, int dy), (window, src, dx, dy))
WM_THUNK(unbind_window, (u32 window), (window))
static int wm_palette_replace(u32 a, u32 count, const u32 *rgb)
{
    gfx2_wm_enter(1);
    int rc = gfx2_palette_apply(a, 0, count, rgb);
    gfx2_wm_enter(0);
    return rc;
}
#undef WM_THUNK
#undef WM_RESERVED

static __attribute__((noinline)) int wm_handoff_arm(u32 a, u32 enable)
{
    if (!wm_context((u32)__builtin_return_address(0))) return OS32_ERR_INVAL;
    if (!enable) return appslot_gfx_arm(0);
    struct gfx2_adapter *active = gfx2_active();
    if (!active || active->index != a) return OS32_ERR_INVAL;
    return appslot_gfx_arm(enable);
}

static __attribute__((noinline)) int wm_head_info(u32 a, u32 head, GFX2_HeadInfo *out)
{
    struct gfx2_ext_caller caller;
    GFX2_HeadInfo info;
    if (!wm_caller(&caller, (u32)__builtin_return_address(0))) return OS32_ERR_INVAL;
    int rc = gfx2_head_info(a, head, &info);
    if (rc) return rc;
    return copy_to_caller(&caller.access, out, &info, sizeof(info)) ? 0 : OS32_ERR_INVAL;
}

static const WmGfx wm_gfx = {
    .version = 1, .size = sizeof(WmGfx),
    .display_enter = wm_display_enter,
    .display_leave = wm_display_leave,
    .adapter_gen = wm_adapter_gen,
    .caps = wm_caps,
    .session_info = wm_session_info,
    .mode_count = wm_mode_count,
    .mode_get = wm_mode_get,
    .mode_set = wm_mode_set,
    .screen_surface = wm_screen_surface,
    .surface_create = wm_surface_create,
    .surface_desc = wm_surface_desc,
    .surface_free = wm_surface_free,
    .lock = wm_lock,
    .unlock = wm_unlock,
    .check_op = wm_check_op,
    .check_actual = wm_check_actual,
    .submit = wm_submit,
    .fence_wait = wm_fence_wait,
    .fence_query = wm_fence_query,
    .palette_get = wm_palette_get,
    .palette = wm_palette,
    .present = wm_present,
    .present_draw = wm_present_draw,
    .extended = wm_extended,
    .ext_caps = wm_ext_caps,
    .cursor_image = wm_cursor_image,
    .cursor_move = wm_cursor_move,
    .cursor_show = wm_cursor_show,
    .bind_window = wm_bind_window,
    .copy_window = wm_copy_window,
    .unbind_window = wm_unbind_window,
    .palette_replace = wm_palette_replace,
    .handoff_arm = wm_handoff_arm,
    .head_info = wm_head_info,
};

static __attribute__((noinline)) int shell_gfx_table_get(u32 version, u32 required,
                                                         const WmGfx **out)
{
    struct gfx2_ext_caller caller;
    const WmGfx *table = &wm_gfx;
    if (!wm_caller(&caller, (u32)__builtin_return_address(0))) return OS32_ERR_INVAL;
    if (version != table->version || required > table->size) return OS32_ERR_VERSION;
    return copy_to_caller(&caller.access, out, &table, sizeof(table)) ? 0 : OS32_ERR_INVAL;
}

void shell_service_publish(u32 load_addr, u32 text_size)
{
    u32 hi = load_addr + text_size;
    g_shell_active = 0;
    g_shell_service.generation++;
    if (g_shell_service.generation == 0) g_shell_service.generation = 1;  /* 0 = 未登録 */
    if (text_size == 0 || hi < load_addr) {
        g_shell_text_lo = g_shell_text_hi = 0;
        return;
    }
    g_shell_service.magic = SHELL_SERVICE_MAGIC;
    g_shell_service.version = SHELL_SERVICE_VERSION;
    g_shell_service.font_source_open = shell_svc_font_source_open;
    g_shell_service.font_source_read_at = shell_svc_font_source_read_at;
    g_shell_service.font_source_validate = shell_svc_font_source_validate;
    g_shell_service.font_source_close = shell_svc_font_source_close;
    g_shell_service.font_guard_run = shell_svc_font_guard_run;
    g_shell_service.gfx_table_get = shell_gfx_table_get;
    g_shell_text_lo = load_addr;
    g_shell_text_hi = hi;
    g_shell_active = 1;
}

void shell_service_retire(void)
{
    gfx2_layer_owner_exit(LEDGER_OWNER_GSHELL);
    gfx2_shell_release();
    exec_font_lease_close_shell();
    g_shell_active = 0;
    g_shell_text_lo = g_shell_text_hi = 0;
}

void shell_service_wm_mark(void)
{
    if (g_shell_active) ring3_wm_shell_gen = g_shell_service.generation;
}
