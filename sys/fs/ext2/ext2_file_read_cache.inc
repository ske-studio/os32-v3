Ext2SmallCache ext2_shared_cache;

static int ext2_read_partial(Ext2Ctx *ctx, u32 block, void *dst,
                             u32 offset, u32 size)
{
    Ext2CacheSlot *slot = ctx->cache ? &ctx->cache->data : NULL;
    if (!slot) {
        if (ext2_read_data_block(ctx, block, ext2_data_buf(ctx)) != 0) return EXT2_ERR_IO;
        ext2_mem_copy(dst, ext2_data_buf(ctx) + offset, size);
        return EXT2_OK;
    }
    if (!(ctx->mounted && !ctx->fs_error && slot->valid &&
          slot->ctx == ctx && slot->block == block)) {
        slot->valid = 0;
        if (ext2_read_data_block(ctx, block, ext2_cache_data(ctx, 3)) != 0)
            return EXT2_ERR_IO;
        if (ctx->mounted && !ctx->fs_error && block != 0) {
            slot->ctx = ctx;
            slot->block = block;
            slot->valid = 1;
        }
    }
    ext2_mem_copy(dst, &ext2_cache_data(ctx, 3)[offset], size);
    return EXT2_OK;
}
