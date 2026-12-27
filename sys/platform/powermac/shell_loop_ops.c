#include "shell_loop_ops.h"
#include "gfx_hal.h"
#include "display_provider.h"
#include "console.h"
#include "exec.h"
#include "sys/kern/idle_work.h"
#include "kprintf.h"

#include "config.h"
#include "gui_fallback.h"
#include "sys/kern/init/sysconfig.h"
#include "display_provider.h"
#include "sys/kern/console/font_source_kcg.h"
#include "rh_observe.h"
#if PPC_FD_PROFILE
#include "ppc_trap.h"
#endif
extern void console_text_gdc_stop(void);
extern void console_text_gdc_start(void);

static struct gui_fallback pending;

static int gui_default(void)
{
#ifdef OS32_C_GUI
    return 1;
#else
    return sysconfig_get_int(SYS_SYSTEM_CFG, "GUI", 0) == 1;
#endif
}

static int prepare(int gui)
{
    int why = 0;
    if (gui) {
        if (!kcg_file_ready()) why = 1;
        else if (gui_fallback_shlib(&pending)) why = 2;
        else if (!pm_rh_full_colors()->clut) why = 3;
        else {
            gfx_prepare_backend();
            if (display_provider_fallback()->probe() && g_backend == display_provider_fallback()) {
                gfx_client_to_gshell();
                shell_print("Loading gshell...\n", ATTR_WHITE);
                console_text_gdc_stop();
            } else {
                why = 3;
            }
        }
        if (why == 3) {
            pending = (struct gui_fallback){
                .warning = "GUI: display mode not supported -> CUI shell",
            };
            why = 2;
        }
    }
    /* 拒否後は prepare(0) を経ずに CUI に入る。 */
    if (!gui || why)
        console_text_gdc_start();
    return why;
}

static void loading(const char *path, int gui)
{
    (void)path;
    /* GUI の行は、文字の画面を止める前に prepare が出す。 */
    if (!gui) {
        if (pending.warning) {
            shell_print(pending.warning, ATTR_RED);
            shell_print("\n", ATTR_RED);
            if (pending.help) {
                shell_print(pending.help, ATTR_RED);
                shell_print("\n", ATTR_RED);
            }
            pending = (struct gui_fallback){0};
        }
#if PPC_FD_PROFILE
        /* The CD has no log to read back: this line is for the photo of a real machine. */
        char count[12];
        kutoa_dec(ppc_pci_machine_checks(), count, sizeof(count));
        shell_print("[pci] empty slots by machine check: ", ATTR_WHITE);
        shell_print(count, ATTR_WHITE);
        shell_print("\n", ATTR_WHITE);
#endif
        shell_print("Loading shell...\n", ATTR_WHITE);
    }
    if (sysconfig_get_int(SYS_SYSTEM_CFG, "BOOTSERIAL", 0) != 1) boot_serial_mirror = 0;
}

static void delay_clear(void)
{
    idle_wait_step();
    console_session_clear();
}

static void result(const char *path, int rc, int gui, int streak)
{
    if (gui && devres_current() && devres_current() == display_provider_key(g_backend))
        (void)shutdown_display(gfx_is_started());
    (void)streak;
    rshell_active = 0;
    (void)path;
    (void)rc;
}

static void failure(int gui, int rc, int streak)
{
    (void)streak;
    if (gui) {
        gui_fallback_exec(rc, exec_layout_rejected(), &pending);
        return;
    }
    shell_print("Cannot load /sys/shell.bin\n", ATTR_RED);
    for (;;) idle_wait_step();
}

const struct shell_loop_ops pm_shell_loop_ops = {
    .gui_default = gui_default,
    .run = exec_run_shell,
    .prepare = prepare,
    .loading = loading,
    .result = result,
    .failure = failure,
    .delay_clear = delay_clear,
};
