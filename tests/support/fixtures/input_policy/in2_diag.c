#include <stdarg.h>
#include "os32api.h"
#include "../../../../userland/lib/rt/diag_wait.h"

KernelAPI *kapi;
extern int main(int, char **, KernelAPI *);
#define Z10 "0000000000"
#define Z60 Z10 Z10 Z10 Z10 Z10 Z10
static const char script[] =
    "v 3 65535 0\nv 0 0 65535\rc\tq\b\036日語\b本child.bin\n"
    "v 4 0 0\nv 1 -1 0\nv 0 65536 0\nv 0 0 4294967296\nv 0 0\n"
    "v 0 0 0 x\nc\nc two words\nxq\nabc\033"
    "v 0 " Z60 Z60 "0 1\n"   /* 127 */
    "v 0 " Z60 Z60 "00 1\nq";
static int pos, polls, caps_calls, states, invalid, children, vibrations, bad;
static int packet, capability, released, disconnected, child_rc, vib_rc, errors;
static int idle, yielded, overflow, wrong_dev;
static u32 now;
static int timeouts;
static int echo, redraw, erase, slots, usage;
static char screen[128];
static int column, display_error;
static int cursor_x(void) { return column; }
static void put(char ch, u8 attr)
{
    if (ch == '\b' && column) {
        screen[--column] = 0;
        ++erase;
    } else if (column < 127) {
        screen[column++] = ch;
        if (ch == 'q') ++echo;
    } else bad = 1;
}
static void print_key(const char *s, u8 attr)
{
    if ((u8)*s < 128) put(*s, attr);
    else {
        put('#', attr);
        put('#', attr);
    }
}
static u32 tick(void) { return now; }
static i32 yield_cpu(void) { now += 5; yielded = 1; return 0; }
static int key(void)
{
    if (pos >= sizeof(script) - 1) { ++pos; return 27; }
    bad |= polls != pos + idle + 1 || caps_calls != polls * 4 || states != polls * 4;
    if (pos == 6 && !idle) { /* Between digits of 65535. */
        idle = 1;
        yielded = 0;
        return -1;
    }
    if (pos == 6) bad |= !yielded;
    return (u8)script[pos++];
}
static int caps(u32 slot, IN2_PadCaps *c)
{
    bad |= slot != caps_calls++ % 4;
    if (polls || slot) return OS32_ERR_NOTFOUND;
    *c = (IN2_PadCaps){.name = "pad"};
    return 0;
}
static int state(u32 slot, IN2_PadState *s)
{
    bad |= slot != states++ % 4;
    if (polls || slot) return OS32_ERR_NOTFOUND;
    *s = (IN2_PadState){.packet = 23};
    return 0;
}
static int events(IN2_Event *e, u32 max)
{
    bad |= max != 16;
    if (++polls != 2) return -9;
    *e = (IN2_Event){.dev = 7, .type = IN2_EV_PADBTN, .time_ms = 42, .u.pad = {0, 8}};
    return 1;
}
static int child(const char *path)
{
    now += 7000;
    ++children;
    bad |= __builtin_strcmp(path, "日本child.bin") != 0;
    return 17;
}
static int vibrate(u32 slot, const IN2_Vibration *v)
{
    static const char rejected[] = "v 0 65536 0\n";
    if (pos >= sizeof(rejected) - 1 &&
        !__builtin_memcmp(script + pos - (sizeof(rejected) - 1), rejected, sizeof(rejected) - 1))
        overflow = 1;
    bad |= slot != (vibrations ? 0 : 3) || v->left != (vibrations ? 0 : 65535) ||
           v->right != (vibrations == 0 ? 0 : vibrations == 1 ? 65535 : 1);
    ++vibrations;
    return OS32_ERR_NOTFOUND;
}
static void output(u8 attr, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
#define ARG va_arg(args, int)
#define IS(s) (!__builtin_strcmp(fmt, s))
    if (IS("\n")) {
        if (erase && !children)
            display_error |= __builtin_strcmp(screen, "c ####child.bin") != 0;
        __builtin_memset(screen, 0, sizeof(screen));
        column = 0;
    }
    if (IS("%s") && !__builtin_strcmp(va_arg(args, char *), "v")) ++redraw;
    if (IS("Input timeout.\n")) ++timeouts;
    if (IS("Usage: %s%s [-t seconds]\n")) ++usage;
    if (IS("slot=%d caps=%d state=%d\n")) ++slots;
    if (IS("invalid command\n")) ++invalid;
    if (IS("v rc=%d\n") && ARG == OS32_ERR_NOTFOUND) ++vib_rc;
    if (IS("c rc=%d\n") && ARG == 17) ++child_rc;
    if (IS("packet=%u time=%u") && ARG == 23) ++packet;
    if (IS("%s vid=%04X pid=%04X type=%d subtype=%d flags=%04X\n")) ++capability;
    if (IS("slot=%d caps=%d state=%d\n") && ARG == 0 && ARG == OS32_ERR_NOTFOUND && ARG == OS32_ERR_NOTFOUND) ++disconnected;
    if (IS("in2_read=%d\n") && ARG == -9) ++errors;
    if (IS("dev=%d type=%d time=%u")) {
        wrong_dev |= ARG != 7;
        if (ARG == IN2_EV_PADBTN && ARG == 42) ++released;
    }
    if (IS(" PADBTN buttons=%04X changed=%04X") && ARG == 0 && ARG == 8) ++released;
    va_end(args);
}
/* One stimulus at tick 95. No keyboard input except in the key cases. */
static int stimulus, reads;
static int timed_key(void)
{
    if (now > 6000) return 27;
    ++reads;
    if (stimulus == 27) return 27;
    return now == 95 && stimulus == 30 ? 30 : -1;
}
static int timed_events(IN2_Event *e, u32 max)
{
    if (now != 95 || stimulus >= 10) return 0;
    *e = (IN2_Event){.type = stimulus};
    return 1;
}
static int timed_caps(u32 slot, IN2_PadCaps *c)
{
    if (slot || (stimulus == 11 && now < 95) || (stimulus == 12 && now >= 95))
        return OS32_ERR_NOTFOUND;
    *c = (IN2_PadCaps){.vid = stimulus == 13 && now >= 95};
    return 0;
}
static int timed_state(u32 slot, IN2_PadState *s)
{
    IN2_PadCaps c;
    if (timed_caps(slot, &c)) return OS32_ERR_NOTFOUND;
    *s = (IN2_PadState){.packet = stimulus == 10 && now >= 95};
    return 0;
}

