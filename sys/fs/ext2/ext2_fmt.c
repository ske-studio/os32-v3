#include "install_access.h"
#include "kprintf.h"
#include "ext2_priv.h"
#include "ext2_layout.h"   /* 大きさの固定点 (票 TASK_HDD_INSTALL N7) */
#include "ext2_medium_contract.h"

static const struct ext2_medium_ops *media[EXT2_MEDIUM_LOOP + 1];

int ext2_medium_register(int kind, const struct ext2_medium_ops *ops)
{
    if (kind < EXT2_MEDIUM_HD || kind > EXT2_MEDIUM_LOOP || !ops) return -1;
    if (kind == EXT2_MEDIUM_LOOP && !ops->claims) return -1;
    if (media[kind]) return -1;
    media[kind] = ops;
    return 0;
}

/*  ext2_format — ディスクにext2ファイルシステムを作成                       */
/*                                                                          */
/*  マルチブロックグループ対応、1KBブロック、128バイトinode。                 */
/*  SPARSE_SUPER対応: Linux mkfs.ext2/e2fsck互換のレイアウトを生成する。     */
/*                                                                          */
/*  スパースグループ規則:                                                    */
/*    グループ 0, 1, 3^n, 5^n, 7^n にのみSBバックアップ+GDTコピーを配置。  */
/*    それ以外のグループはビットマップから開始する。                          */
/*                                                                          */
/*  各グループのレイアウト:                                                  */
/*    スパースグループ:                                                      */
/*      SBバックアップ(1) + GDTコピー(N) + bmap(1) + imap(1) + itable       */
/*    非スパースグループ:                                                    */
/*      bmap(1) + imap(1) + itable                                          */
/* ======================================================================== */

/* formatter 専用の作業域: 下の媒体が ext2 の上の像だと、その inode の I/O が ext2_g_blk を作業域に使い、書く途中で潰すため共有しない (段 6c の N5・試験 A5)。 */
static u8 fmt_blk[EXT2_BLOCK_SIZE];

typedef struct {
    const struct ext2_medium_ops *ops;
    Device *dev;
    u32 base_lba, part_len;
    const struct install_access *access;
} FormatIO;

/* format の I/O は 1 KiB ブロック単位。主 SB の位置は区画相対 LBA から引く。 */
static u32 fmt_super_block(void)
{
    return ext2_super_lba(0) / EXT2_SECTORS_PER_BLOCK;
}

static int fmt_sector(const FormatIO *ctx, u32 block, u32 *sector)
{
    if (block >= ctx->part_len / EXT2_SECTORS_PER_BLOCK) return 0;
    u32 offset = block * EXT2_SECTORS_PER_BLOCK;
    if (ctx->base_lba > U32_MAX - offset) return 0;
    *sector = ctx->base_lba + offset;
    return *sector <= U32_MAX - (EXT2_SECTORS_PER_BLOCK - 1);
}

static int fmt_wr(const FormatIO *ctx, u32 block, const void *buf)
{
    u32 sector;
    int ret = EXT2_ERR_IO;
    if (ctx->ops->after_write) ctx->ops->after_write();
    if (fmt_sector(ctx, block, &sector)) {
        if (platform_install_medium() && ctx->access && ctx->access->generation)
            ret = install_format_transfer(ctx->access, sector, EXT2_SECTORS_PER_BLOCK, 0, buf);
        else ret = dev_blk_write_lba(ctx->dev, sector, EXT2_SECTORS_PER_BLOCK, buf);
    }
    /* ext2_fs_error used to invalidate even for the temporary context. */
    if (ret && ctx->ops->after_write) ctx->ops->after_write();
    return ret;
}

static int fmt_rd(const FormatIO *ctx, u32 block, void *buf)
{
    u32 sector;
    int ret = EXT2_ERR_IO;
    if (fmt_sector(ctx, block, &sector)) {
        if (platform_install_medium() && ctx->access && ctx->access->generation)
            ret = install_format_transfer(ctx->access, sector, EXT2_SECTORS_PER_BLOCK, buf, 0);
        else ret = dev_blk_read_lba(ctx->dev, sector, EXT2_SECTORS_PER_BLOCK, buf);
    }
    if (ret && ctx->ops->after_write) {
        ctx->ops->after_write(); /* raw read failure */
        ctx->ops->after_write(); /* ext2_fs_error for the temporary context */
    }
    return ret;
}

