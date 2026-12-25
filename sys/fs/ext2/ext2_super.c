/* ======================================================================== */
/*  EXT2_SUPER.C — ext2ファイルシステムドライバ (読み書き対応)                */
/*                                                                          */
/*  マルチインスタンス対応: 全関数が Ext2Ctx* を受け取り、                   */
/*  グローバル状態ではなくコンテキスト経由でインスタンスを識別する。          */
/*                                                                          */
/*  ブロック番号を sector_shift で区画相対のセクタ番号に変換する。          */
/* ======================================================================== */

#include "kmalloc.h"
#include "../../kern/mm/pgalloc.h"
#include "install_access.h"
#include "ext2_priv.h"
#include "platform_ext2.h"
#include "kprintf.h"

/* ======================================================================== */
/*  ブロック読み書き基盤                                                     */
/* ======================================================================== */

#include "ext2_super_block_io.inc"

/* ======================================================================== */
/*  エラー状態 (票 B8 往復 5 / ユーザー決裁 2)                               */
/* ======================================================================== */

/* SB の先頭セクタを更新する専用バッファ。**共有バッファ (g_blk / g_aux / g_dat) を
 * 使ってはいけない** — ext2_fs_error は操作の途中 (例えば二重間接表を g_blk に
 * 載せたまま内側の表の読み取りが落ちた瞬間) に呼ばれるので、共有バッファを
 * 潰すと呼び手が走査中の表が化ける (gotcha §4-24 と同じ壊れ方)。 */

enum super_update { SET_ERROR, SET_LARGE, SET_CHECK };

static int ext2_super_update(Ext2Ctx *ctx, enum super_update op, int mode)
{
    u32 sector = ext2_super_lba(ctx->base_lba);
    u8 *buf = ctx->error_sector;
    if (dev_blk_read_lba(ctx->dev, sector, 1, buf) != 0) return EXT2_ERR_IO;
    if (op == SET_CHECK) {
        le16_wr(buf + EXT2_SB_MNT_COUNT_OFF, mode);
        le16_wr(buf + EXT2_SB_MAX_MNT_COUNT_OFF, mode ? mode : 0xffff);
    } else if (op == SET_LARGE) {
        u8 *field = buf + EXT2_SB_FEATURE_RO_COMPAT_OFF;
        le32_wr(field, le32_rd(field) | EXT2_FEATURE_RO_COMPAT_LARGE_FILE);
    } else {
        u8 *field = buf + EXT2_SB_STATE_OFF;
        if (le16_rd(field) & EXT2_ERROR_FS) return EXT2_OK;
        le16_wr(field, le16_rd(field) | EXT2_ERROR_FS);
    }
    return dev_blk_write_lba(ctx->dev, sector, 1, buf) ? EXT2_ERR_IO : EXT2_OK;
}

int ext2_check_mode(const u8 *sb)
{
    u16 max = le16_rd(sb + EXT2_SB_MAX_MNT_COUNT_OFF);
    return (max == 1 || max == 2) && le16_rd(sb + EXT2_SB_MNT_COUNT_OFF) >= max ? max : 0;
}

int ext2_check_mark(Ext2Ctx *ctx, int mode)
{
    int rc = ext2_super_update(ctx, SET_CHECK, mode);
    if (!rc) ctx->check_mode = mode;
    return rc;
}

int ext2_mark_large_file(Ext2Ctx *ctx)
{
    if (ctx->sb_info.large_file) return EXT2_OK;
    if (ext2_super_update(ctx, SET_LARGE, 0)) {
        ext2_fs_error(ctx);
        return EXT2_ERR_IO;
    }
    ctx->sb_info.large_file = 1;
    return EXT2_OK;
}

void ext2_fs_error(Ext2Ctx *ctx)
{
    if (!ctx) return;
    ext2_reset_mount_cache(ctx);
    if (ctx->fs_error) return;          /* 2 回目以降は何もしない */
    ctx->fs_error = 1;                  /* **先に**立てる (下の I/O の失敗で再入しない) */

    /* フォーマット中の一時 ctx など、マウントしていない ctx は媒体に書かない */
    if (!ctx->mounted) return;

    kprintf(KLOG_LEGACY_LIGHT_RED, "[EXT2] I/O error on metadata: writes disabled until remount "
                  "(run fsck)\n");

    /* スーパーブロック (区画の先頭 + 2 セクタ) の先頭 512B に s_state が居る。
     * **そのセクタだけ**を読み直して 1 フィールドだけ変えて書く。空き数などの
     * メモリ上の値は書かない (操作の途中で、ビットマップと合っている保証が無い)。
     * 失敗しても何もしない — メモリ上のエラー状態は立っている。 */
    (void)ext2_super_update(ctx, SET_ERROR, 0);
}

