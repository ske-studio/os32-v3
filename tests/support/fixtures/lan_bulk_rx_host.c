/* LAN_STREAM_DESIGN §2-4 R1–R11 */
#define BULK_VFS_MODEL
#include "lan_bulk_link_host.c"

#define CHECK(c) do { if (!(c)) return __LINE__; } while (0)
#define RX(op, seq, p, n) xs_receive(LINK_OP_S_##op, 0, xs.rid, seq, 0, (const u8 *)(p), n)
static u8 data[1024], dst[32768];

int probe(void)
{
    link_init(local);
    link_state = LINK_S_UP;
    struct link_xs_req q = { XS_FILE_R, 0, 0, 1, "x", 0, dst, 1 };
    struct xs_opened o = {0};
    struct link_xs_info info;
    u32 n;
    le32_wr(o.size_lo, 65536);
    CHECK(!link_xs_begin(&q));
    refuse = 1;
    CHECK(link_bulk_one() < 0 && !xs.grant);
    CHECK(link_bulk_one() && xs.grant == 16384);
    RX(DATA, 0, data, 1024);
    CHECK(!xs.pos_rx);
    RX(OPENED, 0, &o, 20);
    RX(DATA, 1024, data, 1024);
    CHECK(!xs.pos_rx && xs.pending);
    refuse = 1;
    CHECK(link_bulk_one() < 0 && !xs.hole_sent);
    CHECK(link_bulk_one() && xs.hole_sent);
    RX(DATA, 2048, data, 1024);
    CHECK(!link_bulk_one());
    data[0] = 42;
    RX(DATA, 0, data, 1024);
    CHECK(!link_xs_poll(&n, &info) && info.opened && n == 1 && dst[0] == 42);
    link_xs_end();
    for (unsigned i = 1; i < 16; i++) {
        data[0] = i;
        RX(DATA, i * 1024, data, 1024);
        CHECK(!link_bulk_one() && xs.grant == 16384);
    }
    RX(DATA, 0, data, 1024);
    CHECK(xs.pf_len == 16383);
    q.pos = 1024;
    q.size = 16384;
    CHECK(!link_xs_begin(&q) && xs.done == 15360 && dst[0] == 1 && dst[14336] == 15);
    CHECK(link_bulk_one() && xs.grant == 32768);
    us = 30000;
    CHECK(link_bulk_one() && xs.hole_sent && xs.tries == 1);
    RX(DATA, 16384, data, 7);
    CHECK(!link_xs_poll(&n, &info) && !info.opened && n == 15367);
    link_xs_end();
    q.pos = 0;
    CHECK(!link_xs_begin(&q) && xs.rid == 2);
    xs_receive(LINK_OP_S_OPENED, 0, 1, 0, 0, (const u8 *)&o, 20);
    CHECK(xs.state == XS_OPENING);
    RX(OPENED, 0, &o, 20);
    RX(DATA, 0, data, 1024);
    le32_wr(o.status, OS32_ERR_STALE);
    RX(OPENED, 0, &o, 20);
    CHECK(xs.rid == 3 && xs.done == 1024 && xs.pos_rx == 1024);
    RX(OPENED, 0, &o, 20);
    CHECK(link_xs_poll(&n, 0) == OS32_ERR_STALE);
    CHECK(!link_xs_begin(&q));
    link_xs_drop();
    CHECK(link_xs_poll(&n, 0) == OS32_ERR_HOSTDOWN);
    q.kind = XS_IMAGE_R;
    q.size = 512;
    CHECK(!link_xs_begin(&q) && link_bulk_one() && xs.grant == 9);
    u32 session = link_xs_session();
    for (int i = 0; i < 5; i++) {
        us += 30000u << i;
        link_bulk_one();
    }
    CHECK(link_xs_session() == session + 1 && link_xs_poll(&n, 0) == OS32_ERR_HOSTDOWN);
    return 0;
}
