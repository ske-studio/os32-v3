/* Real exec exit dispatch, session transaction and internal WM notification.
 * Model the page directory, hardware stop, registration and other services. */
#include <stdbool.h>
#include "appslot.h"
#include "session.h"
#include "gfx2_int.h"
#include "gfx2_exec.h"
#include "os32_kapi_generated.h"
#include "os32_kapi_slots.h"
#include "gui.h"
#include "lease.h"
#include "os32_kapi_shared.h"
#include "tests/support/fixtures/fm_control/check.h"

static AppSlot slots[APP_SLOT_COUNT], *g_cur_app;
static struct addrspace child_as;
static unsigned pd, generation, notifications, kind_seen, failures, closes, frees;
static unsigned stops, restores, cui, shell_retires, pages_owned, adapter_refs, snapshots;
static int stop_io, defer_as;
static u32 held;
#define display_provider_key(be) 1u
u32 devres_current(void) { return held; }
static KernelAPI api, *kapi = &api;
static uptr ring3_tramp_page;
struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];
u32 gfx2_quar_owner;
volatile u32 ring3_transition_count;
static int gfx_started, owner, restore_error, interrupted_child;
static struct ledger_surface display;
static unsigned unmaps, transfers, lease_restores;
volatile u32 lease_revoke_all_fail_count, lease_revoke_fail_count;
static int context(const struct addrspace *as) { return pd == PAGE_SIZE || pd == as->pd_phys; }
static struct ledger_surface *exec_surface_at(u32 sid) { return &display; }
static u32 exec_surface_bridge_access(u32 flags) { return flags; }
static void exec_surface_bridge_end(u32 access) { transfers++; }
static void exec_surface_restore_on_leave(void) { lease_restores++; }
int ledger_surface_release(u32 sid) { return 0; }
int paging_lease_unmap(struct addrspace *as, u32 base, u32 pages)
{
    if (as != &child_as || !context(as)) return -1;
    unmaps++;
    return 0;
}
static int exec_exit_status, exec_nest_level, g_last_kind, g_last_code;

AppSlot *appslot_at(int id) { return &slots[id]; }
AppSlot *appslot_get(int id) { return &slots[id]; }
u32 appslot_reclaim(int id) { slots[id].state = APP_STATE_FREE; return 0; }
int appslot_return_target(int id) { return APP_ID_SHELL; }
void appslot_switch_to(int id) { owner = id; }
int appslot_gfx_owner(void) { return owner; }
void appslot_gfx_owner_exit(int id) { owner = APP_ID_SHELL; }
u32 paging_kernel_pd_phys(void) { return PAGE_SIZE; }
u32 paging_current_cr3(void) { return pd; }
void paging_load_cr3(u32 cr3) { pd = cr3; }

