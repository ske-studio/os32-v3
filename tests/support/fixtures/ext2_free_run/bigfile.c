#define SECTORS 32768
#include "disk.h"
#include "sys/dev/block/loop_dev.h"
/* Exercise the deferred builder's private abort path without a dense file. */
#include "ext2_file.c"

#define LAST (10ULL * 1024 * 1024 * 1024)
#define TRIPLE 65804u
static Ext2Ctx ctx;
static u8 data[2048], result[2048], bitmap[1024];
static u8 *sb, *gd, *bits;
static u32 before, group_free;

static void observe(int lba, int n, const u8 *src) {}

static void check_free(void)
{
    FAIL_IF(ext2_sync(&ctx) || le32_rd(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF) != before ||
            le16_rd(gd + EXT2_GD_FREE_BLOCKS_OFF) != group_free ||
            memcmp(bits, bitmap, sizeof(bitmap)), "free count after rm");
}

static void boundaries(void)
{
    u32 ino;
    Ext2Inode inode;
    const u32 starts[] = {11, 267, TRIPLE - 1, TRIPLE + 65536 - 1};
    FAIL_IF(ext2_create(&ctx, 2, "wide", NULL, 0) || ext2_lookup(&ctx, "/wide", &ino), "create");
    for (int i = 0; i < 4; i++) {
        kmemset(data, i + 1, 1024);
        kmemset(data + 1024, i + 5, 1024);
        FAIL_IF(ext2_write_stream(&ctx, ino, data, 2048, starts[i] * 1024) != 2048, "crossing");
    }
    FAIL_IF(ext2_write_stream(&ctx, ino, data, 1, 0x7ffffffE) != 1 ||
            (le32_rd(sb + EXT2_SB_FEATURE_RO_COMPAT_OFF) & 2), "early large_file");
    FAIL_IF(ext2_write_stream(&ctx, ino, data, 1, 0x7fffffff) != 1 ||
            !(le32_rd(sb + EXT2_SB_FEATURE_RO_COMPAT_OFF) & 2), "large_file");
    FAIL_IF(ext2_write_stream(&ctx, ino, data, 1024, LAST - 1024) != 1024 ||
            ext2_write_stream(&ctx, ino, data, 1, 16843020ULL * 1024) != EXT2_ERR_FBIG,
            "wide write");
    ext2_unmount(&ctx);
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_read_inode(&ctx, ino, &inode) ||
            ext2_isize(&inode) != LAST || !inode.block[14], "wide size");
    FAIL_IF(ext2_read_stream(&ctx, ino, result, 2048, LAST - 1024) != 1024 ||
            memcmp(result, data, 1024), "last block");
    for (int i = 0; i < 4; i++) {
        kmemset(data, i + 1, 1024);
        kmemset(data + 1024, i + 5, 1024);
        FAIL_IF(ext2_read_stream(&ctx, ino, result, 2048, starts[i] * 1024) != 2048 ||
                memcmp(result, data, 2048), "crossing after remount");
    }
    kmemset(data, 0, sizeof(data));
    FAIL_IF(ext2_read_stream(&ctx, ino, result, 2048, LAST / 2) != 2048 ||
            memcmp(result, data, 2048), "hole");
    FAIL_IF(ext2_unlink(&ctx, 2, "wide"), "rm");
    check_free();

    /* One 1 MiB write crosses into the triple range and needs more tables than one commit window holds. */
    static u8 dense[1024 * 1024], back[sizeof(dense)];
    for (u32 i = 0; i < sizeof(dense); i++) dense[i] = (u8)(i / 1024 * 7 + i);
    FAIL_IF(ext2_create(&ctx, 2, "dense", NULL, 0) || ext2_lookup(&ctx, "/dense", &ino) ||
            ext2_write_stream(&ctx, ino, dense, sizeof(dense), (TRIPLE - 512) * 1024) != sizeof(dense),
            "dense write");
    ext2_unmount(&ctx);
    FAIL_IF(ext2_mount(&ctx, 0) ||
            ext2_read_stream(&ctx, ino, back, sizeof(back), (TRIPLE - 512) * 1024) != sizeof(back) ||
            memcmp(back, dense, sizeof(back)), "dense read");
    FAIL_IF(ext2_unlink(&ctx, 2, "dense"), "dense rm");
    check_free();

    Ext2Inode initial = {.mode = EXT2_S_IFREG | 0644};
    Ext2WriteRecord *record;
    FAIL_IF(ext2_write_begin(&ctx, EXT2_WRITE_NEW_INO, &initial) ||
            ext2_write_reserve(&ctx, TRIPLE, &record), "reserve builder");
    u32 first = record->physical;
    ext2_write_data_done(&ctx, 1);
    FAIL_IF(ext2_write_commit_window(&ctx), "builder commit");
    ext2_write_build_abort(&ctx, 1);
    check_free();
    FAIL_IF(ext2_create(&ctx, 2, "short", NULL, 0) || ext2_lookup(&ctx, "/short", &ino),
            "create short");
    /* Three free blocks cannot cover the data and all three tables. */
    Ext2GroupDesc *group = ext2_gd(&ctx, 0);
    group->free_blocks = 3;
    Ext2GroupDesc *other = ext2_gd(&ctx, 1);
    u32 saved = other->free_blocks;
    other->free_blocks = 0;
    FAIL_IF(ext2_write_stream(&ctx, ino, data, 1, LAST - 1) != EXT2_ERR_NOSPC ||
            ext2_read_inode(&ctx, ino, &inode) || inode.blocks || inode.block[14] ||
            ext2_isize(&inode) || memcmp(bits, bitmap, sizeof(bitmap)), "partial reservation");
    group->free_blocks = group_free;
    other->free_blocks = saved;
    ctx.first_free_group = 0;
    FAIL_IF(ext2_write_stream(&ctx, ino, data, 1, TRIPLE * 1024) != 1 ||
            ext2_read_inode(&ctx, ino, &inode) || inode.blocks != 8 ||
            ext2_bmap(&ctx, &inode, TRIPLE, &ino) || ino != first, "reuse");
    FAIL_IF(ext2_unlink(&ctx, 2, "short"), "rm short");
    check_free();
}