/* グループごとのメタデータ情報 */
typedef struct {
    u32 group_start;    /* グループの最初のブロック番号 (first_data_blockからの絶対値) */
    u32 block_bitmap;   /* ブロックビットマップのブロック番号 */
    u32 inode_bitmap;   /* inodeビットマップのブロック番号 */
    u32 inode_table;    /* inodeテーブル開始ブロック番号 */
    u32 data_start;     /* データブロック開始位置 */
    u32 blocks_in_group;/* このグループのブロック数 */
    u32 inodes_in_group;/* このグループのinode数 */
    u32 inode_tbl_blocks;/* inodeテーブルのブロック数 */
} GroupLayout;

/* SPARSE_SUPER規則: 0, 1, 3^n, 5^n, 7^n のグループにSBバックアップを配置
 * (規則の正典は sys/fs/ext2/ext2_layout.c — 必要量の計算と同じ関数を使う) */
#define is_sparse_group(g)  ext2_layout_is_sparse(g)

/* ===== Block 1: スーパーブロック =====
 * lay (ext2_layout_plan の結果) から SB を組んで block 1 に書く。
 * fmt_wr の結果をそのまま返し、EXT2_ERR_IO への変換は呼び手がする。
 * s_free_blocks_count はここでは仮値 0 (fmt_write_groups が後で埋める)。 */
