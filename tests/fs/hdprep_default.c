#include <stdarg.h>
#include "userland/shell/shell.h"
#include "sys/include/platform_install_boot.h"

static int disks, printed;

/* 入力 E (E-x) の中断の問い合わせ — ホストの試験では中断しない (他の shell の fixture と同じ stub) */
int exec_cmd_interrupted(void) { return 0; }
static CmdHandler hdprep;

static int present(int drive)
{
    return drive < disks;
}

static void capture(u8 attr, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    if (!strcmp(fmt, "hdprep: refused (rc=%d)\n"))
        printed = va_arg(args, int);
    if (!strcmp(fmt, "Refused: %s (code %d). Nothing was written.\n")) {
        (void)va_arg(args, const char *);
        printed = va_arg(args, int);
    }
    va_end(args);
}

static KernelAPI api = {.ide_drive_present = present, .kprintf = capture};
KernelAPI *g_api = &api;

void shell_register_cmds(const ShellCmd *cmds)
{
    hdprep = cmds[0].handler;
}

void shell_print_help(const char *name) {}

int main(void)
{
    char *args[] = {"hdprep", "32", 0};
    InstTarget target;
    int drive;
    shell_cmd_hdprep_init();
    for (disks = 0; disks <= 2; disks += 2) {
        int legacy = disks ? -17 : -1;
        int reason = disks ? HDPREP_E_AMBIGUOUS : HDPREP_E_NO_HDD;
        if (platform_hdprep_select(&api, HDPREP_DRIVE_DEFAULT, &drive) != reason)
            return 1;
        for (int argc = 1; argc <= 2; ++argc) {
            printed = 0;
            if (hdprep(argc, args) != SH_STATUS_ERROR || printed != legacy)
                return 2;
        }
        printed = 0;
        if (platform_install_identify(&api) != legacy || printed != legacy)
            return 3;
        if (platform_install_target(&api, &target) != legacy)
            return 4;
    }
    return 0;
}
