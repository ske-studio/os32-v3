/* THROWAWAY: dmatry [0|1|2|3]. HDD reads only. */
#include "os32api.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv, KernelAPI *api)
{
    static const char *const name[] = {"magic", "rc", "drive", "rev", "pio", "dma", "w63", "w88", "w93",
        "timing0", "timing1", "timing2", "code", "good(of 64)", "last_lba", "bad_off", "want", "got",
        "dbdma_status", "pio_us(1MiB)", "dma_us(8MiB)", "pio_after_rc", "sectors", "ata_status", "ata_error(bit7=CRC)"};
    static unsigned long out[128];
    unsigned long op = argc > 1 ? strtoul(argv[1], 0, 0) : 0;
    int rc = api->ide_read_sector(0x7d, op, out);
    printf("dmatry op=%lu call=%d\n", op, rc);
    if (rc || out[0] != 0x444d4131) return 1;
    for (int i = 1; i < 25; i++) printf("  %s=%ld (0x%08lx)\n", name[i], (long)out[i], out[i]);
    printf("dmatry %s\n", out[1] ? "FAIL" : op ? "OK: DMA data equals PIO data" : "OK: looked only");
    return out[1] != 0;
}
