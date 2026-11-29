#include "v86_fm_timer.h"
#include "check.h"

static struct v86_fm_timer t = {.enable = 31};
static unsigned long long now = 0xfffffffeULL;

static int write_reg(u8 reg, u8 value)
{
    v86_fm_out(&t, 0x188, reg, now, (u32)now);
    return v86_fm_out(&t, 0x18a, value, now, (u32)now);
}

static void status(unsigned us, unsigned flags)
{
    now += us;
    v86_fm_step(&t, now);
    check(v86_fm_in(&t, 0x188) == flags && v86_fm_in(&t, 0x18c) == flags,
          "expiry boundary");
}

void _start(void)
{
    write_reg(0x24, 255);
    write_reg(0x25, 3);
    write_reg(0x26, 255);
    while (t.events.count < SND2_FMQ_LEN) write_reg(0x21, 0);
    check(write_reg(0x27, 0x8f) == -1 && !t.mode && !t.due[0] && !t.due[1], "full retry");
    check(!v86_fm_overloaded(&t, now + 34829), "transient overload");
    check(write_reg(0x27, 0x8f) == -1 && v86_fm_overloaded(&t, now + 34830),
          "sustained overload");
    SND2_FmEv ev;
    while (snd2_fmq_drain(&t.events, &ev, 1)) {}
    now += 1;
    write_reg(0x27, 0x8f);
    check(!v86_fm_overloaded(&t, now + 34830), "retired retry");
    status(18, 0);
    status(1, 1);
    check(t.events.count == 1, "CSM");
    write_reg(0x27, 0x9f);
    status(17, 0);
    ++now;
    v86_fm_step(&t, now);
    check(t.flags == 1, "phase");
    status(251, 1);
    status(1, 3);
    check(v86_fm_sources(&t) == 3, "default enables");
    write_reg(0x27, 0x9f);
    status(17, 2);
    status(1, 3);
    status(100, 3);
    write_reg(0x27, 0x9f);
    status(7, 2);
    status(1, 3);
    write_reg(0x29, 2);
    check(v86_fm_sources(&t) == 2 && t.flags == 3, "IRQ enable");
    write_reg(0x27, 0x10);
    status(1000, 2);
    write_reg(0x27, 0x20);
    write_reg(0x24, 0);
    write_reg(0x25, 0);
    write_reg(0x26, 0);
    write_reg(0x27, 15);
    status(18461, 0);
    write_reg(0x24, 255);
    write_reg(0x25, 3);
    status(1, 1);
    write_reg(0x27, 31);
    status(17, 0);
    status(1, 1);
    status(55366, 1);
    status(1, 3);
    /* NA=920 gives exactly 1875 us. */
    write_reg(0x27, 0x30);
    write_reg(0x24, 230);
    write_reg(0x25, 0);
    write_reg(0x27, 5);
    status(1874, 0);
    status(1, 1);
    write_reg(7, 0xbf);
    check(v86_fm_in(&t, 0x18a) == 0xbf, "SSG mixer");
    write_reg(14, 0);
    check(v86_fm_in(&t, 0x18a) == 255, "port A");
    write_reg(15, 0xcf);
    check(v86_fm_in(&t, 0x18a) == 0xcf, "port B");
    write_reg(7, 0x3f);
    v86_fm_out(&t, 0x188, 15, now, (u32)now);
    check(v86_fm_in(&t, 0x18a) == 0xcf, "input port B");
    write_reg(0xff, 0);
    v86_fm_out(&t, 0x18c, 8, now, (u32)now);
    check(v86_fm_in(&t, 0x18a) == 1 && v86_fm_in(&t, 0x18e) == 255, "bank data");
    write_reg(0x29, 0);
    check(v86_fm_in(&t, 0x18a) == 0x29 && v86_fm_in(&t, 0x18f) == 255, "index echo");
    static struct v86_fm_timer reset;
    v86_fm_out(&reset, 0x188, 15, now, (u32)now);
    check(!v86_fm_in(&reset, 0x18a), "reset port B");
    passed();
}
