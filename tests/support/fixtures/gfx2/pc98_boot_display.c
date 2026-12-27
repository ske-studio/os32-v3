/* DEVICE_RESERVATION_DESIGN E1. Exercise boot and the shell callbacks. */
#include "gfx_config.h"
#include "gfx_hal.h"
#include "tests/support/fixtures/fm_control/check.h"
enum { TATTR_GRAY, TATTR_RED, TVRAM_COLS=80 };
static const char *gshell_warning, *gshell_warning_help;
static int observe_first_display, prepared, transferred, hidden, canceled;
static struct { struct { void (*crt_diag_bootlog)(void); } ops; } kdebug;
static void services_boot(void) {}
static void double_fault_test(void) {}
static void boot_splash(void) {}
static void boot_root_check(void) {}
static void boot_usr_mount(void) {}
static void shlib_init(void) {}
static void wall_time_rebase_rtc(void) {}
static void idle_work_run(void) {}
static void usb_shell_flush_boot_log(void) {}
static void bootlog_save(void) {}
static void trident_module_load(void) {}
static void cirrus_module_load(void) {}
static void geforce_module_load(void) {}
static void clear_shell_warning(const char *s) {}
static void boot_diag_exec(const char *s, int rc, int gui, int streak) {}
static void geforce_heat_notice(void) {}
static int con_dual_cfg(void) { return 0; }
static void console_text_gdc_start(void) {}
static void tvram_print(int x,int y,const char *s,int attr) {}
static void tvram_putchar_at(int x,int y,int c,int attr) {}
static void console_set_cursor(int x,int y) {}
static void shell_print(const char *s,int attr) {}
int gfx_get_backend_pref(void) { return GFX_PREF_PEGC; }
GfxBackend *g_backend;
void gfx_prepare_backend(void) { prepared++; }
void gfx_client_to_gshell(void)
{
    check(prepared == transferred+1, "GUI preparation");
    transferred++;
}
static void console_text_gdc_stop(void)
{
    check(transferred == hidden+1, "GUI transfer before hide");
    hidden++;
}
u32 devres_current(void) { return prepared != canceled; }
u32 display_provider_key(const GfxBackend *be) { return 1; }
int gfx_is_started(void) { return 0; }
int shutdown_display(bool started) { if (!started) canceled++; return 0; }
#include "boot_callbacks.inc"

void _start(void)
{
    platform_boot_services();
    pc98_shell_loading("shell", 0);
    check(!prepared, "cold CUI prepared");
    for (int i=1; i<=2; ++i) {
        pc98_shell_loading("gshell", 1);
        check(hidden == i, "GUI before AS");
        pc98_shell_result("gshell", -1, 1, i);
        check(canceled == i && !devres_current(), "GUI cancel");
    }
    passed();
}
