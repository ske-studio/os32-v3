#define SECTORS (24 * 2048)
#include "disk.h"

#define GROUPS 3
#define PATH "/hd0/data"
static u8 payload[9 * 1024 * 1024];
extern void write_gui_raw(const u32 *value);

static u8 saved[GROUPS][EXT2_BLOCK_SIZE], sb[EXT2_BLOCK_SIZE], gd[EXT2_BLOCK_SIZE];
static u32 bitmap[GROUPS], reads, writes, largest;
static int tracing;

static void observe(int lba, int n, const u8 *src)
{
    if (!tracing) return;
    for (int g = 0; g < GROUPS; g++) {
        if (bitmap[g] < lba || bitmap[g] >= lba + n) continue;
        FAIL_IF(bitmap[g] != lba || n != 2, "bitmap request");
        if (!src) {
            reads++;
            return;
        }
        writes++;
        u32 cleared = 0;
        for (int i = 0; i < EXT2_BLOCK_SIZE; i++)
            cleared += __builtin_popcount(disk[lba + i / 512][i % 512] & ~src[i]);
        if (cleared > largest) largest = cleared;
    }
}

/* Count data and completed indirect tables before the first group crossing. */
static void check_layout(void)
{
    static Ext2Ctx ctx;
    Ext2Inode inode;
    u32 ino, phys;
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_lookup(&ctx, "/data", &ino) ||
            ext2_read_inode(&ctx, ino, &inode), "layout inode");
    u32 boundary = ctx.sb_info.first_data_block + ctx.sb_info.blocks_per_group;
    u32 i;
    for (i = 0; i < sizeof(payload) / EXT2_BLOCK_SIZE; i++) {
        FAIL_IF(ext2_bmap(&ctx, &inode, i, &phys) || !phys, "layout block");
        if (phys >= boundary) break;
    }
    const u32 addresses = EXT2_BLOCK_SIZE / EXT2_BLOCK_PTR_SIZE;
    FAIL_IF(i <= EXT2_NDIR_BLOCKS + addresses ||
            i == sizeof(payload) / EXT2_BLOCK_SIZE ||
            (i + (i - EXT2_NDIR_BLOCKS) / addresses) % 256 == 0,
            "partial group crossing");
    FAIL_IF(inode.block[EXT2_IND_BLOCK] >= boundary, "single table group");
    const u8 *outer = disk[BASE + 2 * inode.block[EXT2_DIND_BLOCK]];
    u32 complete = (i - EXT2_NDIR_BLOCKS) / addresses - 1;
    for (u32 j = 0; j < complete; j++)
        FAIL_IF(le32_rd(outer + j * EXT2_BLOCK_PTR_SIZE) >= boundary, "inner table group");
    ext2_unmount(&ctx);
}

int probe(void)
{
    setup_disk();
    FAIL_IF(vfs_mount("/hd0", "hd0", "ext2"), "mount");
    kmemcpy(sb, disk[BASE + 2], sizeof(sb));
    kmemcpy(gd, disk[BASE + 4], sizeof(gd));
    for (int g = 0; g < GROUPS; g++) {
        bitmap[g] = BASE + 2 * le32_rd(gd + g * EXT2L_GD_SIZE + EXT2_GD_BLOCK_BITMAP_OFF);
        FAIL_IF(bitmap[g] <= BASE || bitmap[g] >= SECTORS - 1, "bitmap location");
        kmemcpy(saved[g], disk[bitmap[g]], EXT2_BLOCK_SIZE);
    }
    enum { REMOVE, TRUNCATE, REPLACE, SINGLE };
    for (int op = REMOVE; op <= SINGLE; op++) {
        u32 size = op == SINGLE ? EXT2_BLOCK_SIZE : sizeof(payload);
        FAIL_IF(vfs_write(PATH, payload, size) < 0, "create");
        if (op != SINGLE) check_layout();
        if (op == REPLACE) FAIL_IF(vfs_write("/hd0/new", "x", 1) < 0, "replacement");
        reads = writes = largest = 0;
        tracing = 1;
        if (op == TRUNCATE) {
            int fd = vfs_open(PATH, O_WRONLY | O_TRUNC);
            FAIL_IF(fd < 0, "truncate");
            tracing = 0;
            FAIL_IF(vfs_write_fd(fd, "x", 1) != 1, "overwrite");
            vfs_close(fd);
        } else if (op == REPLACE) {
            FAIL_IF(vfs_rename("/hd0/new", PATH), "rename");
            tracing = 0;
        }
        FAIL_IF(vfs_rm(PATH), "remove");
        tracing = 0;
        OS32_FsInfo info;
        for (int g = 0; g < GROUPS; g++)
            FAIL_IF(memcmp(saved[g], disk[bitmap[g]], EXT2_BLOCK_SIZE), "bitmap after rm");
        u32 before = le32_rd(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF);
        FAIL_IF(vfs_fs_info("/hd0", 0, &info, sizeof(info)) || info.free_blocks != before ||
                le32_rd(disk[BASE + 2] + EXT2_SB_FREE_BLOCKS_COUNT_OFF) != before, "free count after rm");
        for (int g = 0; g < GROUPS; g++) {
            u32 off = g * EXT2L_GD_SIZE + EXT2_GD_FREE_BLOCKS_OFF;
            FAIL_IF(le16_rd(gd + off) != le16_rd(disk[BASE + 4] + off), "free count after rm");
        }
        FAIL_IF(!writes || writes > (op == SINGLE ? 1 : 48), "bitmap write count");
        FAIL_IF(!reads || reads > (op == SINGLE ? 1 : 8), "bitmap read count");
        FAIL_IF(largest > 256, "bitmap batch size");
        write_gui_raw(&reads);
        write_gui_raw(&writes);
        write_gui_raw(&largest);
    }
    return 0;
}