static void nested(void)
{
    u64 pos;
    VfsStat st;
    const char *path = "/loop/wide";
    int mode = KAPI_O_RDWR | KAPI_O_LARGEFILE;
    loop_dev_init();
    ext2_medium_register(EXT2_MEDIUM_LOOP, &ext2_medium_loop_ops);
    FAIL_IF(vfs_mount("/hd0", "hd0", "ext2"), "HD mount");
    int fd = vfs_open("/hd0/disk.img", mode | KAPI_O_CREAT);
    FAIL_IF(fd < 0 || vfs_seek64(fd, 80 * 1024 * 1024 - 1, 0, &pos) ||
            vfs_write_fd(fd, data, 1) != 1, "loop image");
    vfs_close(fd);
    FAIL_IF(loop_dev_attach("/hd0/disk.img", 0) || ext2_format(OS32_DRV_LOOP(0), 80 * 2048) ||
            vfs_mount("/loop", "lo0", "ext2"), "loop mount");
    for (int i = 0; i < 2; i++) {
        fd = vfs_open(path, mode | KAPI_O_CREAT);
        FAIL_IF(fd < 0 || vfs_seek64(fd, LAST - 1, 0, &pos) ||
                vfs_write_fd(fd, data, 1) != 1, "loop write");
        vfs_close(fd);
        FAIL_IF(vfs_stat_wide(path, &st) || st.st_size != LAST || st.st_blocks != 8, "loop size");
        if (!i) {
            fd = vfs_open(path, mode | KAPI_O_TRUNC);
            FAIL_IF(fd < 0 || vfs_stat_wide(path, &st) || st.st_size || st.st_blocks,
                    "size after truncate");
            vfs_close(fd);
        }
    }
    FAIL_IF(vfs_rm(path) || vfs_umount_checked("/loop"), "loop rm");
    loop_dev_detach(0);
    FAIL_IF(vfs_rm("/hd0/disk.img") || vfs_umount_checked("/hd0"), "image rm");
}

int probe(void)
{
    setup_disk();
    sb = disk[BASE + 2];
    gd = disk[BASE + 4];
    bits = disk[BASE + 2 * le32_rd(gd + EXT2_GD_BLOCK_BITMAP_OFF)];
    before = le32_rd(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF);
    group_free = le16_rd(gd + EXT2_GD_FREE_BLOCKS_OFF);
    kmemcpy(bitmap, bits, sizeof(bitmap));
    FAIL_IF(ext2_mount(&ctx, 0) || ctx.num_groups != 2, "mount");
    boundaries();
    ext2_unmount(&ctx);
    nested();
    return 0;
}
