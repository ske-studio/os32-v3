#define SPARSE_DISK
#define SECTORS ((1 << 28) + BASE)
#include "disk.h"
#include "ext2_layout.h"

static void observe(int lba, int n, const u8 *src) {}

static Ext2Ctx ctx;
static unsigned dots, headings;
void console_printf(u8 attr, const char *fmt, ...)
{
    if (fmt[0] == '.') dots++;
    if (fmt[0] == '[') headings++;
}

/* Open-addressed map of 1 KiB blocks. Absent sectors read as zero. */
static u8 zero[1024];
static u8 *block(u32 number, int create)
{
    static u32 keys[131071];
    static u8 data[131071][1024];
    u32 i = (number * 2654435761u) % 131071;
    for (u32 n = 0; n < 131071; n++, i = (i + 1) % 131071) {
        if (!keys[i]) {
            if (!create) return zero;
            keys[i] = number + 1;
        }
        if (keys[i] == number + 1) return data[i];
    }
    FAIL("sparse capacity");
}

static void transfer(int lba, int n, void *dst, const void *src)
{
    for (int i = 0; i < n; i++, lba++) {
        const u8 *in = src ? (const u8 *)src + i * 512 : NULL;
        FAIL_IF(lba >= 2 && lba < BASE, "partition range");
        u8 *p = lba < 2 ? disk[lba] :
            block((lba - BASE) / 2, in && memcmp(in, zero, 512)) + (lba % 2) * 512;
        if (in) {
            if (p != zero && p != zero + 512) kmemcpy(p, in, 512);
        } else kmemcpy((u8 *)dst + i * 512, p, 512);
    }
}

static u8 *desc(u32 g)
{
    return block(2 + g / 32, 0) + (g % 32) * 32;
}

static void layout(u32 sectors, u32 groups, u32 ipg)
{
    Ext2Layout l;
    FAIL_IF(ext2_layout_plan(sectors, EXT2_MAX_GROUPS, &l) ||
            l.num_groups != groups || l.inodes_per_group != ipg ||
            l.itable_blocks != ipg / 8 || l.gdt_blocks != (groups + 31) / 32,
            "layout fields");
}

/* Fill the prefix, leaving the first usable block in the selected group. */
static void exercise(u32 sectors, u32 target)
{
    Ext2Layout l;
    FAIL_IF(dots != 32 || headings != 1, "format progress");
    FAIL_IF(ext2_layout_plan(sectors, EXT2_MAX_GROUPS, &l) || ext2_mount(&ctx, 0) ||
            ctx.num_groups != l.num_groups || ctx.sb_info.total_blocks != l.total_blocks ||
            ctx.sb_info.total_inodes != l.inodes_count ||
            ctx.sb_info.inodes_per_group != 512, "layout fields");
    u32 free = 0;
    for (u32 g = 0; g < l.num_groups; g++) {
        Ext2GroupDesc *gd = ext2_gd(&ctx, g);
        u32 overhead = ext2_layout_group_overhead(&l, g);
        u32 length = g + 1 == l.num_groups ? l.last_group_blocks : 8192;
        FAIL_IF(!gd || gd->inode_table + l.itable_blocks != 1 + g * 8192 + overhead ||
                gd->free_blocks != length - overhead - (g == 0), "layout fields");
        free += gd->free_blocks;
    }
    FAIL_IF(free != ctx.sb_info.free_blocks_count, "free count");
    ext2_unmount(&ctx);
    for (u32 g = 0; g < target; g++) {
        u8 *d = desc(g);
        free -= le16_rd(d + EXT2_GD_FREE_BLOCKS_OFF);
        le16_wr(d + EXT2_GD_FREE_BLOCKS_OFF, 0);
        kmemset(block(le32_rd(d + EXT2_GD_BLOCK_BITMAP_OFF), 1), 255, 1024);
    }
    u8 *sb = block(1, 0);
    le32_wr(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF, free);
    u8 *d = desc(target);
    u32 count = le16_rd(d + EXT2_GD_FREE_BLOCKS_OFF);
    u8 *bits = block(le32_rd(d + EXT2_GD_BLOCK_BITMAP_OFF), 0);
    u8 saved[1024], buf[4];
    kmemcpy(saved, bits, 1024);
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_create(&ctx, 2, "test", "abcd", 4), "create");
    ext2_unmount(&ctx);
    u32 ino;
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_lookup(&ctx, "/test", &ino) ||
            ext2_read_stream(&ctx, ino, buf, 4, 0) != 4 || memcmp(buf, "abcd", 4) ||
            !memcmp(bits, saved, 1024) || le16_rd(d + EXT2_GD_FREE_BLOCKS_OFF) != count - 1 ||
            ctx.sb_info.free_blocks_count != free - 1, "last group");
    FAIL_IF(ext2_unlink(&ctx, 2, "test"), "unlink");
    ext2_unmount(&ctx);
    FAIL_IF(ext2_mount(&ctx, 0) || memcmp(bits, saved, 1024) ||
            le16_rd(d + EXT2_GD_FREE_BLOCKS_OFF) != count ||
            ctx.sb_info.free_blocks_count != free, "free count");
    ext2_unmount(&ctx);
}

