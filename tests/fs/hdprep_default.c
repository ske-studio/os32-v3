/* HDPREP_DRIVE_DESIGN「機種が引き受ける判定」「共通表示と終了値」「PM の最終反映」「段 3 の取り込みで PM が決めたこと」。
 * 起動時に登録されない非 512 B HDD は選択で NO_HDD。4096 を返す模擬 IDENTIFY は提供者の値検査用。 */
#include <stdarg.h>
#include "sys/include/platform_hd_drive.h"
#include "userland/shell/shell.h"
#include "sys/include/platform_install_boot.h"

#include "ide_contract.h"
#include "install_apm.h"

enum { ABSENT, HDD, ATAPI };
static int devices[4], printed, expected_unit, identify_rc, sector_size = 512;
static const char *printed_reason;
static int read_error, fail_read, reads, root_unit = -1;
static int mounts, mount_queries, umounts, permission, inquiries, identifies;
static const char *mount_device = "";
static u8 sectors[PM_HFS_START][512];
enum { CAPACITY = PM_ROOT_START + 32768 };

/* 入力 E (E-x) の中断の問い合わせ — ホストの試験では中断しない (他の shell の fixture と同じ stub) */
int exec_cmd_interrupted(void) { return 0; }
static CmdHandler hdprep;
static int lookups, lookup_unit, mounted_notice, usage, cancellations;

int platform_hd_drive_lookup(int number, HdDriveTarget *out)
{
    ++lookups;
    lookup_unit = number;
    return HD_DRIVE_UNSUPPORTED;
}

static int present(int drive)
{
    return devices[drive] == HDD;
}

static int identify(int unit, void *buf)
{
    if (unit != expected_unit) __builtin_trap();
    ++identifies;
    *(IdeInfo *)buf = (IdeInfo){.phys_sector_size = sector_size, .total_sectors = CAPACITY};
    return identify_rc;
}

static int read_sector(int unit, u32 lba, void *buf)
{
    if (unit != expected_unit || lba >= PM_HFS_START) __builtin_trap();
    if (++reads == fail_read) return read_error;
    __builtin_memcpy(buf, sectors[lba], 512);
    return 0;
}

static int count(int unit)
{
    if (unit != expected_unit) __builtin_trap();
    ++mount_queries;
    return mounts;
}

static const char *devname(const char *path)
{
    if (!strcmp(path, "/")) return root_unit == 1 ? "hd1" : "fd0";
    /* Answer the /hd0/ registration on the normalized VFS lookup. */
    if (!strcmp(path, "/hd0")) return mount_device;
    return "";
}

static int umount_busy = 1;
static int umount(const char *path)
{
    if (strcmp(path, "/hd0") || mounts != 1) __builtin_trap();
    ++umounts;
    if (umount_busy) return OS32_ERR_BUSY;
    mounts = 0;
    mount_device = "";
    return 0;
}

static int write_permission(int unit, u32 lba, u32 count, const void *buf)
{
    if (unit != expected_unit || lba || count || buf) __builtin_trap();
    ++inquiries;
    return permission;
}

static void capture(u8 attr, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    if (!strcmp(fmt, "%s")) {
        const char *message = va_arg(args, const char *);
        usage += !strcmp(message, "usage: hdprep [DRIVE] [MB]\n");
    }
    if (!strcmp(fmt, "Refused: %s (code %d). Nothing was written.\n")) {
        printed_reason = va_arg(args, const char *);
        printed = va_arg(args, int);
    }
    va_end(args);
}

static KernelAPI api = {.ide_drive_present = present, .kprintf = capture, .ide_identify = identify,
    .ide_read_sector = read_sector, .dev_mount_count = count, .vfs_devname = devname,
    .ide_write_sectors = write_permission, .sys_umount_checked = umount};
KernelAPI *g_api = &api;

void shell_register_cmds(const ShellCmd *cmds)
{
    hdprep = cmds[0].handler;
}

void shell_print_help(const char *name) {}

