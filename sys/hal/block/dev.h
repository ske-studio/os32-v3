/* ======================================================================== */
/*  DEV.H — デバイス抽象化層                                                */
/*                                                                          */
/*  CHS / LBA 2系統ブロックI/O:                                            */
/*    blk_read_chs — CHS ネイティブ (FDD, loop)                           */
/*    blk_read     — LBA ネイティブ (ATAPI CD、IDE HDD)                    */
/*                   HDD の LBA → レジスタ値は sys/dev/ata/ide_addr.c が決める */
/*                                                                          */
/*  dev_blk_read_lba() 汎用ラッパー:                                       */
/*    CHS デバイス → LBA→CHS 変換 → blk_read_chs                         */
/*    LBA デバイス → blk_read 直接呼び出し                                 */
/* ======================================================================== */

#ifndef DEV_H
#define DEV_H

#include "types.h"  /* u8, u16, u32 */

/* ======== デバイスタイプ ======== */
typedef enum {
    DEV_CHAR,       /* キャラクタデバイス (con, serial, fm) */
    DEV_BLOCK       /* ブロックデバイス (fdd, hdd) */
} DevType;

/* ======== バスタイプ (デバイスが接続されているバスを識別) ======== */
typedef enum {
    DEV_BUS_NONE,       /* 不明/未設定 */
    DEV_BUS_FDC,        /* uPD765A FDC (FDD) */
    DEV_BUS_IDE,        /* ATA/IDE PIO */
    DEV_BUS_SCSI,       /* WD33C93 SCSI (将来) */
    DEV_BUS_ATAPI,      /* ATAPI CD-ROM (IDEセカンダリ) */
    DEV_BUS_LOOP        /* ループバックデバイス (仮想) */
} DevBusType;

/* ======== デバイス構造体 ======== */
typedef struct _Device Device;
struct _Device {
    const char *name;        /* デバイス名 ("fdd0", "con", "serial") */
    DevType     type;        /* DEV_CHAR or DEV_BLOCK */
    DevBusType  bus_type;    /* バスタイプ (IDE/FDC/SCSI/ATAPI/LOOP) */
    u8          bus_id;      /* バス上のID (IDE:0-3, SCSI:0-6, FDC:0-1) */
    int         sect_size;   /* セクタサイズ (ブロックデバイスのみ) */
    u32         total_sects; /* 総セクタ数 (ブロックデバイスのみ) */

    /* ブロックデバイス用: LBA 系統 (ATAPI CD 等 LBA ネイティブデバイス) */
    int       (*blk_read)(Device *self, int lba, int count, void *buf);
    int       (*blk_write)(Device *self, int lba, int count, const void *buf);

    /* キャラクタデバイス用: バイト単位 */
    int       (*chr_read)(Device *self, void *buf, int len);
    int       (*chr_write)(Device *self, const void *buf, int len);

    /* デバイス固有制御 */
    int       (*ioctl)(Device *self, int cmd, void *arg);

    void       *priv;        /* ドライバ固有データへのポインタ */

    /* CHS 系統 I/O (FDD, HDD, loop — sect は 1-based) */
    int       (*blk_read_chs)(Device *self, u16 cyl, u8 head, u8 sect,
                              void *buf);
    int       (*blk_write_chs)(Device *self, u16 cyl, u8 head, u8 sect,
                               const void *buf);

    /* CHS ジオメトリ (CHS デバイス用) */
    u16        cyls;          /* シリンダ数 */
    u16        heads;         /* ヘッド数 */
    u16        spt;           /* セクタ/トラック */
    /* Optional: u32 LBA takes priority; old signed callback only in range.
     * NULL media_check means fixed media, generation=0. task context only. */
    int (*blk_read_u32)(Device *, u32 lba, int count, void *buf);
    int (*media_check)(Device *, u32 *generation);
    unsigned cache_generation_only : 1;
    unsigned capacity_unverified : 1;
    int (*iso_read_error)(int rc);
    int (*blk_write_u32)(Device *, u32 lba, int count, const void *buf);
};

/* ======== 定数 ======== */
#define MAX_DEVICES  16  /* fd0/fd1 + lo0..lo3 + hd0..hd3 + cd0 + 予備 */

/* ======== API ======== */

/* デバイス登録表の初期化 */
void dev_init(void);

/* Register last in init: 0=success, -1=full/duplicate/invalid. */
int dev_register(Device *dev);
/* Boot rollback: removes discovery only (0=removed, -1=not registered).
 * Before releasing MODULE_REF_REGISTRATION the adapter must also detach
 * every cached Device pointer (including mounted FS). IRQ/tick/callback and
 * DMA have separate references/stop hooks; all must stop before reclamation.
 * Failure retains the module/dependencies. This never releases
 * permanent ledger DEVICE reservations. Indices are enumeration only. */
int dev_unregister(Device *dev);

enum { DEV_BLOCK_READ_AHEAD = 1, DEV_BLOCK_RESET_READ_CACHE, DEV_BLOCK_BACKING_STALE,
       DEV_BLOCK_GEOMETRY, DEV_BLOCK_INFO, DEV_BLOCK_IDENTIFY, DEV_BLOCK_RANGE,
       DEV_BLOCK_FLUSH, DEV_BLOCK_READ_ONE, DEV_BLOCK_WRITE_ONE, DEV_BLOCK_ATA_GEOM };

struct dev_range { u32 lba, count; };
struct dev_one { u32 lba; void *dst; const void *src; };
struct dev_ata_geom {
    u16 def_cyl, def_heads, def_spt, cur_cyl, cur_heads, cur_spt, w49, w53;
    u32 total;
    int addr_mode;
};
#define DEV_RAW_UNITS 4
Device *dev_raw_disk(unsigned unit);
int dev_bind_raw_disk(unsigned unit, Device *dev);
int dev_raw_read_one(unsigned unit, u32 lba, void *dst);

static inline int dev_block_ioctl(Device *d, int cmd, void *arg)
{
    return d && d->ioctl ? d->ioctl(d, cmd, arg) : -1;
}
#define DEV_BLOCK_WRITE_PROTECTED (-4)
struct dev_read_ahead {
    u32 lba, count;
    void *dst;
};

/* デバイス検索 (名前で) */
Device *dev_find(const char *name);

/* デバイス取得 (インデックスで, 0〜dev_count()-1) */
Device *dev_get(int index);

/* 登録デバイス数 */
int dev_count(void);

/* デバイス名一覧取得 (Tab補完用: names配列にポインタを格納, 戻り値=個数) */
int dev_get_names(const char **names, int max);

/* API用デバイス情報取得 (構造体を隠蔽) */
int dev_api_get_info(int idx, char *name, int name_max, int *type, u32 *total_sects);

/* ======== 汎用 LBA ラッパー ======== */
/* CHS デバイス: ジオメトリから CHS 変換 → blk_read_chs
 * LBA デバイス: blk_read を直接呼び出し */
int dev_blk_read_lba(Device *dev, u32 lba, int count, void *buf);
int dev_blk_write_lba(Device *dev, u32 lba, int count, const void *buf);

/* Registration owns Device/priv/name until unregister. preferred=-1 first
 * free cdN, 0 requires cd0; FULL/EXIST leave registration unchanged. */
int dev_media_check(Device *dev, u32 *generation);
int dev_register_cd(Device *dev, int preferred);
#endif /* DEV_H */