static inline int fmt_write_super(const FormatIO *ctx, const Ext2Layout *lay)
{
    ext2_mem_zero(fmt_blk, EXT2_BLOCK_SIZE);
    le32_wr(&fmt_blk[EXT2_SB_INODES_COUNT_OFF], lay->inodes_count);         /* s_inodes_count */
    le32_wr(&fmt_blk[EXT2_SB_BLOCKS_COUNT_OFF], lay->total_blocks);         /* s_blocks_count */
    le32_wr(&fmt_blk[EXT2_SB_R_BLOCKS_COUNT_OFF], 0);                         /* s_r_blocks_count */
    /* s_free_blocks_count は後で計算 (仮値) */
    le32_wr(&fmt_blk[EXT2_SB_FREE_BLOCKS_COUNT_OFF], 0);
    le32_wr(&fmt_blk[EXT2_SB_FREE_INODES_COUNT_OFF], lay->inodes_count - EXT2_RESERVED_INODES);   /* s_free_inodes_count (予約inode 1-10) */
    le32_wr(&fmt_blk[EXT2_SB_FIRST_DATA_BLOCK_OFF], EXT2L_FIRST_DATA_BLOCK);                        /* s_first_data_block (1 for 1KB block) */
    le32_wr(&fmt_blk[EXT2_SB_LOG_BLOCK_SIZE_OFF], 0);                        /* s_log_block_size (0 = 1KB) */
    le32_wr(&fmt_blk[EXT2_SB_LOG_FRAG_SIZE_OFF], 0);                        /* s_log_frag_size */
    le32_wr(&fmt_blk[EXT2_SB_BLOCKS_PER_GROUP_OFF], EXT2_BLOCKS_PER_GROUP_MAX); /* s_blocks_per_group */
    le32_wr(&fmt_blk[EXT2_SB_FRAGS_PER_GROUP_OFF], EXT2_BLOCKS_PER_GROUP_MAX); /* s_frags_per_group */
    le32_wr(&fmt_blk[EXT2_SB_INODES_PER_GROUP_OFF], lay->inodes_per_group);    /* s_inodes_per_group */
    le32_wr(&fmt_blk[EXT2_SB_MTIME_OFF], 0);                        /* s_mtime */
    le32_wr(&fmt_blk[EXT2_SB_WTIME_OFF], ext2_current_time());      /* s_wtime */
    le16_wr(&fmt_blk[EXT2_SB_MNT_COUNT_OFF], 0);                        /* s_mnt_count */
    le16_wr(&fmt_blk[EXT2_SB_MAX_MNT_COUNT_OFF], (u16)0xFFFF);              /* s_max_mnt_count */
    le16_wr(&fmt_blk[EXT2_SB_MAGIC_OFF], EXT2_SUPER_MAGIC);         /* s_magic */
    le16_wr(&fmt_blk[EXT2_SB_STATE_OFF], EXT2_VALID_FS); /* s_state */
    /* s_errors = RO (票 B8 往復 5)。OS32 自身は値に関わらずメタデータの I/O エラーで
     * 以後の書き込みを止める (ext2_fs_error)。以前の CONTINUE はその振る舞いと
     * 食い違い、ホストの Linux がこの像をマウントしたときにもエラー後に書き続けた。 */
    le16_wr(&fmt_blk[EXT2_SB_ERRORS_OFF], EXT2_ERRORS_RO);
    le16_wr(&fmt_blk[EXT2_SB_MINOR_REV_LEVEL_OFF], 0);                        /* s_minor_rev_level */
    le32_wr(&fmt_blk[EXT2_SB_LASTCHECK_OFF], 0);                        /* s_lastcheck */
    le32_wr(&fmt_blk[EXT2_SB_CHECKINTERVAL_OFF], 0);                        /* s_checkinterval */
    le32_wr(&fmt_blk[EXT2_SB_CREATOR_OS_OFF], 0);                        /* s_creator_os = LINUX */
    le32_wr(&fmt_blk[EXT2_SB_REV_LEVEL_OFF], 1);                        /* s_rev_level = DYNAMIC_REV */
    le16_wr(&fmt_blk[EXT2_SB_DEF_RESUID_OFF], 0);                        /* s_def_resuid */
    le16_wr(&fmt_blk[EXT2_SB_DEF_RESGID_OFF], 0);                        /* s_def_resgid */
    le32_wr(&fmt_blk[EXT2_SB_FIRST_INO_OFF], EXT2_FIRST_NONRESERVED_INO);                       /* s_first_ino */
    le16_wr(&fmt_blk[EXT2_SB_INODE_SIZE_OFF], EXT2L_INODE_SIZE);                      /* s_inode_size */
    le16_wr(&fmt_blk[EXT2_SB_BLOCK_GROUP_NR_OFF], 0);                        /* s_block_group_nr */
    le32_wr(&fmt_blk[EXT2_SB_FEATURE_INCOMPAT_OFF], EXT2_FEATURE_INCOMPAT_FILETYPE);
    le32_wr(&fmt_blk[EXT2_SB_FEATURE_RO_COMPAT_OFF], EXT2_FEATURE_RO_COMPAT_SPARSE_SUPER);
    /* s_volume_name at offset 120 */
    fmt_blk[EXT2_SB_VOLUME_NAME_OFF] = 'O'; fmt_blk[EXT2_SB_VOLUME_NAME_OFF + 1] = 'S'; fmt_blk[EXT2_SB_VOLUME_NAME_OFF + 2] = '3'; fmt_blk[EXT2_SB_VOLUME_NAME_OFF + 3] = '2';
    fmt_blk[EXT2_SB_VOLUME_NAME_OFF + 4] = '_'; fmt_blk[EXT2_SB_VOLUME_NAME_OFF + 5] = 'H'; fmt_blk[EXT2_SB_VOLUME_NAME_OFF + 6] = 'D'; fmt_blk[EXT2_SB_VOLUME_NAME_OFF + 7] = 'D';

    return fmt_wr(ctx, fmt_super_block(), fmt_blk);
}

/* ===== グループ0: inode 2 (ルートディレクトリ) =====
 * inode テーブルの inode 2 を読み書きして root を作り、直後のデータブロックに
 * "." と ".." を書く。fmt_blk を作業域に使う。I/O が失敗したら EXT2_ERR_IO、
 * 成功で EXT2_OK。 */
