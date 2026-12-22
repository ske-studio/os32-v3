/* One foreground transfer. The request slot owns expiry and RELEASE. */
#include "bulk_rx.h"
#include "bulk_tx.h"

#define LINK_BULK_SLOTS 32u
#define LINK_BULK_NMAX 32u
#define LINK_BULK_RTO_US 200000u

static i32 link_slot_pick(void);
static void link_slot_commit(int hh, int owner, u8 state, u16 len);
static struct link_handle *link_slot(i32 h, int owner);
static i32 link_host_terminal(struct link_handle *e);

enum { XB_IDLE, XB_OPEN, XB_RUN, XB_CLOSE, XB_END };
static union {
    struct bulk_rx_slot rx[LINK_BULK_SLOTS];
    struct bulk_tx_slot tx[LINK_BULK_SLOTS];
} link_bulk_slots;
static struct link_bulk {
    u8 phase, tx_ok, refused, open_sent;
    u8 write;
    i8 h;
    u16 slots, open_len;
    u32 rid, offset, size, done, due_us;
    u8 *buf;
    i32 status;
    u8 open[sizeof(struct bulk_open) + 255];
    union { struct bulk_rx rx; struct bulk_tx tx; };
} xb;
static u32 xb_now;

static int link_bulk_live(void)
{
    return xb.phase >= XB_OPEN && xb.phase <= XB_CLOSE && link_h[xb.h].state == LINK_H_BULK;
}

static u32 bulk_now(void)
{
    unsigned f = LINK_IRQ_SAVE();
    u32 lo, hi;
    int rc = io_clock_us(&lo, &hi);
    LINK_IRQ_RESTORE(f);
    return rc ? xb_now : lo;
}

i32 link_bulk_start(const struct link_bulk_req *q)
{
    if (!q->path_len || q->path_len > 255 || q->offset > U32_MAX - q->size)
        return OS32_ERR_INVAL;
    if (!link_ready) return OS32_ERR_NOSYS;
    unsigned f = LINK_IRQ_SAVE();
    i32 h = link_slot_pick();
    u32 slots = q->write ? LINK_BULK_SLOTS : net_link_free_slots();
    if (h >= 0 && slots) link_slot_commit(h, 0, LINK_H_BULK, 0);
    LINK_IRQ_RESTORE(f);
    if (h < 0) return h;
    if (!slots) return OS32_ERR_AGAIN;

    kmemset(&xb, 0, sizeof(xb));
    xb.h = h;
    xb.rid = link_h[h].rid;
    xb.write = q->write;
    xb.buf = q->buf;
    xb.offset = q->offset;
    xb.size = q->size;
    xb.slots = slots < LINK_BULK_SLOTS ? slots : LINK_BULK_SLOTS;
    struct bulk_open *o = (void *)xb.open;
    o->ver = BULK_VERSION;
    o->direction = q->write;
    o->flags = q->flags;
    o->nmax = LINK_BULK_NMAX;
    le32_wr(o->offset, q->offset);
    le32_wr(o->size, q->size);
    le16_wr(o->path_len, q->path_len);
    le16_wr(o->rx_slots, xb.slots);
    kmemcpy(xb.open + sizeof(*o), q->path, q->path_len);
    xb.open_len = sizeof(*o) + q->path_len;
    xb.phase = XB_OPEN;
    return h;
}

i32 link_bulk_poll(i32 h, u32 *done)
{
    unsigned f = LINK_IRQ_SAVE();
    struct link_handle *e = link_slot(h, 0);
    i32 rc = !e ? OS32_ERR_STALE : e->state == LINK_H_STALE ? link_host_terminal(e)
           : xb.phase != XB_END ? OS32_ERR_AGAIN : xb.status;
    if (!rc) *done = xb.done;
    LINK_IRQ_RESTORE(f);
    return rc;
}

static void xb_end(i32 status)
{
    xb.status = status;
    xb.phase = XB_END;
}

static int xb_save(void *ctx, u32 offset, const u8 *bytes, unsigned len)
{
    (void)ctx;
    kmemcpy(xb.buf + (offset - xb.offset), bytes, len);
    xb.done += len;
    return 0;
}

static bool xb_send(void *ctx, u8 op, u32 id, const void *body, u16 len)
{
    (void)ctx;
    if (link_send(op, 0, 0, 0, id, body, len)) return true;
    xb.refused = 1;
    return false;
}

static bool xb_ack(void *ctx, u32 id, const struct bulk_ack *ack)
{
    return xb.tx_ok && xb_send(ctx, LINK_OP_BULK_ACK, id, ack, sizeof(*ack));
}

