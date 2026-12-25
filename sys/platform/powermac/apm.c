/* Apple Partition Map entries use big-endian block counts and LBAs.
 * Apple TN1189, "How the ROM Loads SCSI and ATA Drivers".
 * FreeBSD sys/geom/part/g_part_apm.c, g_part_apm_probe/read. */
#include "apm.h"
#if PM_PRODUCT_BOOT
#include "product_boot.h"
#endif
#include "dev.h"
#include "platform_device.h"
#include "sys/fs/ext2/ext2.h"
#include "kstring.h"

static u32 apm_word(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static int apm_entry(int unit, u32 capacity, u32 number, struct pm_partition *root, int boot, int *later, struct fat_part *out)
{
    /* The firmware map normally reserves 63 sectors. Bound boot storage. */
    struct pm_partition parts[PM_APM_MAX_ENTRIES];
    u8 block[512];
    u32 count = 1;
    int fat = 0;
    u32 first = 0;
    if (!number || capacity < 2) return EXT2_ERR_NOPART;
    if (dev_raw_read_one(unit, 0, block)) return EXT2_ERR_IO;
    if (block[0] != 'E' || block[1] != 'R' || block[2] != 2 || block[3] ||
        apm_word(block + 4) != capacity) return EXT2_ERR_NOPART;
    for (u32 i = 0; i < count; ++i) {
        if (dev_raw_read_one(unit, i + 1, block)) return EXT2_ERR_IO;
        if (block[0] != 'P' || block[1] != 'M' || !block[48]) return EXT2_ERR_NOPART;
        u32 entries = apm_word(block + 4);
        if (!i) count = entries;
        if (count != entries || !count || count >= capacity ||
            count > sizeof(parts) / sizeof(parts[0])) return EXT2_ERR_NOPART;
        if (count < number) return boot ? EXT2_ERR_NOPART : EXT2_ERR_NOTFOUND;
        u32 start = apm_word(block + 8), sectors = apm_word(block + 12);
        if (!start || !sectors || start >= capacity || sectors > capacity - start)
            return out ? EXT2_ERR_INVAL : EXT2_ERR_NOPART;
#if PM_PRODUCT_BOOT
        if (boot && pm_boot_plan()->boot_partition == i+1 &&
            kstrncmp((char *)block+48, "Apple_HFS", 32)) return EXT2_ERR_NOPART;
        if (boot && pm_boot_plan()->boot_partition > count) return EXT2_ERR_NOPART;
#endif
        int is_map = !kstrncmp((char *)block + 48, "Apple_partition_map", 32);
        if (is_map != (i == 0) || (is_map && (start != 1 || sectors < count)))
            return EXT2_ERR_NOPART;
        int unix_part = !kstrncmp((char *)block + 48, "Apple_UNIX_SVR2", 32);
        if (!first && unix_part) first = i + 1;
        if (i + 1 == number && !unix_part) {
            fat = !kstrncmp((char *)block + 48, "DOS_FAT_16", 32) ||
                  !kstrncmp((char *)block + 48, "DOS_FAT_32", 32);
            if (boot || !fat) return EXT2_ERR_NOPART;
            if (out) *out = (struct fat_part){start, sectors, 255, 63,
                !kstrncmp((char *)block + 48, "DOS_FAT_32", 32)};
        }
        for (u32 j = 0; j < i; ++j)
            if (start < parts[j].start + parts[j].sectors && parts[j].start < start + sectors)
                return out ? EXT2_ERR_INVAL : EXT2_ERR_NOPART;
        parts[i] = (struct pm_partition){start, sectors};
    }
    if (out) return fat ? 0 : EXT2_ERR_FAT;
    if (fat) return EXT2_ERR_FAT;
    struct pm_partition selected = parts[number - 1];
    if (selected.sectors < EXT2_MIN_PART_SECTORS) return EXT2_ERR_NOPART;
    if (later) *later = number != first;
    if (!boot) {
        *root = selected;
        return EXT2_OK;
    }
    if (dev_raw_read_one(unit, selected.start + EXT2_SUPER_LBA, block)) return EXT2_ERR_IO;
    if (block[EXT2_SB_MAGIC_OFF] != (EXT2_SUPER_MAGIC & 0xff) ||
        block[EXT2_SB_MAGIC_OFF + 1] != (EXT2_SUPER_MAGIC >> 8)) return EXT2_ERR_MAGIC;
    *root = selected;
    return EXT2_OK;
}

int pm_apm_root(int unit, u32 capacity, u32 number, struct pm_partition *root)
{
    return apm_entry(unit, capacity, number, root, 1, NULL, NULL);
}

int platform_fat_part(int unit, unsigned number, int formatting, struct fat_part *out)
{
    Device *raw = dev_raw_disk(unit);
    if (!raw) return EXT2_ERR_IO;
    int rc = apm_entry(unit, raw->total_sects, number, NULL, 0, NULL, out);
    if (!rc && formatting && out->start < EXT2_FMT_MIN_LBA) return EXT2_ERR_INVAL;
    return rc;
}

int platform_part_resolve(int unit, u32 number, u32 *start, u32 *len, int *later)
{
    struct pm_partition part;
    Device *raw = dev_raw_disk(unit);
    if (!raw || !number || number > 63) return EXT2_ERR_NOPART;
    int rc = apm_entry(unit, raw->total_sects, number, &part, 0, later, NULL);
    if (rc) return rc;
    *start = part.start;
    *len = part.sectors;
    return EXT2_OK;
}
