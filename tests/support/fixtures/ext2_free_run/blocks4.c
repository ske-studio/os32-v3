#define SECTORS (513 * 2048 + 64)
#include "disk.h"
#include "ext2_layout.h"

static Ext2Ctx ctx;
static int writes, published;

static void observe(int lba, int n, const u8 *src)
{
    if (!src) return;
    writes++;
    if (lba == published && n == 1) published = -1;
}

extern void write_gui_raw(const void *);

int probe(void)
{
    static u8 data[8192], result[8192];
    const int drive = OS32_DRV_HDPART(0, 2);
    const u32 base = 64;
    const u32 starts[] = {1035, 1049611};
    u32 ino, other;
    Ext2Layout lay;
    Ext2Inode inode;
    setup_disk();
    le16_wr(disk[1] + PC98PT_OFF_ECYL, 1);
    u8 *entry = disk[1] + PC98PT_ENTRY_SIZE;
    kmemcpy(entry, disk[1], PC98PT_ENTRY_SIZE);
    le16_wr(entry + PC98PT_OFF_SCYL, 2);
    le16_wr(entry + PC98PT_OFF_ECYL, SECTORS / BASE - 1);
    FAIL_IF(ext2_layout_format(768 * 2048, EXT2_MAX_GROUPS, 1, &lay) ||
            lay.num_groups != 6 || lay.inodes_count != 49152, "768 MiB layout");
    void *held = kmalloc(kmalloc_free() - 1024);
    writes = 0;
    FAIL_IF(!held || !ext2_format(drive, 0) || writes, "format without workspace");
    kfree(held);
    FAIL_IF(ext2_format(drive, 0), "513 MiB format");
    u8 *sb = disk[base + 2], *gd = disk[base + 8];
    u8 *backup = disk[base + 262144];
    FAIL_IF(le16_rd(sb + 56) != 0xef53 || le32_rd(sb + 24) != 2 ||
            le32_rd(sb + 40) != 6592 || le32_rd(sb + 20) ||
            le16_rd(backup + 56) != 0xef53 || le16_rd(backup + 90) != 1 ||
            memcmp(gd, disk[base + 262152], 4096), "4K metadata");
    u32 geometry[] = {le32_rd(sb + 20), le32_rd(sb + 32), le32_rd(gd),
                      le32_rd(gd + 32), sizeof(Ext2LargeWork)};
    for (int i = 0; i < 5; i++) write_gui_raw(&geometry[i]);
    extern int pages_fail;
    extern unsigned pages_used;
    pages_fail = 1;
    FAIL_IF(!ext2_mount(&ctx, drive) || pages_used, "mount without workspace");
    pages_fail = 0;
    FAIL_IF(ext2_mount(&ctx, drive), "4K mount");
    ctx.first_free_inode_group = 1;
    FAIL_IF(ext2_create(&ctx, 2, "wide", "a", 1) || ext2_lookup(&ctx, "/wide", &ino) ||
            ino != 6593 || ext2_sync(&ctx), "second group inode");
    FAIL_IF(le32_rd(gd) != 2 || le32_rd(gd + 32) != 32770 ||
            le32_rd(sb + 12) != ctx.sb_info.free_blocks_count, "group descriptors overwritten");
    FAIL_IF(ext2_read_stream(&ctx, ino, result, 1, 0) != 1 ||
            ext2_write_stream(&ctx, ino, "b", 1, 0) != 1 ||
            ext2_read_stream(&ctx, ino, result, 1, 0) != 1 || result[0] != 'b',
            "stale private cache");
    for (int i = 0; i < 2; i++) {
        kmemset(data, 1 + i, 4096);
        kmemset(data + 4096, 3 + i, 4096);
        FAIL_IF(ext2_write_stream(&ctx, ino, data, sizeof(data), (u64)starts[i] * 4096)
                != sizeof(data), "4K crossing");
    }
    u64 end = (u64)(starts[1] + 2) * 4096;
    FAIL_IF(ext2_write_stream(&ctx, ino, "z", 1, end) != 1, "4K append");
    ext2_unmount(&ctx);
    FAIL_IF(ext2_mount(&ctx, drive) || ext2_read_inode(&ctx, ino, &inode) ||
            ext2_isize(&inode) != end + 1 || !inode.block[14] ||
            ext2_read_stream(&ctx, ino, result, 1, end) != 1 || result[0] != 'z', "4K size");
    for (int i = 0; i < 2; i++) {
        kmemset(data, 1 + i, 4096);
        kmemset(data + 4096, 3 + i, 4096);
        FAIL_IF(ext2_read_stream(&ctx, ino, result, sizeof(result), (u64)starts[i] * 4096)
                != sizeof(result) || memcmp(result, data, sizeof(data)), "4K read");
    }
    char name[201];
    kmemset(name, 'a', 200);
    name[200] = 0;
    for (int i = 0; i < 11; i++) {
        name[0] = 'a' + i;
        FAIL_IF(ext2_create(&ctx, 2, name, NULL, 0), "fill directory");
    }
    FAIL_IF(ext2_create(&ctx, 2, "dst", NULL, 0) || ext2_read_inode(&ctx, 2, &inode),
            "late entry");
    published = base + inode.block[0] * 8 + 4;
    FAIL_IF(ext2_rename(&ctx, 2, "wide", 2, "dst") || published != -1 ||
            ext2_lookup(&ctx, "/dst", &other) || other != ino, "late rename");
    ext2_unmount(&ctx);
    return 0;
}
