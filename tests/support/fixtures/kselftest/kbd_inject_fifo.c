#include "appslot.h"
#include "con_sink.h"
#include "kbd_inject.h"
#include "kselftest_probe.h"
#include "launch.h"
#include "../fm_control/check.h"

/* The shell is reading, with no application or launch children. */
volatile int ring3_wm_depth;
int appslot_cur(void) { return APP_ID_SHELL; }
AppSlot *appslot_get(int id) { (void)id; return 0; }
i32 launch_child(i32 id) { (void)id; return 0; }
int con_sink_reader_get(void) { return CON_SINK_NO_READER; }

int main(void)
{
    static const u8 utf8[] = {0xe3, 0x81, 0x82};
    u8 b = 0;
    check(kdi_selftest_inj_push(utf8, 3, APP_ID_SHELL) == 3 &&
          kbd_inject_pending() == 3, "kbd:fifo length");
    for (unsigned i = 0; i < sizeof(utf8); i++)
        check(kbd_inject_take(&b) && b == utf8[i], "kbd:utf8 order");
    b = 0x5a;
    check(!kbd_inject_pending() && !kbd_inject_take(&b) && b == 0x5a, "kbd:empty take");

    for (unsigned i = 0; i < KBD_INJECT_RING_SIZE; i++) {
        b = (u8)i;
        check(kdi_selftest_inj_push(&b, 1, APP_ID_SHELL) == 1, "kbd:fill");
    }
    b = 'Z';
    check(!kdi_selftest_inj_push(&b, 1, APP_ID_SHELL) &&
          kbd_inject_pending() == KBD_INJECT_RING_SIZE &&
          kbd_inject_take(&b) && b == 0, "kbd:drop newest");
    kbd_inject_discard();
    check(!kbd_inject_pending() && kdi_selftest_inj_push((const u8 *)"xy", 2, APP_ID_SHELL) == 2 &&
          kbd_inject_take(&b) && b == 'x' && kbd_inject_take(&b) && b == 'y', "kbd:discard");

    b = 0x5a;
    check(!kbd_inject_peek(&b) && b == 0x5a, "kbd:empty peek");
    check(kdi_selftest_inj_push((const u8 *)"pq", 2, APP_ID_SHELL) == 2, "kbd:push pq");
    for (int i = 0; i < 2; i++) {
        b = 0;
        check(kbd_inject_peek(&b) && b == 'p' && kbd_inject_pending() == 2, "kbd:peek retains p");
    }
    check(kbd_inject_take(&b) && b == 'p' && kbd_inject_peek(&b) && b == 'q', "kbd:peek after take");
    return 0;
}
