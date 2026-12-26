#include "kmalloc.h"
#include "install_access.h"
#include "kprintf.h"
#include "ext2_priv.h"
#include "ext2_layout.h"   /* 大きさの固定点 (票 TASK_HDD_INSTALL N7) */
#include "ext2_medium_contract.h"

static const struct ext2_medium_ops *media[EXT2_MEDIUM_USB + 1];

int ext2_medium_register(int kind, const struct ext2_medium_ops *ops)
{
    if (kind < EXT2_MEDIUM_HD || kind > EXT2_MEDIUM_USB || !ops) return -1;
    if (kind != EXT2_MEDIUM_HD && !ops->claims) return -1;
    if (media[kind]) return -1;
    media[kind] = ops;
    return 0;
}

/*  ext2_format — ディスクにext2ファイルシステムを作成                       */
/*                                                                          */
/*  マルチブロックグループ対応、1・4 KiBブロック、128バイトinode。                 */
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
static u8 small_block[EXT2_BLOCK_SIZE];

typedef struct {
    const struct ext2_medium_ops *ops;
    Device *dev;
    u32 base_lba, part_len, spb;
    const Ext2Layout *layout;
    u8 *buf;
    const struct install_access *access;
} FormatIO;

/* The primary SB is always two sectors, even inside block zero. */
static int fmt_transfer(const FormatIO *ctx, u32 offset, u32 n, void *dst, const void *src)
{
    int ret = EXT2_ERR_IO;
    if (src && ctx->ops->after_write) ctx->ops->after_write();
    if (offset < ctx->part_len && n <= ctx->part_len - offset &&
        offset <= U32_MAX - ctx->base_lba && n - 1 <= U32_MAX - (ctx->base_lba + offset)) {
        u32 sector = ctx->base_lba + offset;
        if (platform_install_medium() && ctx->access && ctx->access->generation)
            ret = install_format_transfer(ctx->access, sector, n, dst, src);
        else if (src) ret = dev_blk_write_lba(ctx->dev, sector, n, src);
        else ret = dev_blk_read_lba(ctx->dev, sector, n, dst);
    }
    if (ret && ctx->ops->after_write) {
        if (!src) ctx->ops->after_write();
        ctx->ops->after_write();
    }
    return ret;
}

static int fmt_wr(const FormatIO *ctx, u32 block, const void *buf)
{
    return fmt_transfer(ctx, block * ctx->spb, ctx->spb, NULL, buf);
}

static int fmt_rd(const FormatIO *ctx, u32 block, void *buf)
{
    return fmt_transfer(ctx, block * ctx->spb, ctx->spb, buf, NULL);
}

