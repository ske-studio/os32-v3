/* HDPREP_DRIVE_DESIGN「機種が引き受ける判定」「共通表示と終了値」「PM の最終反映」 */
#include <stdarg.h>
#include "userland/shell/shell.h"
#include "sys/include/platform_install_boot.h"

#include "ide_contract.h"
#include "install_apm.h"

enum { ABSENT, HDD, ATAPI };
static int devices[4], printed, expected_unit, identify_rc, sector_size = 512;
static int read_error, fail_read, reads, begin_rc, begins, root_unit = -1;
static u8 sectors[4][512];
enum { CAPACITY = PM_ROOT_START + 32768 };

/* 入力 E (E-x) の中断の問い合わせ — ホストの試験では中断しない (他の shell の fixture と同じ stub) */
int exec_cmd_interrupted(void) { return 0; }
static CmdHandler hdprep;

static int present(int drive)
{
    return devices[drive] == HDD;
}

static int identify(int unit, void *buf)
{
    if (unit != expected_unit) __builtin_trap();
    *(IdeInfo *)buf = (IdeInfo){.phys_sector_size = sector_size, .total_sectors = CAPACITY};
    return identify_rc;
}

static int read_sector(int unit, u32 lba, void *buf)
{
    if (unit != expected_unit || lba >= 4) __builtin_trap();
    if (++reads == fail_read) return read_error;
    __builtin_memcpy(buf, sectors[lba], 512);
    return 0;
}

static int begin(const InstallPlanV1 *p, u32 *handle)
{
    if (p->raw_unit != expected_unit) __builtin_trap();
    ++begins;
    return begin_rc;
}

static int count(int unit)
{
    if (unit != expected_unit) __builtin_trap();
    return unit == root_unit;
}

static const char *devname(const char *path)
{
    return !strcmp(path, "/") && root_unit == 1 ? "hd1" : "fd0";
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

static int cancel(void) { return '\n'; }

static KernelAPI api = {.ide_drive_present = present, .kprintf = capture, .ide_identify = identify,
    .ide_read_sector = read_sector, .dev_mount_count = count, .vfs_devname = devname,
    .install_begin = begin, .kbd_getchar = cancel};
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
    for (int disks = 0; disks <= 2; disks += 2) {
        devices[0] = devices[1] = disks ? HDD : ABSENT;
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
    HdprepGeom g;
    HdprepPlan plan;
    for (expected_unit = 0; expected_unit <= 1; ++expected_unit) {
        if (platform_hdprep_select(&api, expected_unit, &drive) || drive != expected_unit ||
            platform_hdprep_check(&api, drive, &g) || hdprep_plan(&g, 32, &plan) ||
            g.drive != drive || g.media.raw_unit != drive || plan.drive != drive ||
            plan.media.raw_unit != drive) return 5;
    }
    expected_unit = 1;
    devices[0] = ATAPI;
    if (platform_hdprep_select(&api, 0, &drive) != HDPREP_E_NO_HDD ||
        platform_hdprep_select(&api, 2, &drive) != HDPREP_E_NO_HDD ||
        platform_hdprep_select(&api, HDPREP_DRIVE_DEFAULT, &drive) || drive != 1) return 6;
    root_unit = 1;
    if (hdprep(1, args) != SH_STATUS_ERROR || printed != HDPREP_E_ROOT || begins) return 7;
    root_unit = -1;
    identify_rc = OS32_ERR_IO;
    if (platform_hdprep_check(&api, 1, &g) != HDPREP_E_IO) return 8;
    identify_rc = 0;
    sector_size = 4096;
    if (platform_hdprep_check(&api, 1, &g) != HDPREP_E_SECLEN) return 9;
    sector_size = 512;

    /* Read order: blank 0,1; APM 0,1,2,3; foreign 0 then replacement 0..3. */
    const InstallPlanPartitionV1 parts[] = {
        {1, 1, PM_MAP_SECTORS, 1}, {2, PM_HFS_START, PM_HFS_SECTORS, 2},
        {3, PM_ROOT_START, CAPACITY - PM_ROOT_START, 3}
    };
    for (int medium = 0; medium < 3; ++medium) {
        int total = medium == 0 ? 2 : medium == 1 ? 4 : 5;
        if (medium == 1) {
            pm_apm_header(sectors[0], CAPACITY);
            for (int i = 0; i < 3; ++i) pm_apm_entry(sectors[i+1], 3, &parts[i]);
        }
        if (medium == 2) sectors[0][0] = 1;
        for (fail_read = 1; fail_read <= total; ++fail_read) {
            for (int busy = 0; busy <= 1; ++busy) {
                read_error = busy ? OS32_ERR_BUSY : OS32_ERR_IO;
                int reason = busy ? HDPREP_E_BUSY : HDPREP_E_IO;
                reads = printed = 0;
                int rc = medium == 2 ? platform_install_identify(&api) :
                                       platform_hdprep_check(&api, 1, &g);
                if (rc != (medium == 2 ? read_error : reason) || printed != rc ||
                    reads != fail_read) return 10;
            }
        }
    }
    const int errors[][2] = {
        {OS32_ERR_BUSY, HDPREP_E_BUSY}, {OS32_ERR_FULL, HDPREP_E_BUSY},
        {OS32_ERR_IO, HDPREP_E_IO}, {OS32_ERR_INVAL, HDPREP_E_INVAL},
        {OS32_ERR_NOSPC, HDPREP_E_TOO_SMALL}, {OS32_ERR_NOSYS, HDPREP_E_IO},
        {OS32_ERR_STALE, HDPREP_E_IO}
    };
    for (unsigned i = 0; i < sizeof(errors)/sizeof(errors[0]); ++i) {
        begin_rc = errors[i][0];
        printed = 0;
        if (platform_hdprep_probe(&api, &plan) != errors[i][1] ||
            printed != errors[i][1] || begins != i+1) return 11;
    }
    return 0;
}
