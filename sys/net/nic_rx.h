/* NET_HOSTSVC_DESIGN addendum: shared declarations, implementation in later stages. */
#ifndef OS32_NET_NIC_RX_H
#define OS32_NET_NIC_RX_H
#include "nic.h"

/* Timestamp for active RX polling. */
void net_rx_note(void);

/* Only link_dispatch_fg under progress_fg's ticking guard may borrow.
 * No poll on empty. RX, reset and unbind cannot reuse the head until done. */
const u8 *net_rx_link_head(u32 *len);
void net_rx_link_done(void);

/* Only link HELLO accepts broadcast.
 * Full link stops the scan before reading the NIC. */
void net_rx_demux(const struct NetNicOps *ops, const u8 local[6], const u8 peer[6]);

#endif
