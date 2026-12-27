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
#include "platform_install_management.h"
#include "lib/crc32_core.inc"
#include "kstring.h"

extern unsigned ata_commands;
unsigned ata_provider_calls;
extern int ata_changed_identity;
enum { ROOT_BLOCKS = 4000, CAPACITY = PM_ROOT_START + ROOT_BLOCKS };

static int ata_failed(const char *stage, int rc)
{
    kprintf(7, "ATA failed=%s rc=%d\r\n", stage, rc);
    return rc;
}

/* Replacement guest report. */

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

static int ata_prepare(const KernelAPI *api, int unit, const char *device, u32 *handle)
{
    static u8 map[4][512];
    struct install_identity identity;
    InstallPlanV1 plan = {
        .version = 1, .size = sizeof(plan), .sector_bytes = 512, .capacity = CAPACITY, .raw_unit = unit,
        .original_table_sectors = 2, .lba0_sectors = 1, .map = {1,1,PM_MAP_SECTORS,1},
        .boot_hfs = {2,PM_HFS_START,PM_HFS_SECTORS,2},
        .root_ext2 = {3,PM_ROOT_START,ROOT_BLOCKS,3}
    };
    int rc = platform_install_medium()->identify(unit, &identity);
    if (rc) return ata_failed("identify", rc);
    plan.serial_crc = identity.serial_crc;
    plan.original_table_crc = crc32_core_final(crc32_core_update(CRC32_INIT, map, 1024));
    unsigned before = ata_commands;
    int free_rc = api->ext2_format_at(unit, PM_ROOT_START, ROOT_BLOCKS);
    /* The asynchronous USB startup message shares this serial console. */
    unsigned flags = irq_save();
    kprintf(7, "ATA free=%d writes=%u\r\n", free_rc, ata_commands-before);
    irq_restore(flags);
    rc = api->install_begin(&plan, handle);
    if (rc) return ata_failed("install_begin", rc);
    before = ata_commands;
    int short_at = api->ext2_format_at(unit, PM_ROOT_START, 2880);
    int short_hd = api->ext2_format(unit, 2880);
    int owner = res_owner_get();
    res_owner_set(owner+1);
    /* Exercise the reservation itself while the shell belongs to another owner. */
    int other_at = ext2_format_at(unit, PM_ROOT_START, ROOT_BLOCKS);
    int other_hd = ext2_format(unit, ROOT_BLOCKS);
    res_owner_set(owner);
    kprintf(7, "ATA active=%d,%d other=%d,%d writes=%u\r\n",
            short_at, short_hd, other_at, other_hd, ata_commands-before);
    rc = api->ext2_format(unit, ROOT_BLOCKS);
    if (rc) return ata_failed("format", rc);
    pm_apm_header(map[0], CAPACITY);
    pm_apm_entry(map[1], 3, &plan.map);
    pm_apm_entry(map[2], 3, &plan.boot_hfs);
    pm_apm_entry(map[3], 3, &plan.root_ext2);
    rc = platform_ide_write_sectors(unit, 0, 1, map[0]);
    if (rc) return ata_failed("header", rc);
    rc = platform_ide_write_sectors(unit, 1, 3, map[1]);
    if (rc) return ata_failed("map", rc);
    rc = api->install_rescan(*handle);
    if (rc) return ata_failed("rescan", rc);
    rc = api->sys_mount("/hd0", device, "ext2");
    if (rc) return ata_failed("mount", rc);
    rc = api->sys_umount_checked("/hd0");
    return rc ? ata_failed("umount", rc) : 0;
}