int probe(void)
{
    static KernelAPI api = {.get_tick = tick, .sys_yield = yield_cpu, .kbd_trygetchar = key, .kprintf = output,
        .console_get_cursor_x = cursor_x, .shell_putchar = put, .shell_print_utf8 = print_key,
        .in2_pad_caps = caps, .in2_pad_state = state, .in2_read = events,
        .in2_pad_vibrate = vibrate, .exec_run = child};
    if (main(0, 0, &api) || pos != sizeof(script) - 1) return 1;
    if (overflow) return 10;
    if (wrong_dev) return 11;
    if (!idle || bad || invalid != 10 || children != 1 || vibrations != 3 || child_rc != 1 || vib_rc != 3) return 2;
    if (display_error || packet != 1 || capability != 1 || released != 2 || disconnected != 1 || errors ||
        echo != 2 || redraw != 1 || erase != 3 || slots != 5) return 3;
    api.kbd_trygetchar = timed_key;
    api.in2_read = timed_events;
    api.in2_pad_caps = timed_caps;
    api.in2_pad_state = timed_state;
    char *args[] = {"in2_test", "1", "extra"};
    now = 0;
    if (main(1, args, &api) || now != 6000 || reads != 1201) return 4;
    const int cases[] = {IN2_EV_MOVE, IN2_EV_BUTTON, IN2_EV_WHEEL, IN2_EV_PADBTN,
                         10, 11, 12, 30, 13, IN2_EV_LOST, IN2_EV_KEY};
    for (unsigned i = 0; i < sizeof(cases)/sizeof(*cases); ++i) {
        stimulus = cases[i];
        now = slots = reads = 0;
        int end = i < 8 ? 195 : 100;
        if (main(2, args, &api) || now != end || reads != end / 5 + 1 ||
            slots != 4 + (stimulus >= 10 && stimulus <= 13)) return 5;
    }
    char *options[] = {"gfxdiag", "legacy", "step", "-t", "2"};
    int argc = 5;
    if (diag_option(&api, &argc, options, 60, DIAG_MODES) != 2 || argc != 3 ||
        diag_option(&api, &argc, options, 60, DIAG_MODES) != 60 || argc != 3) return 12;
    argc = 4;
    if (diag_option(&api, &argc, options, 60, DIAG_MODES) >= 0) return 12;
    usage = 0;
    argc = 3;
    char *timed[] = {"in2_test", "-t", "1"};
    if (diag_option(&api, &argc, timed, 60, DIAG_POSITIONAL) != 1 || argc != 1) return 16;
    argc = 2;
    if (diag_option(&api, &argc, args, 60, DIAG_NONE) >= 0) return 17;
    usage = 0;
    now = timeouts = 0;
    stimulus = 30;
    api.kbd_trygetkey = timed_key;
    if (diag_wait(&api, 1, timed_key, 27) != -1 || now != 195 || timeouts != 1) return 13;
    if (diag_wait_key(&api, 1) != -1 || now != 295 || timeouts != 2) return 14;
    stimulus = 27;
    if (diag_wait_key(&api, 1) != 27 || now != 295 || timeouts != 2) return 15;
    reads = 0;
    if (!main(3, args, &api)) return 6;
    char *invalid_args[] = {"", "0", "-1", "+1", "1s", "42949673", "42949672961"};
    for (unsigned i = 0; i < sizeof(invalid_args)/sizeof(*invalid_args); ++i) {
        args[1] = invalid_args[i];
        if (!main(2, args, &api)) return 7;
    }
    args[1] = "42949672";
    return main(2, args, &api) || reads != 1 || usage != 8;
}
