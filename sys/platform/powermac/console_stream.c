/* Terminal output is distinct from the diagnostic log sinks. */
#include "kboot_log.h"

#include "console_output.h"
#include "kstring.h"
extern int boot_serial_mirror;
/* The common console has already captured PRINT before invoking a mirror. */
static int stream_putchar(char ch) { (void)ch; return 0; }
static const ConOutputOps stream_output = { .putchar = stream_putchar };
void pm_console_stream_init(void)
{
    con_output_register(&stream_output);
    boot_serial_mirror = 0;
}
static void emergency_puts(const char *s) { pm_log_write(s, kstrlen(s)); }
static int emergency_gate(void) { return 0; }
const EmergencyOps emergency_output = { emergency_puts, emergency_gate };