static int capture(void **out) { *out = &slots[1]; snapshots++; return 0; }
static int stop_display(void)
{
    stops++;
    gfx_started = 0;
    int rc = lease_cancel_surface(0);
    if (stop_io) {
        gfx2_adapters[0].state = GFX2_AD_LOST_HELD;
        return OS32_ERR_IO;
    }
    held = 0;
    return rc;
}
static int start(u32 mode) { if (mode) return OS32_ERR_IO; held = gfx_started = 1; return 0; }
static int restore(void *image)
{
    check(!held, "child released before parent restore");
    held = !restore_error;
    restores++;
    return restore_error;
}
static void drop(void *image) { snapshots--; }
void gfx_shutdown(void) { cui++; gfx_started = 0; held = 0; }
int shutdown_display(bool started) { if (started) gfx_shutdown(); return 0; }
static i32 record(u32 op, u32 arg, int id)
{
    if (op == GUI_OP_OWNER_EXIT) {
        if (arg & (1u << 31)) check(held, "parent acquired before WM notification");
        notifications++;
        kind_seen = arg;
    }
    else {
        check(op == GUI_OP_SESSION_REQUEST && arg == GUI_SESSION_SWITCH_CUI &&
              id == APP_ID_SHELL, "display fault callback");
        failures++;
    }
    return 0;
}
static GuiHandler g_gui_handler = record;
static void *g_gui_pump;
#define gui_dispatch(op,arg,id) g_gui_handler(op,arg,id)
#define input_set_gui_mode(mode) ((void)0)
#define ime_set_render(table) ((void)0)
void appslot_gui_registration(int active) {}
static void gfx_display_failed(void) { gui_display_failed(); }
static int mismatch(u32 mode) { return 1; }
static const struct gfx2_session_ops ops = {capture,stop_display,start,restore,drop,gfx_display_failed,mismatch};
static void exec_reclaim_resources(int id) { closes++; }
static int exec_gfx_owner_release(struct addrspace *as) { return defer_as || gfx2_owner_release(as); }
static void exec_shlib_addrspace_detach(struct addrspace *as) {}
static void exec_shlib_release_unused(void) {}
static void exec_owner_diag(AppSlot *a, int exit, u32 pages, u32 left) {}
static void exec_serial_puts_polled(const char *s) {}
static void exec_heap_restore_state(u32 base, u32 size, u32 used) {}
static u32 exec_as_leftover_pages;
u32 ledger_owner_pages(u32 id) { return pages_owned; }
int ledger_reclaim_owner(u32 id, u32 *left) { *left = 0; return 1; }
int ledger_owner_retire(u32 id) { return 1; }
u32 paging_addrspace_free_user_range(struct addrspace *as, u32 start, u32 end) { return 0; }
void paging_addrspace_poison(struct addrspace *as) { check(0, "unexpected AS poison"); }
void paging_addrspace_destroy(struct addrspace *as)
{
    check(pd == paging_kernel_pd_phys() && as == &child_as && !adapter_refs && !pages_owned,
          "AS destroyed under master after reference retirement");
    as->pd_phys = 0;
}
static void kfree(void *ptr)
{
    check(ptr == &child_as && !child_as.pd_phys, "free after AS destroy");
    frees++;
}

struct gfx2_adapter *gfx2_adapter_get(u32 i) { return i ? NULL : gfx2_adapters; }
int gfx2_surf_quiesce(struct gfx2_surf *s, u32 deadline) { return adapter_refs ? OS32_ERR_IO : 0; }
int gfx2_unmap(struct gfx2_surf *s) { s->map_as = 0; return 0; }
void gfx2_map_detach(struct gfx2_surf *s) { s->map_as = 0; }
int gfx2_surf_state_set(struct gfx2_surf *s, u32 state) { s->state = state; return 0; }
int gfx2_gart_quarantine(struct gfx2_surf *s) { check(0, "unexpected GART transfer"); return 0; }
int gfx2_head_restore_v1(struct gfx2_adapter *a, u32 head)
{
    check(0, "duplicate scan restoration");
    return 0;
}
void gfx2_staging_drop(struct gfx2_surf *s) {}
void gfx2_vaspace_drop(struct addrspace *as) {}
int gfx2_surf_destroy(struct gfx2_surf *s)
{
    check(!adapter_refs && pages_owned == 3, "private PFNs released once after stop");
    pages_owned = 0;
    s->state = GFX2_ST_FREE;
    return 0;
}
static void shell_service_retire(void) { shell_retires++; }
#define OS32_HOOK_GFX 1
#define exec_gui_owner_exit gui_owner_exit
#define exec_gfx_return_emergency(id,kind) 0
#define exec_gfx_owner_exit(id) ((void)0)
#define k_jmp_copy(to,from) ((void)0)
#define res_owner_set(id) ((void)0)
#define ikm_policy_owner_exit(id,gen) ((void)0)
#define input_discard_stop() ((void)0)
#define av_focus_exec_leave(id,parent) ((void)0)
#define exec_ime_owner_exit(id) ((void)0)
#define kbd_inject_owner_exit(id) ((void)0)
#define con_sink_is_enabled() 1
#define con_sink_reader_get() 0
#define con_sink_push_exit(id) ((void)0)
#define launch_child(id) 0
#define kbd_inject_discard() ((void)0)
#define launch_owner_exit(id, kind, code) ((void)0)
#define exec_host_owner_exit(id) ((void)0)
#define con_sink_owner_exit(id) ((void)0)
#define console_printf(...) ((void)0)
#define input_display_restore_drain() 0
#define irq_save() 0
#define input_ime_exec_exit(id,gen) ((void)0)
#define input_interrupt_exec_exit(id,gen) ((void)0)
#define input_context_owner_release(id,gen) ((void)0)
#define irq_restore(saved) ((void)0)
#include "tests/support/fixtures/fail.h"
typedef struct { int owner, closing; } Snd2Stream;
typedef struct { Snd2Stream stream; } TestDevice;
static TestDevice devices[2];
static TestDevice *snd2_device(u32 dev) { return &devices[dev]; }
static int snd2_dev_info(u32 i, SND2_DevInfo *info) { info->dev = i; return i < 2 ? 0 : -1; }
enum { CHIP_COUNT = 2, LINK_HANDLES = 2, LINK_H_FREE = 0, LINK_H_STALE = 2 };
static struct { int owner; } snd2_chips[CHIP_COUNT];
static struct { int owner, state; } link_h[LINK_HANDLES];
#define LINK_IRQ_SAVE() 0
#define LINK_IRQ_RESTORE(f) ((void)(f))
int appslot_state(int id) { return slots[id].state; }
#include GFX2_EXIT_BODY

