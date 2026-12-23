#ifndef FATX_DISKIO_H
#define FATX_DISKIO_H
void fatx_dev_name(char name[8], int type, int unit);
int fatx_vol_take(int type, int unit);
void fatx_vol_drop(int pdrv);
void fatx_vol_expire(int pdrv);
#endif
