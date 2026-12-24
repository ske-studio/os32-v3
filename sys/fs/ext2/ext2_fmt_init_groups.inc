/* ext2_fmt.c から同じ翻訳単位に取り込む。 */
static int fmt_init_groups(const FormatIO *ctx, const Ext2Layout *lay)
{
    u32 g, i;
    int ret;
    GroupLayout gl;
    u32 next_dot = 1;

    /* ===== 各グループのビットマップとinodeテーブルを初期化 ===== */
    for (g = 0; g < lay->num_groups; g++) {
        u32 overhead, bmap_blk, imap_blk, itable_blk;

        /* レイアウトを再計算 */
        gl.group_start = ext2_group_start(ctx->layout->first_data, lay->blocks_per_group, g);
        gl.blocks_in_group = lay->blocks_per_group;
        if (g == lay->num_groups - 1) {
            gl.blocks_in_group = lay->total_blocks - gl.group_start;
        }

        if (is_sparse_group(g)) {
            /* スパースグループ: SB + GDT + bmap + imap + itable */
            bmap_blk   = ext2_gdt_start(gl.group_start) + lay->gdt_blocks;
            imap_blk   = bmap_blk + 1;
            itable_blk = imap_blk + 1;
            overhead = (itable_blk + lay->itable_blocks) - gl.group_start;
        } else {
            /* 非スパースグループ: bmap + imap + itable のみ */
            bmap_blk  = gl.group_start;
            imap_blk  = bmap_blk + 1;
            itable_blk = imap_blk + 1;
            overhead = 1 + 1 + lay->itable_blocks;
        }

        /* ブロックビットマップ */
        ext2_mem_zero(ctx->buf, ctx->layout->block_size);
        /* オーバーヘッドブロックをマーク */
        for (i = 0; i < overhead; i++) {
            ctx->buf[i / BITS_PER_BYTE] |= (u8)(1 << (i % BITS_PER_BYTE));
        }
        /* グループ0: ルートディレクトリ用データブロック1つ */
        if (g == 0) {
            ctx->buf[overhead / BITS_PER_BYTE] |= (u8)(1 << (overhead % BITS_PER_BYTE));
        }
        /* グループ内のブロック数以降のビットを全て使用不可にマーク
         * (ext2仕様: ビットマップのパディング部分は1) */
        for (i = gl.blocks_in_group; i < lay->blocks_per_group; i++) {
            ctx->buf[i / BITS_PER_BYTE] |= (u8)(1 << (i % BITS_PER_BYTE));
        }
        ret = fmt_wr(ctx, bmap_blk, ctx->buf);
        if (ret != 0) return EXT2_ERR_IO;

        /* inodeビットマップ */
        ext2_mem_zero(ctx->buf, ctx->layout->block_size);
        if (g == 0) {
            /* inode 1-10は予約 (ビット0-9) */
            for (i = 0; i < EXT2_RESERVED_INODES; i++) {
                ctx->buf[i / BITS_PER_BYTE] |= (u8)(1 << (i % BITS_PER_BYTE));
            }
        }
        /* inodes_per_group以降のビットを全て使用不可にマーク
         * (ext2仕様: ビットマップのパディング部分は1) */
        for (i = lay->inodes_per_group; i < lay->blocks_per_group; i++) {
            ctx->buf[i / BITS_PER_BYTE] |= (u8)(1 << (i % BITS_PER_BYTE));
        }
        ret = fmt_wr(ctx, imap_blk, ctx->buf);
        if (ret != 0) return EXT2_ERR_IO;

        /* inodeテーブル (ゼロクリア) */
        ext2_mem_zero(ctx->buf, ctx->layout->block_size);
        for (i = 0; i < lay->itable_blocks; i++) {
            ret = fmt_wr(ctx, itable_blk + i, ctx->buf);
            if (ret != 0) return EXT2_ERR_IO;
        }
        if (lay->num_groups > 32 && (g + 1) * 32 >= next_dot * lay->num_groups) {
            console_printf(KLOG_ATTR, ".");
            next_dot++;
        }
    }
    if (lay->num_groups > 32) console_printf(KLOG_ATTR, "\n");

    return EXT2_OK;
}
