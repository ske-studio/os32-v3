#define GROUPS 8
#define SECTORS (GROUPS * 8 * 2048)
#include "disk.h"

static Ext2Ctx ctx;
#define MIB (1024 * 1024)
static u8 payload[2 * MIB], readback[sizeof(payload)];
static u32 inode_lba, commits;

static void observe(int lba, int n, const u8 *src)
{
    if (src && lba == inode_lba) commits++;
}

static void exercise(const u32 *space, u32 blocks, u32 expected_commits)
{
    u8 *gd = disk[BASE + 4], *sb = disk[BASE + 2];
    u32 ino, free = 0, size = blocks * EXT2_BLOCK_SIZE;
    if (space) {
        for (u32 g = 0; g < GROUPS; g++) {
            u8 *desc = gd + g * EXT2L_GD_SIZE;
            u8 *bits = disk[BASE + 2 * le32_rd(desc + EXT2_GD_BLOCK_BITMAP_OFF)];
            kmemset(bits, 255, EXT2_BLOCK_SIZE);
            for (u32 i = 0; i < space[g]; i++)
                bits[512 + i / 8] &= ~(1u << (i % 8));
            le16_wr(desc + EXT2_GD_FREE_BLOCKS_OFF, space[g]);
            free += space[g];
        }
        le32_wr(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF, free);
    }
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_create(&ctx, EXT2_ROOT_INO, "data", payload, 0)
            || ext2_lookup(&ctx, "/data", &ino), "create");
    inode_lba = BASE + 2 * (le32_rd(gd + EXT2_GD_INODE_TABLE_OFF) +
                (ino - 1) * ctx.sb_info.inode_size / EXT2_BLOCK_SIZE);
    commits = 0;
    int written = ext2_write_stream(&ctx, ino, payload, blocks > 1024 ? 2 * MIB : MIB, 0);
    FAIL_IF(written != size, "stream prefix");
    FAIL_IF(commits != expected_commits, "inode commits");
    ext2_unmount(&ctx);
    if (space)
        FAIL_IF(le32_rd(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF) !=
                free - blocks - (blocks == 268 ? 1 : 5), "unused reservation");
    kmemset(readback, 0, sizeof(readback));
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_read_stream(&ctx, ino, readback, sizeof(readback), 0) != size
            || memcmp(payload, readback, size), "remount prefix");
    ext2_unmount(&ctx);
}

int probe(void)
{
    /* 64 data + single indirect exhaust four groups at a window boundary. */
    static const u32 boundary[GROUPS] = {16, 16, 16, 17, 1000};
    /* At logical 268 the last two reservations cannot acquire a lower table. */
    static const u32 scarce[GROUPS] = {271};
    setup_disk();
    for (u32 i = 0; i < sizeof(payload); i++) payload[i] = (u8)(i + i / 1024);
    exercise(NULL, 1024, 1);
    /* A sixth leaf forces a commit even with abundant free blocks. */
    FAIL_IF(ext2_format(0, SECTORS - BASE), "format leaves");
    exercise(NULL, 2048, 2);
    FAIL_IF(ext2_format(0, SECTORS - BASE), "format boundary");
    exercise(boundary, 1024, 2);
    FAIL_IF(ext2_format(0, SECTORS - BASE), "format scarce");
    exercise(scarce, 268, 1);
    return 0;
}
