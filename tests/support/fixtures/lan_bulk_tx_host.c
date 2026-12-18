/* 期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The native host has 64-bit long. Supply the target's integer widths. */
#define OS32_KAPI_SHARED_H
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t i32;
#include "sys/net/bulk_tx.c"
#include "lan_bulk_vectors.inc"

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

static struct bulk_tx tx;
static struct bulk_tx_slot storage[32];
static u8 wire[1 + sizeof(struct bulk_data)];
static unsigned calls, reads, length;
static bool accept, readable;

static bool capture(void *ctx, u8 op, u32 id, const void *body, u16 len)
{
    calls++;
    if (ctx != storage || id != 17 || len + 1u > sizeof(wire)) return false;
    wire[0] = op;
    memcpy(wire + 1, body, len);
    length = 1u + len;
    return accept;
}

static bool source(void *ctx, u32 offset, u8 *dst, u16 len)
{
    reads++;
    if (!readable || ctx != storage || len > 1024) return false;
    memset(dst, 'Y' + (offset / 1024) % 11, len);
    return true;
}

static struct bulk_opened setup(u32 size, unsigned count)
{
    tx = (struct bulk_tx){ .slots = storage, .capacity = count, .ctx = storage,
                           .send = capture, .read = source };
    struct bulk_opened msg = { .nmax = 8 };
    le32_wr(msg.size, size);
    le32_wr(msg.id, 17);
    le16_wr(msg.rx_slots, count);
    accept = readable = true;
    calls = reads = 0;
    return msg;
}

static bool ack(u32 base, u32 received, u32 written, u32 grant, u32 now)
{
    struct bulk_ack msg = {0};
    le32_wr(msg.base, base);
    le32_wr(msg.received, received);
    le32_wr(msg.written, written);
    le32_wr(msg.grant, grant);
    return bulk_tx_ack(&tx, 17, &msg, now);
}

static int window(void)
{
    struct bulk_opened msg = setup(24 * 1024 + 1, 22);
    tx.offset = 37;
    CHECK(bulk_tx_opened(&tx, &msg, 0));
    for (unsigned f = 0; f < 22; f++) {
        CHECK(bulk_tx_step(&tx, f) && calls == f + 1 && wire[0] == LINK_OP_BULK_DATA);
        CHECK(le32_rd(wire + 1) == f / 8 && le32_rd(wire + 5) == 37 + f * 1024);
        CHECK(wire[11] == f % 8 && wire[12] == 8 && le16_rd(wire + 9) == 1024);
    }
    CHECK(!bulk_tx_step(&tx, 22));
    CHECK(!ack(23, 0, 0, 25, 22) && !ack(0, 1u << 22, 0, 22, 22));
    CHECK(!ack(1, 0, 1, 22, 22) && !ack(2, 0, 0, 1, 22));
    CHECK(!ack(1, 0, 0, 26, 22));
    struct bulk_ack bad = {0};
    CHECK(!bulk_tx_ack(&tx, 18, &bad, 22));
    CHECK(ack(2, 2, 0, 24, 30));
    CHECK(ack(0, 1u << 4, 1u << 4, 22, 31));
    CHECK(tx.base == 2 && tx.recv_bits == 6 && tx.done_bits == 4 && tx.grant == 24);
    CHECK(bulk_tx_step(&tx, 32) && bulk_tx_step(&tx, 33) && !bulk_tx_step(&tx, 34));
    CHECK(bulk_tx_step(&tx, 200002) && le32_rd(wire + 5) == 37 + 2 * 1024);
    CHECK(bulk_tx_step(&tx, 200005) && le32_rd(wire + 5) == 37 + 5 * 1024);
    CHECK(reads == 24);
    CHECK(ack(24, 0, 0, 25, 200006) && bulk_tx_step(&tx, 200006));
    CHECK(wire[12] == 1 && le16_rd(wire + 9) == 1 && wire[14] == 0);
    CHECK(ack(25, 0, 0, 25, 200007) && tx.state == BULK_CLOSE_WAIT);
    CHECK(bulk_tx_step(&tx, 200007) && wire[0] == LINK_OP_CLOSE && length == 5 && !le32_rd(wire+1));
    CHECK(!bulk_tx_step(&tx, 400006) && bulk_tx_step(&tx, 400007));
    CHECK(wire[0] == LINK_OP_CLOSE && length == 5 && !le32_rd(wire+1));
    struct bulk_closed closed = {0};
    le32_wr(closed.written_bytes, tx.size);
    CHECK(!bulk_tx_closed(&tx, 18, &closed) && bulk_tx_closed(&tx, 17, &closed));
    CHECK(tx.state == BULK_DONE && !bulk_tx_step(&tx, 500000));
    return 0;
}

