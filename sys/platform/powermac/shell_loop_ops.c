#include "shell_loop.h"
#include "gfx_hal.h"
#include "display_provider.h"
#include "config.h"
#include "console.h"
#include "sysconfig.h"
#include "kprintf.h"

#include "gui_fallback.h"
#include "sys/kern/console/font_source_kcg.h"
#include "rh_observe.h"
#if PPC_FD_PROFILE
#include "ppc_trap.h"
#endif
extern void console_text_gdc_stop(void);
extern void console_text_gdc_start(void);

static int prepare(int gui, struct gui_fallback *notice)
{
    int why = 0;
    if (gui) {
        if (!kcg_file_ready()) why = 1;
        else if (gui_fallback_shlib(notice)) why = 2;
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
            *notice = (struct gui_fallback){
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

static void loading(const char *path, int gui, const struct gui_fallback *notice)
{
    (void)path;
    /* GUI の行は、文字の画面を止める前に prepare が出す。 */
    if (!gui) {
        if (notice->warning) {
            shell_print(notice->warning, ATTR_RED);
            shell_print("\n", ATTR_RED);
            if (notice->help) {
                shell_print(notice->help, ATTR_RED);
                shell_print("\n", ATTR_RED);
            }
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

static void result(const char *path, int rc, int gui, int streak)
{
    (void)gui;
    (void)streak;
    (void)path;
    /* 載らなかった時、停止の理由が直列にも出るようにする。 */
    if (rc < 0) boot_serial_mirror = 1;
}

const struct shell_loop_ops platform_shell_ops = {
    .prepare = prepare,
    .loading = loading,
    .result = result,
};
