#ifndef PM_DIAG_SLOTS_H
#define PM_DIAG_SLOTS_H
#include "debug_probe_snapshot.h"
#include "sys/kern/kdebug/hwb_wire.h"

#include "fd_redirect.h"

void pm_selftest_run(void);

struct pm_diag_slots {
    void (*snapshot)(struct probe_list *list);
    u32 (*abort_take)(void);
    u32 (*cfg_read)(u32 bdf, u32 offset, u32 width, u32 *value);
    u32 (*cfg_write)(u32 bdf, u32 offset, u32 width, u32 value);
    u32 (*bar)(u32 bdf, u32 bar, u32 space, u32 base, u32 offset, u32 bytes, u32 *addr);
    u32 (*phys)(struct hw_req *req);
    u32 (*block)(struct hw_block_req *block);
    u32 (*phys_check)(u32 addr, u32 width, u32 bytes);
    int (*present)(u32 page);
    u32 (*flags)(u32 page);
    void (*kprintf)(u8, const char *, ...);
    void (*kdi_kselftest_reset)(void);
    void (*kdi_kselftest_count)(int);
    u32 (*kdi_get_kselftest_pass)(void);
    u32 (*kdi_get_kselftest_fail)(void);
    u32 (*kdi_get_kbd_inject_drop_count)(void);
    void (*kdi_set_kbd_inject_drop_count)(u32);
    void (*kbd_inject_discard)(void);
    int (*appslot_gfx_owner)(void);
    int (*con_sink_reader_get)(void);
    i32 (*kbd_inject)(const u8 *, u32);
    u32 (*kbd_inject_pending)(void);
    u32 (*appslot_gfx_owner_selftest)(void);
    int (*bootlog_is_active)(void);
    u32 (*bootlog_len)(void);
    int (*kdi_get_ring3_in_syscall)(void);
    void (*kdi_set_ring3_in_syscall)(int);
    int (*kdi_get_ring3_wm_depth)(void);
    void (*kdi_set_ring3_wm_depth)(int);
    u32 (*kdi_get_ring3_range_reject_count)(void);
    void (*ring3_wm_enter)(void);
    void (*ring3_wm_leave)(void);
    int (*fd_redirect_buf_write_ok)(const FdRedirect *, u32);
    int (*fd_redirect_to_buffer)(int, u8 *, u32, u32);
    int (*fd_is_redirected)(int);
    int (*console_get_cursor_x)(void);
    int (*console_get_cursor_y)(void);
    void (*console_get_size)(int *, int *);
    void (*tvram_readchar_at)(int, int, u16 *, u8 *);
    void (*console_set_cursor)(int, int);
    void (*con_sink_enable)(void);
    void (*shell_print)(const char *, u8);
    void (*con_sink_disable)(void);
};
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, snapshot) == 0 * 4, pm_slot_snapshot);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, abort_take) == 1 * 4, pm_slot_abort_take);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, cfg_read) == 2 * 4, pm_slot_cfg_read);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, cfg_write) == 3 * 4, pm_slot_cfg_write);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, bar) == 4 * 4, pm_slot_bar);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, phys) == 5 * 4, pm_slot_phys);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, block) == 6 * 4, pm_slot_block);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, phys_check) == 7 * 4, pm_slot_phys_check);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, present) == 8 * 4, pm_slot_present);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, flags) == 9 * 4, pm_slot_flags);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kprintf) == 10 * 4, pm_slot_kprintf);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_kselftest_reset) == 11 * 4, pm_slot_kdi_kselftest_reset);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_kselftest_count) == 12 * 4, pm_slot_kdi_kselftest_count);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_get_kselftest_pass) == 13 * 4, pm_slot_kdi_get_kselftest_pass);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_get_kselftest_fail) == 14 * 4, pm_slot_kdi_get_kselftest_fail);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_get_kbd_inject_drop_count) == 15 * 4, pm_slot_kdi_get_kbd_inject_drop_count);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_set_kbd_inject_drop_count) == 16 * 4, pm_slot_kdi_set_kbd_inject_drop_count);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kbd_inject_discard) == 17 * 4, pm_slot_kbd_inject_discard);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, appslot_gfx_owner) == 18 * 4, pm_slot_appslot_gfx_owner);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, con_sink_reader_get) == 19 * 4, pm_slot_con_sink_reader_get);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kbd_inject) == 20 * 4, pm_slot_kbd_inject);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kbd_inject_pending) == 21 * 4, pm_slot_kbd_inject_pending);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, appslot_gfx_owner_selftest) == 22 * 4, pm_slot_appslot_gfx_owner_selftest);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, bootlog_is_active) == 23 * 4, pm_slot_bootlog_is_active);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, bootlog_len) == 24 * 4, pm_slot_bootlog_len);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_get_ring3_in_syscall) == 25 * 4, pm_slot_kdi_get_ring3_in_syscall);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_set_ring3_in_syscall) == 26 * 4, pm_slot_kdi_set_ring3_in_syscall);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_get_ring3_wm_depth) == 27 * 4, pm_slot_kdi_get_ring3_wm_depth);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_set_ring3_wm_depth) == 28 * 4, pm_slot_kdi_set_ring3_wm_depth);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, kdi_get_ring3_range_reject_count) == 29 * 4, pm_slot_kdi_get_ring3_range_reject_count);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, ring3_wm_enter) == 30 * 4, pm_slot_ring3_wm_enter);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, ring3_wm_leave) == 31 * 4, pm_slot_ring3_wm_leave);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, fd_redirect_buf_write_ok) == 32 * 4, pm_slot_fd_redirect_buf_write_ok);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, fd_redirect_to_buffer) == 33 * 4, pm_slot_fd_redirect_to_buffer);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, fd_is_redirected) == 34 * 4, pm_slot_fd_is_redirected);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, console_get_cursor_x) == 35 * 4, pm_slot_console_get_cursor_x);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, console_get_cursor_y) == 36 * 4, pm_slot_console_get_cursor_y);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, console_get_size) == 37 * 4, pm_slot_console_get_size);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, tvram_readchar_at) == 38 * 4, pm_slot_tvram_readchar_at);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, console_set_cursor) == 39 * 4, pm_slot_console_set_cursor);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, con_sink_enable) == 40 * 4, pm_slot_con_sink_enable);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, shell_print) == 41 * 4, pm_slot_shell_print);
STATIC_ASSERT(__builtin_offsetof(struct pm_diag_slots, con_sink_disable) == 42 * 4, pm_slot_con_sink_disable);
STATIC_ASSERT(sizeof(struct pm_diag_slots) == 172, pm_slot_size);
extern struct pm_diag_slots kdebug_import_slots;
#endif
