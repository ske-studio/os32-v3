#include "ide.h"
#include "dev.h"
#include "platform_device.h"
_Static_assert((int)DEV_BLOCK_ATA_GEOM > (int)DEV_BLOCK_WRITE_ONE, "ATA ioctl number must follow the common block commands");

static int read_many(Device *dev, u32 lba, int count, void *dst)
{
    return ide_install_read_many(dev->bus_id, lba, count, dst);
}

static int write_many(Device *dev, u32 lba, int count, const void *src)
{
    return ide_install_write(dev->bus_id, lba, count, src);
}

static int disk_ioctl(Device *dev, int cmd, void *arg)
{
    unsigned unit = dev->bus_id;
    IdeInfo info;
    int rc;
    switch (cmd) {
    case DEV_BLOCK_GEOMETRY:
        rc = ide_get_info(unit, &info);
        if (!rc) *(struct platform_disk_geometry *)arg = (struct platform_disk_geometry){
            info.total_sectors, info.cylinders, info.heads, info.sectors, info.phys_sector_size};
        return rc;
    case DEV_BLOCK_INFO:
        return ide_get_info(unit, arg);
    case DEV_BLOCK_IDENTIFY: {
        struct dev_identify *id = arg;
        return ide_install_identify(unit, &id->info, id->serial);
    }
    case DEV_BLOCK_ATA_GEOM: {
        IdeGeom g;
        rc = ide_get_geom(unit, &g);
        if (!rc) *(struct dev_ata_geom *)arg = (struct dev_ata_geom){
            g.def_cyl, g.def_heads, g.def_spt, g.cur_cyl, g.cur_heads, g.cur_spt,
            g.w49, g.w53, g.total, ide_addr_mode_of(unit)};
        return rc;
    }
    case DEV_BLOCK_RANGE: {
        struct dev_range *r = arg;
        return ide_range_ok(unit, r->lba, r->count);
    }
    case DEV_BLOCK_READ_ONE: {
        struct dev_one *r = arg;
        return ide_install_read(unit, r->lba, r->dst);
    }
    case DEV_BLOCK_WRITE_ONE: {
        struct dev_one *r = arg;
        return ide_write_one(unit, r->lba, r->src);
    }
    case DEV_BLOCK_ATA_CHECK_FLUSH:
        return ide_check_flush(unit);
    case DEV_BLOCK_FLUSH:
        return ide_install_flush(unit);
    default:
        return -1;
    }
}

static Device parents[IDE_MAX_DRIVES];
static const char *const names[] = {"hd0", "hd1", "hd2", "hd3"};
static Device public_disks[IDE_MAX_DRIVES];

Device *ide_probe_device(unsigned unit)
{
    if (unit >= IDE_MAX_DRIVES) return 0;
    Device *d = &parents[unit];
    d->bus_id = unit;
    d->ioctl = disk_ioctl;
    return d;
}

int ide_detect_devices(void)
{
    static int hpa_boot_done;
    int found = ide_init();
    for (unsigned i = 0; i < IDE_MAX_DRIVES; ++i) {
        Device *d = ide_probe_device(i);
        IdeInfo info;
        dev_bind_raw_disk(i, 0);
        if (ide_get_info(i, &info)) continue;
        *d = (Device){.type = DEV_BLOCK, .bus_type = DEV_BUS_IDE, .bus_id = i,
            .sect_size = SYS_HDD_SECTOR_SIZE, .total_sects = info.total_sectors,
            .cyls = info.cylinders, .heads = info.heads, .spt = info.sectors,
            .blk_read_u32 = read_many, .blk_write_u32 = write_many, .ioctl = disk_ioctl};
        dev_bind_raw_disk(i, d);
        if (!hpa_boot_done && ide_hpa_lift(i)) {
            ide_get_info(i, &info);
            d->total_sects = info.total_sectors;
            d->cyls = info.cylinders;
        }
    }
    hpa_boot_done = 1;
    return found;
}

/* PC-98's public read retains the signed callback boundary. */
static int public_read(Device *d, int lba, int count, void *dst)
{
    Device *parent = dev_raw_disk(d->bus_id);
    return parent ? parent->blk_read_u32(parent, lba, count, dst) : IDE_ERR_NO_DRIVE;
}

static int public_write(Device *d, u32 lba, int count, const void *src)
{
    Device *parent = dev_raw_disk(d->bus_id);
    return parent ? parent->blk_write_u32(parent, lba, count, src) : IDE_ERR_NO_DRIVE;
}

void dev_register_hdd(int unit)
{
    Device *parent = dev_raw_disk(unit);
    if (!parent || dev_find(names[unit])) return;
    Device *d = &public_disks[unit];
    *d = *parent;
    d->name = names[unit];
    d->blk_read = public_read;
    d->blk_read_u32 = 0;
    d->blk_write_u32 = public_write;
    dev_register(d);
}
