/* Real exec exit dispatch, session transaction and internal WM notification.
 * Model the page directory, hardware stop, registration and other services. */
#include "appslot.h"
#include "session.h"
#include "gui.h"
#include "lease.h"
#include "os32_kapi_shared.h"
#include "tests/support/fixtures/fm_control/check.h"

static AppSlot slots[APP_SLOT_COUNT], *g_cur_app;
static struct addrspace child_as;
static unsigned pd, generation, notifications, kind_seen, failures, closes, frees;
static unsigned stops, restores, cui, shell_retires;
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

static int capture(void **out) { *out = &slots[1]; return 0; }
static int stop_display(void)
{
    stops++;
    gfx_started = 0;
    return lease_cancel_surface(0);
}
static int start(u32 mode) { gfx_started = 1; return 0; }
static int restore(void *image) { restores++; return restore_error; }
static void drop(void *image) {}
static void gfx_shutdown(void) { cui++; gfx_started = 0; }
static void record(int op, u32 arg, int id)
{
    if (op == GUI_OP_OWNER_EXIT) { notifications++; kind_seen = arg; }
    else {
        check(op == GUI_OP_SESSION_REQUEST && arg == GUI_SESSION_SWITCH_CUI &&
              id == APP_ID_SHELL, "display fault callback");
        failures++;
    }
}
static void (*g_gui_handler)(int,u32,int) = record;
static void *g_gui_pump;
#define gui_dispatch(op,arg,id) g_gui_handler(op,arg,id)
#define input_set_gui_mode(mode) ((void)0)
#define ime_set_render(table) ((void)0)
void appslot_gui_registration(int active) {}
static void gfx_display_failed(void) { gui_display_failed(); }
static const struct gfx2_session_ops ops = {capture,stop_display,start,restore,drop,gfx_display_failed};
static void exec_reclaim_resources(int id) { closes++; }
static void exec_teardown_app(AppSlot *a)
{
    check(pd == paging_kernel_pd_phys() && a->as == &child_as && a->cpl3, "master teardown");
    check(!lease_revoke_all(a->as), "exit revoke");
    frees++;
    a->as = 0;
    a->cpl3 = 0;
}
static void exec_restore_context(int id) { g_cur_app = 0; }
static void shell_service_retire(void) { shell_retires++; }
#define OS32_HOOK_GFX 1
#define exec_gui_owner_exit gui_owner_exit
#define exec_gfx_return_emergency(id,kind) 0
#define exec_gfx_owner_exit(id) ((void)0)
#define exec_drain_held() ((void)0)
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
#define launch_owner_exit(id) ((void)0)
#define exec_host_owner_exit(id) ((void)0)
#define con_sink_owner_exit(id) ((void)0)
#define console_printf(...) ((void)0)
#define input_display_restore_drain() 0
#define irq_save() 0
#define input_ime_exec_exit(id,gen) ((void)0)
#define input_interrupt_exec_exit(id,gen) ((void)0)
#define input_context_owner_release(id,gen) ((void)0)
#define irq_restore(saved) ((void)0)
#include GFX2_EXIT_BODY

static void child(int kind, int full, int explicit_close, int parked, int broken)
{
    const int id = APP_ID_MIN;
    g_cur_app = &slots[id];
    *g_cur_app = (AppSlot){.cpl3=1,.as=&child_as,.exec_gen=++generation,.state=APP_STATE_RUNNING};
    pd = 2 * PAGE_SIZE;
    owner = full ? id : APP_ID_SHELL;
    if (full) check(!gfx2_session_start(&ops, APP_ID_SHELL, id, generation, 0), "session start");
    stops = restores = failures = frees = closes = notifications = 0;
    child_as.pd_phys = pd;
    child_as.leases[0] = (struct as_lease){.token=5,.sid=0,.npages=1};
    display.role = LEDGER_ROLE_DISPLAY;
    display.lease_count = 1;
    unmaps = transfers = lease_restores = 0;
    restore_error = broken;
    if (explicit_close) check(!gfx2_session_stop(id, generation), "explicit close");
    if (parked) {
        slots[id].state = APP_STATE_PARKED;
        exec_kill_one(id);
        exec_kill_one(id);
        exec_drain_parked();
        check(closes == 1 && !frees && !stops && !notifications && !slots[id].as,
              "parked STOP must transfer to master");
        paging_load_cr3(paging_kernel_pd_phys());
        exec_drain_parked();
        exec_drain_parked();
    } else exec_finish(id, 0, kind);
    check(unmaps == 1 && !display.lease_count && !child_as.leases[0].token &&
          !transfers && !lease_restores, "display lease cancelled once without writeback");
    check(frees == 1 && closes == 1 && notifications == 1, "exit reclaim count");
    check(stops == (unsigned)full && restores == (unsigned)full && failures == (unsigned)broken,
          "exit display count");
    check(kind_seen == ((u32)kind | (full && !broken ? 1u<<31 : 0)), "WM exit kind");
}

void _start(void)
{
    child(EXEC_KIND_EXITED, 1, 1, 0, 0);
    child(EXEC_KIND_ABORTED, 1, 0, 0, 0);
    child(EXEC_KIND_FAULT, 1, 0, 0, 1);
    child(EXEC_KIND_EXITED, 0, 0, 0, 0);
    child(EXEC_KIND_ABORTED, 1, 0, 1, 0);
    child(EXEC_KIND_ABORTED, 0, 0, 1, 0);
    for (int kind=EXEC_KIND_EXITED; kind<=EXEC_KIND_ABORTED; kind++) {
        cui = shell_retires = 0;
        owner = APP_ID_SHELL;
        gfx_started = 1;
        g_gui_handler = record;
        if (kind == EXEC_KIND_EXITED) gfx_shutdown();
        exec_finish(APP_ID_SHELL, 0, kind);
        check(cui == 1 && shell_retires == 1 && !g_gui_handler, "shell CUI restore count");
    }
    passed();
}
