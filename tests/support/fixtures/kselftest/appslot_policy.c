#include "appslot.h"
#include "fd_redirect.h"
#include "../fm_control/check.h"

void fd_redirect_clear_state(FdRedirectState *state) { (void)state; }

int main(void)
{
    /* Use the original STOP table against the production slot implementation. */
    appslot_at(APP_ID_SHELL)->state = APP_STATE_RUNNING;
    u32 bad = appslot_abort_admit_selftest();
    check(!(bad & 1), "stop:CUI");
    check(!(bad & 2), "stop:WM chooses target");
    check(!(bad & 4), "stop:runaway");
    check(!(bad & 8), "stop:shell excluded");
    check(!(bad & 16), "stop:OP_WAIT");

    struct addrspace requester = {0}, target = {.pd_phys = 0x1000};
    int id = APP_ID_MIN;
    AppSlot *slot = appslot_at(id);
    appslot_at(APP_ID_SHELL)->as = &requester;
    slot->as = &target;
    slot->state = APP_STATE_PARKED;
    slot->gui = slot->cpl3 = 1;
    appslot_trim_request_as(&requester);
    check(slot->trim_pending, "trim:mark parked GUI");
    u32 marked = slot->trim_epoch;
    appslot_trim_request_as(&requester);
    check(slot->trim_epoch == marked && appslot_trim_mark_count == 1, "trim:pending coalesces");
    check(!appslot_trim_done(id, marked + 1) && appslot_trim_done(id, marked) &&
          !appslot_trim_done(id, marked), "trim:done and stale");
    for (int s = APP_STATE_FREE; s <= APP_STATE_FAULT_PENDING; s++) {
        slot->state = s;
        slot->gui = s < APP_STATE_PARKED || s > APP_STATE_WAIT_POLL;
        appslot_trim_request_as(&requester);
        check(!slot->trim_pending, "trim:excluded state or CUI");
    }
    slot->state = APP_STATE_PARKED;
    slot->gui = 1;
    appslot_trim_request_as(&target);
    check(!slot->trim_pending, "trim:exclude requester");
    appslot_trim_request_as(&requester);
    check(slot->trim_pending, "trim:mark before reclaim");
    appslot_reclaim(id);
    check(!slot->trim_pending && !slot->trim_epoch, "trim:reclaim");
    return 0;
}
