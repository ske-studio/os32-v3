/* ======================================================================== */
/*  DISKIO.C — FatFs ディスクI/Oブリッジ (OS32カーネル用)                    */
/*                                                                          */
/*  FatFsモジュールとOS32のディスクドライバ (FDC/IDE) を接続する。           */
/*                                                                          */
/*  物理ドライブマッピング:                                                 */
/*    pdrv=0 : 選択した fdN の Device                                      */
/*    pdrv=1 : HDD (ATA/IDE PIO, 512B/sector, ide.c経由)                   */
/*                                                                          */
/*  出典: FatFs R0.15 Application Note (elm-chan.org)                       */
/* ======================================================================== */

#include "../../fs/fat/fatfs/ff.h"
#include "../../fs/fat/fatfs/diskio.h"

#include "dev.h"
#include "ide_contract.h"
#include "platform_device.h"
#include "config.h"
#include "../../fs/fat/fatfs/diskio_os32.h"
#include "../../fs/fat/fat_write_run.inc"
/* 物理ドライブ番号 */
#define DRV_FDD   0
#define DRV_HDD   1

/* ドライブ状態 */
static DSTATUS fdd_status = STA_NOINIT;
static DSTATUS hdd_status = STA_NOINIT;

static char fdd_name[] = "fd0";
static Device *fdd_dev;
/* HDDドライブ番号 (OS32側: 通常0) */
static int hdd_drive = 0;
/* HDDパーティションオフセット (LBA, IDE物理セクタ単位) — PC-98パーティション対応 */
static u32 hdd_part_offset = 0;
/* HDD論理セクタサイズ (PC-98 DOSでは1024、通常は512) */
static u16 hdd_sector_size = SYS_HDD_SECTOR_SIZE;
/* HDD IDE物理セクタサイズ (SASI HDI=256, IDE=512)
 * NP21/WはSASI形式HDIをIDE経由で提供するが、内部LBAは256B単位。
 * IDE転送は常に512Bだが、連続セクタでオーバーラップが発生するため
 * 256B時はLBAを2刻みで進める必要がある。 */
static u16 hdd_ide_phys_size = SYS_HDD_SECTOR_SIZE;
/* Device API ポインタ (diskio_set_hdd_drive時に取得) */
static Device *hdd_dev = 0;


/* ドライブ番号設定 API (fatfs_vfs.c から呼ばれる)
 * ドライブ変更時はstatusとオフセットをリセットし、f_mountでの再初期化を促す */
/* 先読みはここでは捨てない: STA_NOINIT にするので、次の読みの前に必ず
 * disk_initialize (そこで捨てる) を通る (disk_read は NOINIT なら
 * RES_NOTRDY を返し、FatFs は disk_status を見て初期化し直す)。 */
void diskio_set_fdd_drive(int drv)
{
    fdd_name[2] = '0' + drv;
    fdd_status = STA_NOINIT;
}
void diskio_set_hdd_drive(int drv) {
    char devname[8];
    hdd_drive = drv; hdd_status = STA_NOINIT;
    hdd_part_offset = 0; hdd_sector_size = SYS_HDD_SECTOR_SIZE; hdd_ide_phys_size = SYS_HDD_SECTOR_SIZE;
    devname[0] = 'h'; devname[1] = 'd';
    devname[2] = '0' + (char)drv; devname[3] = '\0';
    hdd_dev = dev_find(devname);
}
void diskio_set_hdd_partition(u32 offset) { hdd_part_offset = offset; hdd_status = STA_NOINIT; }
void diskio_set_hdd_sector_size(u16 sz) { hdd_sector_size = sz; }
void diskio_set_hdd_ide_phys_size(u16 sz) { hdd_ide_phys_size = sz; }


/* ======================================================================== */
/*  disk_status — ドライブ状態取得                                          */
/* ======================================================================== */