int ext2_check_writable(Ext2Ctx *ctx)
{
    if (!ctx->mounted) return EXT2_ERR_NOMOUNT;
    if (ctx->fs_error || ctx->raw_written) return EXT2_ERR_ROFS;
    return EXT2_OK;
}

/* ======================================================================== */
/*  ヘルパー                                                                */
/* ======================================================================== */

/* ext2_mem_copy / ext2_mem_zero / ext2_str_len / ext2_str_ncmp は
 * ext2_priv.h のマクロで kstring 関数 (ASM最適化済み) に転送済み */

/* ======================================================================== */
/*  メタデータの汚れ / 解決済み経路の記憶                                    */
/* ======================================================================== */

/* スーパーブロックかグループ記述子を動かした側が呼ぶ。
 * 次の ext2_sync() が実際にディスクへ書く。 */
void ext2_meta_touch(Ext2Ctx *ctx, u32 group)
{
    u32 window = ctx->gd_win_block[0] == (group >> ctx->gd_shift) ? 0 : 1;
    ctx->gd_dirty[window] = 1;
    if (platform_install_medium())
        install_dirty_begin(ctx, ctx->dev, ctx->base_lba, ctx->part_len);
    ctx->meta_dirty = 1;
}

/* 名前空間を動かした側が呼ぶ (ext2_add_entry / ext2_delete_entry)。
 * 世代が進むと記憶は全部まとめて無効になる。 */
void ext2_ns_touch(Ext2Ctx *ctx)
{
    ctx->ns_gen++;
    if (ctx->ns_gen == 0) {
        /* 一周した。同じ世代番号の古い記憶と衝突しないよう全部捨てる */
        ext2_path_memo_reset(ctx);
        ctx->ns_gen = 1;
    }
}

void ext2_path_memo_reset(Ext2Ctx *ctx)
{
    int i;
    for (i = 0; i < EXT2_PATH_MEMO_N; i++) ctx->memo[i].gen = 0;
    ctx->memo_next = 0;
}

int ext2_path_memo_get(Ext2Ctx *ctx, const char *path, u32 *out_ino)
{
    int i;
    for (i = 0; i < EXT2_PATH_MEMO_N; i++) {
        if (ctx->memo[i].gen == ctx->ns_gen &&
            kstrcmp(ctx->memo[i].path, path) == 0) {
            *out_ino = ctx->memo[i].ino;
            return EXT2_OK;
        }
    }
    return EXT2_ERR_NOTFOUND;
}

void ext2_path_memo_put(Ext2Ctx *ctx, const char *path, u32 ino)
{
    int i;

    /* 収まらない経路は覚えない。kstrncpy は黙って切り詰めるので、
     * 覚えてしまうと別の経路に化けて当たる */
    if (kstrlen(path) >= OS32_MAX_PATH) return;

    for (i = 0; i < EXT2_PATH_MEMO_N; i++) {
        if (ctx->memo[i].gen == ctx->ns_gen &&
            kstrcmp(ctx->memo[i].path, path) == 0) {
            ctx->memo[i].ino = ino;
            return;
        }
    }

    i = ctx->memo_next;
    ctx->memo_next = (i + 1) % EXT2_PATH_MEMO_N;
    kstrncpy(ctx->memo[i].path, path, OS32_MAX_PATH);
    ctx->memo[i].ino = ino;
    ctx->memo[i].gen = ctx->ns_gen;
}

/* ======================================================================== */
/*  スーパーブロック / グループディスクリプタ 書き戻し                       */
/* ======================================================================== */