static int fmt_super_io(const FormatIO *ctx, int write)
{
    if (!write) ext2_mem_zero(ctx->buf, ctx->layout->block_size);
    return fmt_transfer(ctx, ext2_super_lba(0), EXT2_SUPER_SECTORS,
                        write ? NULL : ctx->buf, write ? ctx->buf : NULL);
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

/* ===== 主スーパーブロック (区画先頭 + 1024 B) =====
 * fmt_super_io の結果をそのまま返し、EXT2_ERR_IO への変換は呼び手がする。
 * s_free_blocks_count はここでは仮値 0 (fmt_write_groups が後で埋める)。 */
static inline int fmt_write_super(const FormatIO *ctx, const Ext2Layout *lay)
{
    ext2_mem_zero(ctx->buf, ctx->layout->block_size);
    le32_wr(&ctx->buf[EXT2_SB_INODES_COUNT_OFF], lay->inodes_count);         /* s_inodes_count */
    le32_wr(&ctx->buf[EXT2_SB_BLOCKS_COUNT_OFF], lay->total_blocks);         /* s_blocks_count */
    le32_wr(&ctx->buf[EXT2_SB_R_BLOCKS_COUNT_OFF], 0);                         /* s_r_blocks_count */
    /* s_free_blocks_count は後で計算 (仮値) */
    le32_wr(&ctx->buf[EXT2_SB_FREE_BLOCKS_COUNT_OFF], 0);
    le32_wr(&ctx->buf[EXT2_SB_FREE_INODES_COUNT_OFF], lay->inodes_count - EXT2_RESERVED_INODES);   /* s_free_inodes_count (予約inode 1-10) */
    le32_wr(&ctx->buf[EXT2_SB_FIRST_DATA_BLOCK_OFF], ctx->layout->first_data);                        /* s_first_data_block (1 for 1KB block) */
    u32 log_size = lay->block_size == EXT2_LARGE_BLOCK ? 2 : 0;
    le32_wr(&ctx->buf[EXT2_SB_LOG_BLOCK_SIZE_OFF], log_size);
    le32_wr(&ctx->buf[EXT2_SB_LOG_FRAG_SIZE_OFF], log_size);
    le32_wr(&ctx->buf[EXT2_SB_BLOCKS_PER_GROUP_OFF], lay->blocks_per_group); /* s_blocks_per_group */
    le32_wr(&ctx->buf[EXT2_SB_FRAGS_PER_GROUP_OFF], lay->blocks_per_group); /* s_frags_per_group */
    le32_wr(&ctx->buf[EXT2_SB_INODES_PER_GROUP_OFF], lay->inodes_per_group);    /* s_inodes_per_group */
    le32_wr(&ctx->buf[EXT2_SB_MTIME_OFF], 0);                        /* s_mtime */
    le32_wr(&ctx->buf[EXT2_SB_WTIME_OFF], ext2_current_time());      /* s_wtime */
    le16_wr(&ctx->buf[EXT2_SB_MNT_COUNT_OFF], 0);                        /* s_mnt_count */
    le16_wr(&ctx->buf[EXT2_SB_MAX_MNT_COUNT_OFF], (u16)0xFFFF);              /* s_max_mnt_count */
    le16_wr(&ctx->buf[EXT2_SB_MAGIC_OFF], EXT2_SUPER_MAGIC);         /* s_magic */
    le16_wr(&ctx->buf[EXT2_SB_STATE_OFF], EXT2_VALID_FS); /* s_state */
    /* s_errors = RO (票 B8 往復 5)。OS32 自身は値に関わらずメタデータの I/O エラーで
     * 以後の書き込みを止める (ext2_fs_error)。以前の CONTINUE はその振る舞いと
     * 食い違い、ホストの Linux がこの像をマウントしたときにもエラー後に書き続けた。 */
    le16_wr(&ctx->buf[EXT2_SB_ERRORS_OFF], EXT2_ERRORS_RO);
    le16_wr(&ctx->buf[EXT2_SB_MINOR_REV_LEVEL_OFF], 0);                        /* s_minor_rev_level */
    le32_wr(&ctx->buf[EXT2_SB_LASTCHECK_OFF], 0);                        /* s_lastcheck */
    le32_wr(&ctx->buf[EXT2_SB_CHECKINTERVAL_OFF], 0);                        /* s_checkinterval */
    le32_wr(&ctx->buf[EXT2_SB_CREATOR_OS_OFF], 0);                        /* s_creator_os = LINUX */
    le32_wr(&ctx->buf[EXT2_SB_REV_LEVEL_OFF], 1);                        /* s_rev_level = DYNAMIC_REV */
    le16_wr(&ctx->buf[EXT2_SB_DEF_RESUID_OFF], 0);                        /* s_def_resuid */
    le16_wr(&ctx->buf[EXT2_SB_DEF_RESGID_OFF], 0);                        /* s_def_resgid */
    le32_wr(&ctx->buf[EXT2_SB_FIRST_INO_OFF], EXT2_FIRST_NONRESERVED_INO);                       /* s_first_ino */
    le16_wr(&ctx->buf[EXT2_SB_INODE_SIZE_OFF], EXT2L_INODE_SIZE);                      /* s_inode_size */
    le16_wr(&ctx->buf[EXT2_SB_BLOCK_GROUP_NR_OFF], 0);                        /* s_block_group_nr */
    le32_wr(&ctx->buf[EXT2_SB_FEATURE_INCOMPAT_OFF], EXT2_FEATURE_INCOMPAT_FILETYPE);
    le32_wr(&ctx->buf[EXT2_SB_FEATURE_RO_COMPAT_OFF], EXT2_FEATURE_RO_COMPAT_SPARSE_SUPER);
    /* s_volume_name at offset 120 */
    ctx->buf[EXT2_SB_VOLUME_NAME_OFF] = 'O'; ctx->buf[EXT2_SB_VOLUME_NAME_OFF + 1] = 'S'; ctx->buf[EXT2_SB_VOLUME_NAME_OFF + 2] = '3'; ctx->buf[EXT2_SB_VOLUME_NAME_OFF + 3] = '2';
    ctx->buf[EXT2_SB_VOLUME_NAME_OFF + 4] = '_'; ctx->buf[EXT2_SB_VOLUME_NAME_OFF + 5] = 'H'; ctx->buf[EXT2_SB_VOLUME_NAME_OFF + 6] = 'D'; ctx->buf[EXT2_SB_VOLUME_NAME_OFF + 7] = 'D';

    return fmt_super_io(ctx, 1);
}

/* ===== グループ0: inode 2 (ルートディレクトリ) =====
 * inode テーブルの inode 2 を読み書きして root を作り、直後のデータブロックに
 * "." と ".." を書く。ctx->buf を作業域に使う。I/O が失敗したら EXT2_ERR_IO、
 * 成功で EXT2_OK。 */
static inline int fmt_write_root(const FormatIO *ctx, u32 gdt_blocks,
                                 u32 inode_tbl_blocks_per_group)
{
    int ret;
    u32 itable_g0, ino_block, ino_offset, root_data_blk;

    itable_g0 = ext2_gdt_start(ctx->layout->first_data) + gdt_blocks + 1 + 1; /* boot+SB+GDT+bmap+imap */
    ino_block = itable_g0 + (1 * EXT2L_INODE_SIZE) / ctx->layout->block_size;  /* inode 2 = index 1 */
    ino_offset = (1 * EXT2L_INODE_SIZE) % ctx->layout->block_size;
    root_data_blk = itable_g0 + inode_tbl_blocks_per_group; /* オーバーヘッド直後 */

    ret = fmt_rd(ctx, ino_block, ctx->buf);
    if (ret != 0) return EXT2_ERR_IO;

    le16_wr(&ctx->buf[ino_offset + EXT2_INODE_MODE_OFF], (u16)(EXT2_S_IFDIR | OS32_DEFAULT_DIR_PERM));
    le16_wr(&ctx->buf[ino_offset + EXT2_INODE_UID_OFF], 0);
    le32_wr(&ctx->buf[ino_offset + EXT2_INODE_SIZE_OFF], ctx->layout->block_size);
    {
        u32 now = ext2_current_time();
        le32_wr(&ctx->buf[ino_offset + EXT2_INODE_ATIME_OFF], now);
        le32_wr(&ctx->buf[ino_offset + EXT2_INODE_CTIME_OFF], now);
        le32_wr(&ctx->buf[ino_offset + EXT2_INODE_MTIME_OFF], now);
    }
    le16_wr(&ctx->buf[ino_offset + EXT2_INODE_LINKS_COUNT_OFF], EXT2_EMPTY_DIR_LINKS);   /* links_count */
    le32_wr(&ctx->buf[ino_offset + EXT2_INODE_BLOCKS_OFF], ctx->spb);   /* blocks (512B単位) */
    le32_wr(&ctx->buf[ino_offset + EXT2_INODE_BLOCK_OFF], root_data_blk); /* block[0] */

    ret = fmt_wr(ctx, ino_block, ctx->buf);
    if (ret != 0) return EXT2_ERR_IO;

    /* ルートディレクトリデータブロック */
    ext2_mem_zero(ctx->buf, ctx->layout->block_size);
    le32_wr(&ctx->buf[0], EXT2_ROOT_INO);                 /* "." → inode 2 */
    le16_wr(&ctx->buf[EXT2_DIRENT_RECLEN_OFF], EXT2_DOT_RECLEN);
    ctx->buf[EXT2_DIRENT_NAMELEN_OFF] = 1;
    ctx->buf[EXT2_DIRENT_TYPE_OFF] = EXT2_FT_DIR;
    ctx->buf[EXT2_DIRENT_NAME_OFF] = '.';
    le32_wr(&ctx->buf[EXT2_DOT_RECLEN], EXT2_ROOT_INO);                /* ".." → inode 2 */
    le16_wr(&ctx->buf[EXT2_DOT_RECLEN + EXT2_DIRENT_RECLEN_OFF], (u16)(ctx->layout->block_size - EXT2_DOT_RECLEN));
    ctx->buf[EXT2_DOT_RECLEN + EXT2_DIRENT_NAMELEN_OFF] = 2;
    ctx->buf[EXT2_DOT_RECLEN + EXT2_DIRENT_TYPE_OFF] = EXT2_FT_DIR;
    ctx->buf[EXT2_DOT_RECLEN + EXT2_DIRENT_NAME_OFF] = '.'; ctx->buf[EXT2_DOT_RECLEN + EXT2_DIRENT_NAME_OFF + 1] = '.';

    ret = fmt_wr(ctx, root_data_blk, ctx->buf);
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
static int format_range(int later, const struct ext2_medium_ops *ops, int ide_drive, u32 base_lba, u32 part_len,
                             u32 sectors, const struct install_access *access)
{
    int ret;
    Ext2Layout lay;
    FormatIO fmt_ctx;

    if (!ops->present(ide_drive)) return EXT2_ERR_IO;
    if (sectors > part_len) sectors = part_len;

    if (ext2_layout_format(sectors, EXT2_MAX_GROUPS, later, &lay) != EXT2L_OK)
        return EXT2_ERR_NOSPC;
    /* 書く範囲 (固定点で決まった大きさ) を ATA の指定の方式の上限と照合する。
     * 入口 (ext2_format / ext2_format_at) に関係なく、最初の書き込みの前に
     * **この 1 か所**で見る (Codex ラリー 2 の 3: ext2_format は グループ上限への
     * 頭打ちで、以前は大きすぎて断っていた入力もここへ来る)。 */
    if (!ops->range_ok(ide_drive, base_lba, lay.total_blocks * (lay.block_size / EXT2_SECTOR_SIZE)))
        return EXT2_ERR_INVAL;

    fmt_ctx.ops = ops;
    fmt_ctx.access = access;
    fmt_ctx.dev = ops->dev(ide_drive);
    if (!fmt_ctx.dev) return EXT2_ERR_IO;
    fmt_ctx.base_lba = base_lba;
    fmt_ctx.part_len = part_len;

    fmt_ctx.layout = &lay;
    fmt_ctx.spb = lay.block_size / EXT2_SECTOR_SIZE;
    fmt_ctx.buf = small_block;
    if (lay.block_size == EXT2_LARGE_BLOCK) {
        fmt_ctx.buf = kmalloc(lay.block_size);
        if (!fmt_ctx.buf) {
            console_printf(KLOG_LEGACY_LIGHT_RED, "format: not enough memory\n");
            return EXT2_ERR_IO;
        }
        console_printf(KLOG_ATTR, "[EXT2] format: 4096-byte blocks\n");
    }
    if (lay.num_groups > 32)
        console_printf(KLOG_ATTR, "[EXT2] formatting %u MiB", lay.total_blocks / (1048576 / lay.block_size));

    ext2_mem_zero(fmt_ctx.buf, lay.block_size);
    ret = fmt_wr(&fmt_ctx, 0, fmt_ctx.buf);
    if (!ret) ret = fmt_write_super(&fmt_ctx, &lay);
    if (!ret) ret = fmt_write_groups(&fmt_ctx, &lay);
    if (!ret) ret = fmt_write_backups(&fmt_ctx, &lay);
    if (!ret) ret = fmt_init_groups(&fmt_ctx, &lay);
    if (!ret) ret = fmt_write_root(&fmt_ctx, lay.gdt_blocks, lay.itable_blocks);
    if (fmt_ctx.buf != small_block) kfree(fmt_ctx.buf);
    return ret ? EXT2_ERR_IO : EXT2_OK;
}

int ext2_format_range(const struct ext2_medium_ops *ops, int drive, u32 base, u32 length,
                      u32 sectors, const struct install_access *access)
{
    return format_range(0, ops, drive, base, length, sectors, access);
}

/* ======================================================================== */
/*  入口                                                                    */
/* ======================================================================== */

const struct ext2_medium_ops *ext2_loop_medium(int drv)
{
    for (int kind = EXT2_MEDIUM_LOOP; kind <= EXT2_MEDIUM_USB; kind++) {
        const struct ext2_medium_ops *ops = media[kind];
        if (ops && ops->claims(drv)) return ops;
    }
    return NULL;
}

static const struct ext2_medium_ops *format_medium(int drv)
{
    const struct ext2_medium_ops *ops = ext2_loop_medium(drv);
    /* Never let an unregistered or invalid udN reach HD unit masking. */
    if (ops || VFS_MOUNT_DEV_TYPE(drv) == VFS_DEV_USB) return ops;
    return media[EXT2_MEDIUM_HD];
}

/* The previous managed provider accepts only a whole, pre-approved root.
 * Keep that ABI until its platform header selects the automatic reservation. */
#ifndef PLATFORM_INSTALL_FORMAT_HD
static int platform_install_format_hd(int drv, u32 sectors)
{
    u32 start, length;
    int rc = media[EXT2_MEDIUM_HD]->find_part(drv, &start, &length, NULL);
    if (rc != EXT2_OK) return rc;
    if (sectors != length) return EXT2_ERR_INVAL;
    return ext2_format_at(drv, start, length);
}
#endif

static int mounted_medium(const struct ext2_medium_ops *ops, int drive)
{
    return ops != media[EXT2_MEDIUM_HD] && vfs_dev_mount_count(drive) > 0;
}

/* Keep udN registered until the last transfer, even across a detach. */
static int format_usb(const struct ext2_medium_ops *ops, int drive, u32 sectors)
{
    if (mounted_medium(ops, drive)) return EXT2_ERR_BUSY;
    Device *dev = ops->dev(drive);
    if (dev_block_ioctl(dev, DEV_BLOCK_MOUNTED, NULL)) return EXT2_ERR_IO;
    u32 start, len;
    int rc = ops->find_part(drive, &start, &len, NULL);
    if (!rc) {
        if (!sectors || sectors > len) sectors = len;
        if (sectors > EXT2L_MAX_SECTORS(EXT2_MAX_GROUPS))
            sectors = EXT2L_MAX_SECTORS(EXT2_MAX_GROUPS);
        rc = format_range(1, ops, drive, start, len, sectors, NULL);
        if (dev_block_ioctl(dev, DEV_BLOCK_FLUSH, NULL) < 0) rc = EXT2_ERR_IO;
        /* A swapped or removed medium shows up as an I/O failure above. */
        if (rc == EXT2_ERR_IO && dev_block_ioctl(dev, DEV_BLOCK_BACKING_STALE, NULL) > 0)
            rc = OS32_ERR_STALE;
    }
    dev_block_ioctl(dev, DEV_BLOCK_UNMOUNTED, NULL);
    return rc;
}

int ext2_format(int ide_drive, u32 total_sectors)
{
    u32 start, len;
    int ret;

    const struct ext2_medium_ops *ops = format_medium(ide_drive);
    if (ops && ops == media[EXT2_MEDIUM_USB]) return format_usb(ops, ide_drive, total_sectors);
    if (!ops || !ops->present(ide_drive)) return EXT2_ERR_IO;
    if (mounted_medium(ops, ide_drive)) return EXT2_ERR_BUSY;
    if (ops == media[EXT2_MEDIUM_HD] && (unsigned)ide_drive < VFS_DEV_UNIT_MAX &&
        platform_install_medium())
        return platform_install_format_hd(ide_drive, total_sectors);
    /* 区画表の OS32 区画に作る。区画が無ければ作らない (以前は LBA 1088 を
     * 仮定して書き始めた、F12)。長さは区画で頭打ち — インストーラは
     * 「総数 - 1632」を渡すが、区画はシリンダ単位で切り下げてある。 */
    int later = 0;
    ret = ops->find_part(ide_drive, &start, &len, &later);
    if (ret != EXT2_OK) return ret;
    if (ops == media[EXT2_MEDIUM_HD]) {
        if (vfs_part_busy(VFS_HD_UNIT(ide_drive), start, len) >= 0) return EXT2_ERR_BUSY;
        if ((unsigned)ide_drive <= 255 && VFS_HD_PART(ide_drive)) total_sectors = len;
    }
    /* 区画が 16384 グループ (128 GiB) より大きければ、上限の大きさへ頭打ちにする
     * (m2)。format_at は大きすぎる範囲を断る (hdprep は上限の内側で計画する)。 */
    if (total_sectors > EXT2L_MAX_SECTORS(EXT2_MAX_GROUPS))
        total_sectors = EXT2L_MAX_SECTORS(EXT2_MAX_GROUPS);
    return format_range(later, ops, ide_drive, start, len, total_sectors, 0);
}

int ext2_format_at(int ide_drive, u32 start_lba, u32 length)
{
    u32 disk_sectors;

    const struct ext2_medium_ops *ops = format_medium(ide_drive);
    if (ops && ops == media[EXT2_MEDIUM_USB]) return EXT2_ERR_INVAL;
    if (!ops || !ops->present(ide_drive)) return EXT2_ERR_IO;
    if (mounted_medium(ops, ide_drive)) return EXT2_ERR_BUSY;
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
