#include "appslot.h"
#include "con_sink.h"
#include "kbd_inject.h"
#include "launch.h"
#include "os32_kapi_shared.h"
#include "../fail.h"

volatile int ring3_wm_depth;
static int owner, waiting;
static AppSlot slots[APP_SLOT_COUNT];
int res_owner_get(void) { return owner; }
int appslot_cur(void) { return owner; }
int appslot_gfx_owner(void) { return 0; }
AppSlot *appslot_get(int id) { return &slots[id]; }
int appslot_state(int id) { return id == waiting ? APP_STATE_WAIT_KEY : APP_STATE_RUNNING; }
int con_sink_is_enabled(void) { return 1; }
int con_sink_reader_get(void) { return 2; }

static int start(int parent, int child, int receiver)
{
    owner = parent;
    slots[parent].gui = slots[parent].cpl3 = 1;
    slots[parent].hdr_flags = OS32X_FLAG_LAUNCHER;
    int token = launch_req("child");
    owner = APP_ID_SHELL;
    FAIL_IF(token <= 0 || launch_take(0, 0, 0, 0, 0) != token, "launch take");
    if (receiver) FAIL_IF(launch_intr_read(child), "stale pending on entry");
    FAIL_IF(launch_report(token, child), "launch report");
    owner = parent;
    return token;
}

int main(void)
{
    u8 ch;
    i32 kind, arg, st;
    launch_init();
    int token = start(2, 3, 1);
    FAIL_IF(kbd_inject((const u8 *)"xy", 2) != 2, "paste setup");
    FAIL_IF(launch_cancel(token) || launch_pending(), "receiver was killed");
    FAIL_IF(launch_poll(token, &st) || st != (LAUNCH_ST_RUNNING | 3), "receiver detached");
    FAIL_IF(kbd_inject_pending() || !launch_intr_read(3) || launch_intr_read(3), "interrupt once");
    start(3, 4, 1);
    owner = 2;
    waiting = 4;
    FAIL_IF(launch_cancel(token) || launch_intr_read(3) || !launch_intr_read(4), "deepest receiver");
    FAIL_IF(!kbd_inject_take_for(4, &ch) || ch != 27 || kbd_inject_pending(), "wake with escape");
    waiting = 0;
    FAIL_IF(launch_cancel(token), "cancel before exit");
    launch_owner_exit(4, EXEC_KIND_ABORTED, 0);
    FAIL_IF(launch_intr_read(4), "pending survived exit");
    launch_owner_exit(3, EXEC_KIND_EXITED, 7);
    FAIL_IF(launch_poll(token, &st) || st != (LAUNCH_ST_DONE | (EXEC_KIND_EXITED << 16) | 7),
            "reap child");
    for (int kind = EXEC_KIND_EXITED; kind <= EXEC_KIND_FAULT; kind++) {
        int code = kind == EXEC_KIND_EXITED ? 9 : 0;
        token = launch_req("short");
        owner = APP_ID_SHELL;
        FAIL_IF(token <= 0 || launch_take(0, 0, 0, 0, 0) != token, "short take");
        launch_owner_exit(3, kind, code);
        FAIL_IF(launch_report(token, 0), "short report");
        owner = 2;
        FAIL_IF(launch_poll(token, &st) || st != (LAUNCH_ST_DONE | (kind << 16) | code),
                "short result");
    }
    token = start(2, 3, 0);
    FAIL_IF(launch_cancel(token), "cancel unregistered");
    owner = APP_ID_SHELL;
    FAIL_IF(launch_take(0, 0, 0, &kind, &arg) != token ||
            kind != LAUNCH_KIND_KILL || arg != 3, "receiver survived exit");
    return 0;
}
