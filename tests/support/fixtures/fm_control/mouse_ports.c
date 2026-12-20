#include "v86.h"
#include "v86_mem.h"
#include "v86_sound.h"
#include "module.h"
#include "v86_module.h"
#include "tss.h"
#include "kstring.h"
#include "check.h"
#include "v86_io.h"

static unsigned writes, last_port, last_value, reads;
unsigned int inp(unsigned int port) { reads++; last_port = port; return 0x5a; }
void outp(unsigned int port, unsigned int value) { writes++; last_port = port; last_value = value; }
struct v86_session_state v86_session;
struct kdebug kdebug;
struct boot_fm *v86_sound_current(void) { return 0; }
int v86_sound_io(struct boot_fm *fm, u16 port, int writing, u8 data, u32 *out) { __builtin_trap(); }
int v86_bios_is_hle(u32 vector) { return 0; }
void v86_bios_dispatch(u32 *frame, u32 vector) {}
int v86_gp_handler(u32 *frame);
int v86_kbd_is_port(u16 port) { return 0; }
u32 v86_kbd_in(u16 port) { return 0; }
void v86_kbd_out(u16 port, u32 value) {}
int v86_kbd_pending(void) { return 0; }

static int capture(void) { return 1; }
static int observed(u16 port) { return 0; }
static int out_width;
static void note_out(u16 port, int size, u32 value) { out_width = size; }
static const struct kdebug_ops debug = {.gcap_note_out = note_out, .gcap_active = capture, .gcap_port_passed = observed};
const struct kdebug_ops *v86_debug_ops(void) { return &debug; }
void v86_kbd_reset(void) {}
void fm_all_off(void) {}
void ssg_v86_all_off(void) {}
volatile u32 tick_count;
void display_restore_98(void) {}
void *kmemset(void *dst, int c, u32 n)
{
    u8 *p = dst;
    while (n--) *p++ = (u8)c;
    return dst;
}

__attribute__((section(".guest_code"), aligned(16)))
static const u8 code[32] = {0xef, 0xed, 0x66, 0xef, 0x66, 0xed};

enum { INTERVAL_PORT = 0xbfdb };

static void check_io(u16 port)
{
    u32 frame[V86F_SS + 1] = {0};
    frame[V86F_CS] = (u32)code >> 4;
    frame[V86F_EDX] = port;
    frame[V86F_EAX] = 0x1234ab80;
    reads = writes = 0;
    check(!v86_gp_handler(frame) && frame[V86F_EIP] == 1 && out_width == 2, "word mouse decode");
    if (port != INTERVAL_PORT)
        check(writes == 1 && last_port == port && last_value == 0x80, "word mouse output");
    writes = 0;
    check(!v86_gp_handler(frame) && frame[V86F_EIP] == 2 && reads == 1 &&
          last_port == port && frame[V86F_EAX] == 0x1234ff5a, "word mouse input");
    check(!v86_gp_handler(frame) && frame[V86F_EIP] == 4 && writes == 1 &&
          last_port == port && last_value == 0x5a && out_width == 4, "dword mouse output");
    check(!v86_gp_handler(frame) && frame[V86F_EIP] == 6 && reads == 2 &&
          last_port == port && frame[V86F_EAX] == 0xffffff5a, "dword mouse input");
}

void probe_interval(void)
{
    v86_io_out(INTERVAL_PORT, 2, 0xab80);
    check(writes == 1 && last_port == INTERVAL_PORT && last_value == 0x80, "interval port word output");
    passed();
}

void _start(void)
{
    const u16 ports[] = {0x7fd9, 0x7fdb, 0x7fdd, 0x7fdf, INTERVAL_PORT};
    tss_iomap_select(1);
    v86_io_apply_policy();
    for (unsigned i = 0; i < sizeof ports / sizeof ports[0]; ++i) {
        check(tss_iomap_is_allowed(ports[i]), "guest mouse port");
        check(!tss_iomap_is_allowed(ports[i] - 1) && !tss_iomap_is_allowed(ports[i] + 1), "neighbor port");
        check_io(ports[i]);
    }
    v86_io_reset_policy();
    for (unsigned i = 0; i < sizeof ports / sizeof ports[0]; ++i)
        check(!tss_iomap_is_allowed(ports[i]), "host policy");
    passed();
}
