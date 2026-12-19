#ifndef OS32_NET_BULK_RX_H
#define OS32_NET_BULK_RX_H

#include "bulk_wire.h"
#include <stdbool.h>

enum bulk_rx_state { BULK_RX_ACTIVE, BULK_RX_DONE, BULK_RX_FAILED };
struct bulk_rx_slot { u8 bytes[BULK_DATA_SIZE]; };

struct bulk_rx_io {
    struct bulk_rx_slot *slots;
    unsigned capacity;
    void *ctx;
    int (*save)(void *ctx, u32 offset, const u8 *bytes, unsigned len);
    bool (*ack)(void *ctx, u32 id, const struct bulk_ack *ack);
};

struct bulk_rx {
    struct bulk_rx_io io;
    u32 total, base, next_write, grant, recv_bits, done_bits, due_us;
    u32 id, start, size, failed_offset, advertised_grant;
    int status;
    unsigned nmax, capacity, saved;
    enum bulk_rx_state state;
    bool pending;
};

/* Caller matches OPENED to its request and owns the slots until retirement.
 * DATA and PROBE receive the link transfer ID after session/epoch validation. */
int bulk_rx_opened(struct bulk_rx *rx, const struct bulk_rx_io *io, u32 start, const u8 *body, unsigned len);
bool bulk_rx_data(struct bulk_rx *rx, u32 id, const u8 *body, unsigned len, u32 now);
bool bulk_rx_probe(struct bulk_rx *rx, u32 id, u32 now);
void bulk_rx_step(struct bulk_rx *rx, u32 now);

#endif