static int deadlines(void)
{
    u32 start = 0xffff0000u;
    struct bulk_opened msg = setup(2048, 1);
    CHECK(bulk_tx_opened(&tx, &msg, start));
    accept = false;
    CHECK(!bulk_tx_step(&tx, start));
    accept = true;
    start += 700000;
    CHECK(bulk_tx_step(&tx, start) && reads == 1);
    CHECK(!bulk_tx_step(&tx, start + 199999));
    for (unsigned n = 1; n <= 5; n++) CHECK(bulk_tx_step(&tx, start + n * 200000));
    CHECK(!bulk_tx_step(&tx, start + 1200000) && tx.state == BULK_FAILED && reads == 1);
    msg = setup(2048, 1);
    CHECK(bulk_tx_opened(&tx, &msg, 0));
    accept = false;
    CHECK(!bulk_tx_step(&tx, 0) && ack(0, 0, 0, 1, 999999));
    CHECK(!bulk_tx_step(&tx, 999999) && tx.state == BULK_ACTIVE);
    CHECK(!bulk_tx_step(&tx, 1000000) && tx.state == BULK_FAILED);
    for (unsigned saved = 0; saved <= 1; saved++) {
        msg = setup(2048, 1);
        CHECK(bulk_tx_opened(&tx, &msg, start) && bulk_tx_step(&tx, start));
        CHECK(ack(saved, !saved, 0, 1, start));
        CHECK(!bulk_tx_step(&tx, start + 199999));
        CHECK(bulk_tx_step(&tx, start + 200000) && length == 5 && wire[0] == LINK_OP_PROBE);
        CHECK(le32_rd(wire + 1) == saved && ack(saved, !saved, 0, 1, start + 4999999));
        CHECK(!bulk_tx_step(&tx, start + 5000000) && tx.state == BULK_FAILED);
    }
    return 0;
}

int main(void)
{
    if (window() || deadlines()) return 1;
    struct bulk_opened msg = setup(10 * 1024 + 1, 22);
    CHECK(bulk_tx_opened(&tx, &msg, 0));
    for (unsigned n = 0; n <= 10; n++) CHECK(bulk_tx_step(&tx, 0));
    for (unsigned i = 0; i < sizeof(vectors)/sizeof(vectors[0]); i++)
        if (vectors[i].op == LINK_OP_BULK_DATA)
            CHECK(vectors[i].length == length && !memcmp(vectors[i].bytes, wire, length));
    msg = setup(2, 1);
    tx.offset = 0xfffffffeu;
    CHECK(!bulk_tx_opened(&tx, &msg, 0) && tx.state == BULK_FAILED);
    msg = setup(1, 1);
    msg.mode = BULK_FINAL_INLINE;
    le16_wr(msg.data_len, 1);
    CHECK(bulk_tx_opened(&tx, &msg, 0) && tx.state == BULK_DONE && !bulk_tx_step(&tx, 0));
    msg = setup(1, 1);
    readable = false;
    CHECK(bulk_tx_opened(&tx, &msg, 0) && !bulk_tx_step(&tx, 0) && tx.state == BULK_FAILED);
    return 0;
}
