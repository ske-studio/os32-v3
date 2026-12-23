#include "nic_module.h"
#include "io.h"

/* One foreground loader. The PCI match is borrowed only through attach. */
static struct nic_slot *loading;
static const void *loading_where;

static int tick_ref(struct nic_slot *s, struct module_record *r)
{
    unsigned flags = irq_save();
    int acquired = module_ref_acquire(s->handle, r->owner, MODULE_REF_TICK,
                                      (u32)(uptr)s->drv.tick);
    if (acquired) s->tick_fn = s->drv.tick;
    irq_restore(flags);
    return acquired;
}

static void tick_drop(struct nic_slot *s)
{
    unsigned flags = irq_save();
    if (s->tick_fn) {
        s->tick_fn = 0;
        module_ref_release(s->handle, MODULE_REF_TICK);
    }
    irq_restore(flags);
}

static int nic_start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)exports;
    struct nic_slot *s = loading;
    int (*init)(struct NicDriver *) = (int (*)(struct NicDriver *))(uptr)entry;
    if (init(&s->drv)) return MODULE_INIT_FAILED;
    if (s->drv.tick && !tick_ref(s, r)) return MODULE_INIT_FAILED;
    int up = s->drv.attach(s, loading_where);
    if (up == NIC_NONE) tick_drop(s);
    return up == NIC_UP ? 0 : MODULE_INIT_FAILED;
}

int nic_module_load(struct nic_slot *s, const struct module_request *q, const void *where)
{
    struct module_request request = *q;
    request.lifecycle = (struct module_lifecycle){.start = nic_start};
    int rc = module_load(&request, &s->handle);
    if (rc) return rc;
    loading = s;
    loading_where = where;
    rc = module_start(s->handle);
    loading = 0;
    loading_where = 0;
    if (!rc && !module_exports(s->handle)) return MODULE_INIT_FAILED;
    return rc;
}

int nic_slot_publish(struct nic_slot *s, enum NetRxState (*rx_state)(void))
{
    return net_adapter_register_named(s->drv.name, s->drv.priority, s->drv.adapter, rx_state);
}

void nic_slot_tick(struct nic_slot *s)
{
    if (s->tick_fn) s->tick_fn();
}

int nic_slot_callable(struct nic_slot *s)
{
    struct module_record *r = module_record_get(s->handle);
    return r && r->state == MODULE_RUNNING;
}
