#ifndef PM_KDEBUG_IMPORTS_H
#define PM_KDEBUG_IMPORTS_H
#include "diag_slots.h"
#include "hwb_resource.h"
#include "sys/kern/exec/exec_hwb.h"
#include "lan_boot.h"
#include "sys/kern/mm/paging.h"
#include "appslot.h"
#include "exec.h"
#include "kprintf.h"
#include "kselftest.h"
#include "kbd_inject.h"
#include "con_sink.h"
#include "console.h"
#include "text_screen.h"
#include "bootlog.h"
#include "sys.h"
#include "sys/hal/time/cpu_calibrate.h"

extern volatile int ring3_in_syscall;
static u32 kdi_get_kbd_inject_drop_count(void) { return kbd_inject_drop_count; }
static void kdi_set_kbd_inject_drop_count(u32 value) { kbd_inject_drop_count = value; }
static int kdi_get_ring3_in_syscall(void) { return ring3_in_syscall; }
static void kdi_set_ring3_in_syscall(int value) { ring3_in_syscall = value; }
static int kdi_get_ring3_wm_depth(void) { return ring3_wm_depth; }
static void kdi_set_ring3_wm_depth(int value) { ring3_wm_depth = value; }
static u32 kdi_get_ring3_range_reject_count(void) { return ring3_range_reject_count; }

#define KDEBUG_IMPORT_COUNT 44U
#define KDEBUG_ABI_GEN 2U

