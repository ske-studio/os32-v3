/* ======================================================================== */
/*  EXT2_LAYOUT.C — ext2 の一括フォーマットの配置 (固定点、純粋関数)         */
/*                                                                          */
/*  規則は ext2_layout.h。sys/fs/ext2/ext2_fmt.c はここで決まった値だけを書く。       */
/* ======================================================================== */

#include "ext2_layout.h"

#define EXT2_SPARSE_BASE3 3
#define EXT2_SPARSE_BASE5 5
#define EXT2_SPARSE_BASE7 7
#define EXT2_GROUP_BITMAPS 2UL

static int is_power_of(u32 n, u32 base)
{
    u32 v = base;
    while (v < n) v *= base;
    return (v == n) ? 1 : 0;
}

int ext2_layout_is_sparse(u32 g)
{
    if (g <= 1) return 1;
    return (is_power_of(g, EXT2_SPARSE_BASE3) || is_power_of(g, EXT2_SPARSE_BASE5) || is_power_of(g, EXT2_SPARSE_BASE7)) ? 1 : 0;
}

u32 ext2_layout_group_overhead(const Ext2Layout *l, u32 g)
{
    u32 n = EXT2_GROUP_BITMAPS + l->itable_blocks;               /* bitmap 2 + inode 表 */
    if (ext2_layout_is_sparse(g)) n += 1UL + l->gdt_blocks;   /* SB + GDT */
    return n;
}

/* total_blocks から残りの値を決める */
static int layout_fill(u32 total_blocks, u32 max_groups, Ext2Layout *l)
{
    u32 inodes, last;

    if (total_blocks < EXT2L_MIN_BLOCKS) return EXT2L_ERR_SMALL;

    l->total_blocks = total_blocks;
    l->num_groups = (total_blocks - l->first_data
                     + l->blocks_per_group - 1UL) / l->blocks_per_group;
    if (l->num_groups == 0) l->num_groups = 1;
    if (l->num_groups > max_groups) return EXT2L_ERR_GROUPS;

    inodes = total_blocks / EXT2L_BLOCKS_PER_INODE;
    if (inodes > EXT2L_INODE_FLOOR) {
        inodes = total_blocks / EXT2L_LARGE_BLOCKS_PER_INODE;
        if (inodes < EXT2L_INODE_FLOOR) inodes = EXT2L_INODE_FLOOR;
    }
    l->inodes_per_group = (inodes + l->num_groups - 1UL) / l->num_groups;
    u32 unit = l->block_size / EXT2L_INODE_SIZE;
    l->inodes_per_group = (l->inodes_per_group + unit - 1) & ~(unit - 1);
    l->inodes_count = l->inodes_per_group * l->num_groups;
    l->itable_blocks = (l->inodes_per_group * EXT2L_INODE_SIZE
                        + l->block_size - 1UL) / l->block_size;
    l->gdt_blocks = (l->num_groups * EXT2L_GD_SIZE + l->block_size - 1UL)
                    / l->block_size;

    last = l->num_groups - 1UL;
    l->last_group_blocks = total_blocks
                           - (l->first_data + last * l->blocks_per_group);
    l->last_group_need = ext2_layout_group_overhead(l, last);
    if (last == 0) l->last_group_need += EXT2L_ROOT_DATA_BLOCKS;
    return EXT2L_OK;
}

int ext2_layout_plan(u32 sectors, u32 max_groups, Ext2Layout *out)
{
    return ext2_layout_format(sectors, max_groups, 0, out);
}

int ext2_layout_format(u32 sectors, u32 max_groups, int later, Ext2Layout *out)
{
    Ext2Layout l;
    u32 tb;
    int rc, iter;

    if (!out) return EXT2L_ERR_SMALL;
    l.block_size = later && sectors > 512u * 2048 ? 4096 : 1024;
    l.first_data = l.block_size == 1024;
    l.blocks_per_group = l.block_size * BITS_PER_BYTE;
    tb = sectors / (l.block_size / EXT2_SECTOR_SIZE);

    for (iter = 0; iter < EXT2L_MAX_ITER; iter++) {
        rc = layout_fill(tb, max_groups, &l);
        if (rc != EXT2L_OK) return rc;
        if (l.last_group_blocks >= l.last_group_need) {
            *out = l;
            return EXT2L_OK;
        }
        /* 最終グループに全メタデータが入らない → そのグループを落とす。
         * グループ数・inode 数が変わるので、次の周で全部を計算し直す。 */
        if (l.num_groups <= 1) return EXT2L_ERR_SMALL;
        tb = l.first_data
             + (l.num_groups - 1UL) * l.blocks_per_group;
    }
    return EXT2L_ERR_SMALL;
}
