/* Product FatFs and its VFS adapter read and write a 1.44 MB FAT12 floppy. */
#include "fat/fatfs/ff.h"
#include "fat/fatfs/diskio.h"
#include "dev.h"
#include "kstring.h"
#include "loop_contract.h"
#include "vfs.h"
#include "wall_time.h"

extern int fatfs_init(void);
extern u8 fat_image[];

void wall_time_date(ClockDate *date) { *date = (ClockDate){.year = 2026, .month = 1, .day = 1}; }

#include "fat/fat_write_run.inc"

static DRESULT write_sectors(BYTE drive, const BYTE *buf, LBA_t sector, UINT count)
{
    if (drive || sector >= 2880 || count > 2880 - sector) return RES_PARERR;
    kmemcpy(fat_image + sector * 512, buf, count * 512);
    return RES_OK;
}

DSTATUS disk_initialize(BYTE drive) { return drive == 0 ? 0 : STA_NODISK; }
DSTATUS disk_status(BYTE drive) { return disk_initialize(drive); }
void diskio_set_fdd_drive(int drv) { if (drv != 0) __builtin_trap(); }

DRESULT disk_read(BYTE drive, BYTE *buf, LBA_t sector, UINT count)
{
    DRESULT rc = flush_write_run();
    if (rc != RES_OK) return rc;
    if (drive || sector >= 2880 || count > 2880 - sector) return RES_PARERR;
    kmemcpy(buf, fat_image + sector * 512, count * 512);
    return RES_OK;
}

DRESULT disk_ioctl(BYTE drive, BYTE cmd, void *buf)
{
    if (drive) return RES_PARERR;
    if (cmd == GET_SECTOR_SIZE) *(WORD *)buf = 512;
    else if (cmd == CTRL_SYNC) return flush_write_run();
    else return RES_PARERR;
    return RES_OK;
}

int probe_fat(void)
{
    static Device fd = {.name = "fd0", .sect_size = 512, .total_sects = 2880};
    if (dev_register(&fd) || fatfs_init() || vfs_mount("/fat", "fd0", "fat") ||
        loop_dev_attach("/fat/A.IMG", 0)) return 26;
    if (loop_dev_attach("/fat/a.img", 1) != LOOP_ERR_BUSY) return 27;
    loop_dev_detach(0);
    static u8 bytes[1440 * 1024];
    int file = vfs_open("/fat/fill", O_CREAT | O_WRONLY);
    int n = vfs_write_fd(file, bytes, sizeof(bytes));
    if (n <= 0 || n >= (int)sizeof(bytes) ||
        vfs_write_fd(file, bytes, 1) != VFS_ERR_NOSPC ||
        vfs_write_fd(file, bytes, 0) != 0) return 44;
    vfs_close(file);
    return vfs_umount_checked("/fat") ? 26 : 0;
}
