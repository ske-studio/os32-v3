#include "kprintf.h"
#include "gfx2_int.h"
#include "extended.h"
#include "os32_kapi_shared.h"
#include "appslot.h"
#include "exec_font_guard.h"
#include "exec_font_lease.h"
#include "fd_redirect.h"
#include "gui.h"
#include "paging.h"
#include "pgalloc.h"
#include "ring3_str.h"
#include "shell_service.h"
#ifdef __PPC__
#include "exec_arch.h"
#include "kapi_call.h"
#include "ppc_frame.h"
#endif

_Static_assert(__builtin_offsetof(KernelAPI, gfx2_submit) == 8 + 4 * 274, "submit slot");
_Static_assert(__builtin_types_compatible_p(__typeof__(((KernelAPI *)0)->gfx2_submit),
               int (*)(u32, const GFX2_Op *, u32, u32, u32 *, u32 *)), "submit type");

/* Model the display provider at this ABI boundary. Exercise wrapper outputs. */
int gfx_enter_for(int id, u32 mode, u32 *a, u32 *gen)
{
    if (mode || id != APP_ID_SHELL) return OS32_ERR_INVAL;
    *a = 3;
    *gen = 17;
    return 0;
}
int gfx_leave_for(int id, u32 a) { return id == APP_ID_SHELL && a == 3 ? 0 : OS32_ERR_INVAL; }
int gfx2_display_enter(u32 mode, u32 *a, u32 *gen)
{ return gfx_enter_for(APP_ID_SHELL, mode, a, gen); }
int gfx2_display_leave(u32 a) { return gfx_leave_for(APP_ID_SHELL, a); }

static u32 words[2] = {0xcafebabe, 0x1234abcd};
static GFX2_ExtCaps caps;
static GFX2_ExtHeader cmd;
static GFX2_Op shape;
static struct {
    u32 before;
    GFX2_SessionInfo value;
    u32 after;
} session = {0x1234abcd, {1, 2, 3, 4, 5, 6, 7, 8}, 0xcafebabe};
static const char path[] = "/data/example.osri";
static const char *osri_path;
static u32 osri_duration;
static unsigned osri_calls;
static struct gfx2_adapter adapter = {.gen = 17, .flags = GFX2_AF_ACTIVE};
static AppSlot shell = {.state = APP_STATE_RUNNING};
static int current = APP_ID_SHELL;
static int owner = GUI_SHELL_OWNER;
static unsigned lookups, reads, writes;
static const WmGfx *wm;
static const void *wm_header, *wm_out;
volatile int ring3_in_syscall, ring3_wm_depth;

int appslot_cur(void) { return current; }
struct gfx2_adapter *gfx2_active(void) { return &adapter; }
int appslot_gfx_arm(u32 enable) { (void)enable; return OS32_ERR_BUSY; }
int gfx2_head_info(u32 a, u32 head, GFX2_HeadInfo *out)
{ (void)a; (void)head; (void)out; return OS32_ERR_INVAL; }
AppSlot *appslot_get(int id) { return id == APP_ID_SHELL ? &shell : 0; }
int res_owner_get(void) { return owner; }
int ring3_call_from_user(void) { return ring3_guard_active(ring3_in_syscall, ring3_wm_depth); }
u32 paging_kernel_pd_phys(void) { return 0x123000; }

/* Publishing the real table also retains unrelated font entries. */
#if OS32_HOOK_FONT_LEASE
#define FONT_ENTRY(name) font_lease_##name
#else
#define FONT_ENTRY(name) exec_font_lease_##name
#endif
i32 FONT_ENTRY(shell_open)(const char *, u32, u32 *, u32 *) { __builtin_trap(); }
i32 FONT_ENTRY(shell_read_at)(u32, u32, u32, void *, u32) { __builtin_trap(); }
i32 FONT_ENTRY(shell_validate)(u32, u32) { __builtin_trap(); }
i32 FONT_ENTRY(shell_close)(u32, u32) { __builtin_trap(); }
void FONT_ENTRY(close_shell)(void) {}
#if OS32_HOOK_FONT_GUARD
int font_guard_run(int (*)(void *), void *) { __builtin_trap(); }
#else
int exec_font_guard_run(int (*)(void *), void *) { __builtin_trap(); }
#endif

static int trusted_shell(const struct caller_access *c)
{
    return c->origin == CALLER_TRUSTED && c->app_id == APP_ID_SHELL &&
           c->as == 0 && c->pd_phys == paging_kernel_pd_phys() &&
           c->owner == LEDGER_OWNER_GSHELL && c->generation == 0;
}

