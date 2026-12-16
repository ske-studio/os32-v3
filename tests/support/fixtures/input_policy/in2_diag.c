#include <stdarg.h>
#include "os32api.h"

extern int main(int, char **, KernelAPI *);
#define Z10 "0000000000"
#define Z60 Z10 Z10 Z10 Z10 Z10 Z10
static const char script[] =
    "v 3 65535 0\nv 0 0 65535\rc child.bin\n"
    "v 4 0 0\nv 1 -1 0\nv 0 65536 0\nv 0 0 4294967296\nv 0 0\n"
    "v 0 0 0 x\nc\nc two words\nq x\n"
    "v 0 " Z60 Z60 "0 1\n"   /* 127 */
    "v 0 " Z60 Z60 "00 1\nq\n";
static int pos, polls, caps_calls, states, invalid, children, vibrations, bad;
static int packet, capability, released, disconnected, child_rc, vib_rc, errors;
static int idle, yielded, overflow, wrong_dev;
static u32 tick(void) { static u32 t; return t++; }
static i32 yield_cpu(void) { yielded = 1; return 0; }
static int key(void)
{
    if (!script[pos]) __builtin_trap();
    bad |= polls != pos + idle + 1 || caps_calls != polls * 4 || states != polls * 4;
    if (pos == 6 && !idle) { /* Between digits of 65535. */
        idle = 1;
        yielded = 0;
        return -1;
    }
    if (pos == 6) bad |= !yielded;
    return script[pos++];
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
    ++children;
    bad |= __builtin_strcmp(path, "child.bin") != 0;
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
int probe(void)
{
    static KernelAPI api = {.get_tick = tick, .sys_yield = yield_cpu, .kbd_trygetchar = key, .kprintf = output,
        .in2_pad_caps = caps, .in2_pad_state = state, .in2_read = events,
        .in2_pad_vibrate = vibrate, .exec_run = child};
    if (main(0, 0, &api) || pos != sizeof(script) - 1) return 1;
    if (overflow) return 10;
    if (wrong_dev) return 11;
    if (!idle || bad || invalid != 10 || children != 1 || vibrations != 3 || child_rc != 1 || vib_rc != 3) return 2;
    return packet != 1 || capability != 1 || released != 2 || disconnected != polls - 1 || errors != polls - 1;
}
