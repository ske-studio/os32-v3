typedef struct {
    Ext2Ctx *ctx;
    u32 block;
    int valid;
    u8 data[EXT2_BLOCK_SIZE];
} Ext2IndirectCache;

static Ext2IndirectCache ext2_indirect[3];

static void ext2_indirect_cache_reset(void)
{
    for (int i = 0; i < 3; i++) ext2_indirect[i].valid = 0;
}

static int ext2_indirect_cache_read(Ext2Ctx *ctx, u32 block, u32 index,
                                   int level, u32 *value)
{
    Ext2IndirectCache *slot = &ext2_indirect[level];
    if (ctx->private_write) {
        if (ext2_read_block(ctx, block, ctx->data_buf) != 0) return EXT2_ERR_IO;
        *value = le32_rd(ctx->data_buf + index * EXT2_BLOCK_PTR_SIZE);
        return EXT2_OK;
    }
    if (!(ctx->mounted && !ctx->fs_error && slot->valid &&
          slot->ctx == ctx && slot->block == block)) {
        slot->valid = 0;
        if (ext2_read_block(ctx, block, slot->data) != 0) return EXT2_ERR_IO;
        if (ctx->mounted && !ctx->fs_error && block != 0) {
            slot->ctx = ctx;
            slot->block = block;
            slot->valid = 1;
        }
    }
    *value = le32_rd(&slot->data[index * EXT2_BLOCK_PTR_SIZE]);
    return EXT2_OK;
}