int ext2_write_super_raw(Ext2Ctx *ctx)
{
    int ret;
    u32 sector = ext2_super_lba(ctx->base_lba);
    ret = ext2_device_transfer(ctx, sector, EXT2_SUPER_SECTORS, ext2_block_buf(ctx), 0);
    if (ret != 0) {
        ext2_fs_error(ctx);
        return EXT2_ERR_IO;
    }
    le32_wr(&ext2_block_buf(ctx)[EXT2_SB_FREE_BLOCKS_COUNT_OFF], ctx->sb_info.free_blocks_count);
    le32_wr(&ext2_block_buf(ctx)[EXT2_SB_FREE_INODES_COUNT_OFF], ctx->sb_info.free_inodes_count);
    ext2_reset_mount_cache(ctx);
    ret = ext2_device_transfer(ctx, sector, EXT2_SUPER_SECTORS, 0, ext2_block_buf(ctx));
    if (ret != 0) ext2_fs_error(ctx);
    return ret;
}

static int ext2_gd_flush(Ext2Ctx *ctx, u32 w)
{
    if (!ctx->gd_dirty[w]) return EXT2_OK;
    u32 block = ctx->gd_win_block[w];
    u32 physical = ext2_gdt_start(ctx->sb_info.first_data_block) + block;
    /* 未使用の欄と末尾の記述子を残す。 */
    if (ext2_read_block(ctx, physical, ext2_gd_io(ctx)) != 0) return EXT2_ERR_IO;
    u32 count = ctx->num_groups - (block << ctx->gd_shift);
    for (u32 i = 0; i < (1u << ctx->gd_shift) && i < count; i++) {
        Ext2GroupDesc *gd = &ext2_window(ctx, w)[i];
        u32 offset = i * EXT2L_GD_SIZE;
        le32_wr(&ext2_gd_io(ctx)[offset + EXT2_GD_BLOCK_BITMAP_OFF], gd->block_bitmap);
        le32_wr(&ext2_gd_io(ctx)[offset + EXT2_GD_INODE_BITMAP_OFF], gd->inode_bitmap);
        le32_wr(&ext2_gd_io(ctx)[offset + EXT2_GD_INODE_TABLE_OFF], gd->inode_table);
        le16_wr(&ext2_gd_io(ctx)[offset + EXT2_GD_FREE_BLOCKS_OFF], gd->free_blocks);
        le16_wr(&ext2_gd_io(ctx)[offset + EXT2_GD_FREE_INODES_OFF], gd->free_inodes);
        le16_wr(&ext2_gd_io(ctx)[offset + EXT2_GD_USED_DIRS_OFF], gd->used_dirs);
    }
    if (ext2_write_block(ctx, physical, ext2_gd_io(ctx)) != 0) return EXT2_ERR_IO;
    ctx->gd_dirty[w] = 0;
    return EXT2_OK;
}

int ext2_write_gd_raw(Ext2Ctx *ctx)
{
    if (ext2_gd_flush(ctx, 0) != 0) return EXT2_ERR_IO;
    return ext2_gd_flush(ctx, 1);
}

Ext2GroupDesc *ext2_gd(Ext2Ctx *ctx, u32 group)
{
    u32 block = group >> ctx->gd_shift;
    u32 index = group & ((1u << ctx->gd_shift) - 1);
    for (u32 w = 0; w < 2; w++) {
        if (ctx->gd_win_block[w] == block) {
            ctx->gd_recent = w;
            return &ext2_window(ctx, w)[index];
        }
    }
    u32 w = 1 - ctx->gd_recent;
    if (ext2_gd_flush(ctx, w) != 0 ||
        ext2_read_block(ctx, ext2_gdt_start(ctx->sb_info.first_data_block) + block, ext2_gd_io(ctx)) != 0)
        return NULL;
    for (u32 i = 0; i < (1u << ctx->gd_shift); i++) {
        Ext2GroupDesc *gd = &ext2_window(ctx, w)[i];
        u32 offset = i * EXT2L_GD_SIZE;
        gd->block_bitmap = le32_rd(&ext2_gd_io(ctx)[offset + EXT2_GD_BLOCK_BITMAP_OFF]);
        gd->inode_bitmap = le32_rd(&ext2_gd_io(ctx)[offset + EXT2_GD_INODE_BITMAP_OFF]);
        gd->inode_table  = le32_rd(&ext2_gd_io(ctx)[offset + EXT2_GD_INODE_TABLE_OFF]);
        gd->free_blocks  = le16_rd(&ext2_gd_io(ctx)[offset + EXT2_GD_FREE_BLOCKS_OFF]);
        gd->free_inodes  = le16_rd(&ext2_gd_io(ctx)[offset + EXT2_GD_FREE_INODES_OFF]);
        gd->used_dirs    = le16_rd(&ext2_gd_io(ctx)[offset + EXT2_GD_USED_DIRS_OFF]);
    }
    ctx->gd_win_block[w] = block;
    ctx->gd_recent = w;
    return &ext2_window(ctx, w)[index];
}

