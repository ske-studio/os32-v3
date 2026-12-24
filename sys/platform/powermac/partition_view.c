#if PM_PRODUCT_BOOT
#include "product_boot.h"
#endif
#include "apm.h"
#include "sys/fs/vfs.h"
#include "platform_ext2.h"
#include "ide_contract.h"
#include "sys/fs/ext2/ext2_priv.h"
#include "ext2_medium_contract.h"

static const char *const names[IDE_MAX_DRIVES] = {"hd0", "hd1", "hd2", "hd3"};
struct partition_view {
    Device *current, *retired;
    u32 first, generation;
    int writable;
};
static struct partition_view views[IDE_MAX_DRIVES];

static Device view = {.type = DEV_BLOCK, .bus_type = DEV_BUS_IDE, .sect_size = 512};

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
    if (number != pm_boot_plan()->root_partition || part.start != pm_boot_plan()->root_start ||
        part.sectors != pm_boot_plan()->root_sectors) return EXT2_ERR_INVAL;
#endif
    view.priv = dev_raw_disk(unit);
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

u32 platform_ext2_physical(int drive, u32 base)
{
    return VFS_HD_PART(drive) ? base : views[drive].first + base;
}

int platform_ext2_resolve(int logical_drive, Device **dev, u32 *base, u32 *len)
{
    const struct ext2_medium_ops *loop = ext2_loop_medium(logical_drive);
    if (loop) {
        int rc = loop->find_part(logical_drive, base, len, NULL);
        if (!rc) *dev = loop->dev(logical_drive);
        return rc;
    }
    if ((unsigned)logical_drive <= 255 && VFS_HD_PART(logical_drive)) {
        int unit = VFS_HD_UNIT(logical_drive);
        *dev = dev_raw_disk(unit);
        return platform_part_resolve(unit, VFS_HD_PART(logical_drive), base, len, NULL);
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
#include "ide_boot.h"
#include "install_backend.h"
#include "kmalloc.h"

int pm_install_view_unit(unsigned logical, u32 *unit)
{
    if (logical <= 255 && VFS_HD_PART(logical)) {
        *unit = VFS_HD_UNIT(logical);
        return dev_raw_disk(*unit) != 0;
    }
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

int pm_install_resolve(Device *dev, u32 lba, u32 count, int writing, u32 *unit,
                       u32 *physical, u32 *generation, Device **parent, int *ordinary_rc)
{
    if (!dev || dev->bus_type != DEV_BUS_IDE) return 0;
    if ((unsigned)dev->bus_id >= IDE_MAX_DRIVES) return OS32_ERR_INVAL;
    struct partition_view *v = &views[dev->bus_id];
    /* A view keeps the fixed parent descriptor across detection. Admission
     * and recovery still own failed transfers if the medium disappears. */
    if (dev->priv && dev != v->current) return OS32_ERR_STALE;
    *parent = dev == v->current ? dev->priv : dev;
    *ordinary_rc = dev == v->current && (!count || (writing && !v->writable)) ? IDE_ERR_RANGE : 0;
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

static int publish_view(u32 unit, u32 first, u32 sectors, u32 generation, int writable)
{
    struct partition_view *v = &views[unit];
    Device *next = kmalloc(sizeof(*next));
    if (!next) return OS32_ERR_NOSPC;
    *next = view;
    next->priv = dev_raw_disk(unit);
    next->name = names[unit];
    next->bus_id = unit;
    next->total_sects = sectors;
    if (dev_register(next)) {
        kfree(next);
        return OS32_ERR_BUSY;
    }
    if (v->retired) kfree(v->retired);
    *v = (struct partition_view){.current = next, .generation = generation,
                                 .first = first, .writable = writable};
    return 0;
}

int pm_install_bind(const InstallPlanV1 *p, u32 generation)
{
    u32 unit = p->raw_unit;
    struct partition_view *v = &views[unit];
    Device *registered = dev_find(names[unit]);
    if (registered)
        return registered == v->current && v->generation == generation ? 0 : OS32_ERR_BUSY;
    return publish_view(unit, p->root_ext2.start_lba, p->root_ext2.sectors, generation, 0);
}

#if !PM_PRODUCT_BOOT
/* RAM root: hdN is the first OS32 partition of each disk, as on PC-98. It is
 * not mounted here, because the installers refuse a disk in use. */
void pm_media_disks(void)
{
    for (int unit = 0; unit < IDE_MAX_DRIVES; ++unit) {
        Device *raw = dev_raw_disk(unit);
        struct pm_partition part;
        for (u32 number = 2; raw && number <= PM_APM_MAX_ENTRIES; ++number) {
            if (pm_apm_root(unit, raw->total_sects, number, &part)) continue;
            (void)publish_view(unit, part.start, part.sectors, 0, 1);
            break;
        }
    }
}
#endif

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
