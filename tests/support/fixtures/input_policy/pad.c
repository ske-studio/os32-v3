#include "av_contract.h"
#include "in2_int.h"
#include "kstring.h"

unsigned input_test_irq;
static int owner = 1, calls;
static u32 now = 100;
static IN2_Vibration output;
int res_owner_get(void) { return owner; }
int av_focus_owner(void) { return 1; }
u32 in2_time_ms(void) { return now; }

static void rumble(void *ctx, u16 l, u16 r)
{
    ++calls;
    *(IN2_Vibration *)ctx = (IN2_Vibration){l, r};
}

static int event(u16 buttons, u16 changed)
{
    IN2_Event e;
    return in2_read(&e, 1) == 1 && e.type == IN2_EV_PADBTN && e.dev == 7 &&
           e.time_ms == now && e.u.pad.buttons == buttons && e.u.pad.changed == changed;
}

#define CHECK_ID(id, expr) do { if (!(expr)) return (id); } while (0)
#define CHECK(expr) CHECK_ID(__LINE__, expr)

int probe(void)
{
    IN2_PadCaps caps = {.size = sizeof(caps), .vid = 123};
    IN2_PadState s, zero = {0};
    IN2_Gamepad g = {.buttons = 0x9000, .ly = -32768};
    IN2_Vibration v = {17, 29};
    IN2_Event e;
    CHECK(in2_pad_state(4, &s) == OS32_ERR_INVAL);
    CHECK(in2_pad_attach(7, &caps, rumble, &output) == 0);
    caps.vid = 456;
    for (int i = 1; i < 4; ++i)
        CHECK(in2_pad_attach(i, &caps, 0, 0) == i);
    CHECK(in2_pad_attach(5, &caps, 0, 0) < 0);
    CHECK(!in2_pad_caps(0, &caps) && caps.vid == 123);
    in2_pad_report_native(0, &g);
    CHECK(event(0x9000, 0x9000));
    ++now;
    in2_pad_report_native(0, &g);
    CHECK_ID(202, !in2_pad_state(0, &s) && s.packet == 1 && s.time_ms == 100);
    g.rt = 255;
    in2_pad_report_native(0, &g);
    CHECK(!in2_pad_state(0, &s) && s.packet == 2 && s.time_ms == now &&
          !memcmp(&s.pad, &g, sizeof(g)));
    CHECK(!in2_read(&e, 1));
    CHECK(!in2_pad_vibrate(1, &v) && !calls);
    CHECK(!in2_pad_vibrate(0, &v) && calls == 1 && output.left == 17 && output.right == 29);
    owner = 2;
    CHECK(in2_pad_vibrate(1, &v) == OS32_ERR_BUSY && calls == 1);
    CHECK_ID(201, in2_pad_vibrate(0, &v) == OS32_ERR_BUSY && calls == 1);
    CHECK(!in2_pad_state(0, &s) && !memcmp(&s, &zero, sizeof(s)));
    owner = 1;
    g.buttons = 0x8000;
    in2_pad_report_native(0, &g);
    CHECK_ID(203, event(0x8000, 0x1000));
    ++now;
    in2_pad_detach(0);
    CHECK_ID(204, event(0, 0x8000) && !in2_read(&e, 1) && calls == 1);
    CHECK(in2_pad_state(0, &s) == OS32_ERR_NOTFOUND);
    CHECK(in2_pad_caps(0, &caps) == OS32_ERR_NOTFOUND);
    CHECK(in2_pad_vibrate(0, &v) == OS32_ERR_NOTFOUND && calls == 1);
    CHECK(in2_pad_attach(7, &caps, 0, 0) == 0);
    CHECK(!in2_pad_state(0, &s) && !memcmp(&s, &zero, sizeof(s)));
    CHECK(!in2_pad_vibrate(0, &v) && calls == 1);
    /* Leave a hole and a non-rumbling pad between two pending requests. */
    IN2_Vibration last = v;
    in2_pad_detach(0);
    in2_pad_detach(2);
    in2_pad_detach(3);
    CHECK(in2_pad_attach(7, &caps, rumble, &output) == 0);
    CHECK(in2_pad_attach(2, &caps, 0, 0) == 2);
    CHECK(in2_pad_attach(3, &caps, rumble, &last) == 3);
    in2_pad_detach(2);
    CHECK(!in2_pad_vibrate(0, &v) && !in2_pad_vibrate(3, &v));
    owner = 2;
    in2_pad_stop_all();
    CHECK_ID(205, calls == 5 && !output.left && !output.right && !last.left && !last.right);
    in2_pad_stop_all();
    CHECK_ID(206, calls == 7 && !output.left && !output.right && !last.left && !last.right);
    return input_test_irq;
}
