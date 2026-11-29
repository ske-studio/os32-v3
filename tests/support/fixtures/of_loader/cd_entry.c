/* The kernel ABI supplies the client interface in r5. */
#include "ppc_boot.h"

const char marker[] __attribute__((section(".root"))) = "ROOT";
static volatile unsigned tail;
void cd_entry(void *arg, unsigned bytes, ppc_ci ci)
{
    if (arg || bytes || *(volatile const char *)marker != 'R' || tail) return;
    cell chosen[] = {(cell)"finddevice", 1, 1, (cell)"/chosen", 0};
    if (ci(chosen)) return;
    cell output;
    cell prop[] = {(cell)"getprop", 4, 1, chosen[4], (cell)"stdout", (cell)&output, 4, 0};
    if (ci(prop) || prop[7] != 4) return;
    static const char message[] = "CD second image entered\r\n";
    cell write[] = {(cell)"write", 3, 1, output, (cell)message, sizeof(message)-1, 0};
    ci(write);
}
