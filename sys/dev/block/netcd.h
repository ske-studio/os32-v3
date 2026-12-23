#ifndef OS32_DRIVERS_BLOCK_NETCD_H
#define OS32_DRIVERS_BLOCK_NETCD_H
#include "../../hal/block/dev.h"

int netcd_register(const char *alias);
int netcd_read(Device *dev, u32 lba, int count, void *buf);
int netcd_media_check(Device *dev, u32 *generation);

#endif
