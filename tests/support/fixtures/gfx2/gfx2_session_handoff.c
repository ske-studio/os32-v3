#include "appslot.h"
#include "os32_kapi_shared.h"
#include "tests/support/fixtures/fm_control/check.h"

unsigned input_test_irq;
int res_owner_get(void) { return APP_ID_MIN; }

void _start(void)
{
    AppSlot *child = appslot_at(APP_ID_MIN);
    child->state = APP_STATE_RUNNING;
    child->cpl3 = child->gui = 1;
    child->parent = APP_ID_SHELL;
    child->hdr_flags = OS32X_FLAG_GFX;
    child->exec_gen = 5;
    check(appslot_gfx_claim(1) == OS32_ERR_BUSY, "unarmed declared child claimed the screen");
    check(appslot_gfx_owner() == APP_ID_SHELL, "parent lost ownership");
    check(!appslot_gfx_arm(1), "parent could not arm");
    check(appslot_gfx_arm(1) == OS32_ERR_BUSY, "duplicate arm");
    appslot_gfx_commit(APP_ID_MIN);
    ++child->exec_gen;
    check(appslot_gfx_claim(1) == OS32_ERR_BUSY, "stale child generation");
    --child->exec_gen;
    check(!appslot_gfx_claim(1), "committed child refused");
    check(appslot_gfx_claim(1) == OS32_ERR_BUSY, "duplicate acquisition");
    passed();
}