static const struct pm_diag_slots kdebug_kexports[] = {{
    .abort_take = exec_hwb_abort_take,
    .cfg_read = pm_hwb_cfg_read,
    .cfg_write = pm_hwb_cfg_write,
    .bar = pm_hwb_bar,
    .phys = pm_hwb_phys,
    .block = pm_hwb_block,
    .phys_check = pm_hwb_phys_check,
    .present = paging_is_present,
    .flags = paging_pte_flags,
    .kprintf = kprintf,
    .kdi_kselftest_reset = kdi_kselftest_reset,
    .kdi_kselftest_count = kdi_kselftest_count,
    .kdi_get_kselftest_pass = kdi_get_kselftest_pass,
    .kdi_get_kselftest_fail = kdi_get_kselftest_fail,
    .kdi_get_kbd_inject_drop_count = kdi_get_kbd_inject_drop_count,
    .kdi_set_kbd_inject_drop_count = kdi_set_kbd_inject_drop_count,
    .kbd_inject_discard = kbd_inject_discard,
    .appslot_gfx_owner = appslot_gfx_owner,
    .con_sink_reader_get = con_sink_reader_get,
    .kbd_inject = kbd_inject,
    .kbd_inject_pending = kbd_inject_pending,
    .appslot_gfx_owner_selftest = appslot_gfx_owner_selftest,
    .bootlog_is_active = bootlog_is_active,
    .bootlog_len = bootlog_len,
    .kdi_get_ring3_in_syscall = kdi_get_ring3_in_syscall,
    .kdi_set_ring3_in_syscall = kdi_set_ring3_in_syscall,
    .kdi_get_ring3_wm_depth = kdi_get_ring3_wm_depth,
    .kdi_set_ring3_wm_depth = kdi_set_ring3_wm_depth,
    .kdi_get_ring3_range_reject_count = kdi_get_ring3_range_reject_count,
    .ring3_wm_enter = ring3_wm_enter,
    .ring3_wm_leave = ring3_wm_leave,
    .fd_redirect_buf_write_ok = fd_redirect_buf_write_ok,
    .fd_redirect_to_buffer = fd_redirect_to_buffer,
    .fd_is_redirected = fd_is_redirected,
    .console_get_cursor_x = console_get_cursor_x,
    .console_get_cursor_y = console_get_cursor_y,
    .console_get_size = console_get_size,
    .tvram_readchar_at = tvram_readchar_at,
    .console_set_cursor = console_set_cursor,
    .con_sink_enable = con_sink_enable,
    .shell_print = shell_print,
    .con_sink_disable = con_sink_disable,
    .sys_time_now = sys_time_now,
    .cpu_delay_us = cpu_delay_us,
}};
static const struct module_symbol_contract kdebug_import_contracts[] = {
    {0xf6e013c7U, 1, 1}, /* exec_hwb_abort_take */
    {0x0c09c712U, 1, 1}, /* pm_hwb_cfg_read */
    {0xcfac2415U, 1, 1}, /* pm_hwb_cfg_write */
    {0x3b62f8caU, 1, 1}, /* pm_hwb_bar */
    {0xe3613055U, 1, 1}, /* pm_hwb_phys */
    {0xc289f872U, 1, 1}, /* pm_hwb_block */
    {0x2f5a81ceU, 1, 1}, /* pm_hwb_phys_check */
    {0x57c7e202U, 1, 1}, /* paging_is_present */
    {0xb38c36d5U, 1, 1}, /* paging_pte_flags */
    {0x70485fd1U, 1, 1}, /* kprintf */
    {0x05e680b1U, 1, 1}, /* kdi_kselftest_reset */
    {0x23f6ff9dU, 1, 1}, /* kdi_kselftest_count */
    {0x6deca3daU, 1, 1}, /* kdi_get_kselftest_pass */
    {0x294801c3U, 1, 1}, /* kdi_get_kselftest_fail */
    {0xad12c57eU, 1, 1}, /* kdi_get_kbd_inject_drop_count */
    {0x2707aa52U, 1, 1}, /* kdi_set_kbd_inject_drop_count */
    {0xedf3c2c1U, 1, 1}, /* kbd_inject_discard */
    {0x669680dcU, 1, 1}, /* appslot_gfx_owner */
    {0x3249b368U, 1, 1}, /* con_sink_reader_get */
    {0x77a68158U, 1, 1}, /* kbd_inject */
    {0x02d6067cU, 1, 1}, /* kbd_inject_pending */
    {0x44c2a0b7U, 1, 1}, /* appslot_gfx_owner_selftest */
    {0x262415edU, 1, 1}, /* bootlog_is_active */
    {0x333b0e71U, 1, 1}, /* bootlog_len */
    {0x8ec37876U, 1, 1}, /* kdi_get_ring3_in_syscall */
    {0x9e81e332U, 1, 1}, /* kdi_set_ring3_in_syscall */
    {0xda20418dU, 1, 1}, /* kdi_get_ring3_wm_depth */
    {0x913fb569U, 1, 1}, /* kdi_set_ring3_wm_depth */
    {0x669560eeU, 1, 1}, /* kdi_get_ring3_range_reject_count */
    {0x12faa6fcU, 1, 1}, /* ring3_wm_enter */
    {0x1a590761U, 1, 1}, /* ring3_wm_leave */
    {0xcbfb2289U, 1, 1}, /* fd_redirect_buf_write_ok */
    {0xdd20c32fU, 1, 1}, /* fd_redirect_to_buffer */
    {0x6fda2a20U, 1, 1}, /* fd_is_redirected */
    {0x6535ddefU, 1, 1}, /* console_get_cursor_x */
    {0x6435dc5cU, 1, 1}, /* console_get_cursor_y */
    {0x69c564abU, 1, 1}, /* console_get_size */
    {0xa96cc152U, 1, 1}, /* tvram_readchar_at */
    {0xeb796cbcU, 1, 1}, /* console_set_cursor */
    {0x35586727U, 1, 1}, /* con_sink_enable */
    {0xaf06b43dU, 1, 1}, /* shell_print */
    {0x458c7054U, 1, 1}, /* con_sink_disable */
    {0x3de73f21U, 1, 1}, /* sys_time_now */
    {0xf63ff746U, 1, 1}, /* cpu_delay_us */
};
static const struct module_symbol_contract kdebug_export_contracts[MODULE_OPS_SLOTS] = {
    [__builtin_offsetof(struct kdebug_ops, selftest_run) / sizeof(u32) - 1] = {0xbcb84611U, 1, 1},
    [__builtin_offsetof(struct kdebug_ops, dbg_call) / sizeof(u32) - 1] = {0x2283f8adU, 1, 1}
};
#endif
