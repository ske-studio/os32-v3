#include "arch_input_interrupt.h"
#include "io.h"
#include "sys/input/input_context.h"

/* Cooperative syscall boundary, after releasing kernel resources. */
int arch_input_child_interrupted(u32 owner, u32 gen)
{
    unsigned flags = irq_save();
    KbdPolicySnapshot now;
    u32 reason;
    int pending = input_interrupt_pending_for(owner, gen, 0) &&
                  !input_context_snapshot(&now) && !input_interrupt_take(&now, &reason);
    irq_restore(flags);
    return pending;
}