static void child(int kind, int full, int explicit_close, int parked, int broken, int fail_stop)
{
    const int id = APP_ID_MIN;
    g_cur_app = &slots[id];
    *g_cur_app = (AppSlot){.cpl3=1,.as=&child_as,.exec_gen=++generation,.state=APP_STATE_RUNNING};
    pd = 2 * PAGE_SIZE;
    owner = full ? id : APP_ID_SHELL;
    stop_io = 0;
    if (full == 2) {
        stops = restores = restore_error = 0;
        check(gfx2_session_start(&ops, APP_ID_SHELL, id, generation, 1) == OS32_ERR_IO &&
              stops == 1 && restores == 1 && !snapshots, "child start rollback");
        appslot_gfx_owner_exit(id);
    } else if (full) check(!gfx2_session_start(&ops, APP_ID_SHELL, id, generation, 0), "session start");
    stops = restores = failures = frees = closes = notifications = 0;
    child_as.pd_phys = pd;
    child_as.owner = LEDGER_OWNER_KERNEL + 5;
    child_as.leases[0] = (struct as_lease){.token=5,.sid=0,.npages=1};
    display.role = LEDGER_ROLE_DISPLAY;
    display.lease_count = 1;
    unmaps = transfers = lease_restores = 0;
    restore_error = broken;
    stop_io = fail_stop;
    if (fail_stop) {
        adapter_refs = 1;
        pages_owned = 3;
        gfx2_surfs[1] = (struct gfx2_surf){
            .owner=child_as.owner, .sid=1, .state=GFX2_ST_IDLE,
            .pool=GFX2_POOL_GART, .last_read=1, .gart_n=3,
        };
    }
    if (explicit_close) check(!gfx2_session_stop(id, generation), "explicit close");
    if (parked) {
        slots[id].state = APP_STATE_PARKED;
        exec_kill_one(id);
        exec_kill_one(id);
        exec_drain_parked();
        check(closes == 1 && !frees && !stops && !notifications && !slots[id].as,
              "parked STOP must transfer to master");
        exec_restore_context(APP_ID_SHELL);
        exec_restore_context(APP_ID_SHELL);
    } else exec_finish(id, 0x10a, kind);
    check(unmaps == 1 && !display.lease_count && !child_as.leases[0].token &&
          !transfers && !lease_restores, "display lease cancelled once without writeback");
    if (defer_as) {
        check(!frees && held_exits == &child_as && held && stops == 1 && restores == 1,
              "parent runs while child AS is held");
        defer_as = 0;
        exec_restore_context(APP_ID_SHELL);
        check(!held_exits && held && stops == 1, "drain preserves parent");
    }
    check(frees == !fail_stop && closes == 1 && notifications == 1, "exit reclaim count");
    check(stops == (unsigned)(full == 1) && restores == (unsigned)(full == 1 && !fail_stop) &&
          failures == (unsigned)(broken || fail_stop) && !snapshots, "exit display count");
    check(kind_seen == ((u32)kind | (kind == EXEC_KIND_EXITED ? 10u<<8 : 0) | (full && !broken && !fail_stop ? 1u<<31 : 0)), "WM exit kind");
    if (fail_stop) {
        struct gfx2_surf *s = &gfx2_surfs[1];
        check(held_exits == &child_as && !slots[id].as && child_as.pd_phys &&
              pages_owned == 3 && !frees && s->held_as == &child_as && s->state == GFX2_ST_QUAR,
              "stop failure retains AS and PFNs after lease cancellation");
        exec_restore_context(APP_ID_SHELL);
        check(held_exits == &child_as && !frees && pages_owned == 3, "master keeps unretired AS");
        adapter_refs = 0;
        gfx2_adapters[0].state = GFX2_AD_LOST;
        exec_restore_context(APP_ID_SHELL);
        exec_restore_context(APP_ID_SHELL);
        check(!held_exits && !pages_owned && frees == 1 && stops == 1 &&
              notifications == 1 && failures == 1 && closes == 1,
              "master retires confirmed AS and PFNs once");
    }
}