static inline int fmt_write_root(const FormatIO *ctx, u32 gdt_blocks,
                                 u32 inode_tbl_blocks_per_group)
{
    int ret;
    u32 itable_g0, ino_block, ino_offset, root_data_blk;

    itable_g0 = ext2_gdt_start(EXT2L_FIRST_DATA_BLOCK) + gdt_blocks + 1 + 1; /* boot+SB+GDT+bmap+imap */
    ino_block = itable_g0 + (1 * EXT2L_INODE_SIZE) / EXT2_BLOCK_SIZE;  /* inode 2 = index 1 */
    ino_offset = (1 * EXT2L_INODE_SIZE) % EXT2_BLOCK_SIZE;
    root_data_blk = itable_g0 + inode_tbl_blocks_per_group; /* オーバーヘッド直後 */

    ret = fmt_rd(ctx, ino_block, fmt_blk);
    if (ret != 0) return EXT2_ERR_IO;

    le16_wr(&fmt_blk[ino_offset + EXT2_INODE_MODE_OFF], (u16)(EXT2_S_IFDIR | OS32_DEFAULT_DIR_PERM));
    le16_wr(&fmt_blk[ino_offset + EXT2_INODE_UID_OFF], 0);
    le32_wr(&fmt_blk[ino_offset + EXT2_INODE_SIZE_OFF], EXT2_BLOCK_SIZE);
    {
        u32 now = ext2_current_time();
        le32_wr(&fmt_blk[ino_offset + EXT2_INODE_ATIME_OFF], now);
        le32_wr(&fmt_blk[ino_offset + EXT2_INODE_CTIME_OFF], now);
        le32_wr(&fmt_blk[ino_offset + EXT2_INODE_MTIME_OFF], now);
    }
    le16_wr(&fmt_blk[ino_offset + EXT2_INODE_LINKS_COUNT_OFF], EXT2_EMPTY_DIR_LINKS);   /* links_count */
    le32_wr(&fmt_blk[ino_offset + EXT2_INODE_BLOCKS_OFF], EXT2_SECTORS_PER_BLOCK);   /* blocks (512B単位) */
    le32_wr(&fmt_blk[ino_offset + EXT2_INODE_BLOCK_OFF], root_data_blk); /* block[0] */

    ret = fmt_wr(ctx, ino_block, fmt_blk);
    if (ret != 0) return EXT2_ERR_IO;

    /* ルートディレクトリデータブロック */
    ext2_mem_zero(fmt_blk, EXT2_BLOCK_SIZE);
    le32_wr(&fmt_blk[0], EXT2_ROOT_INO);                 /* "." → inode 2 */
    le16_wr(&fmt_blk[EXT2_DIRENT_RECLEN_OFF], EXT2_DOT_RECLEN);
    fmt_blk[EXT2_DIRENT_NAMELEN_OFF] = 1;
    fmt_blk[EXT2_DIRENT_TYPE_OFF] = EXT2_FT_DIR;
    fmt_blk[EXT2_DIRENT_NAME_OFF] = '.';
    le32_wr(&fmt_blk[EXT2_DOT_RECLEN], EXT2_ROOT_INO);                /* ".." → inode 2 */
    le16_wr(&fmt_blk[EXT2_DOT_RECLEN + EXT2_DIRENT_RECLEN_OFF], (u16)(EXT2_BLOCK_SIZE - EXT2_DOT_RECLEN));
    fmt_blk[EXT2_DOT_RECLEN + EXT2_DIRENT_NAMELEN_OFF] = 2;
    fmt_blk[EXT2_DOT_RECLEN + EXT2_DIRENT_TYPE_OFF] = EXT2_FT_DIR;
    fmt_blk[EXT2_DOT_RECLEN + EXT2_DIRENT_NAME_OFF] = '.'; fmt_blk[EXT2_DOT_RECLEN + EXT2_DIRENT_NAME_OFF + 1] = '.';

    ret = fmt_wr(ctx, root_data_blk, fmt_blk);
    if (ret != 0) return EXT2_ERR_IO;

    return EXT2_OK;
}

#include "ext2_fmt_write_groups.inc"
#include "ext2_fmt_write_backups.inc"
#include "ext2_fmt_init_groups.inc"

