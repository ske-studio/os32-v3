/* ======================================================================== */
/*  FATFS_VFS.C — FatFs VFS統合ラッパー                                     */
/*                                                                          */
/*  FatFs (elm-chan.org) のAPIをOS32のVfsOpsインターフェースに接続する。      */
/*  ext2_vfs.c と同パターンのマルチインスタンス対応。                        */
/*                                                                          */
/*  mount() で FatFsCtx を kmalloc確保、umount() で kfree解放。             */
/* ======================================================================== */

#include "fatfs/ff.h"
#include "fatfs/diskio.h"
#include "../vfs.h"
#include "kmalloc.h"
#include "kstring.h"
#include "endian_le.h"
#include "kprintf.h"
#include "ide_contract.h"
#include "platform_device.h"
#include "dev.h"
#include "os_time.h"
#include "wall_time.h"
#include "pc98pt.h"   /* PC98PartEntry (票 TASK_HDD_INSTALL 段 1-4) */
#include "bootinfo.h" /* bootinfo_part_geom (区画表の幾何、m4) */

#include "fatfs/diskio_os32.h"   /* diskio_set_* */

#define FAT_VOLUME_PREFIX_LEN 2
#define FAT_VOLUME_NAME_CAP 4 /* prefix, optional root slash, NUL */
#define FAT_RESERVED_CLUSTERS 2
#define MBR_PART_TABLE_OFF 446
#define MBR_PART_ENTRY_SIZE 16
#define MBR_PART_COUNT 4
#define MBR_PART_TYPE_OFF 4
#define MBR_PART_LBA_OFF 8
#define FAT_BPB_BPS_OFF 11
#define FAT_BPS_LARGE 1024
#define FAT_UPPER_EXT_FIRST 0x80

#include "fatfs_vfs_read_cache.inc"

/* ======== FatFs VFSコンテキスト ======== */
typedef struct {
    FATFS  fatfs;     /* FatFsワークエリア */
    u32 part_start, part_sectors;
    int    dev_id;    /* OS32デバイスID */
    BYTE   pdrv;      /* FatFs物理ドライブ番号 */
    char   vol[FAT_VOLUME_NAME_CAP];    /* ボリューム文字列 "0:" or "1:" */
    FatReadCache read_cache;
} FatFsCtx;

/* 物理ドライブ占有フラグ (pdrv 0=FDD, 1=HDD)。
 * diskio.c のドライブ選択と FatFs[] ボリューム登録はグローバルなため、
 * 同一 pdrv への多重マウントは先行マウントを破壊する。ここで遮断する。 */
static int pdrv_busy[FF_VOLUMES];

#define FAT_VFS_NAME_RULE VFS_NAME_RULE_FAT
#define FAT_VFS_WRITE_RECOVER(fc) do { \
    rc_invalidate_all(&(fc)->read_cache); \
    f_mount(0, (fc)->vol, 0); \
    (void)f_mount(&(fc)->fatfs, (fc)->vol, 1); \
} while (0)

#include "fatfs_vfs_ops.inc"


/* ======== PC-98パーティション検出 ======== */

/* PC-98パーティションテーブルエントリ (32バイト) は sys/fs/pc98pt.h の
 * PC98PartEntry (標準配置、ext2 / ローダ / hdprep / nhd_deploy.py と共有)。
 * バイト列からは pc98pt_get で取り出す (構造体を重ねない)。 */

/* HDD のパーティションテーブルをスキャンしてFATパーティションのLBAを返す
 * 見つからなければ 0 を返す
 * phys_sec_size: IDE物理セクタサイズ (256=SASI, 512=IDE) */
