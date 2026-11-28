#ifndef KDEBUG_PROBE_WIRE_H
#define KDEBUG_PROBE_WIRE_H
#include "probe_contract.h"
#ifdef __KERNEL_BUILD__
/* Internal descriptor, also copied into each snapshot item. */
struct probe_item { u32 kind, width, address, data_address, index; };
int probe_item_valid(const struct probe_item *item);
i32 probe_index_read(const struct probe_item *item, u32 *value, i32 *restore_rc);
i32 probe_call(void *buf, u32 size);
#endif
#endif
