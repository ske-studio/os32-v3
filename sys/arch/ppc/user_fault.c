/* Match the exception context established by x86 EXC_ENTER. */
#include "ppc_trap.h"
#include "ppc_oea.h"
#include "kprintf.h"
#include "sys/kern/exec/exec.h"
#include "sys/kern/mm/pgalloc.h"

void ppc_user_fault_kill(const struct ppc_frame *f)
{
    kctx_exc_depth++;
    kprintf(KLOG_ATTR, "[ring3] exception (%s) vec=0x%x PC=0x%x addr=0x%x%s -> kill app\n",
            f->srr1 & PPC_MSR_PR ? "PR=1" : "syscall", f->vector, f->srr0,
            ppc_fault_address(f), ring3_wm_depth > 0 ? " (in WM)" : "");
    ring3_fault_kill();
    kctx_exc_depth--;
}
