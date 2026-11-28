#if PM_PRODUCT_BOOT
#include "product_boot.h"
#endif
#include "apm.h"
#include "platform_ext2.h"
#include "sys/dev/ata/ide.h"
#include "sys/fs/ext2/ext2.h"
#include "ext2_medium_contract.h"

static const char *const names[IDE_MAX_DRIVES] = {"hd0", "hd1", "hd2", "hd3"};
struct partition_view {
    Device *current, *retired;
    u32 first, generation;
    int writable;
};
static struct partition_view views[IDE_MAX_DRIVES];
static Device view;

static int view_lba(Device *dev, u32 offset, int count, u32 *lba)
{
    if (dev != views[dev->bus_id].current || count <= 0 || offset > dev->total_sects || (u32)count > dev->total_sects - offset)
        return IDE_ERR_RANGE;
    *lba = views[dev->bus_id].first + offset;
    return IDE_OK;
}

static int view_read(Device *dev, u32 offset, int count, void *buf)
{
    u32 lba;
    int rc = view_lba(dev, offset, count, &lba);
    return rc ? rc : ide_read_sectors(dev->bus_id, lba, count, buf);
}

static int view_write(Device *dev, int offset, int count, const void *buf)
{
    u32 lba;
    if (!views[dev->bus_id].writable || dev != views[dev->bus_id].current) return IDE_ERR_RANGE;
    int rc = view_lba(dev, (u32)offset, count, &lba);
    if (rc) return rc;
#if OS32_FEATURE_IDE
    return ide_install_write(dev->bus_id, lba, count, buf);
#else
    return ide_write_sectors(dev->bus_id, lba, count, buf);
#endif
}

static Device view = {
    .type = DEV_BLOCK, .bus_type = DEV_BUS_IDE, .sect_size = 512,
    .blk_read_u32 = view_read, .blk_write = view_write
};

const char *pm_partition_name(unsigned unit)
{
    return unit < IDE_MAX_DRIVES ? names[unit] : 0;
}

int pm_partition_register(int unit, u32 capacity, u32 number)
{
    const char *name = pm_partition_name(unit);
    if (!name || dev_find(name)) return EXT2_ERR_INVAL;
    struct pm_partition part;
    int rc = pm_apm_root(unit, capacity, number, &part);
    if (rc) return rc;
#if PM_PRODUCT_BOOT
    if (number != pm_expected_plan.root_partition || part.start != pm_expected_plan.root_start ||
        part.sectors != pm_expected_plan.root_sectors) return EXT2_ERR_INVAL;
#endif
    view.name = name;
    views[unit].first = part.start;
    view.bus_id = unit;
    view.total_sects = part.sectors;
    rc = dev_register(&view);
    if (!rc) views[unit].current = &view;
    return rc;
}

void pm_partition_enable_writes(void)
{
    views[view.bus_id].writable = views[view.bus_id].current == &view && dev_find(view.name) == &view;
}

int platform_ext2_resolve(int logical_drive, Device **dev, u32 *base, u32 *len)
{
    const struct ext2_medium_ops *loop = ext2_loop_medium(logical_drive);
    if (loop) {
        int rc = loop->find_part(logical_drive, base, len);
        if (!rc) *dev = loop->dev(logical_drive);
        return rc;
    }
    if ((unsigned)logical_drive >= IDE_MAX_DRIVES) return EXT2_ERR_NOPART;
    Device *current = views[logical_drive].current;
    if (!current || dev_find(names[logical_drive]) != current) return EXT2_ERR_NOPART;
    *dev = current;
    *base = 0;
    *len = current->total_sects;
    return EXT2_OK;
}

#if OS32_FEATURE_IDE
#include "install_backend.h"
#include "kmalloc.h"

int pm_install_view_unit(unsigned logical, u32 *unit)
{
    if (logical >= IDE_MAX_DRIVES) return 0;
    Device *current = views[logical].current;
    if (!current || dev_find(names[logical]) != current) return 0;
    *unit = current->bus_id;
    return 1;
}

int pm_install_is_view(Device *dev)
{
    return dev && (unsigned)dev->bus_id < IDE_MAX_DRIVES && dev == views[dev->bus_id].current;
}

int pm_install_resolve(Device *dev, u32 lba, u32 count, u32 *unit,
                       u32 *physical, u32 *generation)
{
    if (!dev || dev->bus_type != DEV_BUS_IDE) return 0;
    if ((unsigned)dev->bus_id >= IDE_MAX_DRIVES) return OS32_ERR_INVAL;
    struct partition_view *v = &views[dev->bus_id];
    if (dev->blk_read_u32 == view_read && dev != views[dev->bus_id].current) return OS32_ERR_STALE;
    if (lba > dev->total_sects || count > dev->total_sects-lba) return IDE_ERR_RANGE;
    *unit = dev->bus_id;
    *physical = dev == v->current ? v->first+lba : lba;
    *generation = dev == v->current ? v->generation : 0;
    return 1;
}

void pm_install_invalidate(u32 unit)
{
    struct partition_view *v = &views[unit];
    if (!v->current || dev_find(names[unit]) != v->current) return;
    dev_unregister(v->current);
    if (v->current != &view) v->retired = v->current;
    v->current = 0;
    v->writable = 0;
}

int pm_install_bind(const InstallPlanV1 *p, u32 generation)
{
    u32 unit = p->raw_unit;
    struct partition_view *v = &views[unit];
    Device *registered = dev_find(names[unit]);
    if (registered)
        return registered == v->current && v->generation == generation ? 0 : OS32_ERR_BUSY;
    Device *next = kmalloc(sizeof(*next));
    if (!next) return OS32_ERR_NOSPC;
    *next = view;
    next->name = names[unit];
    next->bus_id = unit;
    next->total_sects = p->root_ext2.sectors;
    if (dev_register(next)) {
        kfree(next);
        return OS32_ERR_BUSY;
    }
    if (v->retired) kfree(v->retired);
    *v = (struct partition_view){.current = next, .generation = generation,
                                 .first = p->root_ext2.start_lba};
    return 0;
}

void pm_install_publish(u32 unit)
{
    views[unit].writable = 0;
}

void pm_format_publish(u32 unit, u32 handle)
{
    struct partition_view *v = &views[unit];
    v->writable = v->current && dev_find(names[unit]) == v->current &&
                  v->current->bus_id == (int)unit && v->generation == handle;
}
#endif