static void eviction(void)
{
    FAIL_IF(ext2_mount(&ctx, 0), "mount");
    u32 before = ext2_gd(&ctx, 40)->free_blocks;
    int b = ext2_alloc_block(&ctx);
    FAIL_IF(b < 0 || (b - 1) / 8192 != 40 ||
            !ext2_gd(&ctx, 64) || !ext2_gd(&ctx, 96), "evict");
    ext2_unmount(&ctx);
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_gd(&ctx, 40)->free_blocks != before - 1,
            "gd block after remount");
    FAIL_IF(ext2_free_block(&ctx, b), "free");
    ext2_unmount(&ctx);
}

static void directory(void)
{
    u8 *sb = block(1, 0);
    u32 free = le32_rd(sb + EXT2_SB_FREE_INODES_COUNT_OFF);
    for (u32 g = 0; g < 64; g++) {
        u8 *d = desc(g);
        free -= le16_rd(d + EXT2_GD_FREE_INODES_OFF);
        le16_wr(d + EXT2_GD_FREE_INODES_OFF, 0);
        kmemset(block(le32_rd(d + EXT2_GD_INODE_BITMAP_OFF), 1), 255, 1024);
    }
    le32_wr(sb + EXT2_SB_FREE_INODES_COUNT_OFF, free);
    FAIL_IF(ext2_mount(&ctx, 0), "mount");
    char name[121];
    kmemset(name, 'a', 120);
    name[120] = 0;
    for (int i = 0; i < 9; i++) {
        name[0] = 'a' + i;
        FAIL_IF(ext2_create(&ctx, 2, name, NULL, 0), "directory growth");
    }
    FAIL_IF(ctx.first_free_inode_group != 64, "inode hint");
    /* A released inode before the hint must win the next first-fit search. */
    FAIL_IF(ext2_free_inode(&ctx, 512) || ctx.first_free_inode_group ||
            ext2_alloc_inode(&ctx) != 512, "inode hint rewind");
    ext2_unmount(&ctx);
    Ext2Inode root;
    u32 ino;
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_read_inode(&ctx, 2, &root) ||
            (root.block[1] - 1) / 8192 != 40 || ext2_find_entry(&ctx, 2, name, &ino, NULL) ||
            (ino - 1) / 512 != 64, "directory after remount");
    ext2_unmount(&ctx);
}

int probe(void)
{
    layout(32 * 16384, 32, 2048);
    layout(32 * 16384 + 4, 32, 2048);
    layout(33 * 16384, 33, 1992);
    layout(64 * 16384, 64, 1024);
    layout(1 << 28, 16384, 512);
    setup_disk();
    exercise(1 << 28, 16383);
    dots = headings = 0;
    FAIL_IF(ext2_format(0, 32 * 16384) || headings || dots, "small format progress");
    FAIL_IF(ext2_format(0, 33 * 16384) || headings != 1 || dots != 32 ||
            ext2_mount(&ctx, 0) || ctx.num_groups != 33, "33 groups");
    ext2_unmount(&ctx);
    dots = headings = 0;
    FAIL_IF(ext2_format(0, 129 * 16384), "format 129");
    exercise(129 * 16384, 40);
    eviction();
    directory();
    return 0;
}
