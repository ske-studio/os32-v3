/* ブロック範囲が区画の中か。part_len は区画の長さ
 * (セクタ)。媒体から読んだブロック番号は壊れていることがあるので、掛け算の
 * 前に割り算の側で比べる (block_num * ext2_sectors(ctx) の桁あふれで範囲内に化けない)。 */
static int ext2_block_range_lba(const Ext2Ctx *ctx, u32 first, u32 blocks,
                                u32 *sector)
{
    u32 limit = ctx->part_len >> ctx->sector_shift;
    u32 relative, sectors;
    if (blocks == 0 || blocks > (EXT2_WRITE_SECTORS >> ctx->sector_shift)) return 0;
    if (first >= limit || blocks > limit - first) return 0;
    relative = first << ctx->sector_shift;
    sectors = blocks << ctx->sector_shift;
    if (relative > U32_MAX - ctx->base_lba) return 0;
    *sector = ctx->base_lba + relative;
    if (sectors - 1 > U32_MAX - *sector) return 0;
    return 1;
}

static int ext2_device_transfer(Ext2Ctx *ctx, u32 sector, u32 count,
                                void *dst, const void *src)
{
    if (platform_install_medium()) {
        int handled;
        int rc = install_dirty_transfer(ctx, ctx->dev, sector, count, dst, src, &handled);
        if (handled) return rc;
    }
    if (src) return dev_blk_write_lba(ctx->dev, sector, count, src);
    return dev_blk_read_lba(ctx->dev, sector, count, dst);
}

/* Mount also uses raw I/O before ctx->mounted becomes true. No allocation or
 * retained copy: Device transfers directly into the caller's destination. */
static int ext2_raw_read_blocks(Ext2Ctx *ctx, u32 first, u32 blocks, void *buf)
{
    u32 sector;
    int ret = EXT2_ERR_IO;
    if (blocks <= (EXT2_READ_SECTORS >> ctx->sector_shift) &&
        ext2_block_range_lba(ctx, first, blocks, &sector))
        ret = ext2_device_transfer(ctx, sector, blocks << ctx->sector_shift, buf, 0);
    if (ret != 0) ext2_reset_mount_cache(ctx);
    return ret;
}

static int ext2_raw_write_block(Ext2Ctx *ctx, u32 block_num, const void *buf)
{
    u32 sector;

    ext2_reset_mount_cache(ctx);
    if (!ext2_block_range_lba(ctx, block_num, 1, &sector)) return EXT2_ERR_IO;
    return ext2_device_transfer(ctx, sector, ext2_sectors(ctx), 0, buf);
}

/* **メタデータ**の I/O。失敗したらエラー状態にする (票 B8 往復 5 / 決裁 2)。
 *
 * 既定をメタデータ側に置いた — データブロックの I/O は ext2_file.c の数か所
 * だけで、そこは明示的に _data 版を呼ぶ。逆 (既定をデータ側) にすると、
 * メタデータの呼び手を 1 か所見落としただけでエラー状態が立たなくなる。 */
int ext2_read_block(Ext2Ctx *ctx, u32 block_num, void *buf)
{
    int ret = ext2_raw_read_blocks(ctx, block_num, 1, buf);
    if (ret != 0) ext2_fs_error(ctx);
    return ret;
}

int ext2_write_block(Ext2Ctx *ctx, u32 block_num, const void *buf)
{
    int ret = ext2_raw_write_block(ctx, block_num, buf);
    if (ret != 0) ext2_fs_error(ctx);
    return ret;
}

/* **データブロック**の I/O。失敗しても I/O エラーを返すだけ (Linux ext2 と同じ)。
 *   読み取り: 構造には何も起きていない。
 *   書き込み: ブロックの中身が古いか半分だけ新しいだけで、どの参照も正しい
 *             ブロックを指している (参照を書くのはメタデータ側の段)。
 * どちらも「以後の書き込みが構造を壊す」原因にならないので止めない。 */
int ext2_read_data_block(Ext2Ctx *ctx, u32 block_num, void *buf)
{
    return ext2_raw_read_blocks(ctx, block_num, 1, buf);
}

int ext2_write_data_block(Ext2Ctx *ctx, u32 block_num, const void *buf)
{
    return ext2_raw_write_block(ctx, block_num, buf);
}

int ext2_read_data_blocks(Ext2Ctx *ctx, u32 first, u32 blocks, void *dst)
{
    return ext2_raw_read_blocks(ctx, first, blocks, dst);
}

int ext2_write_data_blocks(Ext2Ctx *ctx, u32 first, u32 blocks, const void *src)
{
    u32 sector;
    ext2_reset_mount_cache(ctx);
    if (!ext2_block_range_lba(ctx, first, blocks, &sector)) return EXT2_ERR_IO;
    return ext2_device_transfer(ctx, sector, blocks << ctx->sector_shift, 0, src);
}

/* ---- セクタ 1 本だけの I/O (票 H2 §2-2-1) ----
 *
 * ext2_write_block は ブロックを複数セクタで書くので、
 * 「1 回の書き込みが失敗した = ブロックは未変更」は成り立たない。
 * 変更したフィールドを含む**セクタ 1 本だけ**を書きたい経路 (ext2_dir.c の
 * 置き換え rename の公開処理) のために、ブロック内のセクタ番号を指定できる
 * 口を出す。sect はブロック内のセクタ番号。
 *
 * **エラー状態 (ext2_fs_error) は立てない。** 公開処理は失敗したセクタを
 * 読み直して「公開済み / 未公開 / 不明」の 3 値を決めるので、どちらへ倒すか
 * (そして書き込み禁止にするか) は呼び手が決める。 */
int ext2_read_sector(Ext2Ctx *ctx, u32 block_num, u32 sect, void *buf)
{
    u32 sector;
    int ret = EXT2_ERR_IO;
    if (sect < ext2_sectors(ctx) &&
        ext2_block_range_lba(ctx, block_num, 1, &sector))
        ret = ext2_device_transfer(ctx, sector + sect, 1, buf, 0);
    if (ret != 0) ext2_reset_mount_cache(ctx);
    return ret;
}

int ext2_write_sector(Ext2Ctx *ctx, u32 block_num, u32 sect, const void *buf)
{
    u32 sector;
    ext2_reset_mount_cache(ctx);
    if (sect >= ext2_sectors(ctx) ||
        !ext2_block_range_lba(ctx, block_num, 1, &sector)) return EXT2_ERR_IO;
    return ext2_device_transfer(ctx, sector + sect, 1, 0, buf);
}