/* HDPREP_DRIVE_DESIGN「機種が引き受ける判定」「実装段と受入」 */
enum failure_point { FORMAT, COMPLETE };
static enum failure_point failure;
static u8 images[4][CAPACITY][512], untouched[CAPACITY][512], file_data[1024];
static unsigned table_mask[4];
static int formats, messages, prompts, successes;
static const char *answer, *stage;

static int format_disk(int unit, u32 start, u32 length)
{
    if (mounts || unit != expected_unit || start != PM_ROOT_START ||
        length != 8 * HDPREP_SECTORS_PER_MB) __builtin_trap();
    ++formats;
    images[unit][start][0] = 0xdb;
    return failure == FORMAT ? OS32_ERR_IO : 0;
}

static int write_table(int unit, u32 lba, const void *buf)
{
    if ((unsigned)unit >= 4 || lba >= 4) __builtin_trap();
    table_mask[unit] |= 1u << lba;
    __builtin_memcpy(images[unit][lba], buf, 512);
    return 0;
}

KernelAPI *kapi;
void sh_msg(u8 attr, unsigned long id, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    if (!strcmp(fmt, "  %s is mounted at %s and will be unmounted first\n"))
        mounted_notice += !strcmp(va_arg(args, const char *), "hd1");
    if (!strcmp(fmt, "hdprep: refused: %s\n")) {
        printed_reason = va_arg(args, const char *);
        ++printed;
    }
    cancellations += !strcmp(fmt, "hdprep: cancelled. Nothing was written.\n");
    if (!strcmp(fmt, "hdprep: INCOMPLETE: hd%d: %s failed\n")) {
        printed = va_arg(args, int);
        stage = va_arg(args, const char *);
        ++messages;
    } else if (!strcmp(fmt, "Type 'yes' to write %s (anything else cancels): ")) {
        prompts += !strcmp(va_arg(args, const char *), hdprep_device_name(expected_unit));
    } else if (!strcmp(fmt, "hdprep: verified ext2 on hd%d at LBA %u (%u sectors)\n")) {
        successes += va_arg(args, int) == expected_unit && va_arg(args, u32) == PM_ROOT_START &&
                     va_arg(args, u32) == 8 * HDPREP_SECTORS_PER_MB;
    }
    va_end(args);
}

static int key(void) { return *answer ? *answer++ : '\n'; }
static void put_char(char ch, u8 attr) {}
static int mount_disk(const char *path, const char *dev, const char *fs)
{
    return strcmp(path, "/hd0") || strcmp(dev, hdprep_device_name(expected_unit)) || strcmp(fs, "ext2");
}
static int open_file(const char *path, int mode) { return strcmp(path, "/hd0/.hdprep") ? -1 : 1; }
static void close_file(int fd) {}
static int unlink_file(const char *path) { return strcmp(path, "/hd0/.hdprep"); }
static int write_file(int fd, const void *buf, u32 n)
{
    if (n > sizeof(file_data)) __builtin_trap();
    __builtin_memcpy(file_data, buf, n);
    return n;
}
static int read_file(int fd, void *buf, u32 n)
{
    if (n > sizeof(file_data)) __builtin_trap();
    __builtin_memcpy(buf, file_data, n);
    return n;
}

static int read_image(int unit, u32 lba, void *buf)
{
    if (unit != expected_unit || lba >= CAPACITY) __builtin_trap();
    __builtin_memcpy(buf, images[unit][lba], 512);
    return 0;
}

