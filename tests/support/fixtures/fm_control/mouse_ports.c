#include "v86_module.h"
#include "tss.h"
#include "kstring.h"
#include "check.h"
#include "v86_io.h"

static unsigned writes, last_port, last_value, reads;
unsigned int inp(unsigned int port) { reads++; last_port = port; return 0x5a; }
void outp(unsigned int port, unsigned int value) { writes++; last_port = port; last_value = value; }
u32 v86_last_gp_cs(void) { return 0; }
u32 v86_last_gp_ip(void) { return 0; }
int v86_pic_is_port(u16 port) { return 0; }
u32 v86_pic_in(u16 port) { return 0; }
void v86_pic_out(u16 port, u32 value) {}
void v86_pic_keyboard_read(int remaining) {}
int v86_kbd_is_port(u16 port) { return 0; }
u32 v86_kbd_in(u16 port) { return 0; }
void v86_kbd_out(u16 port, u32 value) {}
int v86_kbd_pending(void) { return 0; }

static int capture(void) { return 1; }
static int observed(u16 port) { return 0; }
static const struct kdebug_ops debug = {.gcap_active = capture, .gcap_port_passed = observed};
const struct kdebug_ops *v86_debug_ops(void) { return &debug; }
void v86_pic_reset(void) {}
void v86_kbd_reset(void) {}
void fm_all_off(void) {}
void ssg_all_off(void) {}
void v86_cui_display_restore(void) {}
void *kmemset(void *dst, int c, u32 n)
{
    u8 *p = dst;
    while (n--) *p++ = (u8)c;
    return dst;
}

void _start(void)
{
    const u16 ports[] = {0x7fd9, 0x7fdb, 0x7fdd, 0x7fdf, 0xbfdb};
    tss_iomap_select(1);
    v86_io_apply_policy();
    for (unsigned i = 0; i < sizeof ports / sizeof ports[0]; ++i) {
        check(tss_iomap_is_allowed(ports[i]), "guest mouse port");
        check(!tss_iomap_is_allowed(ports[i] - 1) && !tss_iomap_is_allowed(ports[i] + 1), "neighbor port");
    }
    v86_io_out(0x7fdd, 2, 0x0080);
    check(writes == 1 && last_port == 0x7fdd && last_value == 0x80, "word mouse output");
    check(v86_io_in(0x7fdd, 2) == 0xff5a && reads == 1 && last_port == 0x7fdd, "word mouse input");
    v86_io_reset_policy();
    for (unsigned i = 0; i < sizeof ports / sizeof ports[0]; ++i)
        check(!tss_iomap_is_allowed(ports[i]), "host policy");
    passed();
}
