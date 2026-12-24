#define GROUPS 12
#define SECTORS (GROUPS * 8 * 2048)
#include "disk.h"

static Ext2Ctx ctx;
static u8 payload[GROUPS * EXT2_BLOCK_SIZE], readback[sizeof(payload)];
static u8 *bitmap[GROUPS];
static u8 *gd, *sb;

static void observe(int lba, int n, const u8 *src) {}

static void check_space(unsigned used)
{
    for (unsigned g = 0; g < GROUPS; g++) {
        unsigned free = g >= used;
        for (unsigned i = 0; i < EXT2_BLOCK_SIZE; i++)
            FAIL_IF(bitmap[g][i] != (i == 512 ? 255 - free : 255), "bitmap after slot window");
        FAIL_IF(le16_rd(gd + g * EXT2L_GD_SIZE + EXT2_GD_FREE_BLOCKS_OFF) != free,
                "group free count");
    }
    FAIL_IF(le32_rd(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF) != GROUPS - used, "free count");
}

enum operation { CREATE, REPLACE, RANGE };

static void exercise(enum operation op, u32 start, u32 blocks, u32 tables)
{
    u32 ino, size = blocks * EXT2_BLOCK_SIZE, offset = start * EXT2_BLOCK_SIZE;
    for (unsigned i = 0; i < size; i++) payload[i] = (u8)(i + i / 1024 + op + start);
    FAIL_IF(ext2_create(&ctx, EXT2_ROOT_INO, "data", payload,
                        op == CREATE ? size : op == REPLACE ? 1 : 0) ||
            ext2_lookup(&ctx, "/data", &ino), "create");
    if (op == REPLACE)
        FAIL_IF(ext2_write(&ctx, ino, payload, size), "replace");
    if (op == RANGE)
        FAIL_IF(ext2_write_stream(&ctx, ino, payload, size, offset) != size, "range");
    ext2_unmount(&ctx);
    check_space(blocks + tables);
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_lookup(&ctx, "/data", &ino) ||
            ext2_read_stream(&ctx, ino, readback, size, offset) != size ||
            memcmp(payload, readback, size), "content after remount");
    FAIL_IF(ext2_unlink(&ctx, EXT2_ROOT_INO, "data"), "remove");
    check_space(0);
}

int probe(void)
{
    setup_disk();
    sb = disk[BASE + 2];
    gd = disk[BASE + 4];
    le32_wr(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF, GROUPS);
    for (unsigned g = 0; g < GROUPS; g++) {
        u8 *desc = gd + g * EXT2L_GD_SIZE;
        u32 lba = BASE + 2 * le32_rd(desc + EXT2_GD_BLOCK_BITMAP_OFF);
        FAIL_IF(lba <= BASE || lba >= SECTORS - 1, "bitmap location");
        bitmap[g] = disk[lba];
        kmemset(bitmap[g], 255, EXT2_BLOCK_SIZE);
        bitmap[g][512] = 254; /* Only bit 4096 is free. */
        le16_wr(desc + EXT2_GD_FREE_BLOCKS_OFF, 1);
    }
    FAIL_IF(ext2_mount(&ctx, 0), "mount");
    exercise(CREATE, 0, 12, 0);
    exercise(REPLACE, 0, 12, 0);
    exercise(RANGE, 0, 12, 0);
    /* The fourth slot holds data at 12, or the upper table at 268.
     * Cancel the incomplete mapping before retrying it in the next window. */
    exercise(RANGE, 9, 4, 1);
    exercise(RANGE, 267, 2, 3);
    return 0;
}