static int check_disk(void)
{
    char *automatic[] = {"hdprep", "8"};
    char *explicit[] = {"hdprep", "1", "8"};
    api.ide_read_sector = read_image;
    api.ide_write_sector = write_table;
    api.ext2_format_at = format_disk;
    api.kbd_getchar = key;
    api.shell_putchar = put_char;
    api.sys_mount = mount_disk;
    api.sys_open = open_file;
    api.sys_close = close_file;
    api.sys_write = write_file;
    api.sys_read = read_file;
    api.sys_unlink = unlink_file;
    __builtin_memset(images[0], 0xa5, sizeof(untouched));
    __builtin_memcpy(untouched, images[0], sizeof(untouched));
    for (int scenario = FORMAT; scenario <= COMPLETE + 1; ++scenario) {
        int automatic_drive = scenario > COMPLETE;
        failure = automatic_drive ? COMPLETE : scenario;
        expected_unit = automatic_drive ? 3 : 1;
        devices[0] = devices[1] = automatic_drive ? ABSENT : HDD;
        devices[3] = HDD;
        __builtin_memset(images[expected_unit], 0, sizeof(untouched));
        table_mask[0] = table_mask[expected_unit] = 0;
        mounts = automatic_drive;
        mount_device = mounts ? "hd3" : "";
        umount_busy = umounts = prompts = successes = 0;
        formats = messages = 0;
        answer = "yes\n";
        int rc = automatic_drive ? hdprep(2, automatic) : hdprep(3, explicit);
        if (rc != (failure != COMPLETE) || formats != 1 ||
            __builtin_memcmp(untouched, images[0], sizeof(untouched)) ||
            table_mask[0] || table_mask[expected_unit] != (failure == FORMAT ? 0 : 15)) return 12;
        const char *why = "format";
        if (prompts != 1 || successes != (failure == COMPLETE) || umounts != automatic_drive ||
            messages != (failure != COMPLETE) ||
            (messages && (strcmp(stage, why) || printed != expected_unit))) return 14;
    }
    return 0;
}

static const char busy[] = "device busy (-17)";

/* HDPREP_DRIVE_DESIGN「選択から書込みまで」: reject before inspecting or changing the medium. */
static int check_refusals(char **args)
{
    const char *yes = "yes\n";
    api.kbd_getchar = key;
    api.shell_putchar = put_char;
    for (int scenario = 0; scenario < 3; ++scenario) {
        root_unit = scenario == 1 ? 1 : -1;
        mount_device = scenario == 0 ? "hd0" : scenario == 2 ? "hd1" : "";
        mounts = scenario != 0;
        permission = scenario == 2 ? -1 : 0;
        answer = yes;
        printed = identifies = inquiries = reads = umounts = 0;
        mount_queries = 0;
        if (hdprep(2, args) != SH_STATUS_ERROR || printed != 1 ||
            strcmp(printed_reason, permission ? "disk write not allowed (-1)" : busy) ||
            inquiries != 1 || mount_queries != (scenario == 0) ||
            identifies || reads || umounts || answer != yes)
            return 17 + scenario;
    }
    permission = 0;
    mount_device = "hd1";
    mounts = 2; /* Another registration of hd1 at /mnt. */
    if (hdprep(2, args) != SH_STATUS_ERROR || strcmp(printed_reason, busy) ||
        identifies || umounts || answer != yes) return 20;
    mounts = 1;
    for (int confirm = 0; confirm <= 1; ++confirm) {
        answer = confirm ? yes : "no\n";
        mounted_notice = printed = cancellations = 0;
        int rc = hdprep(2, args);
        if (rc != (confirm ? SH_STATUS_ERROR : SH_STATUS_USAGE) ||
            umounts != confirm || mounted_notice != 1 || mounts != 1 ||
            printed != confirm || cancellations != !confirm || (confirm && strcmp(printed_reason, busy))) return 21;
    }
    mount_device = "";
    mounts = 0;
    return 0;
}