/* [base_lba, base_lba + part_len) の中に sectors 分の ext2 を作る。
 * 呼び手 (ext2_format / ext2_format_at) が範囲を検証済みであること。
 * 大きさは ext2_layout_plan の固定点 — 最終グループに全メタデータが
 * 収まらなければそのグループを落として計算し直す (N7 / F12)。 */
int ext2_format_range(const struct ext2_medium_ops *ops, int ide_drive, u32 base_lba, u32 part_len,
                             u32 sectors, const struct install_access *access)
{
    int ret;
    Ext2Layout lay;
    FormatIO fmt_ctx;

    if (!ops->present(ide_drive)) return EXT2_ERR_IO;
    if (sectors > part_len) sectors = part_len;

    if (ext2_layout_plan(sectors, EXT2_MAX_GROUPS, &lay) != EXT2L_OK)
        return EXT2_ERR_NOSPC;
    /* 書く範囲 (固定点で決まった大きさ) を ATA の指定の方式の上限と照合する。
     * 入口 (ext2_format / ext2_format_at) に関係なく、最初の書き込みの前に
     * **この 1 か所**で見る (Codex ラリー 2 の 3: ext2_format は グループ上限への
     * 頭打ちで、以前は大きすぎて断っていた入力もここへ来る)。 */
    if (!ops->range_ok(ide_drive, base_lba, lay.total_blocks * (unsigned long)EXT2_SECTORS_PER_BLOCK))
        return EXT2_ERR_INVAL;

    fmt_ctx.ops = ops;
    fmt_ctx.access = access;
    fmt_ctx.dev = ops->dev(ide_drive);
    if (!fmt_ctx.dev) return EXT2_ERR_IO;
    fmt_ctx.base_lba = base_lba;
    fmt_ctx.part_len = part_len;

    if (lay.num_groups > 32)
        console_printf(KLOG_ATTR, "[EXT2] formatting %u MiB", lay.total_blocks / 1024);

    /* ===== Block 0: ブートブロック (ゼロクリア) ===== */
    ext2_mem_zero(fmt_blk, EXT2_BLOCK_SIZE);
    ret = fmt_wr(&fmt_ctx, 0, fmt_blk);
    if (ret != 0) return EXT2_ERR_IO;

    ret = fmt_write_super(&fmt_ctx, &lay);
    if (ret != 0) return EXT2_ERR_IO;

    ret = fmt_write_groups(&fmt_ctx, &lay);
    if (ret != 0) return EXT2_ERR_IO;

    ret = fmt_write_backups(&fmt_ctx, &lay);
    if (ret != 0) return EXT2_ERR_IO;

    ret = fmt_init_groups(&fmt_ctx, &lay);
    if (ret != 0) return EXT2_ERR_IO;

    ret = fmt_write_root(&fmt_ctx, lay.gdt_blocks, lay.itable_blocks);
    if (ret != 0) return EXT2_ERR_IO;

    return EXT2_OK;
}

/* ======================================================================== */
/*  入口                                                                    */
/* ======================================================================== */

const struct ext2_medium_ops *ext2_loop_medium(int drv)
{
    const struct ext2_medium_ops *loop = media[EXT2_MEDIUM_LOOP];
    if (loop && loop->claims(drv)) return loop;
    return NULL;
}

static const struct ext2_medium_ops *format_medium(int drv)
{
    const struct ext2_medium_ops *loop = ext2_loop_medium(drv);
    return loop ? loop : media[EXT2_MEDIUM_HD];
}

/* The previous managed provider accepts only a whole, pre-approved root.
 * Keep that ABI until its platform header selects the automatic reservation. */
#ifndef PLATFORM_INSTALL_FORMAT_HD
static int platform_install_format_hd(int drv, u32 sectors)
{
    u32 start, length;
    int rc = media[EXT2_MEDIUM_HD]->find_part(drv, &start, &length);
    if (rc != EXT2_OK) return rc;
    if (sectors != length) return EXT2_ERR_INVAL;
    return ext2_format_at(drv, start, length);
}
#endif

static int mounted_loop(const struct ext2_medium_ops *ops, int drive)
{
    return ops == media[EXT2_MEDIUM_LOOP] && vfs_dev_mount_count(drive) > 0;
}

