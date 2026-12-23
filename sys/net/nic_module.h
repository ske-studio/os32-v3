#ifndef NIC_MODULE_H
#define NIC_MODULE_H
#include "nic_driver_contract.h"
#include "nic.h"
#include "sys/kern/module/module_runtime.h"

struct nic_slot {
    struct module_handle handle;
    struct NicDriver drv;
    int (*irq_fn)(unsigned int, void *);
    unsigned irq_line;
    void (*tick_fn)(void);
};

int nic_module_load(struct nic_slot *s, const struct module_request *q, const void *where);
int nic_slot_publish(struct nic_slot *s, enum NetRxState (*rx_state)(void));
void nic_slot_tick(struct nic_slot *s);
int nic_slot_callable(struct nic_slot *s);
#endif