int ring3_user_range_ok(u32 p, u32 n)
{
    return (p == (u32)&cmd && n == sizeof(cmd)) ||
           (p == (u32)&shape && n == sizeof(shape));
}
int ring3_user_ranges_writable(u32 va, u32 la, u32 vb, u32 lb)
{
    if (va == (u32)&caps) return la == sizeof(caps) && !vb && !lb;
    if (va == (u32)&session.value) return la == sizeof(session.value) && !vb && !lb;
    if (va == (u32)words && la == sizeof(words)) return !vb && !lb;
    return va == (u32)words && la == 4 &&
           ((!vb && !lb) || (vb == (u32)(words + 1) && lb == 4));
}
void ring3_fault_kill(void) { __builtin_trap(); }
struct gfx2_adapter *gfx2_adapter_get(u32 a)
{
    lookups++;
    return a == 3 ? &adapter : 0;
}
int caller_access_get_user(struct caller_access *out) { out->origin = CALLER_USER; return 1; }
int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 len)
{
    reads++;
    if (len != sizeof(cmd)) return 0;
    if (c->origin == CALLER_USER ? src != &cmd : !trusted_shell(c) || src != wm_header)
        return 0;
    *(GFX2_ExtHeader *)dst = *(const GFX2_ExtHeader *)src;
    return 1;
}
int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 len)
{
    if (dst == &wm && len == sizeof(wm) && trusted_shell(c)) {
        wm = *(const WmGfx *const *)src;
        return 1;
    }
    writes++;
    if (len != sizeof(caps)) return 0;
    if (c->origin == CALLER_USER ? dst != &caps : !trusted_shell(c) || dst != wm_out)
        return 0;
    *(GFX2_ExtCaps *)dst = *(const GFX2_ExtCaps *)src;
    return 1;
}

/* Two real return-address ranges, both using stack-local input and output. */
#define SHELL_TEXT __attribute__((noipa, section("wm_shell_text")))
extern const char __start_wm_shell_text[], __stop_wm_shell_text[];

static SHELL_TEXT int get_wm_table(void)
{
    volatile int rc = g_shell_service.gfx_table_get(1, sizeof(*wm), &wm);
    return rc;
}

#define WM_CALLER(attr, name) \
    static attr int name(int valid) \
    { \
        GFX2_ExtHeader header = {GFX2_EXT_3D_DRAW, sizeof(header)}; \
        GFX2_ExtCaps out = {11, 22, 33, 44}; \
        u32 reserved[2] = {0x12345678, 0xabcdef01}; \
        wm_header = &header; \
        wm_out = &out; \
        lookups = reads = writes = 0; \
        int ext_rc = wm->extended(3, 17, &header); \
        int caps_rc = wm->ext_caps(3, 17, GFX2_EXT_3D_DRAW, &out); \
        int reserved_rc = wm->adapter_gen(0, reserved); \
        wm_header = wm_out = 0; \
        if (reserved[0] != 0x12345678 || reserved[1] != 0xabcdef01 || \
            header.code != GFX2_EXT_3D_DRAW || header.bytes != sizeof(header)) return 1; \
        if (valid) \
            return ext_rc != OS32_ERR_NOSYS || caps_rc || reserved_rc != OS32_ERR_NOSYS || \
                   lookups != 2 || reads != 1 || writes != 1 || \
                   out.hw || out.now_hw || out.now_sw || out.exact; \
        return ext_rc != OS32_ERR_INVAL || caps_rc != OS32_ERR_INVAL || \
               reserved_rc != OS32_ERR_INVAL || lookups || reads || writes || \
               out.hw != 11 || out.now_hw != 22 || out.now_sw != 33 || out.exact != 44; \
    }

WM_CALLER(SHELL_TEXT, call_from_shell)
WM_CALLER(__attribute__((noipa)), call_outside_shell)
#undef WM_CALLER

