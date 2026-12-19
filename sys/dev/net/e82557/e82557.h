#ifndef E82557_H
#define E82557_H
#include "pci_bind_contract.h"
#include "lan_contract.h"
struct io_slice;
int e82557_fg_service(struct io_slice *slice);
int e82557_recv_ready(void *buf, u32 cap, u32 *len);
extern const struct pci_driver e82557_driver;
#endif