/* ======================================================================== */
/*  マウント / アンマウント                                                  */
/* ======================================================================== */

static int ext2_mount_supported(const u8 *sb)
{
    u32 log_size = le32_rd(sb + EXT2_SB_LOG_BLOCK_SIZE_OFF);
    if (ext2_bad_block_size(log_size)) {
        console_printf(KLOG_LEGACY_LIGHT_RED,
                       "[EXT2] not mounted: block size %u (supported: 1024, 4096)\n",
                       (u32)EXT2_BLOCK_SIZE << log_size);
        return EXT2_ERR_MAGIC;
    }
    u32 rev = le32_rd(sb + EXT2_SB_REV_LEVEL_OFF);
    u32 incompat = le32_rd(sb + EXT2_SB_FEATURE_INCOMPAT_OFF);
    u32 ro_compat = le32_rd(sb + EXT2_SB_FEATURE_RO_COMPAT_OFF);
    if (ext2_bad_features(rev, incompat, ro_compat)) {
        console_printf(KLOG_LEGACY_LIGHT_RED,
                       "[EXT2] not mounted: unsupported features (rev %u, incompat 0x%x, ro_compat 0x%x)\n",
                       rev, incompat, ro_compat);
        return EXT2_ERR_MAGIC;
    }
    return EXT2_OK;
}

