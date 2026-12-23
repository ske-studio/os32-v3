#ifndef FATX_MODULE_H
#define FATX_MODULE_H
#include "../vfs.h"

#define FATX_MODULE_OPS_VERSION 1u
typedef struct { VfsOps *ops; } FatxModuleApi;

int fatx_resident_init(void);
int fatx_module_init(FatxModuleApi *out);
#endif
