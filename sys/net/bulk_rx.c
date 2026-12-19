#include "bulk_rx.h"
#include "kstring.h"

static unsigned frame_length(const struct bulk_rx *rx, u32 frame)
{
    u32 left = rx->size - frame * BULK_DATA_SIZE;
    return left < BULK_DATA_SIZE ? left : BULK_DATA_SIZE;
}

static u32 window_end(const struct bulk_rx *rx)
{
    u32 end = rx->base + rx->capacity;
    return end < rx->total ? end : rx->total;
}

/* Keep the first deadline. An unaccepted ACK remains due on the next step. */
static void schedule_ack(struct bulk_rx *rx, u32 now, bool immediate)
{
    if (immediate)
        rx->due_us = now;
    else if (!rx->pending)
        rx->due_us = now + 1000;
    rx->pending = true;
}

static void send_due(struct bulk_rx *rx, u32 now)
{
    if (!rx->pending || (i32)(now - rx->due_us) < 0) return;
    struct bulk_ack ack;
    le32_wr(ack.base, rx->base);
    le32_wr(ack.received, rx->recv_bits);
    le32_wr(ack.written, rx->done_bits);
    le32_wr(ack.grant, rx->grant);
    le32_wr(ack.status, rx->status);
    le32_wr(ack.failed_offset, rx->failed_offset);
    if (rx->io.ack(rx->io.ctx, rx->id, &ack)) {
        rx->advertised_grant = rx->grant;
        rx->pending = false;
        rx->saved = 0;
    }
}

int bulk_rx_opened(struct bulk_rx *rx, const struct bulk_rx_io *io, u32 start, const u8 *body, unsigned len)
{
    if (len < sizeof(struct bulk_opened)) return -1;
    struct bulk_opened opened;
    kmemcpy(&opened, body, sizeof(opened));
    unsigned inline_len = le16_rd(opened.data_len);
    if (len - sizeof(opened) != inline_len) return -1;
    int status = (i32)le32_rd(opened.status);
    if (status < 0) {
        if (inline_len) return -1;
        *rx = (struct bulk_rx){ .state = BULK_RX_FAILED, .status = status };
        return status;
    }

    u32 size = le32_rd(opened.size);
    unsigned capacity = le16_rd(opened.rx_slots);
    if (size > U32_MAX - start || !opened.nmax || opened.nmax > BULK_WINDOW_BITS ||
        !capacity || capacity > BULK_WINDOW_BITS || capacity > io->capacity ||
        opened.mode > BULK_FINAL_INLINE) return -1;
    bool inlined = opened.mode == BULK_FINAL_INLINE;
    if (inlined ? (size != inline_len || size > BULK_DATA_SIZE) :
                  (inline_len || !le32_rd(opened.id))) return -1;

    *rx = (struct bulk_rx){
        .io = *io, .id = le32_rd(opened.id), .start = start, .size = size,
        .total = size / BULK_DATA_SIZE + (size % BULK_DATA_SIZE != 0),
        .nmax = opened.nmax, .capacity = capacity, .state = BULK_RX_ACTIVE
    };
    rx->advertised_grant = rx->grant = window_end(rx);
    if (inlined || !size) {
        if (inlined) rx->id = 0;
        if (inline_len)
            rx->status = io->save(io->ctx, start, body + sizeof(opened), inline_len);
        if (rx->status < 0) {
            rx->failed_offset = start;
            rx->state = BULK_RX_FAILED;
            return rx->status;
        }
        rx->base = rx->next_write = rx->total;
        rx->state = BULK_RX_DONE;
    }
    return 0;
}

bool bulk_rx_probe(struct bulk_rx *rx, u32 id, u32 now)
{
    if (!id || id != rx->id) return false;
    schedule_ack(rx, now, true);
    send_due(rx, now);
    return true;
}

bool bulk_rx_data(struct bulk_rx *rx, u32 id, const u8 *body, unsigned len, u32 now)
{
    if (!id || id != rx->id || len != sizeof(struct bulk_data)) return false;
    u32 offset = le32_rd(body + 4);
    if (offset < rx->start) return false;
    u32 relative = offset - rx->start;
    u32 frame = relative / BULK_DATA_SIZE;
    if (relative % BULK_DATA_SIZE || frame >= rx->advertised_grant) return false;
    unsigned k = frame % rx->nmax;
    u32 remaining = rx->total - (frame - k);
    unsigned n = remaining < rx->nmax ? remaining : rx->nmax;
    unsigned bytes = frame_length(rx, frame);
    if (le32_rd(body) != frame / rx->nmax || body[10] != k || body[11] != n ||
        le16_rd(body + 8) != bytes) return false;

    if (frame < rx->base || rx->state != BULK_RX_ACTIVE)
        return bulk_rx_probe(rx, id, now);
    u32 bit = bulk_frame_bit(frame - rx->base);
    if (rx->recv_bits & bit) return bulk_rx_probe(rx, id, now);
    kmemcpy(rx->io.slots[frame % rx->capacity].bytes, body + 12, bytes);
    rx->recv_bits |= bit;
    /* A gap below the new arrival, including gaps beyond a ready prefix. */
    bool gap = (rx->recv_bits & (bit - 1)) != bit - 1;
    schedule_ack(rx, now, gap || frame + 1 == rx->advertised_grant);
    send_due(rx, now);
    return true;
}

void bulk_rx_step(struct bulk_rx *rx, u32 now)
{
    if (rx->state == BULK_RX_ACTIVE && (rx->recv_bits & 1)) {
        u32 frame = rx->next_write;
        u32 offset = rx->start + frame * BULK_DATA_SIZE;
        rx->status = rx->io.save(rx->io.ctx, offset, rx->io.slots[frame % rx->capacity].bytes,
                                 frame_length(rx, frame));
        if (rx->status < 0) {
            rx->state = BULK_RX_FAILED;
            rx->failed_offset = offset;
            schedule_ack(rx, now, true);
        } else {
            /* The only written bit is the old base. Advancing consumes it. */
            rx->next_write++;
            rx->base = rx->next_write;
            rx->recv_bits >>= 1;
            rx->grant = window_end(rx);
            if (rx->base == rx->total) rx->state = BULK_RX_DONE;
            rx->saved++;
            schedule_ack(rx, now, rx->saved >= 2 || rx->state == BULK_RX_DONE);
        }
    }
    send_due(rx, now);
}
