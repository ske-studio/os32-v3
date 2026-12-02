#include "kprintf.h"

extern u32 ata_first_pa;
extern void ata_wait_probe(void);

extern int ata_hide_disk;

static u32 ata_hash(const u8 *bytes)
{
    u32 hash = 2166136261U;
    for (int i = 0; i < 512; ++i) hash = (hash ^ bytes[i]) * 16777619U;
    return hash;
}

static void ata_rescan_report(Device *parent)
{
    int rc = pm_partition_register(0, parent->total_sects, 2);
    if (rc) {
        kprintf(7, "ATA failed=partition rc=%d\r\n", rc);
        return;
    }
    Device *view = dev_find("hd0");
    for (int phase = 0; phase < 3; ++phase) {
        if (phase) {
            ata_hide_disk = phase == 1;
            ide_detect_devices();
        }
        unsigned present = 0, registered = 0;
        char name[] = "hd0";
        for (int unit = 0; unit < IDE_MAX_DRIVES; ++unit) {
            name[2] = '0' + unit;
            if (dev_raw_disk(unit)) present |= 1U << unit;
            if (dev_find(name)) registered |= 1U << unit;
        }
        u8 bytes[512];
        Device *raw = dev_raw_disk(0);
        int read = dev_blk_read_lba(view, 3, 1, bytes);
        u32 hash = read ? 0 : ata_hash(bytes);
        int bound = dev_blk_read_lba(view, view->total_sects, 1, bytes);
        kprintf(7, "ATA rescan=%d raw=%u public=%u fixed=%d view=%d sectors=%u read=%d hash=%08x bound=%d\r\n",
                phase, present, registered, raw == parent,
                view != parent && view == dev_find("hd0") && view->priv == parent,
                view->total_sects, read, hash, bound);
    }
}

static void ata_read_report(void)
{
    unsigned present = 0, registered = 0;
    char name[] = "hd0";
    for (int unit = 0; unit < IDE_MAX_DRIVES; ++unit) {
        name[2] = '0' + unit;
        if (dev_raw_disk(unit)) present |= 1U << unit;
        if (dev_find(name)) registered |= 1U << unit;
    }
    kprintf(7, "ATA present=%u registered=%u\r\n", present, registered);
    IdeInfo info;
    if (!dev_block_ioctl(dev_raw_disk(0), DEV_BLOCK_INFO, &info)) {
        kprintf(7, "ATA model=%s sectors=%u\r\n", info.model, info.total_sectors);
        const unsigned lbas[] = {0, 1024, 2047};
        u8 bytes[513] __attribute__((aligned(2)));
        for (unsigned n = 0; n < 3; ++n) {
            int rc = dev_raw_read_one(0, lbas[n], bytes + 1);
            u32 hash = rc ? 0 : ata_hash(bytes + 1);
            kprintf(7, "ATA lba=%u rc=%d hash=%08x\r\n", lbas[n], rc, hash);
        }
        ata_rescan_report(dev_raw_disk(0));
    }
    kprintf(7, "ATA done\r\n");
}