void _start(void)
{
    int id = APP_ID_MIN;
    slots[id].state = APP_STATE_WAIT_POLL;
    devices[1].stream.owner = id;
    FAIL_IF(exec_app_state(id) != 7, "stream held");
    devices[1].stream.closing = 1;
    FAIL_IF(exec_app_state(id) != 4, "stream closing");
    devices[1].stream.owner = 0;
    snd2_chips[1].owner = id;
    FAIL_IF(exec_app_state(id) != 7, "chip held");
    snd2_chips[1].owner = 0;
    FAIL_IF(exec_app_state(id) != 4, "chip released");
    link_h[1].owner = id;
    link_h[1].state = 1;
    FAIL_IF(exec_app_state(id) != 7, "host held");
    slots[id].state = APP_STATE_PARKED;
    FAIL_IF(exec_app_state(id) != 2, "parked host");
    slots[id].state = APP_STATE_WAIT_POLL;
    link_h[1].state = LINK_H_STALE;
    FAIL_IF(exec_app_state(id) != 4, "host stale");
    link_h[1].state = LINK_H_FREE;
    FAIL_IF(exec_app_state(id) != 4, "host released");
    child(EXEC_KIND_EXITED, 2, 0, 0, 0, 0);
    child(EXEC_KIND_EXITED, 1, 1, 0, 0, 0);
    defer_as = 1;
    child(EXEC_KIND_ABORTED, 1, 0, 0, 0, 0);
    child(EXEC_KIND_FAULT, 1, 0, 0, 1, 0);
    child(EXEC_KIND_EXITED, 0, 0, 0, 0, 0);
    child(EXEC_KIND_ABORTED, 1, 0, 1, 0, 0);
    child(EXEC_KIND_ABORTED, 0, 0, 1, 0, 0);
    child(EXEC_KIND_EXITED, 1, 0, 0, 0, 1);
    child(EXEC_KIND_ABORTED, 1, 0, 1, 0, 1);
    stop_io = 0;
    for (int kind=EXEC_KIND_EXITED; kind<=EXEC_KIND_ABORTED; kind++) {
        cui = shell_retires = 0;
        owner = APP_ID_SHELL;
        held = gfx_started = 1;
        g_gui_handler = record;
        if (kind == EXEC_KIND_EXITED) gfx_shutdown();
        exec_finish(APP_ID_SHELL, 0, kind);
        check(cui == 1 && shell_retires == 1 && !g_gui_handler, "shell CUI restore count");
    }
    passed();
}
