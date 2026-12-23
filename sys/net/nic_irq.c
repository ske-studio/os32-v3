#include "nic_module.h"
#include "sys/kern/irq/irq.h"
#include "io.h"

int nic_host_in_irq(void)
{
    return kctx_irq_depth != 0;
}

static int nic_irq(unsigned irq, void *arg)
{
    struct nic_slot *s = arg;
    return s->irq_fn(irq, arg);
}

int nic_host_irq_register(struct nic_slot *s, unsigned irq, irq_handler_fn fn, unsigned flags)
{
    struct module_record *r = module_record_get(s->handle);
    if (!fn || s->irq_fn || !r) return IRQ_ERR_INVAL;
    unsigned int saved = irq_save();
    int rc = IRQ_ERR_BUSY;
    if (module_ref_acquire(s->handle, r->owner, MODULE_REF_IRQ, (u32)(uptr)fn)) {
        rc = irq_register(irq, nic_irq, s, flags);
        if (rc) module_ref_release(s->handle, MODULE_REF_IRQ);
        else { s->irq_fn = fn; s->irq_line = irq; }
    }
    irq_restore(saved);
    return rc;
}

int nic_host_irq_unregister(struct nic_slot *s)
{
    if (!s->irq_fn) return IRQ_ERR_INVAL;
    unsigned int saved = irq_save();
    int rc = irq_unregister(s->irq_line, nic_irq, s);
    if (!rc) {
        s->irq_fn = 0;
        module_ref_release(s->handle, MODULE_REF_IRQ);
    }
    irq_restore(saved);
    return rc;
}
