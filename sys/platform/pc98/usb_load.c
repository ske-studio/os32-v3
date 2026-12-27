#include "sys/dev/usb/usb_shell.h"
#include "sys/dev/usb/usb_parts.h"
#include "usb_probe.h"
#include "sys/dev/pci/pci.h"
#include "config.h"
#include "memory_boot.h"
#include "kprintf.h"
#include "bootlog.h"
#include "con_sink.h"
#include "console.h"
#include "sysconfig.h"
#include "io.h"
#include "kstring.h"
#include <stdarg.h>

int pc98_usb_load(void)
{
    int rc = usb_load();
    if (!rc) usb_shell_start();
    return rc;
}

static int pc98_usb_live_log;

void pc98_usb_boot(void)
{
    pc98_usb_live_log = sysconfig_get_int(SYS_SYSTEM_CFG, "USBDIAG", 0) == 1;
    if (!memory_boot_dma_available()) {
        kprintf(KLOG_ATTR, "[BOOT] usb module skipped: DMA unavailable\n");
        return;
    }
    struct pci_dev dev;
    for (u32 i = 0; !pci_get(i, &dev); i++) {
        if (pc98_usb_is_ohci(&dev)) {
            pc98_usb_load();
            return;
        }
    }
    kprintf(KLOG_ATTR, "[usb] no OHCI candidate\n");
}

/* Live output uses the normal console and its configured serial mirror.
 * Keep masked and early output on memory-backed sinks. */
static void usb_tick_write(const char *buf, u32 len, u8 attr)
{
    if (pc98_usb_live_log && !bootlog_is_active() && _irq_enabled()) {
        console_write(buf, len, attr);
        return;
    }
    bootlog_push(buf, len);
    con_sink_push_print(buf, len, attr);
}

#define KPRINTF_WRITE usb_tick_write
#define KPRINTF_PRINT(str, attr) usb_tick_write(str, kstrlen(str), attr)
#define KPRINTF_PRINT_UTF8 KPRINTF_PRINT
#define KPRINTF_VNAME pc98_usb_tick_vprintf
#define KPRINTF_NAME pc98_usb_tick_printf
#include "../../kern/kprintf_format.inc"

void usbp_log_emit(const char *fmt, const u32 *args)
{
    pc98_usb_tick_vprintf(KLOG_ATTR, fmt, args);
    pc98_usb_tick_vprintf(KLOG_ATTR, "\n", NULL);
}
