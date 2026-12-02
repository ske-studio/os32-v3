#include "ide.h"
#include "dev.h"

/* ======================================================================== */
/*  HDD ドライバ (IDE — LBA の API へ委譲)                                  */
/*                                                                          */
/*  以前はここで IDENTIFY の**既定**幾何を使って LBA → CHS にしていた        */
/*  (ide.c にも同じ変換があった)。BIOS がドライブの現在の変換を変えていると  */
/*  別の物理セクタを指す (票 TASK_HDD_INSTALL F8 / F13)。変換は ide.c の     */
/*  1 か所 (sys/dev/ata/ide_addr.c の方式選択: LBA28 / 現在の CHS / 既定の CHS)  */
/*  に寄せ、ここは LBA をそのまま渡す。範囲外は ide.c が 1 セクタも出さずに  */
/*  断る (IDE_ERR_RANGE)。                                                  */
/* ======================================================================== */

static int hd_read(Device *self, int lba, int count, void *buf)
{
    if (count < 0) return -1;
    return ide_read_sectors((int)self->bus_id, (u32)lba, (u32)count, buf);
}

static int hd_write(Device *self, int lba, int count, const void *buf)
{
    if (count < 0) return -1;
    return ide_write_sectors((int)self->bus_id, (u32)lba, (u32)count, buf);
}

/* cyls/heads/spt は情報用 (dev_register_hdd が IDENTIFY の既定値で埋める)。
 * I/O には使わない — blk_read / blk_write があるので dev_blk_read_lba は
 * CHS の経路を通らない。 */
static Device hd0_dev = {
    "hd0", DEV_BLOCK, DEV_BUS_IDE, 0, SYS_HDD_SECTOR_SIZE, 0,
    hd_read, hd_write, 0, 0, 0, 0,   /* blk_read/write(LBA), chr, ioctl, priv */
    0, 0,                            /* blk_read_chs/write_chs = NULL */
    0, 0, 0,                         /* cyls/heads/spt: dev_register_hdd で設定 */
    0, 0                    /* blk_read_u32, media_check */
};

static Device hd1_dev = {
    "hd1", DEV_BLOCK, DEV_BUS_IDE, 1, SYS_HDD_SECTOR_SIZE, 0,
    hd_read, hd_write, 0, 0, 0, 0,
    0, 0,
    0, 0, 0,
    0, 0                    /* blk_read_u32, media_check */
};

static Device hd2_dev = {
    "hd2", DEV_BLOCK, DEV_BUS_IDE, IDE_DRIVES_PER_BANK, SYS_HDD_SECTOR_SIZE, 0,
    hd_read, hd_write, 0, 0, 0, 0,
    0, 0,
    0, 0, 0,
    0, 0                    /* blk_read_u32, media_check */
};

static Device hd3_dev = {
    "hd3", DEV_BLOCK, DEV_BUS_IDE, IDE_DRIVES_PER_BANK + 1, SYS_HDD_SECTOR_SIZE, 0,
    hd_read, hd_write, 0, 0, 0, 0,
    0, 0,
    0, 0, 0,
    0, 0                    /* blk_read_u32, media_check */
};

/* HDDを登録するユーティリティ (4ドライブ対応) */
static Device *hd_devs[IDE_MAX_DRIVES] = { &hd0_dev, &hd1_dev, &hd2_dev, &hd3_dev };

void dev_register_hdd(int drive)
{
    IdeInfo info;
    if (drive < 0 || drive > IDE_MAX_DRIVES - 1) return;
    if (ide_get_info(drive, &info) == IDE_OK) {
        hd_devs[drive]->total_sects = info.total_sectors;
        hd_devs[drive]->cyls  = info.cylinders;
        hd_devs[drive]->heads = info.heads;
        hd_devs[drive]->spt   = info.sectors;
        dev_register(hd_devs[drive]);
    }
}
