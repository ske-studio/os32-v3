#include "../fail.h"
#include "userland/shell/bootcfg.c"
#include "userland/shell/cmd_sys.c"
#include "userland/shell/cmd_hdprep.c"

static unsigned calls, helps;
static const char *keys, *prompt_target;
static int kind, fat_calls, detail, omitted, wrong_type;
int platform_format_info(KernelAPI *api, int unit, unsigned n, unsigned *len)
{
    *len = 200 * 2048;
    return kind;
}
static int record_fat(int drv)
{
    FAIL_IF(*keys || drv != OS32_DRV_HDPART(1, 2), "FAT before yes or wrong drive");
    ++fat_calls;
    return 0;
}
static int drive, denied, permission_calls, permission_drive, format_rc;
static const char *target, *reason;
static int shown_rc, complete, denied_message;
static u32 sectors;
static int lookup_unit, lookups, unsupported;
static int cancelled, missing;
int platform_hd_drive_lookup(int number, HdDriveTarget *out)
{
    ++lookups;
    lookup_unit = number;
    return HD_DRIVE_UNSUPPORTED;
}

static int record_format(int drv, u32 count)
{
    ++calls;
    drive = drv;
    sectors = count;
    return format_rc;
}

static int same(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

const char *os32_msg(unsigned long id, const char *en) { return en; }
void sh_msg(u8 attr, unsigned long id, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    if (same(fmt, "%s (%u MiB) ")) {
        const char *fs = __builtin_va_arg(args, const char *);
        detail = same(fs, kind == 32 ? "FAT32" : kind ? "FAT16" : "ext2") &&
                 __builtin_va_arg(args, unsigned) == 200;
    } else if (same(fmt, "Formatting %s...\n"))
        target = __builtin_va_arg(args, const char *);
    else if (same(fmt, "Format failed: %s (%d)\n")) {
        reason = __builtin_va_arg(args, const char *);
        shown_rc = __builtin_va_arg(args, int);
    } else if (same(fmt, "Type 'yes' to format %s (anything else cancels): ")) {
        prompt_target = __builtin_va_arg(args, const char *);
    } else if (same(fmt, "format: refused: partition %d not found\n")) {
        missing = __builtin_va_arg(args, int);
    } else {
        const char *msg = fmt;
        omitted += same(msg, "format: refused: partition %d is fat; use 'format %s fat'\n");
        wrong_type += same(msg, "format: refused: partition %d is ext2, not fat\n");
        unsupported += same(msg, "format: refused: drive not supported\n");
        complete += same(msg, "Format complete.\n");
        denied_message += same(msg, "Format failed: disk write not allowed (-1)\n");
        cancelled += same(msg, "cancelled\n");
    }
    __builtin_va_end(args);
}

static int permission(int drv, u32 lba, u32 count, const void *buf)
{
    ++permission_calls;
    permission_drive = drv;
    return lba || count || buf || denied ? -1 : 0;
}
void shell_print_help(const char *name) { ++helps; }
static int next_key(void) { return *keys ? *keys++ : '\n'; }
static void echo_key(char key, u8 attr) { (void)key; (void)attr; }
static int replaced;
static int mounts(int drv) { return 0; }
static int probe_usb(const char *name, u32 lba, int count, void *buf)
{
    FAIL_IF(count || buf || lba, "USB probe");
    return replaced && !*keys ? OS32_ERR_STALE : 0;
}

static KernelAPI api = {
    .dev_mount_count = mounts, .dev_blk_read = probe_usb,
    .ide_write_sectors = permission, .ext2_format = record_format,
    .kbd_getchar = next_key, .shell_putchar = echo_key,
};
KernelAPI *g_api = &api;
int exec_cmd_interrupted(void) { return 0; }

int probe(void)
{
    static const struct {
        char *name, *count;
        int drv;
        u32 sectors;
    } cases[] = {
        {"0", 0, 0, 2880}, {"1", "001", 1, 1}, {"2", 0, 2, 2880},
        {"3", "4294967295", 3, 0xffffffffu},
        {"lo0", 0, 0x600, 2880}, {"lo1", 0, 0x601, 2880},
        {"lo2", 0, 0x602, 2880}, {"lo3", "128", 0x603, 128},
        {0, 0, -1}, {"", 0, -1}, {"10", 0, -1}, {"4", 0, -1},
        {"ud", 0, -1}, {"ud2", 0, -1}, {"ud00", 0, -1},
        {"lo", 0, -1}, {"lo4", 0, -1}, {"lo01", 0, -1}, {"0x", 0, -1},
        {"hd4", 0, 4}, {"hd12", "32", 12}, {"hd2147483647", 0, 2147483647},
        {"hd2147483648", 0, -1}, {"hd04", 0, -1}, {"hd4", "0", -1},
        {"32", 0, -1}, {"lo0x", 0, -1}, {"0", "", -1}, {"0", "0", -1}, {"0", "-1", -1},
        {"0", "12x", -1}, {"0", "4294967296", -1},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        char *argv[] = {"format", cases[i].name, cases[i].count, 0};
        calls = helps = permission_calls = complete = 0;
        target = 0;
        lookups = unsupported = 0;
        int rc = cmd_format(1 + !!argv[1] + !!argv[2], argv);
        if (argv[1] && argv[1][0] == 'h' && cases[i].drv >= 4) {
            if (rc != SH_STATUS_ERROR || calls || permission_calls || helps || target ||
                unsupported != 1 || lookups != 1 || lookup_unit != cases[i].drv) return 5;
            continue;
        }
        if (lookups || unsupported) return 6;
        if (cases[i].drv < 0) {
            if (rc != SH_STATUS_USAGE || calls || permission_calls || helps != 1) return 1;
        } else if (rc || calls != 1 || helps || drive != cases[i].drv ||
                   sectors != cases[i].sectors || complete != 1 || !same(target, argv[1]) ||
                   permission_calls != (drive < 4) || (drive < 4 && permission_drive != drive)) return 2;
    }
    char *hd[] = {"format", "0", 0};
    denied = 1;
    calls = 0;
    target = 0;
    if (cmd_format(2, hd) != SH_STATUS_ERROR || calls || target || denied_message != 1) return 3;
    denied = 0;
    static const struct { int rc; const char *message; } errors[] = {
        {-1, "I/O error"}, {-5, "insufficient space"}, {-10, "invalid partition or length"},
        {-13, "no approved partition"}, {-17, "device busy or reservation unavailable"},
    };
    for (unsigned i = 0; i < sizeof errors / sizeof errors[0]; ++i) {
        format_rc = errors[i].rc;
        reason = 0;
        complete = calls = 0;
        if (cmd_format(2, hd) != SH_STATUS_ERROR || calls != 1 || complete ||
            shown_rc != format_rc || !same(reason, errors[i].message)) return 4;
    }
    char *extra[] = {"format", "0", "128", "extra", 0};
    calls = helps = 0;
    if (cmd_format(4, extra) != SH_STATUS_USAGE || calls || helps != 1) return 7;

    char *part[] = {"format", "hd1p2", "ext2", 0};
    keys = "no\n";
    if (cmd_format(3, part) != SH_STATUS_ERROR || calls || cancelled != 1) return 8;
    keys = "yex\bs\n";
    format_rc = 0;
    complete = 0;
    if (cmd_format(3, part) || calls != 1 || drive != OS32_DRV_HDPART(1, 2) ||
        sectors || complete != 1 || !same(prompt_target, part[1])) return 9;
    keys = "yes\n";
    format_rc = -3;
    if (cmd_format(3, part) != SH_STATUS_ERROR || calls != 2 || missing != 2) return 10;
    kind = 16;
    part[2] = "fat";
    api.fat_format = record_fat;
    api.version = 113;
    FAIL_IF(!cmd_format(3, part) || fat_calls || calls != 2, "old kernel");
    api.version = 114;
    FAIL_IF(!cmd_format(2, part) || calls != 2 || fat_calls || !omitted, "explicit FAT required");
    kind = 0;
    FAIL_IF(!cmd_format(3, part) || fat_calls || !wrong_type, "FAT on ext2");
    kind = 16;
    keys = "no\n";
    FAIL_IF(!cmd_format(3, part) || fat_calls, "cancel FAT");
    for (; kind <= 32; kind += 16) {
        keys = "yes\n";
        detail = 0;
        FAIL_IF(cmd_format(3, part) || !detail || fat_calls != kind / 16 || calls != 2,
                "FAT confirmation");
    }
    char *usb[] = {"format", "ud0", "8192", 0};
    format_rc = calls = permission_calls = denied_message = 0;
    denied = 1;
    prompt_target = NULL;
    keys = "yes\n";
    FAIL_IF(cmd_format(2, usb) != SH_STATUS_ERROR || calls || prompt_target || denied_message != 1 ||
            permission_calls != 1 || permission_drive != OS32_DRV_USB(0), "deny USB before yes");
    denied = 0;
    keys = "no\n";
    FAIL_IF(!cmd_format(2, usb) || calls, "cancel USB");
    keys = "yes\n";
    FAIL_IF(cmd_format(2, usb) || calls != 1 || drive != 0x700 || sectors ||
            !same(prompt_target, usb[1]), "whole USB");
    keys = "yes\n";
    replaced = 1;
    FAIL_IF(!cmd_format(2, usb) || calls != 1, "reconnected before yes");
    replaced = 0;
    usb[1] = "ud1";
    keys = "yes\n";
    FAIL_IF(cmd_format(3, usb) || calls != 2 || drive != 0x701 || sectors != 8192 ||
            permission_calls != 5 || permission_drive != OS32_DRV_USB(1), "USB sectors");
    return 0;
}
