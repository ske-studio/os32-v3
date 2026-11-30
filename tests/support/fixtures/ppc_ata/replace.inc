/* HDD installation design §6, final P1-2. On one foreign raw disk, exercise
 * early and late COMMIT failures and finish a new installation reservation. */
#include "install_access.h"
extern unsigned ata_restore_calls;
extern int ata_fail_super_read;
enum { REPLACE_ROOT = 16384, REPLACE_CAPACITY = PM_ROOT_START + REPLACE_ROOT };

static int ata_replace_report(const KernelAPI *api, int unit)
{
    u8 original[4][512], next[4][512], observed[4][512];
    struct install_identity identity;
    if (ide_read_sectors(unit, 0, 4, original) ||
        platform_install_medium()->identify(unit, &identity)) return ata_failed("replace-id", -1);
    InstallPlanV1 plan = {
        .version = 1, .size = sizeof(plan), .sector_bytes = 512,
        .raw_unit = unit, .capacity = REPLACE_CAPACITY, .serial_crc = identity.serial_crc,
        .original_table_sectors = 4, .lba0_sectors = 1,
        .original_table_crc = crc32_core_final(crc32_core_update(CRC32_INIT, original, sizeof(original))),
        .map = {1, 1, PM_MAP_SECTORS, 1}, .boot_hfs = {2, PM_HFS_START, PM_HFS_SECTORS, 2},
        .root_ext2 = {3, PM_ROOT_START, REPLACE_ROOT, 3}
    };
    pm_apm_header(next[0], REPLACE_CAPACITY);
    pm_apm_entry(next[1], 3, &plan.map);
    pm_apm_entry(next[2], 3, &plan.boot_hfs);
    pm_apm_entry(next[3], 3, &plan.root_ext2);
    for (unsigned step = 0; step < 4; ++step) {
        u32 handle, other;
        struct install_access pending;
        int rc = api->install_begin_replace(&plan, &handle);
        if (!rc) rc = api->ext2_format_at(unit, PM_ROOT_START, REPLACE_ROOT);
        if (!rc) rc = api->ide_write_sector(unit, 0, next[0]);
        if (!rc) rc = api->ide_write_sectors(unit, 1, 3, next[1]);
        if (!rc && step) rc = api->install_rescan(handle);
        if (!rc && step == 1) rc = install_admit(&pending, unit, INSTALL_READ, 0, 1, 0);
        if (rc) return ata_failed("replace-prepare", rc);
        unsigned before = ata_restore_calls;
        ata_fail_super_read = step == 2;
        rc = api->install_end(handle, OS32_INSTALL_END_COMMIT);
        ata_fail_super_read = 0;
        if (step == 3) {
            if (rc || ata_restore_calls != before) return ata_failed("replace-success", rc);
            kprintf(7, "ATA replacement committed\r\n");
            return 0;
        }
        int expected = step == 0 ? OS32_ERR_INVAL : step == 1 ? OS32_ERR_BUSY : OS32_ERR_IO;
        if (rc != expected || ata_restore_calls != before + 1 ||
            api->install_end(handle, OS32_INSTALL_END_ABORT) != OS32_ERR_STALE)
            return ata_failed("replace-commit", rc);
        if (step == 1) {
            if (api->install_begin_replace(&plan, &other) != OS32_ERR_BUSY)
                return ata_failed("replace-quarantine", -1);
            install_complete(&pending);
            install_retry_recovery();
        }
        if (ide_read_sectors(unit, 0, 4, observed) || memcmp(original, observed, sizeof(original)))
            return ata_failed("replace-original", -1);
        kprintf(7, "ATA replacement recovered=%u\r\n", step);
    }
    return -1;
}
