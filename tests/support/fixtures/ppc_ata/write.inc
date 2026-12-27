#include "arch_exec_kapi.h"
#include "kapi_table.h"
#include "sys/dev/ata/ide.h"
#include "install_apm.h"
#include "sys/fs/fd_redirect.h"
#include "sys/fs/ext2/ext2.h"
#include "kmalloc.h"
#include "io.h"
#include "dev.h"
#include "platform_device.h"
#include "lib/crc32_core.inc"
#include "kstring.h"

extern unsigned ata_commands;
unsigned ata_provider_calls;
enum { ROOT_BLOCKS = 4000, CAPACITY = PM_ROOT_START + ROOT_BLOCKS };

static int ata_failed(const char *stage, int rc)
{
    kprintf(7, "ATA failed=%s rc=%d\r\n", stage, rc);
    return rc;
}

static int live_allocations(void)
{
    if (!ata_heap_base) return -1;
    u32 size = kmalloc_total(), offset = 0;
    int live = 0;
    while (size-offset >= BLK_HDR_SIZE) {
        const BlkHdr *block = (const BlkHdr *)(ata_heap_base+offset);
        if (block->magic == BLK_MAGIC_USED) ++live;
        else if (block->magic != BLK_MAGIC_FREE) return -1;
        if (block->size > size-offset-BLK_HDR_SIZE) return -1;
        offset += BLK_HDR_SIZE+block->size;
    }
    return offset == size ? live : -1;
}

static int ata_prepare(const KernelAPI *api, int unit, const char *device, u8 map[4][512])
{
    PmApmPlan plan = {
        .map = {1,1,PM_MAP_SECTORS,1},
        .boot_hfs = {2,PM_HFS_START,PM_HFS_SECTORS,2},
        .root_ext2 = {3,PM_ROOT_START,ROOT_BLOCKS,3}
    };
    int rc = api->ext2_format_at(unit, PM_ROOT_START, ROOT_BLOCKS);
    if (rc) return ata_failed("format", rc);
    pm_apm_header(map[0], CAPACITY);
    pm_apm_entry(map[1], 3, &plan.map);
    pm_apm_entry(map[2], 3, &plan.boot_hfs);
    pm_apm_entry(map[3], 3, &plan.root_ext2);
    rc = platform_ide_write_sectors(unit, 0, 1, map[0]);
    if (rc) return ata_failed("header", rc);
    rc = platform_ide_write_sectors(unit, 1, 3, map[1]);
    if (rc) return ata_failed("map", rc);
    rc = api->sys_mount("/hd0", device, "ext2");
    if (rc) return ata_failed("mount", rc);
    rc = api->sys_umount_checked("/hd0");
    return rc ? ata_failed("umount", rc) : 0;
}

void ata_write_report(int deny)
{
    const KernelAPI *api = (const KernelAPI *)exec_kapi_table();
    static u8 storage[1025] __attribute__((aligned(2)));
    static u8 check[513] __attribute__((aligned(2)));
    u8 *payload = storage + 1;
    int unit = ide_drive_present(0) ? 0 : 1;
    const char *device = unit ? "hd1" : "hd0";
    IdeInfo info;
    int rc = api->ide_identify(unit, &info);
    if (rc || kstrcmp(info.model, "QEMU HARDDISK") ||
        info.total_sectors != (deny ? 2048 : CAPACITY)) {
        ata_failed("medium", rc);
        return;
    }
    if (deny) {
        int one = api->ide_write_sector(unit, 32, payload);
        int many = api->ide_write_sectors(unit, 64, 2, payload);
        ata_provider_calls = 0;
        int child = api->exec_run("/bin/atadeny.bin");
        kprintf(7, "ATA raw=%d,%d child=%d provider_calls=%u\r\n",
                one, many, child, ata_provider_calls);
        return;
    }
    static u8 map[4][512], blocks[16 * 512];
    if (ata_prepare(api, unit, device, map)) return;
    for (unsigned i = 0; i < 1024; ++i) payload[i] = i * 37 + (i >> 8) + 13;
    int one = api->ide_write_sector(unit, 96, payload);
    unsigned before = ata_commands;
    int many = api->ide_write_sectors(unit, 64, 2, payload);
    kprintf(7, "ATA commands=%u\r\n", ata_commands - before);
    kprintf(7, "ATA writes=%d,%d\r\n", one, many);
    const unsigned sectors[] = {96, 64, 65};
    for (unsigned i = 0; i < 3; ++i) {
        rc = api->ide_read_sector(unit, sectors[i], check + 1);
        kprintf(7, "ATA read=%u equal=%d\r\n", sectors[i],
                !rc && !memcmp(check + 1, payload + (i == 2 ? 512 : 0), 512));
    }
    int live = 0;
    for (int i = 0; i < 3; ++i) {
        rc = api->ext2_format(unit, ROOT_BLOCKS);
        if (!rc) rc = api->sys_mount("/hd0", device, "ext2");
        if (!rc && i == 0) {
            before = ata_commands;
            int busy = api->ide_write_sector(unit, PM_ROOT_START, payload);
            kprintf(7, "ATA mounted=%d writes=%u\r\n", busy, ata_commands-before);
        }
        if (!rc) rc = api->sys_umount_checked("/hd0");
        if (rc) { ata_failed("repeat", rc); return; }
        int now = live_allocations();
        if (!i) live = now;
        if (now < 0 || live != now) { ata_failed("heap", i); return; }
    }
    u32 crc = crc32_core_update(CRC32_INIT, map, sizeof(map));
    for (unsigned i = 0; i < ROOT_BLOCKS; i += 16) {
        rc = ide_read_sectors(unit, PM_ROOT_START + i, 16, blocks);
        if (rc) { ata_failed("metadata", rc); return; }
        crc = crc32_core_update(crc, blocks, sizeof(blocks));
    }
    kprintf(7, "ATA metadata=%08x\r\n", crc32_core_final(crc));
    kprintf(7, "ATA retry=0 heap=stable\r\n");
}