int ext2_mount(Ext2Ctx *ctx, int ide_drive)
{
    int ret, i;

    ext2_read_cache_reset();
    if (ctx->mounted) ext2_unmount(ctx);
    ret = platform_ext2_resolve(ide_drive, &ctx->dev, &ctx->base_lba, &ctx->part_len);
    if (ret != EXT2_OK) return ret;
    ctx->drive_num = ide_drive;
    if (ctx->part_len < EXT2_MIN_PART_SECTORS) return EXT2_ERR_NOPART;   /* 主 SB が収まらない */

    /* スーパーブロック読み込み: Device API 経由 */
    {
        u8 sb_sect[EXT2_SECTOR_SIZE];
        ret = dev_blk_read_lba(ctx->dev, ext2_super_lba(ctx->base_lba), 1, sb_sect);
        if (ret != 0) return EXT2_ERR_IO;
        kmemcpy(ctx->block_buf, sb_sect, EXT2_SECTOR_SIZE);
        
        ret = dev_blk_read_lba(ctx->dev, ext2_super_lba(ctx->base_lba) + 1, 1, sb_sect);
        if (ret != 0) return EXT2_ERR_IO;
        kmemcpy(ctx->block_buf + EXT2_SECTOR_SIZE, sb_sect, EXT2_SECTOR_SIZE);
    }

    {
        u16 magic = le16_rd(&ctx->block_buf[EXT2_SB_MAGIC_OFF]);
        if (magic != EXT2_SUPER_MAGIC) return EXT2_ERR_MAGIC;
    }

    ret = ext2_mount_supported(ctx->block_buf);
    if (ret != EXT2_OK) return ret;

    ctx->sb_info.large_file = !!(le32_rd(ctx->block_buf + EXT2_SB_FEATURE_RO_COMPAT_OFF) &
                                 EXT2_FEATURE_RO_COMPAT_LARGE_FILE);
    ctx->sb_info.total_inodes     = le32_rd(&ctx->block_buf[EXT2_SB_INODES_COUNT_OFF]);
    ctx->sb_info.total_blocks     = le32_rd(&ctx->block_buf[EXT2_SB_BLOCKS_COUNT_OFF]);
    ctx->sb_info.free_blocks_count = le32_rd(&ctx->block_buf[EXT2_SB_FREE_BLOCKS_COUNT_OFF]);
    ctx->sb_info.free_inodes_count = le32_rd(&ctx->block_buf[EXT2_SB_FREE_INODES_COUNT_OFF]);
    ctx->sb_info.first_data_block = le32_rd(&ctx->block_buf[EXT2_SB_FIRST_DATA_BLOCK_OFF]);
    ctx->block_shift = 10 + le32_rd(ctx->block_buf + EXT2_SB_LOG_BLOCK_SIZE_OFF);
    ctx->addr_shift = ctx->block_shift - 2;   /* 4-byte pointers */
    ctx->gd_shift = ctx->block_shift - 5;     /* 32-byte descriptors */
    ctx->sector_shift = ctx->block_shift - 9; /* 512-byte sectors */
    ctx->sb_info.block_size = 1u << ctx->block_shift;
    ctx->sb_info.blocks_per_group = le32_rd(&ctx->block_buf[EXT2_SB_BLOCKS_PER_GROUP_OFF]);
    ctx->sb_info.inodes_per_group = le32_rd(&ctx->block_buf[EXT2_SB_INODES_PER_GROUP_OFF]);
    ctx->sb_info.magic            = le16_rd(&ctx->block_buf[EXT2_SB_MAGIC_OFF]);
    ctx->sb_info.first_ino        = le32_rd(&ctx->block_buf[EXT2_SB_FIRST_INO_OFF]);
    /* ファイルシステムが区画より大きい = 区画表と中身が食い違っている。
     * マウントすると区画の外 (次の区画・ディスクの外) を割り当てに使う。 */
    if (ctx->sb_info.total_blocks > (ctx->part_len >> ctx->sector_shift)) {
        kprintf(KLOG_LEGACY_LIGHT_RED, "[EXT2] fs (%u blocks) exceeds partition (%u sectors)\n",
                ctx->sb_info.total_blocks, ctx->part_len);
        return EXT2_ERR_NOPART;
    }
    /* 媒体にエラーの印が残っていても**読み書きでマウントする** (Linux と同じ、
     * ユーザー決裁 2 の条件)。警告だけ出す。エラーの印は fsck が消す。 */
    ctx->fs_error = 0;
    ctx->check_mode = ext2_check_mode(ctx->block_buf);
    ctx->check_window = ctx->raw_written = 0;
    ctx->mounted_with_errors =
        (le16_rd(&ctx->block_buf[EXT2_SB_STATE_OFF]) & EXT2_ERROR_FS) ? 1 : 0;
    if (ctx->mounted_with_errors) {
        kprintf(KLOG_LEGACY_YELLOW, "[EXT2] warning: mounting fs with errors, "
                      "run fsck\n");
    }
    ctx->sb_info.inode_size       = le16_rd(&ctx->block_buf[EXT2_SB_INODE_SIZE_OFF]);
    if (ctx->sb_info.inode_size == 0) ctx->sb_info.inode_size = EXT2L_INODE_SIZE;

    for (i = 0; i < EXT2_VOLUME_NAME_LEN; i++) {
        ctx->sb_info.volume_name[i] = (char)ctx->block_buf[EXT2_SB_VOLUME_NAME_OFF + i];
    }
    ctx->sb_info.volume_name[EXT2_VOLUME_NAME_LEN] = '\0';

    /* グループ数を計算 */
    ctx->num_groups = (ctx->sb_info.total_blocks - ctx->sb_info.first_data_block
                       + ctx->sb_info.blocks_per_group - 1)
                      / ctx->sb_info.blocks_per_group;
    if (ctx->num_groups == 0) ctx->num_groups = 1;
    if (ctx->num_groups > EXT2_MAX_GROUPS) {
        console_printf(KLOG_LEGACY_LIGHT_RED, "[EXT2] not mounted: too large (%u groups, max %u)\n",
                       ctx->num_groups, EXT2_MAX_GROUPS);
        return EXT2_ERR_IO;
    }

    if (ctx->block_shift == 12) {
        /* About 87 KiB for as long as it stays mounted: too much of the 192 KiB kernel heap. */
        u32 phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, EXT2_LARGE_PAGES);
        if (!phys) {
            console_printf(KLOG_LEGACY_LIGHT_RED, "[EXT2] not mounted: not enough memory for 4096-byte blocks\n");
            return EXT2_ERR_IO;
        }
        Ext2LargeWork *large = P2V(phys);
        kmemset(large, 0, sizeof(*large));
        ctx->work = &large->work;
        ctx->cache = &large->cache;
    } else if (VFS_MOUNT_DEV_TYPE(ide_drive) == VFS_DEV_LOOP) {
        ctx->work = kzalloc(sizeof(Ext2SmallWork));
        if (!ctx->work) return EXT2_ERR_IO;
        ctx->cache = NULL;
    } else {
        ctx->work = &ext2_shared_work.work;
        ctx->cache = &ext2_shared_cache.cache;
    }
    ctx->gd_win_block[0] = ctx->gd_win_block[1] = ~(u32)0;
    ctx->gd_dirty[0] = ctx->gd_dirty[1] = 0;
    ctx->gd_recent = 1;
    ctx->first_free_group = ctx->first_free_inode_group = 0;
    if (!ext2_gd(ctx, 0)) {
        ext2_unmount(ctx);
        return EXT2_ERR_IO;
    }

    ctx->mounted = 1;
    /* 読み込んだばかり = ディスクと一致。経路の記憶も持ち越さない
     * (ctx は使い回されることがある) */
    ctx->meta_dirty = 0;
    ctx->ns_gen = 1;
    ext2_path_memo_reset(ctx);

    return EXT2_OK;
}

