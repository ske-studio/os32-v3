#ifndef PLATFORM_EXT2_H
#define PLATFORM_EXT2_H

#include "dev.h"

/* On success, base and len are measured in sectors of dev. */
int platform_ext2_resolve(int logical_drive, Device **dev, u32 *base, u32 *len);

#include "sys/fs/ext2/ext2.h"
u32 platform_ext2_physical(int drive, u32 base);
int platform_ext2_vfs_mount(Ext2Ctx *ctx, int drive);

#endif
