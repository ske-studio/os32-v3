#include "../../../fs/ide_limits.h"
#include "../../../fs/ext2/ext2_priv.h"
#include "ext2_medium_contract.h"
#include "ide_contract.h"
#include "platform_device.h"
#include "bootinfo.h"   /* BOOTINFO_GEOM_BIOS */
#include "kprintf.h"

#include "pc98pt.h"
#include "platform_ext2.h"

#define EXT2_DEVICE_NAME_CAP 8

/* ======================================================================== */
/*  パーティションテーブル解析                                               */
/* ======================================================================== */

Device *ext2_dev_for(int ide_drive)
{
    char devname[EXT2_DEVICE_NAME_CAP];
    devname[0] = 'h';
    devname[1] = 'd';
    int unit = (unsigned)ide_drive <= 255 ? VFS_HD_UNIT(ide_drive) : VFS_MOUNT_DEV_ID(ide_drive);
    devname[2] = (char)('0' + unit);
    devname[3] = '\0';
    return dev_find(devname);
}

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

static int platform_part_resolve(int unit, unsigned number, u32 *base, u32 *len,
                                 int formatting, int *later)
{
    return resolve_entry(unit, number, base, len, formatting, later, NULL);
}

int platform_fat_part(int unit, unsigned number, int formatting, struct fat_part *out)
{
    return resolve_entry(unit, number, NULL, NULL, formatting, NULL, out);
}

/* 区画表を読む共通部。geom_src (NULL 可) にどちらの幾何で CHS を LBA にしたか
 * (BOOTINFO_GEOM_BIOS / BOOTINFO_GEOM_IDENTIFY) を返す。legacy (NULL 可) は
 * NOPART のとき「旧配置の OS32 項目があった」なら 1。 */
static int ext2_find_partition_ex(int ide_drive, u32 *out_start, u32 *out_len,
                                  int *geom_src, int *legacy, int formatting)
{
    u8 pt_sect[PC98PT_SECTOR_SIZE];
    u16 heads, spt;
    unsigned long start, len;
    struct platform_disk_geometry info;
    Device *dev;
    int src;

    if (legacy) *legacy = 0;
    if (!out_start || !out_len) return EXT2_ERR_INVAL;
    if (dev_block_ioctl(dev_raw_disk(ide_drive & FS_IDE_DRIVE_ID_MASK), DEV_BLOCK_GEOMETRY, &info) != IDE_OK) return EXT2_ERR_IO;

    dev = ext2_dev_for(ide_drive);
    if (!dev) return EXT2_ERR_IO;

    /* 区画表 (LBA 1)。**読めなければ失敗** — 以前はここで LBA 1088 を仮定し、
     * format はその位置から書き始めた (F12)。 */
    if (dev_blk_read_lba(dev, PC98PT_LBA, 1, pt_sect) != 0) return EXT2_ERR_IO;

    /* 区画表の CHS は BIOS 幾何で書かれている (IPL と同じ)。ATA の IDENTIFY と
     * 違う機械がある (実機 8GB: BIOS 未測定、IDENTIFY 16/63。F4)。 */
    src = bootinfo_part_geom(ide_drive, &heads, &spt);
    if (src < 0) return EXT2_ERR_NOPART;
    if (geom_src) *geom_src = src;

    if (formatting && src != BOOTINFO_GEOM_BIOS) return EXT2_ERR_NOPART;
    int rc = pc98pt_find_os32(pt_sect, heads, spt, info.total_sectors,
                         (int *)0, &start, &len);
    if (rc != PC98PT_OK) {
        if (formatting && rc == PC98PT_ERR_RANGE &&
            !pc98pt_os32_is_legacy(pt_sect, heads, spt, info.total_sectors))
            return EXT2_ERR_INVAL;
        if (legacy)
            *legacy = pc98pt_os32_is_legacy(pt_sect, heads, spt, info.total_sectors);
        return EXT2_ERR_NOPART;
    }

    *out_start = (u32)start;
    *out_len = (u32)len;
    return EXT2_OK;
}

int ext2_find_partition(int ide_drive, u32 *out_start, u32 *out_len)
{
    return ext2_find_partition_ex(ide_drive, out_start, out_len, (int *)0, (int *)0, 0);
}

int ext2_find_partition_src(int ide_drive, u32 *out_start, u32 *out_len,
                            int *geom_src)
{
    return ext2_find_partition_ex(ide_drive, out_start, out_len, geom_src, (int *)0, 0);
}

