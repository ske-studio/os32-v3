#include "appslot.h"
#include "fd_redirect.h"
#include "io.h"
#include "con_sink.h"
#include "exec_arch.h"
#include "sys/input/input_context.h"
#include "os32_kapi_shared.h"
#include "tests/support/fixtures/fm_control/check.h"

unsigned input_test_irq;
volatile u32 tick_count;
static unsigned launches;
static int owner = APP_ID_SHELL, refuse_prepared;
static int exec_nest_level;
static u32 exec_entry_calls;
static struct arch_fp_context fp_parent[APP_SLOT_COUNT];
static struct addrspace as;

int res_owner_get(void) { return owner; }
void res_owner_set(int id) { owner = id; }
int con_sink_is_enabled(void) { return 1; }
void shell_service_retire(void) {}
void shell_service_publish(u32 load, u32 size) {}
int input_context_owner_reserve(u32 owner, u32 gen, u32 parent, u32 parent_gen, u32 context)
{
    return refuse_prepared;
}
void input_context_owner_activate(u32 id, int foreground) {}
void arch_fp_save(struct arch_fp_context *fp) {}
void arch_fp_init(void) {}
void arch_entry_enter(struct arch_entry_context *ctx, u32 pd) { launches++; }
void av_focus_exec_enter(int id) {}
void exec_owner_diag(AppSlot *a, int exiting, u32 pages, u32 left) {}
void fd_redirect_clear_state(FdRedirectState *state) {}
void *kmemset(void *dst, int value, u32 bytes)
{
    for (u32 i = 0; i < bytes; i++) ((u8 *)dst)[i] = value;
    return dst;
}

#include "sys/kern/exec/exec_entry_commit.inc"

static AppSlot *prepare_child(void)
{
    int id = appslot_start_reserve(1);
    check(id == APP_ID_MIN, "reserve child slot");
    AppSlot *child = appslot_at(id);
    child->as = &as;
    child->cpl3 = 1;
    child->hdr_flags = OS32X_FLAG_GFX;
    return child;
}

static int commit(AppSlot *child)
{
    return exec_enter_prepared(child, APP_ID_MIN, APP_ID_SHELL, 1, 0, 0);
}

int main(void)
{
    AppSlot *child = prepare_child();
    check(!commit(child), "unarmed launch");
    check(appslot_gfx_claim(1) == OS32_ERR_BUSY, "unarmed declared child claimed the screen");
    check(appslot_gfx_owner() == APP_ID_SHELL, "parent lost ownership");
    appslot_reclaim(APP_ID_MIN);
    appslot_switch_to(APP_ID_SHELL);

    check(!appslot_gfx_arm(1), "parent could not arm");
    check(appslot_gfx_arm(1) == OS32_ERR_BUSY, "duplicate arm");
    child = prepare_child();
    refuse_prepared = 1;
    check(commit(child) == EXEC_ERR_INVALID && launches == 1, "failed commit launches nothing");
    appslot_start_release(APP_ID_MIN);
    /* The launch caller cancels its reservation before another exec. */
    check(!appslot_gfx_arm(0), "cancel failed launch");
    check(!appslot_gfx_arm(1), "reserve after failed launch");
    refuse_prepared = 0;
    child = prepare_child();
    check(!commit(child) && launches == 2, "commit binds child");
    ++child->exec_gen;
    check(appslot_gfx_claim(1) == OS32_ERR_BUSY, "stale child generation");
    --child->exec_gen;
    appslot_reclaim(APP_ID_MIN);
    appslot_switch_to(APP_ID_SHELL);
    check(!appslot_gfx_arm(1), "unacquired exit cancels old reservation");
    child = prepare_child();
    check(!commit(child), "new launch commits");
    appslot_shell_reserve_generation();
    check(appslot_gfx_claim(1) == OS32_ERR_BUSY, "stale parent generation");
    appslot_reclaim(APP_ID_MIN);
    appslot_switch_to(APP_ID_SHELL);
    check(!appslot_gfx_arm(1), "new parent reserves");
    child = prepare_child();
    check(!commit(child), "new parent commits");
    check(!appslot_gfx_claim(1), "committed child refused");
    check(appslot_gfx_claim(1) == OS32_ERR_BUSY, "duplicate acquisition");
    passed();
}

void _start(void) { (void)main(); }
