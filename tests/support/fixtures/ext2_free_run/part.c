#include "platform_device.h"
#define SECTORS 16384
#include "disk.h"

static int writes;
static void observe(int lba, int n, const u8 *src)
{
    if (src) ++writes;
}

int probe(void)
{
    int type, id;
    OS32_FsInfo info;
    setup_disk();
    FAIL_IF(vfs_dev_parse("hd0p2", &type, &id) || type != VFS_DEV_HD || id != 8,
            "partition id");
    FAIL_IF(vfs_dev_parse("hd3p63", &type, &id) || id != 255, "last partition");
    const char *bad[] = {"hd0p", "hd0p0", "hd0p64", "hd0p2x", "hd4p1", "hd0x"};
    for (unsigned i = 0; i < sizeof(bad)/sizeof(*bad); i++)
        FAIL_IF(!vfs_dev_parse(bad[i], &type, &id), "bad partition");
    FAIL_IF(vfs_mount("/a", "hd0", "ext2"), "legacy mount");
    FAIL_IF(vfs_part_busy(0, BASE - 1, 2) < 0, "raw overlap");
    FAIL_IF(vfs_part_busy(0, 0, BASE) >= 0 || vfs_part_busy(0, SECTORS, 1) >= 0 ||
            vfs_part_busy(1, BASE, 1) >= 0 || vfs_part_busy(0, BASE, 0) >= 0, "disjoint");
    FAIL_IF(vfs_mount("/b", "hd0p1", "ext2") != VFS_ERR_EXIST, "alias");
    writes = 0;
    FAIL_IF(ext2_format(4, 0) != EXT2_ERR_BUSY ||
            ext2_format_at(0, BASE, 512) != EXT2_ERR_BUSY || writes, "busy format");
    for (unsigned size = 287; size <= 297; size++) {
        kmemset(&info, 0xa5, sizeof(info));
        int rc = vfs_fs_info("/a", 0, &info, size);
        if (size < 288) {
            FAIL_IF(!rc || info.size != 0xa5a5a5a5, "short info");
            continue;
        }
        FAIL_IF(rc || info.size != (size < 296 ? size : 296) ||
                kstrcmp(info.dev, "hd0") || !info.total_blocks, "legacy info");
        for (unsigned j = size; j < sizeof(info); ++j)
            FAIL_IF(((u8 *)&info)[j] != 0xa5, "info overrun");
        if (size >= 296)
            FAIL_IF(info.part_start != BASE || info.part_sectors != SECTORS - BASE, "range");
    }
    FAIL_IF(vfs_umount_checked("/a"), "unmount");
    le16_wr(disk[1] + PC98PT_OFF_ECYL, 255);
    u8 *second = disk[1] + PC98PT_ENTRY_SIZE;
    writes = 0;
    FAIL_IF(ext2_format(8, 0) != EXT2_ERR_NOTFOUND ||
            ext2_format(OS32_DRV_HDPART(0, 17), 0) != EXT2_ERR_NOTFOUND ||
            writes, "missing partition");
    le16_wr(second + PC98PT_OFF_SCYL, 256);
    le16_wr(second + PC98PT_OFF_ECYL, 511);
    second[PC98PT_OFF_SID] = 0xa1;
    writes = 0;
    FAIL_IF(ext2_format(8, 0) != EXT2_ERR_FAT || writes, "DOS format");
    struct fat_part fat;
    second[PC98PT_OFF_MID] = 0xa1;
    FAIL_IF(platform_fat_part(0, 2, 1, &fat) || fat.fat32 ||
            fat.start != 8192 || fat.sectors != 8192, "DOS FAT16 range");
    const u8 unsupported[] = {0x81, 0x0b, 0x1b, 0x2b};
    for (unsigned i = 0; i < sizeof unsupported; i++) {
        second[PC98PT_OFF_SID] = unsupported[i];
        FAIL_IF(platform_fat_part(0, 2, 1, &fat) != EXT2_ERR_NOPART ||
                platform_fat_part(0, 2, 0, &fat), "mount only FAT");
    }
    second[PC98PT_OFF_MID] = 0x20;
    second[PC98PT_OFF_SID] = 0xe1;
    FAIL_IF(platform_fat_part(0, 2, 1, &fat) || !fat.fat32, "FAT32 type");
    le16_wr(second + PC98PT_OFF_SCYL, 255);
    FAIL_IF(platform_fat_part(0, 2, 1, &fat) != EXT2_ERR_INVAL || writes,
            "FAT overlaps first partition");
    le16_wr(second + PC98PT_OFF_SCYL, 256);
    second[PC98PT_OFF_MID] = 0;
    second[PC98PT_OFF_SID] = PC98PT_SID_OS32;
    FAIL_IF(ext2_format(0, 8192) || vfs_mount("/a", "hd0", "ext2") ||
            ext2_format(8, 0) || vfs_mount("/b", "hd0p2", "ext2"), "second mount");
    FAIL_IF(vfs_dev_mount_count(0) != 2 || vfs_fs_info("/b", 0, &info, sizeof(info)) ||
            info.part_start != 8192 || info.part_sectors != 8192 ||
            kstrcmp(info.dev, "hd0p2"), "second info");
    OS32_Stat st;
    FAIL_IF(vfs_write("/b/file", "test", 4) < 0 || vfs_stat("/b/file", &st) ||
            st.st_dev != 9 || vfs_umount_checked("/b") || vfs_mount("/b", "hd0p2", "ext2"),
            "second write");
    char buf[4];
    FAIL_IF(vfs_read("/b/file", buf, 4) != 4 || kstrncmp(buf, "test", 4), "second read");
    return 0;
}
