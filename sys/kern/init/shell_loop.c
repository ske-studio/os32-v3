#include "boot_usr.h"
#include "shell_loop.h"
#include "config.h"
#include "exec.h"
#include "gui.h"
#include "kstring.h"
#include "console.h"
#include "gfx_hal.h"
#include "gfx.h"
#include "gui_fallback.h"
#include "idle_work.h"
#include "kernel_start.h"
#include "kernel_tick.h"
#include "sysconfig.h"
#include "text_screen.h"

extern void console_text_gdc_start(void);

#define GUI_FAULT_STREAK_MAX 3

static void shell_display_release(int gui)
{
    if (gui && devres_current() && devres_current() == display_provider_key(g_backend))
        (void)shutdown_display(gfx_is_started());
}

static void shell_stop(void) __attribute__((noreturn));
static void shell_stop(void)
{
    int rejected = exec_layout_rejected();
    if (rejected & EXEC_REJECT_MIN_API) boot_stop("shell.bin requires a newer kernel");
    if (rejected)
        boot_stop("shell.bin: ABI or layout mismatch; rebuild required\n"
                  "  rebuild /sys (make clean && make all) and deploy it");
    boot_stop("shell.bin load failed");
}

void shell_loop_run(const struct shell_loop_ops *ops)
{
    const char *cur_shell = sysconfig_get_int(SYS_SYSTEM_CFG, "GUI", 0) == 1
                             ? SYS_GSHELL_BIN : SYS_SHELL_BIN;
    struct gui_fallback notice = {0};
    char consumed[OS32_MAX_PATH];
    int gui_fault_streak = 0;

    for (;;) {
        if (gui_take_next_shell(consumed, sizeof(consumed))) {
            cur_shell = consumed;
            gui_fault_streak = 0;   /* 別シェルへ切替 */
        }

        int is_gui = kstrcmp(cur_shell, SYS_GSHELL_BIN) == 0;
        if (is_gui && boot_usr_missing()) {
            cur_shell = SYS_SHELL_BIN;
            is_gui = 0;
        }
        int reason = ops->prepare(is_gui, &notice);
        if (reason) {
            cur_shell = SYS_SHELL_BIN;
            is_gui = 0;
        }
        ops->loading(cur_shell, is_gui, &notice);
        notice = (struct gui_fallback){0};
        int rc = exec_run_shell(reason == 1 ? SYS_SHELL_BIN " --kcg-unavailable" : cur_shell, !is_gui);
        rshell_active = 0;
        shell_display_release(is_gui);
        ops->result(cur_shell, rc, is_gui, gui_fault_streak);

        if (rc < 0 && rc != EXEC_ERR_FAULT) {
            if (!is_gui) shell_stop();
            console_text_gdc_start();
            tvram_clear();
            gui_fallback_exec(rc, exec_layout_rejected(), &notice);
            cur_shell = SYS_SHELL_BIN;
            gui_fault_streak = 0;
            continue;
        } else if (is_gui) {
            if (rc == EXEC_ERR_FAULT) {
                gui_fault_streak++;
                if (gui_fault_streak >= GUI_FAULT_STREAK_MAX) {
                    gui_fallback_exec(rc, exec_layout_rejected(), &notice);
                    cur_shell = SYS_SHELL_BIN;
                    gui_fault_streak = 0;
                }
            } else {
                gui_fault_streak = 0;   /* 正常終了 */
            }
        }
        u32 start = tick_count;
        while ((i32)(tick_count - start) < SHELL_RELOAD_DELAY) idle_wait_step();
        console_session_clear();
    }
}
