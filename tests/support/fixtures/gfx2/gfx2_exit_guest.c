/* Launch from gshell's Run dialog. Wait at the visible child screen so that
 * both the transition and return to the previous desktop can be observed. */
#include "os32_kapi_shared.h"

OS32_KAPI_LAYOUT_STAMP();

__attribute__((section(".text.startup"))) void _start(int, char **, KernelAPI *api)
{
    u32 adapter, generation, sid;
    int rc = api->gfx2_display_enter(1, &adapter, &generation);
    if (rc) {
        api->kprintf(0x0c, "gxexit enter rc=%d\n", rc);
        api->sys_exit(1);
        return;
    }
    GFX2_HeadInfo head;
    const u32 red = 0xff0000;
    rc = api->gfx2_screen_surface(adapter, 0, GFX2_ROLE_DRAW, &sid);
    if (!rc) rc = api->gfx2_head_info(adapter, 0, &head);
    if (!rc) rc = api->gfx2_palette(adapter, 0, 1, &red);
    if (!rc) rc = api->gfx2_present_draw(adapter, 0, 0, 0, head.w, head.h);
    if (rc) {
        api->kprintf(0x0c, "gxexit display rc=%d\n", rc);
        api->sys_exit(1);
        return;
    }
    api->serial_putchar('G');
    int action = api->kbd_getchar();
    if (action == 'f') __builtin_trap();
    if (action == 'c') rc = api->gfx2_display_leave(adapter);
    api->sys_exit(rc);
}
