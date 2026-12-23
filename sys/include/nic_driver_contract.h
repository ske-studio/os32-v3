#ifndef NIC_DRIVER_CONTRACT_H
#define NIC_DRIVER_CONTRACT_H
#include "types.h"

struct NetAdapter;
struct dma_buf;
struct nic_slot;

/* NONE releases IRQ, BH and DMA before returning. QUARANTINED retains
 * references. UP means the driver is usable, independent of link state. */
enum NicUp { NIC_UP = 0, NIC_NONE = 1, NIC_QUARANTINED = 2 };
struct NicDriver {
    const char *name;
    u32 priority;
    int (*attach)(struct nic_slot *host, const void *where);
    void (*tick)(void);
    int (*rx_state)(void);
    const struct NetAdapter *adapter;
    const void *dev;
};

int nic_host_irq_register(struct nic_slot *s, unsigned irq, int (*fn)(unsigned int irq, void *arg), unsigned flags);
int nic_host_irq_unregister(struct nic_slot *s);
int nic_host_in_irq(void);
#endif
