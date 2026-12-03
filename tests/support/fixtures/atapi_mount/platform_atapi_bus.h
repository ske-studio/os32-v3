#define ATAPI_PROBE_TARGET(i) ((i) == 0)
#define ATAPI_CONTROLLER 1
#define ATAPI_DELAY_MAX 100000U
#define ATAPI_NATIVE_LE_WORDS 0

void atapi_bus_delay(u32 us);
void atapi_pio_send_cdb(const u8 *cdb);
