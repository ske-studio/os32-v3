#include "bulk_tx.h"

enum { RTO = 200000, NIC_TIMEOUT = 1000000, SAVE_TIMEOUT = 5000000 };

static bool expired(u32 now, u32 deadline)
{
    return (i32)(now - deadline) >= 0;
}

bool bulk_tx_opened(struct bulk_tx *tx, const struct bulk_opened *msg, u32 now)
{
    if (tx->state != BULK_OPEN_WAIT) return false;
    tx->state = BULK_FAILED;
    if (le32_rd(msg->status)) return true;
    u32 size = le32_rd(msg->size);
    if (size > U32_MAX - tx->offset) return false;
    tx->size = size;
    if (msg->mode == BULK_FINAL_INLINE) {
        if (size > BULK_DATA_SIZE || le16_rd(msg->data_len) != size) return false;
        tx->state = BULK_DONE;
        return true;
    }
    u16 count = le16_rd(msg->rx_slots);
    if (msg->mode || le16_rd(msg->data_len) || !msg->nmax || msg->nmax > 32 ||
        !count || count > 32 || count > tx->capacity || !le32_rd(msg->id)) return false;
    tx->count = count;
    tx->nmax = msg->nmax;
    tx->id = le32_rd(msg->id);
    tx->total = size / BULK_DATA_SIZE + (size % BULK_DATA_SIZE != 0);
    tx->grant = tx->total < count ? tx->total : count;
    tx->due_us = now;
    tx->state = size ? BULK_ACTIVE : BULK_CLOSE_WAIT;
    return true;
}

static struct bulk_tx_slot *slot(struct bulk_tx *tx, u32 frame)
{
    return &tx->slots[frame % tx->count];
}

static void save_wait(struct bulk_tx *tx, u32 now, bool written_progress)
{
    bool waiting = (tx->recv_bits & ~tx->done_bits) ||
                   (tx->base == tx->grant && tx->base < tx->total);
    if (waiting && !tx->waiting_save) tx->due_us = now + RTO;
    if (waiting && (!tx->waiting_save || written_progress)) tx->save_due = now + SAVE_TIMEOUT;
    tx->waiting_save = waiting;
}

bool bulk_tx_ack(struct bulk_tx *tx, u32 id, const struct bulk_ack *msg, u32 now)
{
    if (tx->state != BULK_ACTIVE || id != tx->id) return false;
    u32 base = le32_rd(msg->base), grant = le32_rd(msg->grant);
    u32 received = le32_rd(msg->received), written = le32_rd(msg->written);
    if (base > tx->next || base > grant || grant > tx->total ||
        grant - base > tx->count || (written & ~received)) return false;
    u32 sent = tx->next - base;
    if (sent < 32 && (received >> sent)) return false;
    if ((i32)le32_rd(msg->status) < 0) {
        tx->state = BULK_FAILED;
        return true;
    }

    u32 recv = tx->recv_bits, done = tx->done_bits;
    for (u32 f = tx->base; f < tx->next; f++) {
        u32 bit = bulk_frame_bit(f - tx->base);
        if (f < base) {
            recv |= bit;
            done |= bit;
        } else if (f - base < 32) {
            u32 old_bit = bulk_frame_bit(f - base);
            if (received & old_bit) recv |= bit;
            if (written & old_bit) done |= bit;
        }
    }
    bool progress = done != tx->done_bits;
    if (progress || recv != tx->recv_bits) {
        tx->retries = 0;
        for (u32 f = tx->base; f < tx->next; f++) slot(tx, f)->retries = 0;
    }
    while (done & 1) {
        tx->base++;
        recv >>= 1;
        done >>= 1;
    }
    tx->recv_bits = recv;
    tx->done_bits = done;
    if (grant > tx->grant) tx->grant = grant;
    save_wait(tx, now, progress);
    if (tx->base == tx->total) {
        tx->state = BULK_CLOSE_WAIT;
        tx->due_us = now;
    }
    return true;
}

static bool emit(struct bulk_tx *tx, u8 op, const void *body, u16 len, u32 now)
{
    if (tx->send(tx->ctx, op, tx->id, body, len)) {
        tx->busy = false;
        return true;
    }
    if (!tx->busy) tx->busy_due = now + NIC_TIMEOUT;
    tx->busy = true;
    return false;
}

static bool prepare(struct bulk_tx *tx, u32 f, struct bulk_data *data)
{
    u32 relative = f * BULK_DATA_SIZE;
    u32 remaining = tx->size - relative;
    u16 len = remaining < BULK_DATA_SIZE ? remaining : BULK_DATA_SIZE;
    u8 k = f % tx->nmax;
    u32 group = tx->total - (f - k);
    le32_wr(data->burst, f / tx->nmax);
    le32_wr(data->offset, tx->offset + relative);
    le16_wr(data->len, len);
    data->k = k;
    data->n = group < tx->nmax ? group : tx->nmax;
    for (unsigned i = len; i < BULK_DATA_SIZE; i++) data->bytes[i] = 0;
    return tx->read(tx->ctx, tx->offset + relative, data->bytes, len);
}

bool bulk_tx_step(struct bulk_tx *tx, u32 now)
{
    if (tx->state != BULK_ACTIVE && tx->state != BULK_CLOSE_WAIT) return false;
    if ((tx->busy && expired(now, tx->busy_due)) ||
        (tx->waiting_save && expired(now, tx->save_due))) {
        tx->state = BULK_FAILED;
        return false;
    }
    if (tx->state == BULK_CLOSE_WAIT) {
        struct bulk_close close = {0};
        if (!expired(now, tx->due_us) ||
            !emit(tx, LINK_OP_CLOSE, &close, sizeof(close), now)) return false;
        tx->close_sent = true;
        tx->due_us = now + RTO;
        return true;
    }
    if (tx->waiting_save && expired(now, tx->due_us)) {
        struct bulk_probe probe;
        le32_wr(probe.base, tx->base);
        if (!emit(tx, LINK_OP_PROBE, &probe, sizeof(probe), now)) return false;
        tx->due_us = now + RTO;
        return true;
    }
    u32 f;
    for (f = tx->base; f < tx->next; f++) {
        if (!(tx->recv_bits & bulk_frame_bit(f - tx->base)) &&
            expired(now, slot(tx, f)->due_us)) break;
    }
    bool fresh = f == tx->next;
    if (fresh && f >= tx->grant) {
        tx->busy = false;
        return false;
    }
    struct bulk_tx_slot *s = slot(tx, f);
    if (!fresh && s->retries == 5) {
        tx->state = BULK_FAILED;
        return false;
    }
    if (fresh && !tx->prepared) {
        if (!prepare(tx, f, &s->data)) {
            tx->state = BULK_FAILED;
            return false;
        }
        tx->prepared = true;
    }
    if (!emit(tx, LINK_OP_BULK_DATA, &s->data, sizeof(s->data), now)) return false;
    s->due_us = now + RTO;
    if (fresh) {
        tx->next++;
        tx->prepared = false;
        s->retries = 0;
    } else {
        s->retries++;
        if (s->retries > tx->retries) tx->retries = s->retries;
    }
    return true;
}

bool bulk_tx_closed(struct bulk_tx *tx, u32 id, const struct bulk_closed *msg)
{
    if (tx->state != BULK_CLOSE_WAIT || !tx->close_sent || id != tx->id) return false;
    tx->state = !le32_rd(msg->status) && le32_rd(msg->written_bytes) == tx->size ?
                BULK_DONE : BULK_FAILED;
    return true;
}
