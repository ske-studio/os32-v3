#include "diag_slots.h"
#include "kstring.h"
#include "console_attr.h"
#include "sys/kern/kdebug/selftest_internal.h"

static void check(int cond, const char *name)
{
    kdebug_import_slots.kdi_kselftest_count(cond);
    if (!cond) kdebug_import_slots.kprintf(0xC1, "[selftest] FAIL: %s\n", name);
}

#define console_get_cursor_x kdebug_import_slots.console_get_cursor_x
#define console_get_cursor_y kdebug_import_slots.console_get_cursor_y
#define console_get_size kdebug_import_slots.console_get_size
#define tvram_readchar_at kdebug_import_slots.tvram_readchar_at
#define console_set_cursor kdebug_import_slots.console_set_cursor
#define con_sink_enable kdebug_import_slots.con_sink_enable
#define shell_print kdebug_import_slots.shell_print
#define con_sink_disable kdebug_import_slots.con_sink_disable
#define appslot_gfx_owner_selftest kdebug_import_slots.appslot_gfx_owner_selftest
#define bootlog_is_active kdebug_import_slots.bootlog_is_active
#define bootlog_len kdebug_import_slots.bootlog_len
#define kdi_get_ring3_in_syscall kdebug_import_slots.kdi_get_ring3_in_syscall
#define kdi_set_ring3_in_syscall kdebug_import_slots.kdi_set_ring3_in_syscall
#define kdi_get_ring3_wm_depth kdebug_import_slots.kdi_get_ring3_wm_depth
#define kdi_set_ring3_wm_depth kdebug_import_slots.kdi_set_ring3_wm_depth
#define kdi_get_ring3_range_reject_count kdebug_import_slots.kdi_get_ring3_range_reject_count
#define ring3_wm_enter kdebug_import_slots.ring3_wm_enter
#define ring3_wm_leave kdebug_import_slots.ring3_wm_leave
#define fd_redirect_buf_write_ok kdebug_import_slots.fd_redirect_buf_write_ok
#define fd_redirect_to_buffer kdebug_import_slots.fd_redirect_to_buffer
#define fd_is_redirected kdebug_import_slots.fd_is_redirected
#define ring3_in_syscall (kdi_get_ring3_in_syscall())
#define ring3_wm_depth (kdi_get_ring3_wm_depth())
#define ring3_range_reject_count (kdi_get_ring3_range_reject_count())

#include "sys/kern/kdebug/kselftest/con_sink_render_gate.inc"
#include "sys/kern/kdebug/kselftest/kbd_inject.inc"
#include "sys/kern/kdebug/kselftest/gfx_owner.inc"
#include "sys/kern/kdebug/kselftest/bootlog.inc"
#include "sys/kern/kdebug/kselftest/fd_redirect_access_guard.inc"

void pm_selftest_run(void)
{
    kdebug_import_slots.kdi_kselftest_reset();
    test_con_sink_render_gate();
    test_kbd_inject();
    test_gfx_owner();
    test_bootlog();
    test_fd_redirect_access_guard();

    u32 pass = kdebug_import_slots.kdi_get_kselftest_pass();
    u32 fail = kdebug_import_slots.kdi_get_kselftest_fail();
    if (!fail)
        kdebug_import_slots.kprintf(0xA1, "[selftest] %d/%d passed\n", pass, pass);
    else
        kdebug_import_slots.kprintf(0xC1, "[selftest] %d FAILED (%d passed)\n", fail, pass);
}
