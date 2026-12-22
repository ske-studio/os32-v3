#ifndef OS32_NET_BULK_TX_H
#define OS32_NET_BULK_TX_H

#include "bulk_wire.h"
#include <stdbool.h>

enum bulk_tx_state { BULK_OPEN_WAIT, BULK_ACTIVE, BULK_CLOSE_WAIT, BULK_DONE, BULK_FAILED };
struct bulk_tx_slot {
    u32 due_us;
    u8 retries;
};

typedef bool (*bulk_send_fn)(void *ctx, u8 op, u32 id, const void *body, u16 len);
typedef bool (*bulk_read_fn)(void *ctx, u32 offset, u8 *dst, u16 len);

/* Caller keeps the source stable and zero-initializes the transfer (OPEN_WAIT).
 * Input bodies have already passed link session, request ID and length checks. */
struct bulk_tx {
    struct bulk_tx_slot slots[BULK_WINDOW_BITS];
    struct bulk_data frame;
    u32 held; /* Frame number valid while prepared. */
    bulk_send_fn send;
    bulk_read_fn read;
    void *ctx;
    u32 offset, size, id, total, base, next, grant, recv_bits, done_bits;
    u32 due_us, save_due, busy_due;
    /* Failed ACK result. Abort CLOSED also reports the peer's partial byte count. */
    i32 status;
    u32 failed_offset, written_bytes;
    u8 capacity, count, nmax, state;
    bool aborting;
    bool prepared, waiting_save, busy, close_sent;
};

bool bulk_tx_opened(struct bulk_tx *tx, const struct bulk_opened *msg, u32 now);
bool bulk_tx_ack(struct bulk_tx *tx, u32 id, const struct bulk_ack *msg, u32 now);
bool bulk_tx_closed(struct bulk_tx *tx, u32 id, const struct bulk_closed *msg);
bool bulk_tx_step(struct bulk_tx *tx, u32 now);
#endif
