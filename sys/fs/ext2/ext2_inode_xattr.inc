/* 消える inode が指していた拡張属性ブロックの参照を 1 つ減らす。
 * 呼び手は file_acl を 0 にした inode を先に書いてある。見出しが属性の物で
 * なければ触らない (漏れ)。戻り値 EXT2_OK 以外は「返せなかった」。 */
static int ext2_xattr_drop(Ext2Ctx *ctx, u32 acl)
{
    u8 *head = ext2_block_buf(ctx);
    u32 refs;

    if (acl < ctx->sb_info.first_data_block || acl >= ctx->sb_info.total_blocks)
        return EXT2_ERR_INVAL;
    if (ext2_read_block(ctx, acl, head) != 0) return EXT2_ERR_IO;
    if (le32_rd(head) != EXT2_XATTR_MAGIC || le32_rd(head + EXT2_XATTR_BLOCKS_OFF) != 1)
        return EXT2_ERR_INVAL;
    refs = le32_rd(head + EXT2_XATTR_REFCOUNT_OFF);
    if (refs <= 1) return ext2_free_block(ctx, acl);
    le32_wr(head + EXT2_XATTR_REFCOUNT_OFF, refs - 1);
    return ext2_write_block(ctx, acl, head) == 0 ? EXT2_OK : EXT2_ERR_IO;
}
