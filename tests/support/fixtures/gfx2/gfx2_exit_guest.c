/* Launch from gshell's Run dialog. Wait at the visible child screen so that
 * both the transition and return to the previous desktop can be observed. */
#include "os32_kapi_shared.h"

OS32_KAPI_LAYOUT_STAMP();

__attribute__((section(".text.startup"))) void _start(int, char **, KernelAPI *api)
{
    u32 adapter, generation;
    int rc = api->gfx2_display_enter(1, &adapter, &generation);
    if (rc) {
        api->kprintf(0x0c, "gxexit enter rc=%d\n", rc);
        api->sys_exit(1);
        return;
    }
    api->gfx_set_palette(0, 15, 0, 0);
    api->gfx_present();
    api->serial_putchar('G');
    int action = api->kbd_getchar();
    if (action == 'f') __builtin_trap();
    if (action == 'c') rc = api->gfx2_display_leave(adapter);
    api->sys_exit(rc);
}
