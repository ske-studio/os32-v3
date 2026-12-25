#define SECTORS (32 + 8192)
#include "disk.h"

static void observe(int lba, int n, const u8 *src) {}

static void image(int call, int fd)
{
    u8 *p = disk[BASE];
    u32 left = (SECTORS - BASE) * 512;
    while (left) {
        int n;
        __asm__ volatile("int $0x80" : "=a"(n) : "a"(call), "b"(fd), "c"(p), "d"(left) : "memory");
        FAIL_IF(n <= 0, "image transfer");
        p += n;
        left -= n;
    }
}

/* 短いリンクの本文 "A" をブロック番号 65 として返していないか。 */
static int used_65(Ext2Ctx *ctx)
{
    u32 bit = 65 - ctx->sb_info.first_data_block;
    u32 map = ext2_gd(ctx, 0)->block_bitmap;
    return disk[BASE + map * ext2_sectors(ctx)][bit / 8] & (1u << (bit % 8));
}

int probe(void)
{
    static Ext2Ctx ctx;
    Ext2Inode inode;
    u32 before, ino;
    setup_disk();
    image(3, 0);
    FAIL_IF(ext2_mount(&ctx, 0), "mount");
    FAIL_IF(ext2_lookup(&ctx, "/a", &ino), "lookup a");
    before = ctx.sb_info.free_blocks_count;
    FAIL_IF(ext2_unlink(&ctx, 2, "a") || ctx.sb_info.free_blocks_count != before + 2,
            "single attribute leaked");
    FAIL_IF(ext2_read_inode(&ctx, ino, &inode) || inode.file_acl || inode.blocks,
            "deleted inode");
    before = ctx.sb_info.free_blocks_count;
    FAIL_IF(ext2_unlink(&ctx, 2, "b") || ctx.sb_info.free_blocks_count != before + 1,
            "shared attribute freed");
    before = ctx.sb_info.free_blocks_count;
    FAIL_IF(!used_65(&ctx) || ext2_unlink(&ctx, 2, "link") ||
            ctx.sb_info.free_blocks_count != before + 1 || !used_65(&ctx), "short symlink");
    FAIL_IF(ext2_rename(&ctx, 2, "n", 2, "e") || ext2_rmdir(&ctx, 2, "d"), "replace or rmdir");
    ext2_unmount(&ctx);
    image(4, 1);
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_unlink(&ctx, 2, "c"), "last sharer");
    ext2_unmount(&ctx);
    image(4, 1);
    return 0;
}
