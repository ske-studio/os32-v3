#pragma once
#include "ide_bus.h"

#define ATAPI_PROBE_TARGET(i) ((i) == pm_atapi_target())
#define ATAPI_CONTROLLER pm_atapi_bank()
#define ATAPI_DELAY_MAX 100000u
#define atapi_bus_delay pm_atapi_delay

static inline void atapi_pio_send_cdb(const u8 *cdb)
{
    ide_bus_data_write(cdb, ATAPI_CDB_BYTES / sizeof(u16));
}

#define ATAPI_NATIVE_LE_WORDS 0