static u32 pc98_find_fat_partition(int drv, u16 phys_sec_size, u32 *length)
{
    u8 buf[SYS_HDD_SECTOR_SIZE];
    struct platform_disk_geometry info;
    u16 heads, spt;
    int i;
    int pt_offset;  /* パーティションテーブルのbuf内オフセット */
    int pt_max;     /* 最大エントリ数 */
    char devname[8];
    Device *dev;

    /* ジオメトリ取得。区画表の CHS → LBA は ext2 と同じ規則 (BIOS 幾何、無ければ
     * IDENTIFY の既定) で読む — 票 TASK_HDD_INSTALL 段 1 (m4)。 */
    if (dev_block_ioctl(dev_raw_disk(drv), DEV_BLOCK_GEOMETRY, &info) != 0) return 0;
    if (bootinfo_part_geom(drv, &heads, &spt) < 0) return 0;

    /* Device API ポインタ取得 */
    devname[0] = 'h'; devname[1] = 'd';
    devname[2] = '0' + (char)drv; devname[3] = '\0';
    dev = dev_find(devname);
    if (!dev) return 0;

    kprintf(KLOG_ATTR, "[pc98pt] drv=%d geom: C=%d H=%d S=%d total=%lu phys=%d\n",
            drv, info.cylinders, heads, spt,
            (unsigned long)info.total_sectors, phys_sec_size);

    /* PC-98パーティションテーブルの読み取り。
     * SASI 256Bセクタの場合: パーティションテーブルはHDIセクタ1(256B)にあるが、
     * IDEは512B転送なのLBA 0を読むとHDI sec 0+1が結合される。
     * よってbufの後半256Bにパーティションテーブルがある。
     * IDE 512Bセクタの場合: 従来通りセクタ1を読む。 */
    if (phys_sec_size == SASI_SECTOR_BYTES) {
        /* SASI: LBA 0を読んで後半256Bからパース */
        if (dev_blk_read_lba(dev, 0, 1, buf) != 0) return 0;
        pt_offset = SASI_SECTOR_BYTES;
        pt_max = (SYS_HDD_SECTOR_SIZE - SASI_SECTOR_BYTES) / PC98PT_ENTRY_SIZE;  /* (512-256)/32 = 8エントリ */
    } else {
        /* IDE: セクタ1を読む */
        if (dev_blk_read_lba(dev, 1, 1, buf) != 0) return 0;
        pt_offset = 0;
        pt_max = PC98PT_MAX_ENTRIES;  /* 512/32 = 16エントリ */
    }

    unsigned long first, sectors;
    if (!pc98pt_find_fat(buf + pt_offset, pt_max, heads, spt, &first, &sectors)) {
        *length = sectors;
        return first;
    }

    /* PC-98形式で見つからなかった場合、IBM PC MBRも試す */
    if (dev_blk_read_lba(dev, 0, 1, buf) != 0) return 0;
    if (pc98pt_disk_kind(buf, info.total_sectors, phys_sec_size) == PC98PT_IBM) {
        /* 標準MBRパーティションテーブル (offset 446) */
        for (i = 0; i < MBR_PART_COUNT; i++) {
            u8 *pe = buf + MBR_PART_TABLE_OFF + i * MBR_PART_ENTRY_SIZE;
            u8 type = pe[MBR_PART_TYPE_OFF];
            u32 lba;
            if (type == 0) continue;
            /* FAT系: 01,04,06,0B,0C,0E,0F */
            if (type == 0x01 || type == 0x04 || type == 0x06 ||
                type == 0x0B || type == 0x0C || type == 0x0E) {
                lba = (u32)pe[MBR_PART_LBA_OFF] | ((u32)pe[MBR_PART_LBA_OFF + 1] << 8) |
                      ((u32)pe[MBR_PART_LBA_OFF + 2] << 16) | ((u32)pe[MBR_PART_LBA_OFF + 3] << 24);
                kprintf(KLOG_ATTR, "[mbr] FAT partition at LBA %lu "
                        "(type=%02x)\n", (unsigned long)lba, type);
                *length = (u32)pe[12] | ((u32)pe[13] << 8) |
                          ((u32)pe[14] << 16) | ((u32)pe[15] << 24);
                return lba;
            }
        }
    }

    return 0;
}


