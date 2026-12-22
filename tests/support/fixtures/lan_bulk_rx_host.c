/* 期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19 */
/* OS32 uses ILP32. Give the native host fixture the same integer widths. */
#include <stdint.h>
#define OS32_KAPI_SHARED_H
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t i32;
#include "sys/net/bulk_rx.c"
#include "lan_bulk_vectors.inc"

void *kmemcpy(void *out, const void *in, u32 n)
{
    return __builtin_memcpy(out, in, n);
}

struct fake {
    unsigned writes, sends, len;
    u32 offset;
    u8 buffer[32 * BULK_DATA_SIZE];
    bool reject;
    int error;
    struct bulk_ack ack;
};

static int save(void *ctx, u32 offset, const u8 *data, unsigned len)
{
    struct fake *f = ctx;
    f->writes++;
    f->offset = offset;
    if (f->error) return f->error;
    unsigned at = offset - 17;
    if (at > sizeof(f->buffer) || len > sizeof(f->buffer) - at) return -99;
    kmemcpy(f->buffer + at, data, len);
    f->len += len;
    return 0;
}

static bool ack(void *ctx, u32 id, const struct bulk_ack *body)
{
    struct fake *f = ctx;
    if (id != 9) return false;
    f->sends++;
    f->ack = *body;
    return !f->reject;
}

static int open_rx(struct bulk_rx *rx, struct bulk_rx_io *io, u32 size, unsigned capacity)
{
    struct bulk_opened o = { .nmax = 2 };
    le32_wr(o.id, 9);
    le32_wr(o.size, size);
    le16_wr(o.rx_slots, capacity);
    return bulk_rx_opened(rx, io, 17, (const u8 *)&o, sizeof(o));
}

static struct bulk_data packet(unsigned frame)
{
    struct bulk_data d = { .k = frame % 2, .n = frame == 4 ? 1 : 2 };
    le32_wr(d.burst, frame / 2);
    le32_wr(d.offset, 17 + frame * 1024);
    unsigned len = frame == 4 ? 7 : 1024;
    le16_wr(d.len, len);
    for (unsigned i = 0; i < len; i++) d.bytes[i] = frame + i;
    return d;
}

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
#define DATA(id) bulk_rx_data(&rx, id, (const u8 *)&d, sizeof(d), now)

