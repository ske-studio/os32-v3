/* Reservations live only in the write workspace until the bitmap is written. */
static Ext2WriteBitmap *ext2_bitmap_find(Ext2WriteWork *w, u32 group)
{
    for (u32 i = 0; i < EXT2_WRITE_BITMAP_SLOTS; i++) {
        Ext2WriteBitmap *slot = &w->block_bitmap[i];
        if (slot->valid && slot->group == group) return slot;
    }
    return NULL;
}

int ext2_write_bitmap_reserve(Ext2Ctx *ctx, u32 *out_phys)
{
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    u32 g, bit, limit;
    if (w->scan_group < ctx->first_free_group) w->scan_group = ctx->first_free_group;
    for (g = w->scan_group; g < ctx->num_groups; g++) {
        Ext2GroupDesc *gd = ext2_gd(ctx, g);
        if (!gd) return EXT2_ERR_IO;
        if (!gd->free_blocks) {
            if (g == ctx->first_free_group) ctx->first_free_group++;
            w->scan_group = g + 1;
            continue;
        }
        Ext2WriteBitmap *slot = ext2_bitmap_find(w, g);
        if (slot && gd->free_blocks <= slot->reserved) {
            w->scan_group = g + 1;
            continue;
        }
        if (!slot) {
            for (u32 i = 0; i < EXT2_WRITE_BITMAP_SLOTS; i++) {
                Ext2WriteBitmap *candidate = &w->block_bitmap[i];
                if (!candidate->valid) { slot = candidate; break; }
                if (!candidate->reserved) slot = candidate;
            }
            if (!slot) return EXT2_WRITE_AGAIN;
            slot->valid = 0;
            slot->group = g;
            if (ext2_read_block(ctx, gd->block_bitmap, ext2_bitmap_data(ctx, slot)) != 0)
                return EXT2_ERR_IO;
            slot->valid = 1;
        }
        limit = ctx->sb_info.blocks_per_group;
        if (g == ctx->num_groups - 1) {
            u32 remaining = ctx->sb_info.total_blocks - ctx->sb_info.first_data_block -
                            g * ctx->sb_info.blocks_per_group;
            if (limit > remaining) limit = remaining;
        }
        for (bit = 0; bit < limit; bit++) {
            if (!(bit % BITS_PER_BYTE) && ext2_bitmap_data(ctx, slot)[bit / BITS_PER_BYTE] == 0xff) {
                bit += BITS_PER_BYTE - 1;
                continue;
            }
            if (ext2_bitmap_data(ctx, slot)[bit / BITS_PER_BYTE] & (1u << (bit % BITS_PER_BYTE))) continue;
            ext2_bitmap_data(ctx, slot)[bit / BITS_PER_BYTE] |= (u8)(1u << (bit % BITS_PER_BYTE));
            slot->reserved++;
            slot->dirty = 1;
            *out_phys = ctx->sb_info.first_data_block + g * ctx->sb_info.blocks_per_group + bit;
            return EXT2_OK;
        }
    }
    return EXT2_ERR_NOSPC;
}

int ext2_write_bitmap_reserve_inode(Ext2Ctx *ctx, u32 *out_ino)
{
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    Ext2WriteBitmap *slot = &w->inode_bitmap;
    Ext2WriteInodeReservation *r = &w->inode_reservation;
    u32 g, bit;
    for (g = ctx->first_free_inode_group; g < ctx->num_groups; g++) {
        Ext2GroupDesc *gd = ext2_gd(ctx, g);
        if (!gd) return EXT2_ERR_IO;
        if (gd->free_inodes == 0) {
            if (g == ctx->first_free_inode_group) ctx->first_free_inode_group++;
            continue;
        }
        slot->valid = 0;
        if (ext2_read_block(ctx, gd->inode_bitmap, ext2_bitmap_data(ctx, slot)) != 0)
            return EXT2_ERR_IO;
        slot->valid = 1;
        for (bit = 0; bit < ctx->sb_info.inodes_per_group; bit++) {
            u32 ino = g * ctx->sb_info.inodes_per_group + bit + 1;
            if (ino > ctx->sb_info.total_inodes) break;
            if (ext2_bitmap_data(ctx, slot)[bit / BITS_PER_BYTE] & (1u << (bit % BITS_PER_BYTE))) continue;
            ext2_bitmap_data(ctx, slot)[bit / BITS_PER_BYTE] |= (u8)(1u << (bit % BITS_PER_BYTE));
            slot->reserved = 1;
            slot->dirty = 1;
            r->group = g; r->bit = bit; r->reserved = 1;
            *out_ino = ino;
            return EXT2_OK;
        }
    }
    return EXT2_ERR_NOSPC;
}

void ext2_write_bitmap_cancel(Ext2Ctx *ctx, u32 physical)
{
    u32 relative = physical - ctx->sb_info.first_data_block;
    u32 group = relative / ctx->sb_info.blocks_per_group;
    u32 bit = relative % ctx->sb_info.blocks_per_group;
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    Ext2WriteBitmap *slot = ext2_bitmap_find(w, group);
    if (group < w->scan_group) w->scan_group = group;
    ext2_bitmap_data(ctx, slot)[bit / BITS_PER_BYTE] &= (u8)~(1u << (bit % BITS_PER_BYTE));
    slot->reserved--;
    slot->dirty = slot->reserved != 0;
}

int ext2_write_bitmap_commit(Ext2Ctx *ctx)
{
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    u32 g, i;
    Ext2WriteBitmap *slot;
    for (u32 j = 0; j < EXT2_WRITE_BITMAP_SLOTS; j++) {
        slot = &w->block_bitmap[j];
        g = slot->group;
        if (!slot->dirty) continue;
        Ext2GroupDesc *gd = ext2_gd(ctx, g);
        if (!gd) return EXT2_ERR_IO;
        if (ext2_write_block(ctx, gd->block_bitmap, ext2_bitmap_data(ctx, slot)) != 0)
            return EXT2_ERR_IO;
        gd->free_blocks -= slot->reserved;
        ctx->sb_info.free_blocks_count -= slot->reserved;
        slot->reserved = 0;
        slot->dirty = 0;
        ext2_meta_touch(ctx, g);
        for (i = 0; i < EXT2_WRITE_RECORDS; i++) {
            Ext2WriteRecord *r = &w->record[i];
            if ((r->flags & EXT2_WRITE_REC_NEW) && r->physical &&
                (r->physical - ctx->sb_info.first_data_block) /
                ctx->sb_info.blocks_per_group == g)
                r->flags |= EXT2_WRITE_REC_BITMAP_DONE;
        }
    }
    slot = &w->inode_bitmap;
    if (slot->dirty) {
        g = w->inode_reservation.group;
        Ext2GroupDesc *gd = ext2_gd(ctx, g);
        if (!gd) return EXT2_ERR_IO;
        if (ext2_write_block(ctx, gd->inode_bitmap, ext2_bitmap_data(ctx, slot)) != 0)
            return EXT2_ERR_IO;
        gd->free_inodes--;
        ctx->sb_info.free_inodes_count--;
        slot->reserved = 0;
        slot->dirty = 0;
        w->inode_reservation.bitmap_done = 1;
        ext2_meta_touch(ctx, g);
    }
    return EXT2_OK;
}