/* ======== マウント ======== */
static void *fatfs_vfs_mount(int dev_id)
{
    FatFsCtx *fc;
    FRESULT fr;
    int dev_type;
    int drv_num;

    /* VFS からのエンコード (sys/fs/vfs.h)。
     * VFS_DEV_HD → HDD → pdrv=1 / VFS_DEV_FD → FDD → pdrv=0 */
    dev_type = VFS_MOUNT_DEV_TYPE(dev_id);
    drv_num  = VFS_MOUNT_DEV_ID(dev_id);

    /* FDD/HDD 以外 (CD, hostdrv等) は対象外 */
    if (dev_type != VFS_DEV_HD && dev_type != VFS_DEV_FD) return (void *)0;

    if (dev_type == VFS_DEV_HD && VFS_HD_PART(drv_num)) return 0;
    /* pdrv 占有チェック: diskio のドライブ選択を書き換える前に判定する */
    if (pdrv_busy[dev_type == VFS_DEV_FD ? 0 : 1]) return (void *)0;

    fc = (FatFsCtx *)kzalloc(sizeof(FatFsCtx));
    if (!fc) return (void *)0;

    fc->dev_id = dev_id;

    if (dev_type == VFS_DEV_FD) {
        /* FDD */
        fc->pdrv = 0;
        diskio_set_fdd_drive(drv_num);
    } else {
        /* HDD */
        fc->pdrv = 1;
        diskio_set_hdd_drive(drv_num);
    }

    fc->vol[0] = '0' + fc->pdrv;
    fc->vol[1] = ':';
    fc->vol[FAT_VOLUME_PREFIX_LEN] = '\0';

    /* FatFsにマウント要求 */
    fr = f_mount(&fc->fatfs, fc->vol, 1); /* 1 = 即座にマウント */

    /* 読めた非 FAT 媒体はそのまま断る。読み直しは別形式で 1 回だけ。 */
    if (fr == FR_DISK_ERR && dev_type == VFS_DEV_FD) {
        Device *fd = fatfs_fdd(drv_num);
        if (dev_block_ioctl(fd, DEV_BLOCK_TOGGLE_FD_MEDIA, 0) == 0) {
            fr = f_mount(&fc->fatfs, fc->vol, 1);
            if (fr == FR_OK) {
                kprintf(KLOG_ATTR, "[fatfs] %s mounted: %s\n", fd->name,
                        fd->sect_size == FAT_BPS_LARGE ? "2HD" : "1.44MB");
            } else {
                dev_block_ioctl(fd, DEV_BLOCK_TOGGLE_FD_MEDIA, 0);
            }
        }
    }

    /* マウント失敗かつHDDの場合、パーティションテーブルを解析してリトライ */
    if (fr == FR_NO_FILESYSTEM && dev_type == 0) {
        struct platform_disk_geometry ide_info;
        u16 phys_sec_size = SYS_HDD_SECTOR_SIZE;
        u32 part_lba;
        Device *blkdev = (Device *)0;

        /* IDE物理セクタサイズを取得 (SASI 256B判定) */
        if (dev_block_ioctl(dev_raw_disk(drv_num), DEV_BLOCK_GEOMETRY, &ide_info) == 0) {
            phys_sec_size = ide_info.phys_sector_size;
        }
        diskio_set_hdd_ide_phys_size(phys_sec_size);

        /* Device API ポインタ取得 */
        {
            char dname[8];
            dname[0] = 'h'; dname[1] = 'd';
            dname[2] = '0' + (char)drv_num; dname[3] = '\0';
            blkdev = dev_find(dname);
        }

        part_lba = pc98_find_fat_partition(drv_num, phys_sec_size, &fc->part_sectors);
        fc->part_start = part_lba;
        if (part_lba > 0) {
            u8 dbg[SYS_HDD_SECTOR_SIZE];
            u16 bps = SYS_HDD_SECTOR_SIZE;
            kprintf(KLOG_ATTR, "[fatfs] retrying with partition offset LBA=%lu "
                    "(phys=%d)\n",
                    (unsigned long)part_lba, phys_sec_size);
            /* パーティション先頭セクタを直接読んでBPS取得。
             * part_lbaはphys_sec_size単位のLBA。
             * dev_blk_read_lbaは512B返すのでBPBの先頭は含まれる。 */
            if (blkdev && dev_blk_read_lba(blkdev, (u32)part_lba, 1, dbg) == 0) {
                bps = (u16)dbg[FAT_BPB_BPS_OFF] | ((u16)dbg[FAT_BPB_BPS_OFF + 1] << 8);
                kprintf(KLOG_ATTR, "[fatfs] sector %lu: jmp=%02x BPS=%d\n",
                        (unsigned long)part_lba, dbg[0], bps);
            }
            diskio_set_hdd_partition(part_lba);
            /* BPBの論理セクタサイズをdiskioに反映 (PC-98 DOSでは1024) */
            if (bps == FAT_BPS_LARGE || bps == SYS_HDD_SECTOR_SIZE) {
                diskio_set_hdd_sector_size(bps);
            }
            /* unmount してからリトライ */
            rc_drop_on_umount(&fc->read_cache);
            f_mount(0, fc->vol, 0);
            fr = f_mount(&fc->fatfs, fc->vol, 1);
        }
    }

    if (fr != FR_OK) {
        kprintf(KLOG_ATTR, "[fatfs] mount failed: type=%d drv=%d pdrv=%d err=%d\n",
                dev_type, drv_num, fc->pdrv, (int)fr);
        /* FatFs[] に登録済みの fc->fatfs を解除してから解放する
         * (解除しないと解放済み領域への参照が残る) */
        rc_drop_on_umount(&fc->read_cache);
        f_mount((FATFS *)0, fc->vol, 0);
        kfree(fc);
        return (void *)0;
    }

    if (dev_type == VFS_DEV_HD && !fc->part_sectors) {
        Device *raw = dev_raw_disk(drv_num);
        if (raw) {
            fc->part_start = fc->fatfs.volbase;
            fc->part_sectors = raw->total_sects - fc->part_start;
            if (fc->part_start) {
                u8 boot[512];
                if (!dev_blk_read_lba(raw, 0, 1, boot) &&
                    pc98pt_disk_kind(boot, raw->total_sects, 512) == PC98PT_IBM) {
                    for (int i = 0; i < MBR_PART_COUNT; ++i) {
                        const u8 *pe = boot + MBR_PART_TABLE_OFF + i * MBR_PART_ENTRY_SIZE;
                        if (le32_rd(pe + 8) == fc->part_start) fc->part_sectors = le32_rd(pe + 12);
                    }
                }
            }
        }
    }
    pdrv_busy[fc->pdrv] = 1;

    kprintf(KLOG_ATTR, "[fatfs] mounted: type=%d drv=%d pdrv=%d FAT%s\n",
            dev_type, drv_num, fc->pdrv,
            fc->fatfs.fs_type == FS_FAT12 ? "12" :
            fc->fatfs.fs_type == FS_FAT16 ? "16" :
            fc->fatfs.fs_type == FS_FAT32 ? "32" : "??");

    return (void *)fc;
}