void ext2_unmount(Ext2Ctx *ctx)
{
    if (ctx->mounted) ext2_sync(ctx);
    if (platform_install_medium()) install_dirty_finish(ctx);
    ext2_reset_mount_cache(ctx);
    if (ext2_large(ctx))
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, V2P(ctx->work) / MEM_PAGE_SIZE, EXT2_LARGE_PAGES);
    else if (ctx->work && ctx->work != &ext2_shared_work.work) kfree(ctx->work);
    ctx->work = NULL;
    ctx->cache = NULL;
    ctx->mounted = 0;
}

int ext2_is_mounted_ctx(Ext2Ctx *ctx) { return ctx->mounted; }

static int ext2_sync_metadata(Ext2Ctx *ctx)
{
    int ret;
    if (!ctx->mounted) return EXT2_ERR_NOMOUNT;

    /* エラー状態では空き数も書き戻さない (票 B8 往復 5 / 決裁 2)。メモリ上の
     * 数は成功したビットマップの書き込みだけを数えているが、エラーの後の媒体を
     * これ以上動かさない方針を優先する (数のずれは e2fsck が直す)。
     * 書き戻すべきものが残っていたなら「戻った時点でディスクが正しい」とは
     * 言えないので失敗を返す。
     *
     * **返すのは ROFS ではなく IO**。ROFS は「操作の入口で断った = 何もしていない」
     * (ext2_check_writable) にだけ使う。ここへ来るのは操作が走った後で、
     * 原因はその操作の途中の I/O エラーなので IO が正しい (呼び手の操作が
     * 自分の IO / 漏れを返す前に sync の ROFS で上書きしないため)。 */
    if (ctx->fs_error) return ctx->meta_dirty ? EXT2_ERR_IO : EXT2_OK;

    /* 空きブロック数・空き inode 数・グループ記述子が前回の書き戻しから
     * 一つも動いていなければ、書き戻すものは無い。write-through の契約は
     * 変わらない (戻った時点でディスクは正しい) — 同じ中身を read-modify-
     * write し直す 4 ブロック (= 8 セクタ) を出さないだけ。票 S6-P: 追記
     * 1 回あたり 26 セクタのうち 8 セクタがこれだった。 */
    if (!ctx->meta_dirty) return EXT2_OK;

    ret = ext2_write_super_raw(ctx);
    if (ret != 0) return ret;
    ret = ext2_write_gd_raw(ctx);
    if (ret != 0) return ret;
    if (platform_install_medium()) install_dirty_finish(ctx);
    ctx->meta_dirty = 0;
    return EXT2_OK;
}

int ext2_sync(Ext2Ctx *ctx)
{
    if (!platform_install_medium() || !ctx->mounted) return ext2_sync_metadata(ctx);
    struct install_access pin;
    int pinned = install_sync_pin(ctx->dev, ctx->base_lba, &pin);
    if (pinned < 0) return EXT2_ERR_IO;
    int rc = ext2_sync_metadata(ctx);
    if (pinned) install_complete(&pin);
    return rc;
}

/* ======================================================================== */
