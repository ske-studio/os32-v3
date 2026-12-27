#include "../../../fs/ide_limits.h"
#include "../../../fs/ext2/ext2_priv.h"
#include "ide_contract.h"
#include "platform_device.h"
#include "bootinfo.h"   /* BOOTINFO_GEOM_BIOS */
#include "kprintf.h"

#include "pc98pt.h"

static int resolve_entry(int unit, unsigned number, u32 *base, u32 *len,
                                 int formatting, int *later, struct fat_part *fat)
{
    struct platform_disk_geometry info = {0};
    Device *dev = dev_raw_disk(unit);
    u8 table[PC98PT_SECTOR_SIZE];
    PC98PartEntry entry;
    unsigned long first, sectors;
    u16 heads, spt;
    if (!number || number > PC98PT_MAX_ENTRIES) return EXT2_ERR_NOTFOUND;
    if (!dev || dev_block_ioctl(dev, DEV_BLOCK_GEOMETRY, &info) ||
        dev_blk_read_lba(dev, 0, 1, table)) return EXT2_ERR_IO;
    if (pc98pt_disk_kind(table, info.total_sectors, info.phys_sector_size) != PC98PT_NATIVE)
        return EXT2_ERR_NOPART;
    if (dev_blk_read_lba(dev, PC98PT_LBA, 1, table)) return EXT2_ERR_IO;
    if (pc98pt_get(table, number - 1, &entry) ||
        pc98pt_entry_empty(&entry)) return EXT2_ERR_NOTFOUND;
    unsigned sid = entry.sys_id & 127, mid = entry.bootable & 127;
    if (fat) {
        if (entry.sys_id == PC98PT_SID_OS32) return EXT2_ERR_FAT;
        if (mid < 0x20 || mid > 0x24 || !pc98pt_is_fat(entry.sys_id) ||
            (formatting && sid != 0x21 && sid != 0x61)) return EXT2_ERR_NOPART;
    }
    int src = bootinfo_part_geom(unit, &heads, &spt);
    /* BIOS から見えない 3・4 台目は、fdisk も IDENTIFY の幾何で表を書く。 */
    if (formatting && src != BOOTINFO_GEOM_BIOS && unit < IDE_DRIVES_PER_BANK) return EXT2_ERR_INVAL;
    if (src < 0 || !info.total_sectors ||
        (info.phys_sector_size && info.phys_sector_size != 512) ||
        pc98pt_entry_range(&entry, heads, spt, info.total_sectors, &first, &sectors))
        return fat ? EXT2_ERR_INVAL : EXT2_ERR_NOPART;
    if (fat) {
        unsigned limit = pc98pt_os32_limit(info.total_sectors, heads * spt);
        if (formatting && (first < EXT2_FMT_MIN_LBA || first < (unsigned)heads * spt ||
            (pc98pt_invalid(table, heads, spt, limit, PC98PT_MAX_ENTRIES) & (1u << (number - 1)))))
            return EXT2_ERR_INVAL;
        *fat = (struct fat_part){first, sectors, heads, spt, sid == 0x61};
        return 0;
    }
    if (entry.sys_id != PC98PT_SID_OS32) {
        if (formatting && pc98pt_is_fat(entry.sys_id))
            return EXT2_ERR_FAT;
        return EXT2_ERR_NOPART;
    }
    if (first < EXT2_FMT_MIN_LBA ||
        first + sectors > pc98pt_os32_limit(info.total_sectors, heads * spt))
        return EXT2_ERR_INVAL;
    if (later) {
        int index;
        unsigned long start, length;
        if (pc98pt_find_os32(table, heads, spt, info.total_sectors, &index,
                             &start, &length) != PC98PT_OK) return EXT2_ERR_NOPART;
        *later = number != (unsigned)index + 1;
    }
    *base = first;
    *len = sectors;
    return EXT2_OK;
}

int platform_fat_part(int unit, unsigned number, int formatting, struct fat_part *out)
{
    return resolve_entry(unit, number, NULL, NULL, formatting, NULL, out);
}

int platform_part_resolve(int unit, unsigned number, int formatting,
                          u32 *out_start, u32 *out_len, int *later)
{
    if (number)
        return resolve_entry(unit, number, out_start, out_len, formatting, later, NULL);

    u8 pt_sect[PC98PT_SECTOR_SIZE];
    u16 heads, spt;
    unsigned long start, len;
    struct platform_disk_geometry info;
    Device *dev;
    int src;

    if (!out_start || !out_len) return EXT2_ERR_INVAL;
    if (dev_block_ioctl(dev_raw_disk(unit), DEV_BLOCK_GEOMETRY, &info) != IDE_OK) return EXT2_ERR_IO;

    dev = ext2_dev_for(unit);
    if (!dev) return EXT2_ERR_IO;

    /* 区画表 (LBA 1)。**読めなければ失敗** — 以前はここで LBA 1088 を仮定し、
     * format はその位置から書き始めた (F12)。 */
    if (dev_blk_read_lba(dev, PC98PT_LBA, 1, pt_sect) != 0) return EXT2_ERR_IO;

    /* 区画表の CHS は BIOS 幾何で書かれている (IPL と同じ)。ATA の IDENTIFY と
     * 違う機械がある (実機 8GB: BIOS 未測定、IDENTIFY 16/63。F4)。 */
    src = bootinfo_part_geom(unit, &heads, &spt);
    if (src < 0) return EXT2_ERR_NOPART;

    if (formatting && src != BOOTINFO_GEOM_BIOS) return EXT2_ERR_NOPART;
    int rc = pc98pt_find_os32(pt_sect, heads, spt, info.total_sectors,
                         (int *)0, &start, &len);
    if (rc != PC98PT_OK) {
        if (formatting && rc == PC98PT_ERR_RANGE &&
            !pc98pt_os32_is_legacy(pt_sect, heads, spt, info.total_sectors))
            return EXT2_ERR_INVAL;
        if (!formatting && pc98pt_os32_is_legacy(pt_sect, heads, spt, info.total_sectors))
            kprintf(KLOG_LEGACY_LIGHT_RED, "[EXT2] hd%d: partition table is in the pre-v64 OS32 layout; "
                          "migrate it (host: make nhd-migrate-pt) or reinstall\n",
                    unit);
        return EXT2_ERR_NOPART;
    }
    if (!formatting)
        kprintf(KLOG_ATTR, "[EXT2] hd%d: CHS geometry from %s\n", unit,
                src == BOOTINFO_GEOM_BIOS ? "BIOS" : "IDENTIFY");
    *out_start = (u32)start;
    *out_len = (u32)len;
    return EXT2_OK;
}
