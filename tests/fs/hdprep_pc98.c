#include "sys/include/platform_install_boot.h"
#include "userland/shell/shell.h"
#include <stdarg.h>
#include "ide_contract.h"
#include "platform_device.h"
#include "dev.h"
#include "bootinfo.h"
#include "ext2_medium_contract.h"
#include "ext2.h"

int ext2_find_partition(int unit, u32 *start, u32 *len);
static int unit, wrong_unit, reads, writes;
static HddGeom live;
static IdeInfo cached;
static Device disk;
static u8 sectors[3][512]; /* LBA 0, table, planned probe */
static u32 probe_lba;

static CmdHandler command;
static const char *answer;
static int refused, incomplete, fail_probe;
static const char *refusal, *root_device = "fd0", *mount_device = "";
static int mounts, mount_queries, umounts, permission, inquiries, geometries;
static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
void kprintf(u8 attr, const char *fmt, ...) {}
const char *os32_msg(unsigned long id, const char *en) { return en; }
void sh_msg(u8 attr, unsigned long id, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    if (same(fmt, "hdprep: refused: %s\n")) {
        refusal = va_arg(args, const char *);
        ++refused;
    }
    if (same(fmt, "hdprep: INCOMPLETE: hd%d: %s failed\n") &&
        va_arg(args, int) == 0 && same(va_arg(args, const char *), "probe")) ++incomplete;
    va_end(args);
}
void shell_register_cmds(const ShellCmd *cmds) { command = cmds[0].handler; }
void shell_print_help(const char *name) {}
int exec_cmd_interrupted(void) { return 0; }
static int key(void) { return *answer++; }
static void put(char ch, u8 attr) {}
static const char *devname(const char *path)
{
    if (same(path, "/")) return root_device;
    /* Answer the /hd0/ registration on the normalized VFS lookup. */
    if (same(path, "/hd0")) return mount_device;
    return "";
}
static int count(int drive) { ++mount_queries; return mounts; }
static int umount(const char *path) { ++umounts; return OS32_ERR_BUSY; }
static int write_permission(int n, u32 lba, u32 count, const void *buf)
{
    if (n != unit || lba || count || buf) __builtin_trap();
    ++inquiries;
    return permission;
}
int platform_ide_drive_present(int n) { wrong_unit |= n != unit; return n == unit; }
static int geometry(int n, HddGeom *out)
{
    ++geometries;
    *out = live;
    return !platform_ide_drive_present(n);
}
static int info(int n, void *out)
{
    *(IdeInfo *)out = cached;
    return !platform_ide_drive_present(n);
}
static int read_sector(int n, u32 lba, void *out)
{
    if (!platform_ide_drive_present(n) || (lba > 1 && lba != probe_lba)) return -1;
    ++reads;
    __builtin_memcpy(out, sectors[lba > 1 ? 2 : lba], 512);
    return 0;
}
static int write_sector(int n, u32 lba, const void *in)
{
    if (!platform_ide_drive_present(n) || (lba != 1 && lba != probe_lba)) return -1;
    ++writes;
    if (fail_probe) return -1;
    __builtin_memcpy(sectors[lba == 1 ? 1 : 2], in, 512);
    return 0;
}
static KernelAPI api = {.kprintf = kprintf, .ide_drive_present = platform_ide_drive_present,
    .hdd_geom_info = geometry, .ide_get_info = info, .ide_read_sector = read_sector,
    .ide_write_sector = write_sector, .ide_write_sectors = write_permission,
    .vfs_devname = devname, .dev_mount_count = count, .sys_umount_checked = umount,
    .kbd_getchar = key, .shell_putchar = put};
KernelAPI *g_api = &api;

static int disk_ioctl(Device *dev, int cmd, void *arg)
{
    if (cmd != DEV_BLOCK_GEOMETRY) return -1;
    ((struct platform_disk_geometry *)arg)->total_sectors = cached.total_sectors;
    return 0;
}
Device *dev_raw_disk(unsigned n)
{
    disk.ioctl = disk_ioctl;
    return platform_ide_drive_present(n) ? &disk : 0;
}
int bootinfo_part_geom(int n, u16 *heads, u16 *spt)
{
    if (!platform_ide_drive_present(n)) return -1;
    *heads = live.bios_valid ? live.bios_heads : cached.heads;
    *spt = live.bios_valid ? live.bios_spt : cached.sectors;
    return live.bios_valid ? BOOTINFO_GEOM_BIOS : BOOTINFO_GEOM_IDENTIFY;
}
Device *dev_find(const char *name)
{
    return name[0]=='h' && name[1]=='d' && name[2]=='0'+unit && !name[3] ? &disk : 0;
}
int dev_blk_read_lba(Device *dev, u32 lba, int count, void *buf)
{
    return dev == &disk && count == 1 ? read_sector(unit, lba, buf) : -1;
}
int platform_ide_range_ok(int n, u32 lba, u32 count) { return 0; }
void ext2_read_cache_reset(void) {}

