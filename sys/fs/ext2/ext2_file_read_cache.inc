/* Only partial reads use this slot; full blocks transfer to the destination. */
struct Ext2ReadCache ext2_read_cache;

void ext2_data_cache_reset(void)
{
    ext2_read_cache.data.valid = 0;
}

static int ext2_read_partial(Ext2Ctx *ctx, u32 block, void *dst,
                             u32 offset, u32 size)
{
    Ext2CacheSlot *slot = ctx->cache ? &ctx->cache->data : NULL;
    if (!slot) {
        if (ext2_read_data_block(ctx, block, ctx->data_buf) != 0) return EXT2_ERR_IO;
        ext2_mem_copy(dst, ctx->data_buf + offset, size);
        return EXT2_OK;
    }
    if (!(ctx->mounted && !ctx->fs_error && slot->valid &&
          slot->ctx == ctx && slot->block == block)) {
        slot->valid = 0;
        if (ext2_read_data_block(ctx, block, slot->data) != 0)
            return EXT2_ERR_IO;
        if (ctx->mounted && !ctx->fs_error && block != 0) {
            slot->ctx = ctx;
            slot->block = block;
            slot->valid = 1;
        }
    }
    ext2_mem_copy(dst, &slot->data[offset], size);
    return EXT2_OK;
}
