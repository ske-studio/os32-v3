#include "exec.h"
#include "gui.h"
#include "redir_access.h"
#include "shell_service.h"
#include "ime_control.h"
#include "../fm_control/check.h"

extern volatile int ring3_in_syscall;
volatile u32 ring3_wm_shell_gen;
void shell_service_wm_mark(void) {}
int caller_access_get_user(struct caller_access *out) { (void)out; return 0; }
int check_caller_write_range(const struct caller_access *c, void *dst, u32 len)
{
    __builtin_trap(); /* No saved caller at boot. */
}
static int owner;
static void *render;
int res_owner_get(void) { return owner; }
void ime_set_render(void *table) { render = table; }

int main(void)
{
    u32 local = 0;
    ring3_in_syscall = 1;
    ring3_wm_enter();
    ring3_wm_leave();
    u32 count = ring3_wm_depth_underflow;
    ring3_wm_leave();
    check(ring3_wm_depth == 0, "wm:extra leave depth");
    check(ring3_wm_depth_underflow == count + 1, "wm:extra leave count");
    ring3_wm_depth = -1;
    check(!ring3_user_range_writable((u32)&local, sizeof(local)), "wm:negative depth guards");
    ring3_wm_depth = 0;

    owner = 2;
    gui_ime_set_render(&local);
    check(gui_ime_render_rejected == 1 && !render, "ime:app refused");
    ring3_in_syscall = 0;
    gui_ime_set_render(&local);
    check(gui_ime_render_rejected == 2 && !render, "ime:non-shell refused");
    owner = GUI_SHELL_OWNER;
    ring3_in_syscall = 1;
    gui_ime_set_render(&local);
    check(gui_ime_render_rejected == 3 && !render, "ime:shell syscall refused");
    ring3_in_syscall = 0;
    gui_ime_set_render(&local);
    check(gui_ime_render_rejected == 3 && render == &local, "ime:resident accepted");

    count = gui_ime_render_rejected;
    owner = 2;
    ring3_in_syscall = 1;
    gui_ime_set_render(NULL);
    check(gui_ime_render_rejected == count + 1 && render == &local,
          "ime:app reset refused");
    owner = GUI_SHELL_OWNER;
    ring3_in_syscall = 0;
    gui_ime_set_render(NULL);
    check(gui_ime_render_rejected == count + 1 && !render, "ime:resident reset accepted");
    return 0;
}
