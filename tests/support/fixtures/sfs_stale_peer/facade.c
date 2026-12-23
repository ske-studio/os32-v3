#include "sys/dev/net/e82557/lan_module.c"
struct module_record *module_record_get(struct module_handle handle) {
    static struct module_record running = {.state = MODULE_RUNNING};
    return &running;
}

#ifdef E82557_LIFETIME_TEST
static void model_tick(void) {}
void model_attach_tick(void)
{
    tick_target = model_tick;
    module_ref_acquire(lan_handle, module_record_get(lan_handle)->owner,
                       MODULE_REF_TICK, (u32)tick_target);
}
int model_detach(void)
{
    quiet_done = 1;
    return lan_detach(module_record_get(lan_handle));
}
#endif
