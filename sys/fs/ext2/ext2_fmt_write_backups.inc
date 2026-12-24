/* ext2_fmt.c から同じ翻訳単位に取り込む。 */
static int fmt_write_backups(const FormatIO *ctx, const Ext2Layout *lay)
{
    u32 g, i;
    int ret;

    /* ===== スパースグループへのSBバックアップ + GDTコピー ===== */
    for (g = 1; g < lay->num_groups; g++) {
        u32 gs;
        if (!is_sparse_group(g)) continue;
        gs = ext2_group_start(ctx->layout->first_data, lay->blocks_per_group, g);

        /* SBバックアップ: プライマリSBを読み、s_block_group_nrを変更 */
        ret = fmt_super_io(ctx, 0);
        if (ret != 0) return EXT2_ERR_IO;
        le16_wr(&ctx->buf[EXT2_SB_BLOCK_GROUP_NR_OFF], (u16)g);           /* s_block_group_nr = g */
        ret = fmt_wr(ctx, gs, ctx->buf);
        if (ret != 0) return EXT2_ERR_IO;

        /* GDTコピー: プライマリGDTを各ブロックごとにコピー */
        for (i = 0; i < lay->gdt_blocks; i++) {
            ret = fmt_rd(ctx, ext2_gdt_start(ctx->layout->first_data) + i, ctx->buf);
            if (ret != 0) return EXT2_ERR_IO;
            ret = fmt_wr(ctx, ext2_gdt_start(gs) + i, ctx->buf);
            if (ret != 0) return EXT2_ERR_IO;
        }
    }

    return EXT2_OK;
}