/* ======== アンマウント ======== */
static void fatfs_vfs_umount(void *ctx)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;

    if (fc) {
        rc_drop_on_umount(&fc->read_cache);
        f_mount((FATFS *)0, fc->vol, 0); /* アンマウント */
        pdrv_busy[fc->pdrv] = 0;
        kfree(fc);
    }
}


/* ======== マウント状態確認 ======== */
static int fatfs_vfs_is_mounted(void *ctx)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    return (fc != (void *)0) ? 1 : 0;
}


/* ======== 名前の比較規則 (Codex 実装レビュー ラリー 1 の B4) ========
 * FatFs (FF_USE_LFN = 0、SBCS の FF_CODE_PAGE) は短い名前を探すときに英小文字を
 * 大文字にし、0x80 以上は符号ページの大文字化表 (ff.c の TBL_CT437) で畳む。
 * VFS の BUSY / pinned の名前比較を**同じ規則**にするための 1 バイト版。
 * 表は ff.c の TBL_CT437 の写し (一致は test_vfs_fd_path.py (旧版 3062ccc08e29) の
 * fatfold 段が ff.c の本文と突き合わせる)。符号ページを変えたらここも替える。 */
#if FF_CODE_PAGE != 437 || FF_USE_LFN != 0
#error "fat_name_fold: FatFs の名前規則 (CP437・LFN なし) と表を合わせ直すこと"
#endif
static const u8 fat_upper_ext[128] = {
    0x80, 0x9A, 0x45, 0x41, 0x8E, 0x41, 0x8F, 0x80,
    0x45, 0x45, 0x45, 0x49, 0x49, 0x49, 0x8E, 0x8F,
    0x90, 0x92, 0x92, 0x4F, 0x99, 0x4F, 0x55, 0x55,
    0x59, 0x99, 0x9A, 0x9B, 0x9C, 0x9D, 0x9E, 0x9F,
    0x41, 0x49, 0x4F, 0x55, 0xA5, 0xA5, 0xA6, 0xA7,
    0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF,
    0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7,
    0xB8, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF,
    0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7,
    0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF,
    0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7,
    0xD8, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF,
    0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7,
    0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF,
    0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7,
    0xF8, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF
};