static int wm_probe(void)
{
    shell_service_publish((u32)__start_wm_shell_text,
                          (u32)(__stop_wm_shell_text - __start_wm_shell_text));
    if (get_wm_table() || !wm || wm->version != 1 || wm->size != sizeof(*wm)) return 10;
    if (call_from_shell(1) || call_outside_shell(0)) return 11;
    shell.cpl3 = 1;
    if (call_from_shell(0)) return 12;
    shell.cpl3 = 0;
    owner = APP_ID_SHELL + 1;
    if (call_from_shell(0)) return 12;
    owner = GUI_SHELL_OWNER;
    ring3_in_syscall = 1;
    if (call_from_shell(0)) return 12;
    current = owner = APP_ID_SHELL + 1;
    ring3_wm_depth = 1;
    if (call_outside_shell(0)) return 13; /* No generation mark. */
    shell_service_wm_mark();
    if (call_outside_shell(1)) return 14; /* Handler entered from a syscall. */
    ring3_in_syscall = 0;
    if (call_outside_shell(1)) return 15; /* Pump. */
    shell_service_retire();
    if (call_outside_shell(0)) return 16;
    shell_service_publish((u32)__start_wm_shell_text,
                          (u32)(__stop_wm_shell_text - __start_wm_shell_text));
    if (call_outside_shell(0)) return 17; /* Previous generation's mark. */
    return 0;
}
int kapi_osri_show(const char *p, u32 duration)
{
    osri_path = p;
    osri_duration = duration;
    osri_calls++;
    return OS32_ERR_IO;
}

static KernelAPI table;
static int initialize(KernelAPI *kapi)
{

#include "exec_kapi_init.inc"
#include "slot_addresses.inc"
    return 0;
}

static int extended(int query, u32 code)
{
#ifdef __PPC__
    struct ppc_frame frame = {0};
    struct arch_syscall call = {.native = &frame};
    struct kapi_arg_source src;
    struct kapi_values values;
    frame.gpr[0] = query ? 360 : 359;
    frame.gpr[3] = 3;
    frame.gpr[4] = 17;
    frame.gpr[5] = query ? code : (u32)&cmd;
    frame.gpr[6] = (u32)&caps;
    arch_kapi_source(&src, &call);
    unsigned count = query ? 4 : 3;
    if (!arch_kapi_read_block(&src, 0, count, &values)) return 99;
    return arch_kapi_invoke(query ? (void *)table.gfx2_ext_caps : (void *)table.gfx2_extended,
                            &values, count);
#else
    return query ? table.gfx2_ext_caps(3, 17, code, &caps) : table.gfx2_extended(3, 17, &cmd);
#endif
}

int probe(void)
{
    if (initialize(&table)) return 7;
    if (table.gfx2_surface_free_ref(1, 2, 3, 4, words) != OS32_ERR_NOSYS ||
        words[0] != 0xcafebabe) return 1;
    if (table.gfx2_display_enter(0, words, words + 1) != 0 ||
        words[0] != 3 || words[1] != 17) return 2;
    if (table.gfx2_display_enter(0, words, words) != OS32_ERR_INVAL) return 3;
    if (table.gfx2_display_leave(3) != 0) return 18;
    words[0] = 0xcafebabe; words[1] = 0x1234abcd;
    if (table.gfx2_palette_get(3, 17, 2, words) != OS32_ERR_NOSYS ||
        words[0] != 0xcafebabe || words[1] != 0x1234abcd) return 19;
    const __typeof__(session) saved_session = session;
    if (table.gfx2_session_info(3, &session.value) != OS32_ERR_NOSYS ||
        __builtin_memcmp(&session, &saved_session, sizeof(session))) return 20;
    if (table.osri_show(path, 0x87654321) != OS32_ERR_IO || osri_calls != 1 ||
        osri_path != path || osri_duration != 0x87654321 ||
        table.gfx_osri_show(path, 0x12345678) != OS32_ERR_IO || osri_calls != 2 ||
        osri_path != path || osri_duration != 0x12345678) return 21;
    if (table.gfx2_check_actual(3, 17, &shape, words) != OS32_ERR_NOSYS ||
        words[0] != 0xcafebabe || words[1] != 0x1234abcd) return 22;
    if (table.gfx2_present_draw(3, 1, -7, 11, 13, 17) != OS32_ERR_NOSYS) return 23;
    const u32 lengths[] = {0, 7, 8, 9, U32_MAX};
    for (u32 code = 1; code <= 43; code++) {
        int reserved = code <= 7 || (code >= 32 && code <= 42);
        for (u32 i = 0; i < 5; i++) {
            cmd = (GFX2_ExtHeader){code, lengths[i]};
            int want = reserved && lengths[i] == 8 ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
            if (extended(0, code) != want) return 4;
        }
        caps = (GFX2_ExtCaps){11, 22, 33, 44};
        if (reserved || code == 8) {
            if (extended(1, code) || caps.hw || caps.now_hw || caps.now_sw || caps.exact) return 5;
        } else if (extended(1, code) != OS32_ERR_INVAL || caps.hw != 11 ||
                   caps.now_hw != 22 || caps.now_sw != 33 || caps.exact != 44) return 6;
    }
    return wm_probe();
}
