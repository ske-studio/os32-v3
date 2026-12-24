/* offset は inode.size 以下。stream の EOF 判定は入口で行う。 */
static int ext2_read_inode_range(Ext2Ctx *ctx, const Ext2Inode *inode,
                                void *buf, u32 size, u64 offset)
{
    int ret;
    u32 bi, remaining, to_copy, total_read, phys;
    u32 byte_in_blk, blocks;
    u8 *dst;

    u64 available = ext2_isize(inode) - offset;
    remaining = available > size ? size : (u32)available;

    total_read = 0;
    dst = (u8 *)buf;

    if (offset >= EXT2_FILE_LIMIT || remaining > EXT2_FILE_LIMIT - offset) return EXT2_ERR_FBIG;
    bi = (u32)(offset >> 10);
    byte_in_blk = (u32)offset & (EXT2_BLOCK_SIZE - 1);

    for (; remaining > 0; bi += blocks) {
        blocks = 1;
        /* 読込失敗は途中までのバイト数にせず、I/O エラーを返す (票 B8)。 */
        ret = ext2_bmap(ctx, inode, bi, &phys);
        if (ret != 0) return EXT2_ERR_IO;

        to_copy = EXT2_BLOCK_SIZE - byte_in_blk;
        if (to_copy > remaining) to_copy = remaining;

        if (phys == 0) {
            ext2_mem_zero(&dst[total_read], to_copy);
        } else if (byte_in_blk == 0 && to_copy == EXT2_BLOCK_SIZE) {
            /* EOF, holes and partial blocks never enter a run. */
            while (blocks < remaining / EXT2_BLOCK_SIZE &&
                   blocks < EXT2_DATA_RUN_MAX_BLOCKS) {
                u32 next;
                ret = ext2_bmap(ctx, inode, bi + blocks, &next);
                if (ret != 0) return EXT2_ERR_IO;
                if (next == 0 || next != phys + blocks) break;
                blocks++;
            }
            ret = ext2_read_data_blocks(ctx, phys, blocks, &dst[total_read]);
            to_copy = blocks * EXT2_BLOCK_SIZE;
        } else {
            ret = ext2_read_partial(ctx, phys, &dst[total_read], byte_in_blk, to_copy);
        }
        if (ret != 0) return EXT2_ERR_IO;

        total_read += to_copy;
        remaining -= to_copy;
        byte_in_blk = 0;
    }
    return (int)total_read;
}

