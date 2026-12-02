#include "v86_module.h"
#include "tss.h"
#include "kstring.h"
#include "check.h"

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
    v86_io_reset_policy();
    for (unsigned i = 0; i < sizeof ports / sizeof ports[0]; ++i)
        check(!tss_iomap_is_allowed(ports[i]), "host policy");
    passed();
}