static bool xb_read(void *ctx, u32 offset, u8 *dst, u16 len)
{
    (void)ctx;
    kmemcpy(dst, xb.buf + (offset - xb.offset), len);
    return true;
}

static void xb_tx_result(void)
{
    if (xb.tx.state == BULK_DONE || xb.tx.state == BULK_FAILED) {
        xb.done = xb.tx.written_bytes;
        xb_end(xb.tx.state == BULK_DONE ? 0 : xb.tx.status ? xb.tx.status : OS32_ERR_IO);
    }
}

static void link_bulk_opened(struct link_handle *e, const u8 *pl, u16 len)
{
    if (xb.phase != XB_OPEN || e != &link_h[xb.h]) return;
    link_host_progress(xb.h);
    xb.phase = XB_RUN;
    if (xb.write) {
        xb.tx = (struct bulk_tx){
            .slots = link_bulk_slots.tx, .capacity = xb.slots, .send = xb_send,
            .read = xb_read, .offset = xb.offset, .size = xb.size
        };
        bulk_tx_opened(&xb.tx, (const void *)pl, xb_now);
        xb_tx_result();
        return;
    }
    struct bulk_rx_io io = {
        .slots = link_bulk_slots.rx, .capacity = xb.slots, .save = xb_save, .ack = xb_ack
    };
    int rc = bulk_rx_opened(&xb.rx, &io, xb.offset, pl, len);
    if (rc || xb.rx.state == BULK_RX_DONE) xb_end(rc);
}

static void link_bulk_rx(u8 op, u32 id, const u8 *pl, u16 len)
{
    if (!link_bulk_live() || xb.phase == XB_OPEN) return;
    struct bulk_rx *rx = &xb.rx;
    if (xb.write) {
        struct bulk_tx *tx = &xb.tx;
        if (op == LINK_OP_BULK_ACK) {
            u32 base = tx->base, recv = tx->recv_bits, done = tx->done_bits;
            if (bulk_tx_ack(tx, id, (const void *)pl, xb_now) &&
                (base != tx->base || recv != tx->recv_bits || done != tx->done_bits))
                link_host_progress(xb.h);
        } else if (op == LINK_OP_CLOSED && bulk_tx_closed(tx, id, (const void *)pl)) {
            link_host_progress(xb.h);
            xb_tx_result();
        }
        return;
    }
    if (id != rx->id) return;
    if (op == LINK_OP_BULK_DATA) {
        u32 before = rx->recv_bits;
        if (!bulk_rx_data(rx, id, pl, len, xb_now)) return;
        if (before != rx->recv_bits) link_host_progress(xb.h);
        bulk_rx_step(rx, xb_now);
    } else if (op == LINK_OP_PROBE) {
        bulk_rx_probe(rx, id, xb_now);
    } else if (op == LINK_OP_BULK_ACK) {
        const struct bulk_ack *ack = (const void *)pl;
        i32 status = (i32)le32_rd(ack->status);
        if (status < 0) xb_end(status);
    } else if (op == LINK_OP_CLOSED && xb.phase == XB_CLOSE) {
        link_host_progress(xb.h);
        xb_end((i32)le32_rd(pl));
    }
}

/* One send per bulk turn. An outstanding final ACK takes priority over CLOSE. */
static int link_bulk_one(void)
{
    xb.refused = 0;
    if (!link_bulk_live()) return 0;
    struct bulk_rx *rx = &xb.rx;
    if (xb.phase == XB_OPEN || (xb.phase == XB_CLOSE && !rx->pending)) {
        if (xb.open_sent && (i32)(xb_now - xb.due_us) < 0) return 0;
        struct bulk_close close = {0};
        bool sent = xb.phase == XB_OPEN
            ? xb_send(0, LINK_OP_OPEN, xb.rid, xb.open, xb.open_len)
            : xb_send(0, LINK_OP_CLOSE, rx->id, &close, sizeof(close));
        if (!sent) return -1;
        xb.open_sent = 1;
        xb.due_us = xb_now + LINK_BULK_RTO_US;
        return 1;
    }
    if (xb.write) {
        bool sent = bulk_tx_step(&xb.tx, xb_now);
        xb_tx_result();
        return xb.refused ? -1 : sent;
    }
    u32 before = xb.done;
    bool pending = rx->pending;
    xb.tx_ok = 1;
    bulk_rx_step(rx, xb_now);
    xb.tx_ok = 0;
    if (rx->state == BULK_RX_DONE && !rx->pending) {
        xb.phase = XB_CLOSE;
        xb.due_us = xb_now;
    }
    if (before != xb.done) return 1;
    return xb.refused ? -1 : pending && !rx->pending;
}