int main(void)
{
    struct bulk_rx rx;
    struct fake f = {0};
    struct bulk_rx_io io = { 32, &f, save, ack };
    for (unsigned i = 0; i < sizeof(vectors)/sizeof(vectors[0]); i++) {
        if (vectors[i].op != LINK_OP_OPENED) continue;
        CHECK(!bulk_rx_opened(&rx, &io, 17, vectors[i].bytes + 1, vectors[i].length - 1));
        CHECK(rx.state == BULK_RX_DONE && f.writes == 1 && f.offset == 17);
        CHECK(f.len == 1 && f.buffer[0] == 'b' && !f.sends);
    }

    f = (struct fake){0};
    CHECK(!open_rx(&rx, &io, 4103, 3));
    u32 now = 0xffffff00;
    struct bulk_data d = packet(3);
    CHECK(!DATA(9));
    d = packet(1);
    CHECK(!DATA(8));
    d.n++;
    CHECK(!DATA(9));
    d = packet(1);
    d.k--;
    CHECK(!DATA(9));
    d = packet(1);
    d.burst[0]++;
    CHECK(!DATA(9));
    d = packet(1);
    d.offset[0]++;
    CHECK(!DATA(9));
    d = packet(1);
    d.len[0]++;
    CHECK(!DATA(9));
    CHECK(!bulk_rx_data(&rx, 9, (const u8 *)&d, sizeof(d)-1, now));
    CHECK(!f.sends && !f.writes);

    d = packet(1);
    CHECK(DATA(9) && f.sends == 1);
    CHECK(le32_rd(f.ack.base) == 0 && le32_rd(f.ack.received) == 2);
    CHECK(le32_rd(f.ack.grant) == 3 && !le32_rd(f.ack.written));
    d.bytes[0] = 99;
    CHECK(DATA(9) && f.sends == 2);
    bulk_rx_step(&rx, now);
    CHECK(f.writes == 1 && f.buffer[1024] == 1);
    d = packet(0);
    CHECK(DATA(9) && f.writes == 2 && f.sends == 3);
    bulk_rx_step(&rx, now);
    CHECK(f.writes == 2 && f.sends == 3 && f.buffer[1024] == 1);
    CHECK(le32_rd(f.ack.base) == 2 && le32_rd(f.ack.grant) == 5);
    CHECK(DATA(9) && f.sends == 4 && f.writes == 2);
    d = packet(2);
    CHECK(DATA(9));
    bulk_rx_step(&rx, now + 100);
    bulk_rx_step(&rx, now + 999);
    CHECK(f.sends == 4);
    bulk_rx_step(&rx, now + 1000);
    CHECK(f.sends == 5 && le32_rd(f.ack.base) == 3);
    now += 1001;
    d = packet(3);
    CHECK(DATA(9));
    f.buffer[4103] = 0xa5;
    f.reject = true;
    d = packet(4);
    CHECK(DATA(9) && f.sends == 6 && f.writes == 5 && f.buffer[4103] == 0xa5);
    bulk_rx_step(&rx, now);
    CHECK(rx.state == BULK_RX_DONE && f.writes == 5 && f.sends == 7);
    CHECK(le32_rd(f.ack.base) == 5 && le32_rd(f.ack.grant) == 5);
    CHECK(f.offset == 4113 && f.len == 4103);
    for (unsigned i = 0; i < f.len; i++)
        CHECK(f.buffer[i] == (u8)(i / 1024 + i % 1024));
    f.reject = false;
    bulk_rx_step(&rx, now);
    CHECK(f.sends == 8 && !bulk_rx_probe(&rx, 8, now));
    CHECK(bulk_rx_probe(&rx, 9, now) && DATA(9) && f.sends == 10 && f.writes == 5);

    CHECK(!open_rx(&rx, &io, 4103, 1));
    d = packet(0);
    f.error = -7;
    CHECK(DATA(9));
    CHECK(rx.state == BULK_RX_FAILED && (i32)le32_rd(f.ack.status) == -7);
    CHECK(le32_rd(f.ack.failed_offset) == 17 && !le32_rd(f.ack.base));
    CHECK(le32_rd(f.ack.received) == 0 && le32_rd(f.ack.grant) == 1);
    CHECK(DATA(9));
    bulk_rx_step(&rx, now);
    CHECK(f.writes == 6);

    f = (struct fake){0};
    CHECK(!open_rx(&rx, &io, 32768, 32));
    d = packet(31);
    CHECK(DATA(9) && le32_rd(f.ack.received) == 0x80000000u);
    f = (struct fake){0};
    CHECK(!open_rx(&rx, &io, 4103, 2));
    d = packet(0);
    CHECK(DATA(9));
    bulk_rx_step(&rx, now);
    d = packet(2);
    CHECK(!DATA(9) && !f.sends);
    d = packet(1);
    CHECK(DATA(9) && f.sends == 1 && le32_rd(f.ack.grant) == 4);
    d = packet(2);
    CHECK(DATA(9));

    struct bulk_opened empty = { .mode = BULK_FINAL_INLINE, .nmax = 1 };
    le16_wr(empty.rx_slots, 1);
    CHECK(!bulk_rx_opened(&rx, &io, 17, (const u8 *)&empty, sizeof(empty)));
    CHECK(rx.state == BULK_RX_DONE && f.writes == 3);
    le32_wr(empty.status, (u32)-5);
    CHECK(bulk_rx_opened(&rx, &io, 17, (const u8 *)&empty, sizeof(empty)) == -5);
    CHECK(rx.state == BULK_RX_FAILED && f.writes == 3);
    return 0;
}
