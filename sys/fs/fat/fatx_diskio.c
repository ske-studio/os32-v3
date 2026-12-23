#include "fatfs/ff.h"
#include "fatfs/diskio.h"
#include "fatx_diskio.h"
#include "../vfs.h"
#include "dev.h"
#include "loop_contract.h"

typedef struct {
    char name[8];
    u8 type, unit, used, ready, prot;
} FatxVol;

static FatxVol volumes[FF_VOLUMES];

void fatx_dev_name(char name[8], int type, int unit)
{
    *name++ = type == VFS_DEV_LOOP ? 'l' : 'u';
    *name++ = type == VFS_DEV_LOOP ? 'o' : 'd';
    if (unit >= 100) *name++ = '0' + unit / 100;
    if (unit >= 10) *name++ = '0' + unit / 10 % 10;
    *name++ = '0' + unit % 10;
    *name = 0;
}

int fatx_vol_take(int type, int unit)
{
    for (int i = 0; i < FF_VOLUMES; i++) {
        FatxVol *v = &volumes[i];
        if (v->used) continue;
        *v = (FatxVol){.type = type, .unit = unit, .used = 1};
        fatx_dev_name(v->name, type, unit);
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
    Device *d = dev_find(v->name);
    v->ready = 0;
    if (!d || !d->total_sects || d->sect_size < FF_MIN_SS ||
        d->sect_size > FF_MAX_SS || (d->sect_size & (d->sect_size - 1)))
        return STA_NOINIT;
    v->ready = 1;
    v->prot = v->type == VFS_DEV_LOOP ? !loop_dev_lba_writable(v->unit)
                                      : !d->blk_write_u32 && !d->blk_write;
    return disk_status(pdrv);
}

static Device *volume_device(BYTE pdrv)
{
    if (disk_status(pdrv) & STA_NOINIT) return 0;
    Device *d = dev_find(volumes[pdrv].name);
    if (!d) fatx_vol_expire(pdrv);
    return d;
}

DRESULT disk_read(BYTE pdrv, BYTE *buf, LBA_t sector, UINT count)
{
    Device *d = volume_device(pdrv);
    if (!d) return RES_NOTRDY;
    return dev_blk_read_lba(d, sector, count, buf) ? RES_ERROR : RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buf, LBA_t sector, UINT count)
{
    Device *d = volume_device(pdrv);
    if (!d) return RES_NOTRDY;
    FatxVol *v = &volumes[pdrv];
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
    if (cmd == CTRL_SYNC) return RES_OK;
    Device *d = volume_device(pdrv);
    if (!d) return RES_NOTRDY;
    switch (cmd) {
    case GET_SECTOR_COUNT: *(LBA_t *)buf = d->total_sects; break;
    case GET_SECTOR_SIZE: *(WORD *)buf = d->sect_size; break;
    case GET_BLOCK_SIZE: *(DWORD *)buf = 1; break;
    default: return RES_PARERR;
    }
    return RES_OK;
}
