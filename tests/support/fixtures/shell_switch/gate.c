#include "../fail.h"
#include "config.h"
#include "gui.h"
#include "kstring.h"
#include "shell_loop.h"
#include <setjmp.h>

static int missing, checks;
int boot_usr_missing(void) { checks++; return missing; }

static int owner = GUI_SHELL_OWNER;
static int fallback, runs, gui_prepares;
static jmp_buf done;
static const char second[] = "/bin/second.bin";

int res_owner_get(void) { return owner; }

#include "gfx_hal.h"
int rshell_active;
volatile u32 tick_count;
GfxBackend *g_backend;
u32 devres_current(void) { return 0; }
u32 display_provider_key(const GfxBackend *be) { return 0; }
int shutdown_display(bool started) { return 0; }
int gfx_is_started(void) { return 0; }
void idle_wait_step(void) { ++tick_count; }
void console_text_gdc_start(void) {}
void tvram_clear(void) {}
int exec_layout_rejected(void) { return 0; }
void boot_stop(const char *why) { FAIL("selected shell changed"); }
int sysconfig_get_int(const char *path, const char *key, int def) { return 0; }

static int prepare(int gui, struct gui_fallback *notice)
{
    if (gui) {
        FAIL_IF(++gui_prepares > 1, "switch request consumed twice");
        return 2;
    }
    return 0;
}

int exec_run_shell(const char *path, int line_edit)
{
    if (!line_edit || kstrcmp(path, fallback ? SYS_SHELL_BIN : second)) {
        FAIL("selected shell changed");
    }
    if (missing && !runs)
        FAIL_IF(sys_switch_shell(SYS_GSHELL_BIN), "second gui request");
    ++runs;
    return 0;
}

static void loading(const char *path, int gui, const struct gui_fallback *notice) {}
static void result(const char *path, int rc, int gui, int streak) {}
void gui_fallback_exec(int rc, int rejected, struct gui_fallback *notice) { FAIL("selected shell changed"); }
void console_session_clear(void) { if (runs == 2) longjmp(done, 1); }

const struct shell_loop_ops platform_shell_ops = {
    .prepare = prepare, .loading = loading,
    .result = result,
};

static void two_runs(void)
{
    runs = 0;
    if (!setjmp(done)) shell_loop_run(&platform_shell_ops);
}

int probe(void)
{
    char overlong[OS32_MAX_PATH + 1];
    kmemset(overlong, 'a', OS32_MAX_PATH);
    overlong[OS32_MAX_PATH] = 0;
    if (sys_switch_shell(second)) FAIL("shell owner request rejected");
    if (sys_switch_shell("") != OS32_ERR_INVAL ||
        sys_switch_shell(overlong) != OS32_ERR_NAMETOOLONG) FAIL("invalid switch accepted");
    owner = 2;
    if (sys_switch_shell("/bin/child.bin") != OS32_ERR_INVAL) FAIL("invalid switch accepted");
    owner = GUI_SHELL_OWNER;
    two_runs();
    FAIL_IF(gui_prepares, "selected shell changed");

    fallback = 1;
    if (sys_switch_shell(SYS_GSHELL_BIN)) FAIL("shell owner request rejected");
    two_runs();
    FAIL_IF(gui_prepares != 1, "switch request consumed twice");
    checks = 0;
    missing = 1;
    FAIL_IF(sys_switch_shell(SYS_GSHELL_BIN), "missing gui request");
    two_runs();
    FAIL_IF(checks != 2 || gui_prepares != 1, "missing volume on repeated switch");
    return 0;
}