int main(void)
{
    char *args[] = {"hdprep", "32", 0};
    InstTarget target;
    int drive;
    shell_cmd_hdprep_init();
    KernelAPI display_only = {.kprintf = capture};
    g_api = &display_only;
    const struct { char *name; int unit; } extended[] = {
        {"hd4", 4}, {"hd12", 12}, {"hd2147483647", 2147483647},
        {"hd2147483648", -1}, {"hd04", -1}, {"4", -1}, {"lo0", -1}
    };
    for (unsigned i = 0; i < sizeof(extended)/sizeof(extended[0]); ++i) {
        char *words[] = {"hdprep", extended[i].name, "32"};
        int supported_syntax = extended[i].unit >= 4;
        lookups = printed = usage = 0;
        int rc = hdprep(3, words);
        if (rc != (supported_syntax ? SH_STATUS_ERROR : SH_STATUS_USAGE) ||
            inquiries || lookups != supported_syntax || usage != !supported_syntax ||
            printed != supported_syntax || (printed && (lookup_unit != extended[i].unit ||
            strcmp(printed_reason, "drive not supported")))) return 22;
    }
    g_api = &api;
    for (int disks = 0; disks <= 2; disks += 2) {
        devices[0] = devices[1] = disks ? HDD : ABSENT;
        int legacy = disks ? -17 : -1;
        int reason = disks ? HDPREP_E_AMBIGUOUS : HDPREP_E_NO_HDD;
        if (platform_hdprep_select(&api, HDPREP_DRIVE_DEFAULT, &drive) != reason)
            return 1;
        for (int argc = 1; argc <= 2; ++argc) {
            printed = 0;
            if (hdprep(argc, args) != SH_STATUS_ERROR || printed != 1 || inquiries ||
                strcmp(printed_reason, disks ? "multiple HDDs found; specify a drive" : "no HDD found")) return 2;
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
            g.drive != drive || plan.drive != drive) return 5;
    }
    expected_unit = 1;
    devices[0] = ATAPI;
    if (platform_hdprep_select(&api, 0, &drive) != HDPREP_E_NO_HDD ||
        platform_hdprep_select(&api, 2, &drive) != HDPREP_E_NO_HDD ||
        platform_hdprep_select(&api, HDPREP_DRIVE_DEFAULT, &drive) || drive != 1) return 6;
    int rc = check_refusals(args);
    if (rc) return rc;
    identify_rc = OS32_ERR_IO;
    if (platform_hdprep_check(&api, 1, &g) != HDPREP_E_IO) return 8;
    identify_rc = 0;
    sector_size = 4096;
    devices[1] = ABSENT; /* 起動時の IDENTIFY で登録を拒否された unit */
    reads = 0;
    if (platform_hdprep_select(&api, 1, &drive) != HDPREP_E_NO_HDD || reads)
        return 9;
    devices[1] = HDD;
    if (platform_hdprep_check(&api, 1, &g) != HDPREP_E_SECLEN) return 9;
    sector_size = 512;

    /* Read order: blank 0..63; APM 0,1,2,3; foreign 0. */
    const PmApmPartition parts[] = {
        {1, 1, PM_MAP_SECTORS, 1}, {2, PM_HFS_START, PM_HFS_SECTORS, 2},
        {3, PM_ROOT_START, CAPACITY - PM_ROOT_START, 3}
    };
    for (int medium = 0; medium < 3; ++medium) {
        int total = medium == 0 ? PM_HFS_START : medium == 1 ? 4 : 1;
        if (medium == 1) {
            pm_apm_header(sectors[0], CAPACITY);
            for (int i = 0; i < 3; ++i) pm_apm_entry(sectors[i+1], 3, &parts[i]);
        }
        if (medium == 2) sectors[0][0] = 1;
        for (fail_read = 1; fail_read <= total; ++fail_read) {
            read_error = OS32_ERR_IO;
            int reason = HDPREP_E_IO;
            reads = printed = 0;
            printed_reason = 0;
            int rc = medium == 2 ? platform_install_identify(&api) :
                                   platform_hdprep_check(&api, 1, &g);
            if (rc != (medium == 2 ? read_error : reason) || printed != (medium == 2 ? rc : 0) ||
                reads != fail_read) return 10;
        }
    }
    __builtin_memset(sectors, 0, sizeof(sectors));
    fail_read = 0;
    api.kbd_getchar = key;
    api.shell_putchar = put_char;
    return check_disk();
}
