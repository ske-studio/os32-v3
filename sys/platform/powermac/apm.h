#pragma once
#include "types.h"

#define PM_APM_MAX_ENTRIES 128

struct pm_partition { u32 start, sectors; };
int platform_part_resolve(int unit, u32 number, u32 *start, u32 *len, int *later);
int pm_apm_root(int unit, u32 capacity, u32 number, struct pm_partition *root);
const char *pm_partition_name(unsigned unit);
int pm_partition_register(int unit, u32 capacity, u32 number);
void pm_partition_enable_writes(void);
