#include "fatfs/ff.h"
#include "fatfs/diskio.h"
#include "fatx_diskio.h"
#include "../vfs.h"
#include "dev.h"
#include "loop_contract.h"

typedef struct {
    u32 base, sectors;
    u8 type, unit, used, ready, prot;
} FatxVol;

static FatxVol volumes[FF_VOLUMES];

void fatx_dev_name(char name[8], int type, int unit)
{
    if (type == VFS_DEV_HD) {
        *name++ = 'h';
        *name++ = 'd';
        *name++ = '0' + VFS_HD_UNIT(unit);
        *name++ = 'p';
        unit = VFS_HD_PART(unit);
    } else {
        *name++ = type == VFS_DEV_LOOP ? 'l' : 'u';
        *name++ = type == VFS_DEV_LOOP ? 'o' : 'd';
    }
    if (unit >= 100) *name++ = '0' + unit / 100;
    if (unit >= 10) *name++ = '0' + unit / 10 % 10;
    *name++ = '0' + unit % 10;
    *name = 0;
}

Device *fatx_device(int type, int unit)
{
    if (type == VFS_DEV_HD) return dev_raw_disk(VFS_HD_UNIT(unit));
    char name[8];
    fatx_dev_name(name, type, unit);
    return dev_find(name);
}

int fatx_vol_take(int type, int unit, u32 base, u32 sectors)
{
    for (int i = 0; i < FF_VOLUMES; i++) {
        FatxVol *v = &volumes[i];
        if (v->used) continue;
        *v = (FatxVol){.type = type, .unit = unit, .used = 1,
                       .base = base, .sectors = sectors};
        return i;
    }
    return -1;
}

void fatx_vol_drop(int pdrv)
{
    volumes[pdrv].used = volumes[pdrv].ready = 0;
}

void fatx_vol_expire(int pdrv)
{
    volumes[pdrv].ready = 0;
}

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv >= FF_VOLUMES || !volumes[pdrv].ready) return STA_NOINIT;
    return volumes[pdrv].prot ? STA_PROTECT : 0;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    if (pdrv >= FF_VOLUMES || !volumes[pdrv].used) return STA_NOINIT;
    FatxVol *v = &volumes[pdrv];
    Device *d = fatx_device(v->type, v->unit);
    v->ready = 0;
    if (!d || !d->total_sects || d->sect_size < FF_MIN_SS ||
        d->sect_size > FF_MAX_SS || (d->sect_size & (d->sect_size - 1)))
        return STA_NOINIT;
    if (v->type == VFS_DEV_HD && d->sect_size != 512) return STA_NOINIT;
    v->ready = 1;
    v->prot = v->type == VFS_DEV_LOOP ? !loop_dev_lba_writable(v->unit)
                                      : !d->blk_write_u32 && !d->blk_write;
    return disk_status(pdrv);
}

static Device *volume_device(BYTE pdrv)
{
    if (disk_status(pdrv) & STA_NOINIT) return 0;
    Device *d = fatx_device(volumes[pdrv].type, volumes[pdrv].unit);
    if (!d) fatx_vol_expire(pdrv);
    return d;
}

static int translate(BYTE pdrv, LBA_t *sector, UINT count)
{
    FatxVol *v = &volumes[pdrv];
    if (v->type != VFS_DEV_HD) return 1;
    if (*sector >= v->sectors || count > v->sectors - *sector) return 0;
    *sector += v->base;
    return 1;
}

#include "fat_write_run.inc"

DRESULT disk_read(BYTE pdrv, BYTE *buf, LBA_t sector, UINT count)
{
    DRESULT result = flush_write_run();
    if (result != RES_OK) return result;
    Device *d = volume_device(pdrv);
    if (!d) return RES_NOTRDY;
    if (!translate(pdrv, &sector, count)) return RES_PARERR;
    return dev_blk_read_lba(d, sector, count, buf) ? RES_ERROR : RES_OK;
}

static DRESULT write_sectors(BYTE pdrv, const BYTE *buf, LBA_t sector, UINT count)
{
    Device *d = volume_device(pdrv);
    if (!d) return RES_NOTRDY;
    FatxVol *v = &volumes[pdrv];
    if (!translate(pdrv, &sector, count)) return RES_PARERR;
    if (v->prot) return RES_WRPRT;
    int loop = v->type == VFS_DEV_LOOP;
    int rc = loop ? loop_dev_write_lba(v->unit, sector, count, buf)
                  : dev_blk_write_lba(d, sector, count, buf);
    if (rc == (loop ? LOOP_ERR_WRITE_PROTECTED : DEV_BLOCK_WRITE_PROTECTED)) {
        v->prot = 1;
        return RES_WRPRT;
    }
    return rc ? RES_ERROR : RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buf)
{
    if (cmd == CTRL_SYNC) return flush_write_run();
    Device *d = volume_device(pdrv);
    if (!d) return RES_NOTRDY;
    switch (cmd) {
    case GET_SECTOR_COUNT:
        *(LBA_t *)buf = volumes[pdrv].type == VFS_DEV_HD ? volumes[pdrv].sectors : d->total_sects;
        break;
    case GET_SECTOR_SIZE: *(WORD *)buf = d->sect_size; break;
    case GET_BLOCK_SIZE: *(DWORD *)buf = 1; break;
    default: return RES_PARERR;
    }
    return RES_OK;
}
