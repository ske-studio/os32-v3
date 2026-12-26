/* Shared IDE values and the fixed 96-byte KAPI information layout. */
#ifndef IDE_CONTRACT_H
#define IDE_CONTRACT_H

#include "types.h"

struct _Device;
struct _Device *ide_probe_device(unsigned unit);
int ide_detect_devices(void);
void dev_register_hdd(int drive);

#define SASI_SECTOR_BYTES      256

#define IDE_BANK_COUNT         2
#define IDE_DRIVES_PER_BANK    2
#define IDE_MAX_DRIVES         (IDE_BANK_COUNT * IDE_DRIVES_PER_BANK)

#define IDE_MODEL_LEN          40

#define IDE_SERIAL_LEN         20

#define IDE_FIRMWARE_LEN       8

/* エラー定義 */
#define IDE_OK              0
#define IDE_ERR_TIMEOUT    -1
#define IDE_ERR_NO_DRIVE   -2
#define IDE_ERR_IO         -3
#define IDE_ERR_RANGE      -4    /* 指定の方式で指せないセクタ (LBA28 上限・総数・
                                  * シリンダ 16 ビット・lba + count の桁あふれ) */
#define IDE_ERR_NO_FLUSH   -5    /* IDENTIFY 成功、FLUSH CACHE の対応表示なし */
#define IDE_ERR_IDENTIFY   -6    /* ide_flush で対応を確認できなかった */

/* IDENTIFY DEVICE情報 */
typedef struct {
    u32 total_sectors;   /* LBA総セクタ数 */
    u16 cylinders;       /* シリンダ数 */
    u16 heads;           /* ヘッド数 */
    u16 sectors;         /* セクタ数/トラック */
    u32 size_mb;         /* サイズ(MB) */
    char model[IDE_MODEL_LEN + 1];      /* モデル名 */
    char serial[IDE_SERIAL_LEN + 1];     /* シリアル番号 */
    char firmware[IDE_FIRMWARE_LEN + 1];    /* ファームウェアリビジョン */
    int  lba_supported;  /* LBAサポート有無 */
    u16  phys_sector_size; /* 物理セクタサイズ (SASI=256, IDE=512) */
} IdeInfo;

struct dev_identify { IdeInfo info; char serial[IDE_SERIAL_LEN]; };

/* ATA-specific queries through Device.ioctl. */
enum { DEV_BLOCK_ATA_GEOM = 0x100, DEV_BLOCK_ATA_CHECK_FLUSH };
struct dev_ata_geom {
    u16 def_cyl, def_heads, def_spt, cur_cyl, cur_heads, cur_spt, w49, w53;
    u32 total;
    int addr_mode;
};

/* IDE初期化 (ドライブ検出) */
int ide_init(void);

/* ドライブ情報取得 */
int ide_identify(int drive, IdeInfo *info);

int ide_read_sectors(int drive, u32 lba, u32 count, void *buf);

/* [lba, lba+count) がそのドライブの指定の方式で指せる範囲か (LBA28 の上限・総数・
 * CHS のシリンダ 16 ビット・桁あふれ)。1 = 収まる / 0 = 収まらないかドライブが無い。
 * 書き込みの**前に**範囲全体を照合するため (ext2_format_at、Codex C4)。 */
int ide_range_ok(int drive, u32 lba, u32 count);

/* ドライブ存在チェック */
int ide_drive_present(int drive);

/* キャッシュされたドライブ情報の取得 */
int ide_get_info(int drive, IdeInfo *info);

#endif /* IDE_CONTRACT_H */