/* Read after the last format: its timestamps are what the host sees. */
static int ata_metadata(int unit)
{
    static u8 blocks[16 * 512] __attribute__((aligned(4)));
    int rc = ide_read_sectors(unit, 0, 4, blocks);
    u32 crc = crc32_core_update(CRC32_INIT, blocks, 4 * 512);
    for (unsigned i = 0; !rc && i < ROOT_BLOCKS; i += 16) {
        rc = ide_read_sectors(unit, PM_ROOT_START + i, 16, blocks);
        crc = crc32_core_update(crc, blocks, sizeof(blocks));
    }
    if (rc) return ata_failed("metadata", rc);
    kprintf(7, "ATA metadata=%08x\r\n", crc32_core_final(crc));
    return 0;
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
    if (!rc && !deny && info.total_sectors == REPLACE_CAPACITY && !kstrcmp(info.model, "QEMU HARDDISK")) {
        (void)ata_replace_report(api, unit);
        return;
    }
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
        kprintf(7, "ATA unreserved=%d,%d child=%d provider_calls=%u\r\n",
                one, many, child, ata_provider_calls);
        return;
    }
    u32 handle;
    if (ata_prepare(api, unit, device, &handle)) return;
    for (unsigned i = 0; i < 1024; ++i) payload[i] = i * 37 + (i >> 8) + 13;
    int one = api->ide_write_sector(unit, 96, payload);
    unsigned before = ata_commands;
    int many = api->ide_write_sectors(unit, 64, 2, payload);
    kprintf(7, "ATA commands=%u\r\n", ata_commands - before);
    int range = api->ide_write_sectors(unit, PM_ROOT_START - 1, 2, payload);
    kprintf(7, "ATA writes=%d,%d range=%d\r\n", one, many, range);
    const unsigned sectors[] = {96, 64, 65};
    for (unsigned i = 0; i < 3; ++i) {
        rc = api->ide_read_sector(unit, sectors[i], check + 1);
        kprintf(7, "ATA read=%u equal=%d\r\n", sectors[i],
                !rc && !memcmp(check + 1, payload + (i == 2 ? 512 : 0), 512));
    }
    rc = api->install_end(handle, OS32_INSTALL_END_COMMIT);
    if (rc) { ata_failed("commit", rc); return; }
    struct install_identity id;
    if (platform_install_medium()->identify(unit, &id)) { ata_failed("retry-id", -1); return; }
    u8 table[2048];
    if (ide_read_sectors(unit, 0, 4, table)) { ata_failed("retry-table", -1); return; }
    InstallPlanV1 plan = {
        .version = 1, .size = sizeof(plan), .sector_bytes = 512, .capacity = CAPACITY, .raw_unit = unit,
        .serial_crc = id.serial_crc, .original_table_sectors = 4,
        .original_table_crc = crc32_core_final(crc32_core_update(CRC32_INIT, table, sizeof(table))),
        .map = {1,1,PM_MAP_SECTORS,1}, .boot_hfs = {2,PM_HFS_START,PM_HFS_SECTORS,2},
        .root_ext2 = {3,PM_ROOT_START,ROOT_BLOCKS,3}
    };
    Device *old = dev_find(device);
    rc = api->install_begin(&plan, &handle);
    if (rc) { ata_failed("retry-begin", rc); return; }
    kprintf(7, "ATA end=%d\r\n", api->install_end(handle, OS32_INSTALL_END_ABORT));
    before = ata_commands;
    int stale = dev_blk_write_lba(old, 0, 1, payload);
    kprintf(7, "ATA stale=%d writes=%u\r\n", stale < 0, ata_commands-before);
    int live = 0;
    for (int i = 0; i < 3; ++i) {
        rc = api->ext2_format(unit, ROOT_BLOCKS);
        if (!rc) rc = api->sys_mount("/hd0", device, "ext2");
        if (!rc && i == 0) {
            /* The reservation has ended. Only the mounted range blocks this write. */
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
    if (ata_metadata(unit)) return;
    kprintf(7, "ATA retry=0 heap=stable\r\n");
    if (unit == 1) {
        rc = api->install_begin(&plan, &handle);
        if (rc) { ata_failed("identity-begin", rc); return; }
        ata_changed_identity = 1;
        rc = api->ext2_format(unit, ROOT_BLOCKS);
        kprintf(7, "ATA identity=%d\r\n", rc);
    }
}
