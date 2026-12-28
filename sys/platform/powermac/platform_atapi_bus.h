#pragma once
#include "sys/hal/time/cpu_calibrate.h"
#include "ide_bus.h"

#define ATAPI_CONTROLLER pm_atapi_bank()
#define ATAPI_DELAY_MAX CPU_DELAY_US_MAX
#define atapi_bus_delay cpu_delay_us

static inline void atapi_pio_send_cdb(const u8 *cdb)
{
    ide_bus_data_write(cdb, ATAPI_CDB_BYTES / sizeof(u16));
}

#define ATAPI_NATIVE_LE_WORDS 0
