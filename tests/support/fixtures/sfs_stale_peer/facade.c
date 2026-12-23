#include "sys/dev/net/e82557/e82557_module.c"
#include "sys/net/nic_irq.c"
struct module_record *module_record_get(struct module_handle handle) {
    static struct module_record running = {.state = MODULE_RUNNING};
    return &running;
}
