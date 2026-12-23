#ifndef ATAPI_MODULE_H
#define ATAPI_MODULE_H
#include "../../kern/module/module_runtime.h"
#include "dev.h"
#include "vfs.h"

#define ATAPI_MODULE_OPS_VERSION 1u
typedef struct {
    Device *device;              /* NULL only when no ATAPI drive was found */
} AtapiModuleApi;

int atapi_module_load(void);
#endif
