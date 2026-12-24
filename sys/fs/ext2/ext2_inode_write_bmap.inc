static Ext2WriteTable *ext2_write_table_find(Ext2Ctx *ctx, u32 physical)
{
    u32 i;
    for (i = 0; i < EXT2_WRITE_TABLE_SLOTS; i++) {
        Ext2WriteTable *slot = &ext2_write_workspace(ctx)->table[i];
        if (slot->valid && slot->physical == physical) return slot;
    }
    return (Ext2WriteTable *)0;
}

/* A fresh child must not evict its parent before the link is installed. */
static int ext2_write_table_load(Ext2Ctx *ctx, u32 physical, int level,
                                 int fresh, u32 parent, Ext2WriteTable **out)
{
    Ext2WriteTable *slot = ext2_write_table_find(ctx, physical);
    if (slot) { *out = slot; return EXT2_OK; }
    for (u32 i = 0; i < EXT2_WRITE_TABLE_SLOTS; i++) {
        Ext2WriteTable *candidate = &ext2_write_workspace(ctx)->table[i];
        if (candidate->valid && (candidate->dirty || candidate->physical == parent)) continue;
        slot = candidate;
        if (!slot->valid || slot->level == level) break;
    }
    if (!slot) return EXT2_WRITE_AGAIN;
    slot->level = level;
    slot->valid = 0;
    if (fresh) ext2_mem_zero(ext2_table_data(ctx, slot), ctx->sb_info.block_size);
    else if (ext2_read_block(ctx, physical, ext2_table_data(ctx, slot)) != 0) return EXT2_ERR_IO;
    slot->physical = physical;
    slot->valid = 1;
    slot->dirty = fresh;
    *out = slot;
    return EXT2_OK;
}

static void ext2_write_link(Ext2Ctx *ctx, u32 parent, u16 index, u32 physical)
{
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    if (parent == 0) w->inode.current.block[index] = physical;
    else {
        Ext2WriteTable *slot = ext2_write_table_find(ctx, parent);
        le32_wr(ext2_table_data(ctx, slot) + index * EXT2_BLOCK_PTR_SIZE, physical);
        slot->dirty = 1;
    }
    w->inode.dirty = 1;
}

static int ext2_write_new_table(Ext2Ctx *ctx, u32 parent, u16 index,
                                int level, u32 *physical)
{
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    Ext2WriteTable *slot;
    Ext2WriteRecord *r;
    if (w->inode.current.blocks > 0xffffffffu - ext2_sectors(ctx)) return EXT2_ERR_FBIG;
    int ret = ext2_write_bitmap_reserve(ctx, physical);
    if (ret != 0) return ret;
    ret = ext2_write_table_load(ctx, *physical, level, 1, parent, &slot);
    if (ret != 0) { ext2_write_bitmap_cancel(ctx, *physical); return ret; }
    r = &w->record[EXT2_WRITE_WINDOW_BLOCKS + w->table_count++];
    r->physical = *physical; r->parent = parent; r->index = index;
    r->kind = level ? EXT2_WRITE_KIND_UPPER : EXT2_WRITE_KIND_LOWER;
    r->flags = EXT2_WRITE_REC_NEW | EXT2_WRITE_REC_LINKED;
    ext2_write_link(ctx, parent, index, *physical);
    w->inode.current.blocks += ext2_sectors(ctx);
    return EXT2_OK;
}

/* Locate the leaf pointer; parent == 0 denotes the inode. */
static int ext2_write_leaf(Ext2Ctx *ctx, u32 logical, int create,
                            u32 *parent, u16 *index)
{
    Ext2Inode *inode = &ext2_write_workspace(ctx)->inode.current;
    Ext2WriteTable *slot;
    u32 physical, span = ext2_addresses(ctx);
    int level = 0;
    *parent = 0;
    if (logical >= ext2_file_blocks(ctx)) return EXT2_ERR_FBIG;
    if (logical < EXT2_NDIR_BLOCKS) { *index = (u16)logical; return EXT2_OK; }
    logical -= EXT2_NDIR_BLOCKS;
    while (logical >= span) {
        logical -= span;
        span *= ext2_addresses(ctx);
        level++;
    }
    *index = EXT2_IND_BLOCK + level;
    physical = inode->block[*index];
    for (; level >= 0; level--) {
        int ret;
        if (!physical) {
            if (!create) { *parent = 0; return EXT2_OK; }
            ret = ext2_write_new_table(ctx, *parent, *index, level, &physical);
            if (ret != 0) return ret;
        }
        ret = ext2_write_table_load(ctx, physical, level, 0, 0, &slot);
        if (ret != 0) return ret;
        *parent = physical;
        *index = (u16)((logical >> (level * ctx->addr_shift)) & (ext2_addresses(ctx) - 1));
        if (level) physical = le32_rd(ext2_table_data(ctx, slot) + *index * EXT2_BLOCK_PTR_SIZE);
    }
    return EXT2_OK;
}

