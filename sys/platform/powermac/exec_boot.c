#include "exec_boot.h"
#include "fd_redirect.h"
#include "pipe_buffer.h"
#include "exec.h"
#include "sys/kern/mm/shlib.h"
#include "sys/kern/exec/appslot.h"
#include "sys/kern/exec/exec_font_guard.h"
#include "sys/kern/sqlite_engine.h"
#include "ppc_trap.h"

#include "arch_io.h"
#include "kprintf.h"
#include "pm_console.h"
#include "platform_trap_sink.h"

void exec_fault_recover(void);
extern volatile int ring3_in_syscall;

void font_guard_fault(u32 vector, u32 pc, u32 addr)
{
    (void)ppc_irq_save();
    pm_console_halt();
    kprintf(0x07, "Font fault - system halted\r\n");
    kprintf(0x07, "[font] fault vector=0x%x PC=0x%x addr=0x%x\r\n", vector, pc, addr);
    pm_console_fault("Font fault", vector, pc, addr, " System halted.", 1);
    arch_cpu_stop();
}

#if OS32_HOOK_KAPI_DB
void sqlite_engine_fault(u32 vector, u32 pc, u32 addr)
{
    (void)ppc_irq_save();
    pm_console_halt();
    kprintf(0x07, "SQLite fault vector=0x%x PC=0x%x addr=0x%x\r\n", vector, pc, addr);
    pm_console_fault("SQLite fault", vector, pc, addr, " System halted.", 1);
    arch_cpu_stop();
}
#endif

static void kernel_fault(struct ppc_frame *f, u32 reason)
{
    u32 addr = ppc_fault_address(f);
    if (exec_font_guard_active()) font_guard_fault(f->vector, f->srr0, addr);
#if OS32_HOOK_KAPI_DB
    if (sqlite_engine_active) sqlite_engine_fault(f->vector, f->srr0, addr);
#endif
    AppSlot *a = appslot_get(appslot_cur());
    if (exec_nest_level <= 0 || !a || a->state != APP_STATE_RUNNING) return;  /* 停止は呼び手 */
    if (!ring3_in_syscall) pm_trap_report(f, reason, " >> Returning to shell...", 0);
    __builtin_memcpy(a->jmpbuf->opaque + PPC_JMP_BUSY_OFFSET, &f->busy, sizeof(f->busy));
    ppc_trap_onfault_clear();
    if (ring3_in_syscall) ppc_user_fault_kill(f);
    exec_fault_recover();
}

void pm_exec_boot(void)
{
    fd_redirect_init();
    pipe_buffer_init();
    exec_init();
    shlib_init();
    ppc_trap_set_resident_fault(kernel_fault);
}