DSTATUS disk_status(BYTE pdrv)
{
    switch (pdrv) {
    case DRV_FDD:
        return fdd_status;
    case DRV_HDD:
        return hdd_status;
    }
    return STA_NOINIT;
}


/* ======================================================================== */
/*  disk_initialize — ドライブ初期化                                        */
/* ======================================================================== */

DSTATUS disk_initialize(BYTE pdrv)
{
    switch (pdrv) {
    case DRV_FDD:
        fdd_dev = dev_find(fdd_name);
        fdd_status = fdd_dev ? 0 : STA_NOINIT;
        if (fdd_dev && fdd_dev->ioctl)
            fdd_dev->ioctl(fdd_dev, DEV_BLOCK_RESET_READ_CACHE, 0);
        return fdd_status;

    case DRV_HDD:
        /* IDEはカーネル起動時に ide_init() で初期化済み */
        if (dev_raw_disk(hdd_drive)) {
            hdd_status = 0;
        } else {
            hdd_status = STA_NOINIT;
        }
        return hdd_status;
    }
    return STA_NOINIT;
}


/* ======================================================================== */
/*  disk_read — セクタ読み込み                                              */
/* ======================================================================== */

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    int rc;
    DRESULT result = flush_write_run();
    if (result != RES_OK) return result;

    switch (pdrv) {
    case DRV_FDD:
        if (fdd_status & STA_NOINIT) return RES_NOTRDY;
        if (fdd_dev->ioctl) {
            struct dev_read_ahead req = { sector, count, buff };
            rc = fdd_dev->ioctl(fdd_dev, DEV_BLOCK_READ_AHEAD, &req);
        } else {
            rc = dev_blk_read_lba(fdd_dev, sector, count, buff);
        }
        if (rc != 0) return RES_ERROR;
        return RES_OK;

    case DRV_HDD:
        if (hdd_status & STA_NOINIT) return RES_NOTRDY;
        if (!hdd_dev) return RES_ERROR;
        if (hdd_ide_phys_size == SASI_SECTOR_BYTES) {
            /* SASI 256Bセクタ: NP21/WのIDE LBAは256B単位だが転送は512B。
             * 連続LBAでは256Bずつしか進まずオーバーラップするため、
             * LBAを2刻みで進めて非重複の512Bを取得する。 */
            u32 sasi_lba = (u32)sector * (hdd_sector_size / SASI_SECTOR_BYTES)
                         + hdd_part_offset;
            u32 total_256 = (u32)count * (hdd_sector_size / SASI_SECTOR_BYTES);
            u32 ide_reads = total_256 / SASI_SECTORS_PER_IDE;  /* 512B = 2x256B */
            u32 j;
            for (j = 0; j < ide_reads; j++) {
                rc = dev_blk_read_lba(hdd_dev, sasi_lba + j * SASI_SECTORS_PER_IDE, 1,
                                      buff + j * SYS_HDD_SECTOR_SIZE);
                if (rc != 0) return RES_ERROR;
            }
        } else {
            /* 通常IDE 512Bセクタ */
            u32 phys_sector = (u32)sector * (hdd_sector_size / SYS_HDD_SECTOR_SIZE)
                            + hdd_part_offset;
            u32 phys_count  = (u32)count  * (hdd_sector_size / SYS_HDD_SECTOR_SIZE);
            rc = dev_blk_read_lba(hdd_dev, phys_sector, (int)phys_count, buff);
            if (rc != 0) return RES_ERROR;
        }
        return RES_OK;
    }
    return RES_PARERR;
}


/* ======================================================================== */
/*  disk_write — セクタ書き込み                                             */
/* ======================================================================== */

#if FF_FS_READONLY == 0