int platform_ext2_resolve(int ide_drive, Device **dev, u32 *base, u32 *len)
{
    int ret;
    const struct ext2_medium_ops *loop = ext2_loop_medium(ide_drive);
    if (loop) {
        ret = loop->find_part(ide_drive, base, len, NULL);
        if (ret == EXT2_OK) *dev = loop->dev(ide_drive);
        return ret;
    }
    if ((unsigned)ide_drive <= 255 && VFS_HD_PART(ide_drive)) {
        *dev = ext2_dev_for(ide_drive);
        if (!*dev) return EXT2_ERR_IO;
        return platform_part_resolve(VFS_HD_UNIT(ide_drive), VFS_HD_PART(ide_drive), base, len, 0, NULL);
    }
    if (ide_drive < 0 || ide_drive >= VFS_DEV_UNIT_MAX) return EXT2_ERR_IO;
    if (!dev_raw_disk(ide_drive)) return EXT2_ERR_IO;

    /* Device API ポインタを取得 */
    *dev = ext2_dev_for(ide_drive);
    if (!*dev) return EXT2_ERR_IO;

    /* 区画表から (開始, 長さ) を得る。見つからない / 読めないならマウントしない */
    {
        int src = 0, legacy = 0;
        ret = ext2_find_partition_ex(ide_drive, base, len,
                                     &src, &legacy, 0);
        if (ret == EXT2_ERR_NOPART && legacy) {
            /* v63 までの OS32 が書いた旧配置。v64 は読まない (票 段 1-4) ので、
             * NOPART だけでは直し方が分からない — 何をすればよいかを出す (Opus M2) */
            kprintf(KLOG_LEGACY_LIGHT_RED, "[EXT2] hd%d: partition table is in the pre-v64 OS32 layout; "
                          "migrate it (host: make nhd-migrate-pt) or reinstall\n",
                    ide_drive & FS_IDE_DRIVE_ID_MASK);
        }
        if (ret != EXT2_OK) return ret;
        /* どちらの幾何で区画の位置を決めたか (BIOS が無いと IDENTIFY に落ちる。m3) */
        kprintf(KLOG_ATTR, "[EXT2] hd%d: partition LBA %u +%u (CHS geometry from %s)\n",
                ide_drive & FS_IDE_DRIVE_ID_MASK, *base, *len,
                src == BOOTINFO_GEOM_BIOS ? "BIOS" : "IDENTIFY");
    }
    return EXT2_OK;
}

static int ide_total_sectors(int drv, u32 *out)
{
    struct platform_disk_geometry info;
    if (dev_block_ioctl(dev_raw_disk(drv & FS_IDE_DRIVE_ID_MASK), DEV_BLOCK_GEOMETRY, &info) != IDE_OK) return EXT2_ERR_IO;
    *out = info.total_sectors;
    return EXT2_OK;
}

static int ide_find_part(int ide_drive, u32 *start, u32 *len, int *later)
{
    int src = 0;
    if ((unsigned)ide_drive <= 255 && VFS_HD_PART(ide_drive))
        return platform_part_resolve(VFS_HD_UNIT(ide_drive), VFS_HD_PART(ide_drive), start, len, 1, later);
    int ret = ext2_find_partition_ex(ide_drive, start, len, &src, NULL,
                                     (unsigned)ide_drive < VFS_DEV_UNIT_MAX);
    if (ret != EXT2_OK) return ret;
    /* 区画表の位置を IDENTIFY の幾何で読んだだけのときは書かない (m3)。
     * BIOS の幾何と違えば別の場所を指している (F4)。 */
    if (src != BOOTINFO_GEOM_BIOS) {
        kprintf(KLOG_LEGACY_LIGHT_RED, "[EXT2] format: no BIOS geometry for hd%d; "
                      "refusing to write\n", ide_drive & FS_IDE_DRIVE_ID_MASK);
        return EXT2_ERR_INVAL;
    }
    return EXT2_OK;
}

static int disk_present(int unit)
{
    return dev_raw_disk(unit & FS_IDE_DRIVE_ID_MASK) != 0;
}

static int disk_range_ok(int unit, u32 lba, u32 count)
{
    struct dev_range r = {lba, count};
    return dev_block_ioctl(dev_raw_disk((unsigned)unit <= 255 ? VFS_HD_UNIT(unit) : unit), DEV_BLOCK_RANGE, &r) == 1;
}

const struct ext2_medium_ops ext2_medium_ide_ops = {
    .present = disk_present,
    .total_sectors = ide_total_sectors,
    .find_part = ide_find_part,
    .range_ok = disk_range_ok,
    .dev = ext2_dev_for,
    .after_write = ext2_read_cache_reset,
    .min_lba = EXT2_FMT_MIN_LBA,
};
