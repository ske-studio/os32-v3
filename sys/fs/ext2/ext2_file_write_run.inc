/* Reserve just this window before issuing data, so new allocations can join
 * existing blocks in a run. No data copy is retained beside the caller's buf. */
static int ext2_write_run_window(Ext2Ctx *ctx, const u8 *src, u32 size,
                                  u64 offset, u32 *completed)
{
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    u32 planned = 0, logical = (u32)(offset >> ctx->block_shift);
    u32 edge = (u32)offset & (ctx->sb_info.block_size - 1);
    int ret = EXT2_OK;
    *completed = 0;
    w->scan_group = ctx->first_free_group;
    while (planned < size && w->data_count < EXT2_WRITE_WINDOW_BLOCKS) {
        Ext2WriteRecord *r;
        u32 bytes = ctx->sb_info.block_size - edge;
        if (bytes > size - planned) bytes = size - planned;
        ret = ext2_write_reserve(ctx, logical, &r);
        if (ret != 0) break;
        planned += bytes;
        logical++; edge = 0;
    }
    /* A metadata read failure forbids all subsequent writes, including data. */
    if (ctx->fs_error) return EXT2_ERR_IO;
    edge = (u32)offset & (ctx->sb_info.block_size - 1);
    while (*completed < planned) {
        Ext2WriteRecord *r = &w->record[w->data_done];
        const u8 *data = src + *completed;
        u32 blocks = 1, bytes = ctx->sb_info.block_size - edge;
        int io;
        if (bytes > planned - *completed) bytes = planned - *completed;
        if (edge || bytes < ctx->sb_info.block_size) {
            if (r->flags & EXT2_WRITE_REC_NEW) ext2_mem_zero(ext2_data_buf(ctx), ctx->sb_info.block_size);
            else if (ext2_read_data_block(ctx, r->physical, ext2_data_buf(ctx)) != 0)
                return EXT2_ERR_IO;
            ext2_mem_copy(ext2_data_buf(ctx) + edge, data, bytes);
            io = ext2_write_data_block(ctx, r->physical, ext2_data_buf(ctx));
        } else {
            while (blocks < (EXT2_WRITE_SECTORS >> ctx->sector_shift) &&
                   blocks < ((planned - *completed) >> ctx->block_shift) &&
                   w->record[w->data_done + blocks].physical == r->physical + blocks)
                blocks++;
            io = ext2_write_data_blocks(ctx, r->physical, blocks, data);
            bytes = blocks * ctx->sb_info.block_size;
        }
        /* Even a final-completion failure leaves the whole request uncounted. */
        if (io != 0) return EXT2_ERR_IO;
        ext2_write_data_done(ctx, blocks);
        *completed += bytes;
        edge = 0;
        if (offset + *completed > ext2_isize(&w->inode.current))
            ext2_isize_set(&w->inode.current, offset + *completed);
        w->inode.dirty = 1;
    }
    return ret;
}