static DRESULT write_sectors(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    int rc;

    switch (pdrv) {
    case DRV_FDD:
        if (disk_status(pdrv) & STA_NOINIT) return RES_NOTRDY;
        if (fdd_status & STA_PROTECT) return RES_WRPRT;
        rc = dev_blk_write_lba(fdd_dev, sector, count, buff);
        if (rc == DEV_BLOCK_WRITE_PROTECTED) {
            fdd_status |= STA_PROTECT;
            return RES_WRPRT;
        }
        if (rc) return RES_ERROR;
        return RES_OK;

    case DRV_HDD:
        if (hdd_status & STA_NOINIT) return RES_NOTRDY;
        if (!hdd_dev) return RES_ERROR;
        if (hdd_ide_phys_size == SASI_SECTOR_BYTES) {
            /* SASI 256Bセクタ: LBA 2刻み書き込み */
            u32 sasi_lba = (u32)sector * (hdd_sector_size / SASI_SECTOR_BYTES)
                         + hdd_part_offset;
            u32 total_256 = (u32)count * (hdd_sector_size / SASI_SECTOR_BYTES);
            u32 ide_writes = total_256 / SASI_SECTORS_PER_IDE;
            u32 j;
            for (j = 0; j < ide_writes; j++) {
                rc = dev_blk_write_lba(hdd_dev, sasi_lba + j * SASI_SECTORS_PER_IDE, 1,
                                       buff + j * SYS_HDD_SECTOR_SIZE);
                if (rc != 0) return RES_ERROR;
            }
        } else {
            /* 通常IDE 512Bセクタ */
            u32 phys_sector = (u32)sector * (hdd_sector_size / SYS_HDD_SECTOR_SIZE)
                            + hdd_part_offset;
            u32 phys_count  = (u32)count  * (hdd_sector_size / SYS_HDD_SECTOR_SIZE);
            rc = dev_blk_write_lba(hdd_dev, phys_sector, (int)phys_count, buff);
            if (rc != 0) return RES_ERROR;
        }
        return RES_OK;
    }
    return RES_PARERR;
}

#endif /* FF_FS_READONLY == 0 */


/* ======================================================================== */
/*  disk_ioctl — デバイス制御                                               */
/* ======================================================================== */

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    struct platform_disk_geometry ide_info;
    if (cmd == CTRL_SYNC) {
        DRESULT rc = flush_write_run();
        if (rc != RES_OK) return rc;
    }

    switch (pdrv) {
    case DRV_FDD:
        if (fdd_status & STA_NOINIT) return RES_NOTRDY;
        switch (cmd) {
        case CTRL_SYNC:
            /* 保留分は入口で転送済み。 */
            return RES_OK;
        case GET_SECTOR_COUNT:
            *(LBA_t *)buff = fdd_dev->total_sects;
            return RES_OK;
        case GET_SECTOR_SIZE:
            *(WORD *)buff = fdd_dev->sect_size;
            return RES_OK;
        case GET_BLOCK_SIZE:
            *(DWORD *)buff = 1; /* 消去ブロック = 1セクタ */
            return RES_OK;
        }
        return RES_PARERR;

    case DRV_HDD:
        if (hdd_status & STA_NOINIT) return RES_NOTRDY;
        switch (cmd) {
        case CTRL_SYNC:
            return RES_OK;
        case GET_SECTOR_COUNT:
            if (dev_block_ioctl(dev_raw_disk(hdd_drive), DEV_BLOCK_GEOMETRY, &ide_info) != 0) return RES_ERROR;
            /* パーティションオフセット分を差し引き、論理セクタ単位に変換 */
            *(LBA_t *)buff = (LBA_t)((ide_info.total_sectors - hdd_part_offset)
                                     / (hdd_sector_size / hdd_ide_phys_size));
            return RES_OK;
        case GET_SECTOR_SIZE:
            *(WORD *)buff = (WORD)hdd_sector_size;
            return RES_OK;
        case GET_BLOCK_SIZE:
            *(DWORD *)buff = 1;
            return RES_OK;
        }
        return RES_PARERR;
    }
    return RES_PARERR;
}