int ext2_format(int ide_drive, u32 total_sectors)
{
    u32 start, len;
    int ret;

    const struct ext2_medium_ops *ops = format_medium(ide_drive);
    if (!ops || !ops->present(ide_drive)) return EXT2_ERR_IO;
    if (mounted_loop(ops, ide_drive)) return EXT2_ERR_BUSY;
    if (ops == media[EXT2_MEDIUM_HD] && (unsigned)ide_drive < VFS_DEV_UNIT_MAX &&
        platform_install_medium())
        return platform_install_format_hd(ide_drive, total_sectors);
    /* 区画表の OS32 区画に作る。区画が無ければ作らない (以前は LBA 1088 を
     * 仮定して書き始めた、F12)。長さは区画で頭打ち — インストーラは
     * 「総数 - 1632」を渡すが、区画はシリンダ単位で切り下げてある。 */
    ret = ops->find_part(ide_drive, &start, &len);
    if (ret != EXT2_OK) return ret;
    if (ops == media[EXT2_MEDIUM_HD]) {
        if (vfs_part_busy(VFS_HD_UNIT(ide_drive), start, len) >= 0) return EXT2_ERR_BUSY;
        if ((unsigned)ide_drive <= 255 && VFS_HD_PART(ide_drive)) total_sectors = len;
    }
    /* 区画が 16384 グループ (128 GiB) より大きければ、上限の大きさへ頭打ちにする
     * (m2)。format_at は大きすぎる範囲を断る (hdprep は上限の内側で計画する)。 */
    if (total_sectors > EXT2L_MAX_SECTORS(EXT2_MAX_GROUPS))
        total_sectors = EXT2L_MAX_SECTORS(EXT2_MAX_GROUPS);
    return ext2_format_range(ops, ide_drive, start, len, total_sectors, 0);
}

int ext2_format_at(int ide_drive, u32 start_lba, u32 length)
{
    u32 disk_sectors;

    const struct ext2_medium_ops *ops = format_medium(ide_drive);
    if (!ops || !ops->present(ide_drive)) return EXT2_ERR_IO;
    if (mounted_loop(ops, ide_drive)) return EXT2_ERR_BUSY;
    if (ops->total_sectors(ide_drive, &disk_sectors) != 0) return EXT2_ERR_IO;
    /* 範囲の検査。**どれか 1 つでも外れたら 1 バイトも書かない**。
     *   - 長さ 0 / 開始が IPL・区画表・ローダ (LBA 0〜17) に掛かる
     *   - 総数が分からない / 開始 + 長さがディスクの外 (足し算の桁あふれも) */
    if (length == 0) return EXT2_ERR_INVAL;
    if (start_lba < ops->min_lba) return EXT2_ERR_INVAL;
    if (disk_sectors == 0) return EXT2_ERR_INVAL;
    if (start_lba >= disk_sectors) return EXT2_ERR_INVAL;
    if (length > disk_sectors - start_lba) return EXT2_ERR_INVAL;
    /* 総数だけでなく、ATA の指定の方式で**本当に指せる**範囲か (LBA28 の上限・
     * 現在の CHS の容量・シリンダ 16 ビット)。最初の書き込みの前に範囲全体で
     * 照合する (Codex C4)。 */
    if (!ops->range_ok(ide_drive, start_lba, length)) return EXT2_ERR_INVAL;
    if (ops == media[EXT2_MEDIUM_HD]) {
        if ((unsigned)ide_drive >= VFS_DEV_UNIT_MAX) return EXT2_ERR_INVAL;
        if (vfs_part_busy(ide_drive, start_lba, length) >= 0) return EXT2_ERR_BUSY;
    }
    if (platform_install_medium() && (unsigned)ide_drive < VFS_DEV_UNIT_MAX) {
        struct install_access access;
        int rc = install_format_begin(&access, ide_drive, start_lba, length);
        if (rc) return rc;
        rc = ext2_format_range(ops, ide_drive, start_lba, length, length, &access);
        return install_format_finish(&access, rc);
    }
    return ext2_format_range(ops, ide_drive, start_lba, length, length, 0);
}
