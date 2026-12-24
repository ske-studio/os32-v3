#include "os32api.h"
#include "ide_contract.h"
#include "msg/os32_msg.h"
#include "fail.h"
#include <stdio.h>
#ifdef TEST_APM
#include "install_apm.h"

static void installer(void)
{
    unsigned char sector[512];
    InstallPlanPartitionV1 parts[] = {
        {1, 1, PM_MAP_SECTORS, 1}, {2, PM_HFS_START, PM_HFS_SECTORS, 2},
        {3, PM_ROOT_START, 524288, 3}
    };
    pm_apm_header(sector, 1008 * 1024);
    fwrite(sector, 512, 1, stdout);
    for (int i = 0; i < 3; i++) {
        pm_apm_entry(sector, 3, &parts[i]);
        fwrite(sector, 512, 1, stdout);
    }
}
#endif
#include <stdlib.h>
#include <string.h>

static FILE *image;
static int mounted;

void os32_msg_bind(const char *scope, void *(*alloc)(unsigned long), unsigned long cap) {}
const char *os32_msg(unsigned long id, const char *en) { return en; }
int os32_msg_printf(unsigned long id, const char *en, ...)
{
    va_list ap;
    va_start(ap, en);
    int n = vprintf(en, ap);
    va_end(ap);
    return n;
}

static int is_terminal(int fd) { return 0; }
static int present(int unit) { return unit == 0; }
static unsigned capacity(void)
{
    return getenv("LARGE") ? 268435455 : 1008 * 1024;
}

static int info(int unit, void *out)
{
    *(IdeInfo *)out = (IdeInfo){.total_sectors = capacity(), .phys_sector_size = getenv("SASI") ? 256 : 512,
                               .heads = 16, .sectors = 63};
    return 0;
}

static int geometry(int unit, HddGeom *g)
{
    *g = (HddGeom){.ata_present = 1, .ata_total = capacity(), .addr_mode = 1,
        .bios_valid = 1, .bios_queried = 1, .bios_cyl = getenv("FULL_BIOS") ? 1024 : 512, .bios_seclen = 512,
        .bios_heads = 16, .bios_spt = 63};
    return 0;
}

static int read_sector(int unit, u32 lba, void *out)
{
    return fseek(image, 512 * lba, SEEK_SET) || fread(out, 512, 1, image) != 1;
}

static int permission(int unit, u32 lba, u32 count, const void *buf)
{
    return count != 0;
}

static int write_sector(int unit, u32 lba, const void *buf)
{
#ifdef TEST_APM
    FAIL_IF(unit || !lba || lba > 63, "write outside map");
#else
    FAIL_IF(unit || lba != 1, "write outside table");
#endif
    FAIL_IF(mounted, "mounted partition");
    FAIL_IF(getenv("CANCEL_WRITE"), "confirmation");
    return fseek(image, 512 * lba, SEEK_SET) || fwrite(buf, 512, 1, image) != 1;
}

static int fs_info(const char *path, u32 index, OS32_FsInfo *f, u32 size)
{
    if (index || !mounted) return OS32_ERR_NOTFOUND;
    *f = (OS32_FsInfo){.dev = "hd0p2", .prefix = "/mnt",
        .part_start = 132 * 1008, .part_sectors = 130 * 1008};
#ifdef TEST_APM
    *f = (OS32_FsInfo){.dev = "hd0p3", .prefix = "/", .part_start = PM_ROOT_START,
                      .part_sectors = 524288};
#else
    if (getenv("ROOT")) {
        *f = (OS32_FsInfo){.dev = "hd0", .prefix = "/",
            .part_start = 2016, .part_sectors = 130 * 1008};
    }
#endif
    return 0;
}

int __real_main(int, char **, KernelAPI *);
int __wrap_main(int argc, char **argv)
{
#ifdef TEST_APM
    if (getenv("INSTALL_MAP")) {
        installer();
        return 0;
    }
#endif
    KernelAPI api = {.sys_isatty = is_terminal, .ide_drive_present = present, .ide_get_info = info,
        .hdd_geom_info = geometry, .ide_read_sector = read_sector,
        .ide_write_sectors = permission, .ide_write_sector = write_sector,
        .sys_fs_info = fs_info};
    mounted = getenv("MOUNTED") != NULL;
    image = fopen("disk", "r+b");
    FAIL_IF(!image, "image open");
    return __real_main(argc, argv, &api);
}
