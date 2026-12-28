/* Terminal output is distinct from the diagnostic log sinks. */
#include "sys/kern/console/console_stream.h"
#include "kboot_log.h"
#include "con_sink.h"

#include "platform_console.h"
#include "console_output.h"
#include "console.h"
#include "os32_kapi_shared.h"
#include "text_screen.h"
#include "kstring.h"
#include "rh_observe.h"
extern int boot_serial_mirror;
/* 端末が開くまで、端末の文を起動時の画面に写す。開いた後は putc が何もしない。 */
static int stream_putchar(char ch)
{
    if (!con_sink_is_enabled()) pm_rh_text_putc(ch);
    return 0;
}
static const ConOutputOps stream_output = { .putchar = stream_putchar };
void pm_console_stream_init(void)
{
    con_output_register(&stream_output);
    boot_serial_mirror = 1;
}
void console_stream_write(const void *bytes, u32 len)
{
    console_write(bytes, len, ATTR_WHITE);
}
void pm_fd1_write(const char *buf, u32 size, u8 color)
{
    console_write(buf, size, color);
}
static void emergency_puts(const char *s) { pm_log_write(s, kstrlen(s)); }
static int emergency_gate(void) { return 0; }
const EmergencyOps emergency_output = { emergency_puts, emergency_gate };

void platform_console_clear(void)
{
    tvram_clear();
}
