#include "kselftest.h"
#include "sys/kern/mm/memory_boot.h"
#include "selftest_internal.h"
#include "platform_kdebug_kbd.h"

int kaudit_run(const char *tag)
{
    int a = paging_master_audit(exec_tramp_page_addr());
    if (a < 0) {
        kdi_kaudit_count(-1, tag);
        return -1;
    }
    int b = lease_audit_all();
    int c = !ledger_selfcheck(tag);
    int bad = (a != 0) + (b != 0) + c;
    kdi_kaudit_count(bad, tag);
    if (a) paging_audit_report(tag, bad);
    return bad;
}

void kaudit_boot_pages(void)
{
    struct memory_page_counts c;
    kdi_kaudit_count(kdi_boot_page_counts(&c) != 0, "boot-pages");
    kprintf(KLOG_ATTR, "[mem] pages fixed=%u slack=%u pool=%u meta=%u bb=%u kdebug=%u other=%u total=%u phys=%u %s diff=%d\n",
            c.fixed, c.slack, c.pool, c.meta, c.bb, c.kdebug, c.other,
            c.total, c.phys, c.diff ? "ng" : "ok", c.diff);
}
