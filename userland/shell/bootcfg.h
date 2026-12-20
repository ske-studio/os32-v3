#ifndef SHELL_BOOTCFG_H
#define SHELL_BOOTCFG_H
#include "os32api.h"

#define BOOTCFG_TOO_LONG 1023
int bootcfg_read_kdebug(const KernelAPI *api, int *out);
int bootcfg_read_timeout(const KernelAPI *api, int *out);
int bootcfg_read_gfx(const KernelAPI *api, char *out, unsigned cap);
int bootcfg_save(const KernelAPI *api, const char *key, const char *val, int only_existing);
#endif
