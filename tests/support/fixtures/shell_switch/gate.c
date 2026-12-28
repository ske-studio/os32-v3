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

static int default_cui(void) { return 0; }

static int prepare(int gui)
{
    if (gui) {
        FAIL_IF(++gui_prepares > 1, "switch request consumed twice");
        return 2;
    }
    return 0;
}

static int run(const char *path, int line_edit)
{
    if (!line_edit || kstrcmp(path, fallback ? SYS_SHELL_BIN : second)) {
        FAIL("selected shell changed");
    }
    if (missing && !runs)
        FAIL_IF(sys_switch_shell(SYS_GSHELL_BIN), "second gui request");
    ++runs;
    return 0;
}

static void loading(const char *path, int gui) {}
static void result(const char *path, int rc, int gui, int streak) {}
static void failure(int gui, int rc, int streak) { FAIL("selected shell changed"); }
static void delay(void) { if (runs == 2) longjmp(done, 1); }

const struct shell_loop_ops platform_shell_ops = {
    .gui_default = default_cui, .run = run, .prepare = prepare, .loading = loading,
    .result = result, .failure = failure, .delay_clear = delay,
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
