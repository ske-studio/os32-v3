/* Foreground probe diagnostics. Never called under irq_save, from IRQ or tick. */
#include "nic_trace.h"
#include "sys/dev/net/e82557/e82557.h"
#include "sys/include/kprintf.h"
#include "sys/fs/vfs.h"
#include "sys/include/config.h"
#include "generated/kdebug_import_macros.h"

#define NIC_TRACE_CAP 768U /* LB3 stages, u32 tick at full width */
static char trace_buf[NIC_TRACE_CAP];
static u32 trace_len;
static int trace_off;

static void append(const char *s)
{
    while (*s && trace_len < NIC_TRACE_CAP - 1)
        trace_buf[trace_len++] = *s++;
    if (*s) trace_off = 1;
    trace_buf[trace_len] = 0;
}

void nic_trace(u32 stage)
{
    static const char *const names[] = {
        "win", "rst", "base", "eeprom", "dma", "cfg", "ia", "tx", "stop", "phy", "link", "tx2", "stat", "done",
        "irq", "ring", "lb", "cmp", "rst2", "cfg2", "ia2", "ru", "swi", "bound"
    };
    char number[11];
    if (trace_off) return;
    if (stage == E82557_TRACE_WIN) {
        /* The first probe precedes bootlog on a fresh root. */
        int rc = vfs_mkdir(SYS_BOOTLOG_VAR_DIR);
        if (rc != VFS_OK && rc != VFS_ERR_EXIST) goto failed;
        rc = vfs_mkdir(SYS_BOOTLOG_DIR);
        if (rc != VFS_OK && rc != VFS_ERR_EXIST) goto failed;
        trace_len = 0;
    }
    if (stage < E82557_TRACE_WIN || stage > E82557_TRACE_BOUND) goto failed;
    append("LB3 ");
    append(names[stage - E82557_TRACE_WIN]);
    append(" tick=");
    kutoa_dec(tick_count, number, sizeof(number));
    append(number);
    append("\n");
    if (trace_off) goto failed;
    int rc = vfs_write(E82557_LOG_PATH, trace_buf, trace_len);
    if ((rc != 0 && rc != (int)trace_len) || vfs_sync() != VFS_OK) goto failed;
    return;
failed:
    trace_off = 1;
    /* The void export reports through the kernel logger before probe's final line. */
    kprintf(KLOG_ATTR, "[e82557] trace=off\n");
}