static int check(void)
{
    HdprepGeom g;
    HdprepPlan plan;
    u32 start, len;
    int selected;
    cached = (IdeInfo){.heads=5, .sectors=19, .phys_sector_size=512, .total_sectors=40000};
    live = (HddGeom){.ata_present=1, .ata_total=60000, .ata_def_heads=7, .ata_def_spt=21,
        .ata_cur_heads=8, .ata_cur_spt=23, .ata_cur_cyl=250, .ata_w53=1,
        .addr_mode=HDPREP_AMODE_CHS_CUR, .bios_valid=unit<2, .bios_queried=unit<2,
        .bios_heads=4, .bios_spt=17, .bios_cyl=500, .bios_seclen=512};
    reads = writes = 0;
    __builtin_memset(sectors[1], 0, 512);
    if (platform_hdprep_select(&api, unit ? unit : HDPREP_DRIVE_DEFAULT, &selected) ||
        selected != unit || platform_hdprep_check(&api, selected, &g) ||
        hdprep_plan(&g, 32, &plan) || plan.drive != unit) return 1;
    u32 cyl = unit < 2 ? 4*17 : 5*19;
    u32 limit = unit < 2 ? 500*cyl : cached.total_sectors;
    u32 expected = (HDPREP_BOOT_RESERVE_LBA+cyl-1)/cyl*cyl;
    HdprepGeom large = g;
    large.ata_total = 1UL << 28;
    large.addr_mode = HDPREP_AMODE_LBA28;
    HdprepPlan full;
    if (pc98_partition_limit(&large, 0) != (1UL << 28) / cyl * cyl ||
        hdprep_plan(&large, HDPREP_DEFAULT_MB, &full) ||
        full.end_cyl != (unit < 2 ? 499 : 65535)) return 11;
    probe_lba = plan.start + plan.len - 1;
    if (platform_hdprep_probe(&api, &plan) || platform_hdprep_partition(&api, &plan) ||
        reads != 4 || writes != 2) return 3;
    if (ext2_find_partition(unit, &start, &len) || start != plan.start || len != plan.len)
        return 4;
    if (plan.start != expected || plan.len != (limit-expected)/cyl*cyl) return 2;
    if (unit >= 2 && ext2_medium_ide_ops.find_part(unit, &start, &len, 0) != EXT2_ERR_NOPART)
        return 5;
    if (platform_hdprep_check(&api, unit, &g) != HDPREP_E_PT_USED) return 6;
    __builtin_memset(sectors[1], 0, 512);
    sectors[0][510] = 0x55;
    sectors[0][511] = 0xaa;
    if (platform_hdprep_check(&api, unit, &g) != HDPREP_E_MBR_SIG) return 7;
    sectors[0][510] = sectors[0][511] = 0;
    if (unit < 2) live.bios_seclen = 256;
    else cached.phys_sector_size = 256;
    if (platform_hdprep_check(&api, unit, &g) != HDPREP_E_SECLEN) return 8;
    cached.phys_sector_size = live.bios_seclen = 512;
    live.bios_valid = 0;
    cached.heads = 256;
    if (platform_hdprep_check(&api, unit, &g) != HDPREP_E_NO_BIOS) return 9;
    cached.heads = 5;
    cached.sectors = 0;
    if (platform_hdprep_check(&api, unit, &g) != HDPREP_E_NO_BIOS) return 10;
    return wrong_unit || writes != 2 ? 11 : 0;
}

/* HDPREP_DRIVE_DESIGN「選択から書込みまで」: reject before inspecting or changing the medium. */
static int check_refusals(char **argv)
{
    const char *yes = "yes\n";
    const char *busy = "device busy (-17) or not enough slots or memory for the reservation";
    for (int scenario = 0; scenario < 3; ++scenario) {
        root_device = scenario == 1 ? "hd0" : "fd0";
        mount_device = scenario == 0 ? "hd1" : scenario == 2 ? "hd0" : "";
        mounts = scenario != 0;
        permission = scenario == 2 ? -1 : 0;
        answer = yes;
        refused = geometries = inquiries = reads = writes = umounts = 0;
        mount_queries = 0;
        if (command(2, argv) != SH_STATUS_ERROR || refused != 1 ||
            !same(refusal, permission ? "disk write not allowed (-1)" : busy) ||
            inquiries != 1 || mount_queries != (scenario == 0) ||
            geometries || reads || writes || umounts || answer != yes)
            return 14 + scenario;
    }
    mount_device = "";
    mounts = permission = 0;
    return 0;
}

int probe(void)
{
    int rc = 0;
    for (unit = 0; unit < 4 && !rc; ++unit) rc = check();
    if (rc) return rc;
    shell_cmd_hdprep_init();
    char *argv[] = {"hdprep", "32"};
    if (command(2, argv) != SH_STATUS_ERROR || refused != 1 ||
        !same(refusal, "no HDD found") || inquiries) return 12;
    unit = wrong_unit = 0;
    rc = check();
    if (rc) return rc;
    live.bios_valid = 1;
    fail_probe = 1;
    rc = check_refusals(argv);
    if (rc) return rc;
    answer = "yes\n";
    if (command(2, argv) != SH_STATUS_ERROR || incomplete != 1 || writes != 1) return 13;
    return 0;
}
