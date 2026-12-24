static int ext2_indirect_cache_read(Ext2Ctx *ctx, u32 block, u32 index,
                                   int level, u32 *value)
{
    Ext2CacheSlot *slot = ctx->cache ? &ctx->cache->indirect[level] : NULL;
    if (!slot) {
        if (ext2_read_block(ctx, block, ext2_data_buf(ctx)) != 0) return EXT2_ERR_IO;
        *value = le32_rd(ext2_data_buf(ctx) + index * EXT2_BLOCK_PTR_SIZE);
        return EXT2_OK;
    }
    if (!(ctx->mounted && !ctx->fs_error && slot->valid &&
          slot->ctx == ctx && slot->block == block)) {
        slot->valid = 0;
        if (ext2_read_block(ctx, block, ext2_cache_data(ctx, level)) != 0) return EXT2_ERR_IO;
        if (ctx->mounted && !ctx->fs_error && block != 0) {
            slot->ctx = ctx;
            slot->block = block;
            slot->valid = 1;
        }
    }
    *value = le32_rd(&ext2_cache_data(ctx, level)[index * EXT2_BLOCK_PTR_SIZE]);
    return EXT2_OK;
}