static u8 fat_name_fold(u8 c)
{
    if (c >= 'a' && c <= 'z') return (u8)(c - 'a' + 'A');
    if (c >= FAT_UPPER_EXT_FIRST) return fat_upper_ext[c - FAT_UPPER_EXT_FIRST];
    return c;
}

/* ======== VfsOps テーブル ======== */
static void fatfs_part_range(void *ctx, u32 *start, u32 *sectors)
{
    FatFsCtx *fc = ctx;
    *start = fc->part_start;
    *sectors = fc->part_sectors;
}

static VfsOps fatfs_ops = {
    "fat",
    fatfs_vfs_mount,       fatfs_vfs_umount,      fatfs_vfs_is_mounted,
    fatfs_vfs_list,        fatfs_vfs_mkdir,        fatfs_vfs_rmdir,
    fatfs_vfs_read,        fatfs_vfs_write,        fatfs_vfs_unlink,
    fatfs_vfs_rename,
    fatfs_vfs_get_size,    fatfs_vfs_read_stream,  fatfs_vfs_write_stream,
    fatfs_vfs_sync,
    fatfs_vfs_total_blocks, fatfs_vfs_free_blocks, fatfs_vfs_block_size,
    fatfs_vfs_stat,
    /* set_mtime は持たない (票 H3)。vfs_set_mtime が OS32_ERR_NOSYS を
     * 返す = 失敗ではなく「この FS には無い」。**明示的に 0 を置く** —
     * -Wmissing-field-initializers が「書き忘れ」と区別できないため。 */
    0,
    /* create_excl (O_EXCL) も持たない (票 H2 §2-1)。**ホスト側が同時に書ける
     * FS では排他性が成り立たない**ので、持てないものは持たないと言う。
     * vfs_open が O_EXCL に OS32_ERR_NOSYS を返し、呼び手 (hsync) は
     * 直接上書きへ落ちずに replace_unsupported で断る。 */
    0,
    /* inode で動く口も持たない (票 TASK_VFS_FD_PATH)。FD はパスで動く */
    0,
    /* 大文字小文字を区別しない (FatFs の短い名前の規則) */
    fat_name_fold,
    0, /* SQLite capability is not implied by filesystem permissions. */
    0, /* resource_check */
    .resource_refresh = 0,
    .part_range = fatfs_part_range
};


/* ======== 初期化・登録 ======== */
int fatfs_init(void)
{
    return vfs_register_fs(&fatfs_ops);
}

#include "fatfs_fattime.inc"