int ext2_write_bmap_get(Ext2Ctx *ctx, u32 logical, u32 *out_phys)
{
    u32 parent;
    u16 index;
    int ret;
    *out_phys = 0;
    ret = ext2_write_leaf(ctx, logical, 0, &parent, &index);
    if (ret != 0) return ret;
    if (logical < EXT2_NDIR_BLOCKS) *out_phys = ext2_write_workspace(ctx)->inode.current.block[index];
    else if (parent) *out_phys = le32_rd(ext2_table_data(ctx, ext2_write_table_find(ctx, parent)) +
                                       index * EXT2_BLOCK_PTR_SIZE);
    return EXT2_OK;
}

int ext2_write_bmap_set(Ext2Ctx *ctx, u32 logical, u32 physical)
{
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    u32 parent;
    u16 index;
    Ext2WriteRecord *r = &w->record[w->data_count - 1];
    int ret = ext2_write_leaf(ctx, logical, 1, &parent, &index);
    if (ret != 0) return ret;
    if (w->inode.current.blocks > 0xffffffffu - ext2_sectors(ctx)) return EXT2_ERR_FBIG;
    r->parent = parent; r->index = index;
    ext2_write_link(ctx, parent, index, physical);
    r->flags |= EXT2_WRITE_REC_LINKED;
    w->inode.current.blocks += ext2_sectors(ctx);
    return EXT2_OK;
}

static void ext2_write_cancel_record(Ext2Ctx *ctx, Ext2WriteRecord *r)
{
    if (!(r->flags & EXT2_WRITE_REC_NEW) || !r->physical) return;
    if (r->flags & EXT2_WRITE_REC_LINKED) {
        ext2_write_link(ctx, r->parent, r->index, 0);
        ext2_write_workspace(ctx)->inode.current.blocks -= ext2_sectors(ctx);
    }
    ext2_write_bitmap_cancel(ctx, r->physical);
    r->flags = 0;
    r->physical = 0;
}

void ext2_write_bmap_trim(Ext2Ctx *ctx)
{
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    u32 i, j;
    for (i = w->data_done; i < w->data_count; i++)
        ext2_write_cancel_record(ctx, &w->record[i]);
    /* Reverse creation order drops empty children before their new parents. */
    for (i = w->table_count; i > 0; i--) {
        Ext2WriteRecord *r = &w->record[EXT2_WRITE_WINDOW_BLOCKS + i - 1];
        Ext2WriteTable *slot;
        if (!r->physical) continue;
        slot = ext2_write_table_find(ctx, r->physical);
        for (j = 0; j < ctx->sb_info.block_size && ext2_table_data(ctx, slot)[j] == 0; j++) { }
        if (j != ctx->sb_info.block_size) continue;
        ext2_write_cancel_record(ctx, r);
        slot->valid = 0; slot->dirty = 0;
    }
}

int ext2_write_bmap_commit(Ext2Ctx *ctx)
{
    for (int level = 0; level < 3; level++) {
        for (u32 i = 0; i < EXT2_WRITE_TABLE_SLOTS; i++) {
            Ext2WriteTable *slot = &ext2_write_workspace(ctx)->table[i];
            if (!slot->valid || !slot->dirty || slot->level != level) continue;
            if (ext2_write_block(ctx, slot->physical, ext2_table_data(ctx, slot)) != 0) return EXT2_ERR_IO;
            slot->dirty = 0;
        }
    }
    return EXT2_OK;
}
