#ifndef FATX_MODULE_H
#define FATX_MODULE_H
#include "../vfs.h"

#include "platform_device.h"

#define FATX_MODULE_OPS_VERSION 2u
typedef struct {
    VfsOps *ops;
    int (*format)(int unit, const struct fat_part *part);
} FatxModuleApi;

int fatx_resident_init(void);
int fatx_module_init(FatxModuleApi *out);
#endif
