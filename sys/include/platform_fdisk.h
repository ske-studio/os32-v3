#ifndef PLATFORM_FDISK_H
#define PLATFORM_FDISK_H

#include "os32api.h"

typedef struct {
    unsigned start, length, type;
    char label[33];
    unsigned char space, locked, protected;
    int invalid, os32;
} FdiskPart;

typedef struct {
    unsigned start, length;
} FdiskRun;

typedef struct {
    int unit, count, boot, readonly;
    const char *format;
    unsigned total, limit, bios, split, heads, spt, alignment, sectors_per_mib;
    FdiskPart *parts;
    FdiskRun *runs;
    int nruns, hidden_free, numbered, used, blank;
} FdiskTable;

int platform_fdisk_open(KernelAPI *api, int requested, FdiskTable *table);
#define FDISK_ERR_LIMIT (-2)
int platform_fdisk_add(FdiskTable *table, unsigned start, unsigned length, int fat);
void platform_fdisk_delete(FdiskTable *table, int index);
int platform_fdisk_write(KernelAPI *api, FdiskTable *table);
#endif
