#include "kselftest.h"
#include "kprintf.h"
#include "module/module.h"
#include "serial_diag.h"
#include "mm/memory_boot.h"
#include "mm/paging.h"

/* Stable kernel.map symbols, including when no debug module is loaded. */
int kselftest_pass;
int kselftest_fail;

void kselftest_count(int pass)
{
    if (pass) kselftest_pass++;
    else kselftest_fail++;
}

void kdi_kselftest_count(int pass) { kselftest_count(pass); }
void kdi_kselftest_reset(void) { kselftest_pass = kselftest_fail = 0; }
u32 kdi_get_kselftest_pass(void) { return kselftest_pass; }
u32 kdi_get_kselftest_fail(void) { return kselftest_fail; }

void kselftest_skipped(void)
{
    kdi_kselftest_reset();
    if (kdebug.state == KDEBUG_OFF)
        kprintf(0xA1, "[selftest] skipped (KDEBUG=0)\n");
    else
        kprintf(0xA1, "[selftest] not run (kdebug rejected: %s) — ON の受入は未成立\n",
                kdebug_state_name(kdebug.state));
}

u8 kdebug_post_probe_armed;
u32 audit_runs, audit_fail, memmap_audit_skip;

void kdi_kaudit_count(int bad, const char *tag)
{
    if (bad < 0) {
        memmap_audit_skip++;
        return;
    }
    audit_runs++;
    if (bad && !audit_fail && !serial_gate_active()) {
        serial_puts_polled("[audit] first failure: ");
        serial_puts_polled(tag);
        serial_puts_polled("\r\n");
    }
    audit_fail += bad;
}

int kdi_boot_page_counts(struct memory_page_counts *out)
{
    memory_boot_page_counts(kdebug.pages ? kdebug.base_pa / PAGE_SIZE : 0,
                            kdebug.pages, out);
    return out->diff;
}
