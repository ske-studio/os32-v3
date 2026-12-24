/* 期待の出所: SHRINK_DESIGN §3・§5 (2026-12-20) */
#include "sys/net/link.c"
#include "sys/net/nic_rx.h"
#include "sys/net/rx_work.h"
#include "io.h"
#include "fail.h"
#include "app_ids.h"
#include "exec_caller_contract.h"
#include "user_read_contract.h"
#include "kapi_host.h"

unsigned model_if = 1;
static u32 now, sent, mailbox;
static u8 frame[ETH_HLEN + LINK_HDR_LEN + LINK_MAX_PAYLOAD];
static u32 frame_len;
static u8 last_op;
volatile u32 kctx_irq_depth;
static const u8 local[ETH_ALEN] = {2, 0, 0, 0, 0, 1};
static const u8 peer[ETH_ALEN] = {2, 0, 0, 0, 0, 2};
enum { SESSION = 3, EPOCH = 4 };

u32 link_platform_lock(void) { return irq_save(); }
void link_platform_unlock(u32 flags) { irq_restore(flags); }
u32 link_platform_now(void) { return now; }
int io_clock_us(u32 *lo, u32 *hi) { *lo = now * 10000; *hi = 0; return 0; }
u32 tick_clock_ms(void) { return now * 10; }
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_take(u32 share, u32 tail) { return 1; }
int tick_budget_peek(u32 share, u32 tail) { return 1; }
int rx_work_take(struct rx_work_budget *b) { return 1; }
void net_rx_schedule(void) {}
void net_rx_note(void) {}
int net_nic_poll_once(void) { return 0; }
u8 net_rx_fixed_frames(void) { return 1; }
u32 net_rx_credit_bytes(void) { return LINK_STREAM_BUF; }
int net_mac(u8 out[6]) { kmemcpy(out, local, 6); return 0; }
static u32 tx_refuse;        /* the NIC refuses this many frames (TX not completed yet) */
int net_tx(const void *p, u32 len)
{
    if (tx_refuse) { tx_refuse--; return OS32_ERR_AGAIN; }
    last_op = ((const u8 *)p)[ETH_HLEN + LINK_OFF_OP];
    sent++;
    return 0;
}
int host_mailbox_put(u32 gen, u16 svc, u16 kind, const void *p, u16 n, int alive)
{
    mailbox++;
    return 0;
}

static int receive(void *out, u32 cap, u32 *len)
{
    if (!frame_len || cap < frame_len) return OS32_ERR_AGAIN;
    kmemcpy(out, frame, frame_len);
    *len = frame_len;
    frame_len = 0;
    return 0;
}

static void enqueue(u8 op, u8 flags, u16 epoch, u32 rid, u32 seq, u32 ack,
                    const u8 *payload, u16 length)
{
    const struct NetNicOps nic = { .rx = receive };
    struct rx_work_budget b = {0};
    u8 *h = frame + ETH_HLEN;
    frame_len = ETH_HLEN + LINK_HDR_LEN + length;
    kmemset(frame, 0, frame_len);
    kmemcpy(frame, local, ETH_ALEN);
    kmemcpy(frame + ETH_ALEN, peer, ETH_ALEN);
    frame[ETH_TYPE_OFF] = LINK_ETHERTYPE >> 8;
    frame[ETH_TYPE_OFF + 1] = LINK_ETHERTYPE & 255;
    h[LINK_OFF_OP] = op;
    h[LINK_OFF_FLAGS] = flags;
    le_write16(h + LINK_OFF_SESS, SESSION);
    le_write16(h + LINK_OFF_EPOCH, epoch);
    le_write32(h + LINK_OFF_RID, rid);
    le_write32(h + LINK_OFF_SEQ, seq);
    le_write32(h + LINK_OFF_ACK, ack);
    le_write16(h + LINK_OFF_LENGTH, length);
    if (length) kmemcpy(h + LINK_HDR_LEN, payload, length);
    net_rx_demux_budget(&nic, local, 0, &b);
}

static void foreground(void)
{
    link_dispatch_fg(1);
}

#define CHECK(x) FAIL_IF(!(x), #x)
enum delivery { ADVANCE, SILENT, OLD_EPOCH, OTHER_RID, DUPLICATE };

static void fresh_session(void)
{
    now = 0;
    link_init(local);
    link_state = LINK_S_UP;
    link_sess = SESSION;
    link_epoch = EPOCH;
    link_hs_due = 0;
    kmemcpy(link_peer_mac, peer, ETH_ALEN);
}

static int current_owner;
static int from_user;
volatile int ring3_wm_depth;

int res_owner_get(void) { return current_owner; }
int ring3_call_from_user(void) { return from_user; }
int ring3_user_range_ok(u32 p, u32 len) { return 1; }

/* WM の要求はアプリ切替・終了をまたぐ。直呼びはアプリごとに回収する。 */
static void host_owner_calls(void)
{
    char byte;
    fresh_session();
    current_owner = APP_ID_MIN;
    ring3_wm_depth = 1;
    int h = kapi_host_open("ECHO 1", 6);
    CHECK(h >= 0);

    ring3_wm_depth = 0;
    current_owner = APP_ID_MIN + 1;
    from_user = 1;
    CHECK(kapi_host_close(h) == OS32_ERR_INVAL);
    from_user = 0;
    ring3_wm_depth = 1;
    CHECK(kapi_host_status(h, 0, 0) == OS32_ERR_AGAIN);
    CHECK(kapi_host_write(h, "x", 1) == OS32_ERR_AGAIN);
    CHECK(kapi_host_read(h, &byte, 1) == OS32_ERR_AGAIN);
    CHECK(kapi_host_close(h) == 0);
    CHECK(last_op == LINK_OP_RELEASE);

    current_owner = APP_ID_MIN;
    h = kapi_host_open("READ", 4);
    CHECK(h >= 0);
    host_owner_exit(current_owner);
    ring3_wm_depth = 0;
    current_owner = APP_ID_SHELL;
    CHECK(kapi_host_close(h) == 0);

    from_user = 1;
    current_owner = APP_ID_MIN;
    h = kapi_host_open("READ", 4);
    CHECK(h >= 0);
    current_owner = APP_ID_MIN + 1;
    CHECK(kapi_host_close(h) == OS32_ERR_INVAL);
    current_owner = APP_ID_MIN;
    CHECK(kapi_host_close(h) == 0);
    from_user = 0;
    h = kapi_host_open("READ", 4);
    CHECK(h >= 0);
    host_owner_exit(current_owner);
    CHECK(kapi_host_close(h) == OS32_ERR_INVAL);
}

static int expiry(enum delivery delivery, int relack)
{
    fresh_session();
    int h = link_host_open("READ", 4, 1);
    CHECK(h >= 0);
    struct link_handle *e = &link_h[h];
    CHECK(!e->req_due && !e->retries);
    if (delivery == DUPLICATE) {
        e->req_acked = 1;
        CHECK(!e->wlen);
    }
    now += LINK_HOST_SILENCE_TICKS + 1;
    if (delivery == ADVANCE) {
        enqueue(LINK_OP_ACK, 0, EPOCH, e->rid, 0, 0, 0, 0);
        foreground();
        CHECK(e->req_acked && link_deadline[h].progress_tick == now &&
              link_host_status(h, 0, 0, 1) == OS32_ERR_AGAIN);
        return 0;
    }
    if (delivery == SILENT) {
        link_notify_session(SESSION, EPOCH, 0, 0, 0);
        u32 before = sent;
        foreground();
        CHECK(e->state == LINK_H_STALE && e->rel_tries == 1 &&
              sent == before + 2 && last_op == LINK_OP_RELEASE);
    } else {
        enqueue(LINK_OP_ACK, 0, EPOCH - (delivery == OLD_EPOCH),
                e->rid + (delivery == OTHER_RID), 0, 0, 0, 0);
        CHECK(net_rx_queued(NET_RX_LINK) == 1);
        foreground();
        CHECK(!net_rx_queued(NET_RX_LINK) && !link_deadline[h].progress_tick);
    }
    foreground();
    CHECK(e->state == LINK_H_STALE && link_host_status(h, 0, 0, 1) == OS32_ERR_HOSTDOWN);
    now += e->rel_interval;
    foreground();
    foreground();
    CHECK(last_op == LINK_OP_RELEASE && !e->rel_due && e->rel_pending);
    if (relack) {
        enqueue(LINK_OP_ACK, LINK_F_RELACK, EPOCH, e->rid, 0, 0, 0, 0);
        foreground();
        CHECK(!e->rel_pending);
        return 0;
    }
    for (unsigned i = e->rel_tries; i <= LINK_TRIES; i++) {
        now += e->rel_interval;
        foreground();
        foreground();
    }
    CHECK(link_state == LINK_S_SYN && last_op == LINK_OP_HELLO);
    u8 sa[LINK_HELLO_SA_LEN] = {0}, es[LINK_HELLO_ES_LEN] = {0};
    le_write16(sa + LINK_HELLO_REQ_SESS_OFF, SESSION);
    le_write16(sa + LINK_HELLO_REQ_EPOCH_OFF, EPOCH + 1);
    enqueue(LINK_OP_HELLO, LINK_HS_SYNACK, EPOCH+1, 0, link_nonce, 17, sa, sizeof(sa));
    foreground();
    foreground();
    enqueue(LINK_OP_HELLO, LINK_HS_ESTAB, EPOCH+1, 0, 0, link_nonce, es, sizeof(es));
    foreground();
    CHECK(link_state == LINK_S_UP && link_host_status(h, 0, 0, 1) == OS32_ERR_STALE);
    return 0;
}

static int response(int h, const u8 *body, u16 len)
{
    u8 pl[LINK_RESP_LEN] = {0};
    le_write16(pl, 200);
    le_write32(pl + LINK_RESPONSE_LENGTH_OFF, len);
    enqueue(LINK_OP_RESPONSE, 0, link_epoch, link_h[h].rid, 0, 0, pl, sizeof(pl));
    foreground();
    u32 status;
    CHECK(link_host_status(h, &status, 0, 1) == 0 && status == 200);
    const u8 *out;
    /* 期待の出所: LAN_OPERATOR_DESIGN §5 (2026-12-23): the reader that takes the
     * stream offers WINDOW to the NIC itself, before any foreground round. */
    u32 before_window = sent;
    CHECK(link_host_read_stage(h, len, &out, 1) == OS32_ERR_AGAIN);
    CHECK(sent == before_window + 1 && last_op == LINK_OP_WINDOW);
    /* Reading frees the stream, so the new credit is offered there as well. */
    u16 half = len / 2;
    enqueue(LINK_OP_DATA, 0, link_epoch, link_h[h].rid, 1, 0, body, half);
    foreground();
    foreground();
    before_window = sent;
    CHECK(link_host_read_stage(h, half, &out, 1) == half);
    CHECK(sent == before_window + 1 && last_op == LINK_OP_WINDOW);
    for (u16 i = 0; i < half; i++) CHECK(out[i] == body[i]);
    enqueue(LINK_OP_DATA, 0, link_epoch, link_h[h].rid, 2, 0, body + half, len - half);
    foreground();
    CHECK(link_host_read_stage(h, len - half, &out, 1) == len - half);
    for (u16 i = 0; i < len - half; i++) CHECK(out[i] == body[half + i]);
    /* close offers RELEASE to the NIC itself, before any foreground round */
    u32 before = sent;
    CHECK(link_host_close(h, 1) == 0);
    CHECK(sent > before && last_op == LINK_OP_RELEASE && !link_h[h].rel_due);
    return 0;
}

/* 縮めの補い 2・3: a close whose frames the NIC refuses once. The reserved
 * slot keeps ACK then RELEASE, the foreground reports "wait" while only the
 * refused TX is left, and the slot is not reused before RELACK. */
static int close_refused(void)
{
    int h = link_host_open("READ", 4, 1);
    CHECK(h >= 0);
    struct link_handle *e = &link_h[h];
    u8 pl[LINK_RESP_LEN] = {0};
    le_write16(pl, 200);
    le_write32(pl + LINK_RESPONSE_LENGTH_OFF, 1);
    enqueue(LINK_OP_RESPONSE, 0, link_epoch, e->rid, 0, 0, pl, sizeof(pl));
    foreground();
    const u8 *out;
    CHECK(link_host_read_stage(h, 1, &out, 1) == OS32_ERR_AGAIN);
    tx_refuse = ~0u;                      /* the DATA ACK stays owed */
    enqueue(LINK_OP_DATA, 0, link_epoch, e->rid, 1, 0, (const u8 *)"x", 1);
    foreground();
    CHECK(link_host_read_stage(h, 1, &out, 1) == 1 && e->want_ack);
    u32 rid = e->rid, before = sent;
    tx_refuse = 1;
    CHECK(link_host_close(h, 1) == 0);
    CHECK(sent == before && e->rel_pending && e->rel_due && e->rel_want_ack);
    /* Only the refused frames are left: wait for the NIC, do not spin. */
    tx_refuse = 1;
    CHECK(link_dispatch_fg(1) == IO_WAIT && sent == before && e->rel_due);
    /* A second queued frame can still progress even when TX is refused. */
    enqueue(LINK_OP_ACK, 0, EPOCH - 1, rid, 0, 0, 0, 0);
    enqueue(LINK_OP_ACK, 0, EPOCH - 1, rid, 0, 0, 0, 0);
    tx_refuse = 1;
    CHECK(link_dispatch_fg(1) == IO_MORE && sent == before && net_rx_queued(NET_RX_LINK) == 1);
    /* The NIC takes the ACK, then refuses the RELEASE once more. */
    tx_refuse = 0;
    foreground();
    CHECK(sent == before + 1 && last_op == LINK_OP_ACK && e->rel_due && !e->rel_want_ack);
    tx_refuse = 1;
    foreground();
    CHECK(sent == before + 1 && e->rel_due);
    foreground();
    CHECK(sent == before + 2 && last_op == LINK_OP_RELEASE && !e->rel_due && e->rel_pending);
    /* Reserved until RELACK: a new request must not get this slot. */
    int other = link_host_open("READ", 4, 1);
    CHECK(other >= 0 && other != h);
    CHECK(link_host_close(other, 1) == 0);
    enqueue(LINK_OP_ACK, LINK_F_RELACK, link_epoch, rid, 0, 0, 0, 0);
    foreground();
    CHECK(!e->rel_pending);
    return 0;
}

/* 期待の出所: link_host_api の期限 (1000 ms 進みが無い) と link_wire の生存確認。
 * A host job longer than the silence limit answers STATUS with PROCESSING. */
static int acked_request(void)
{
    int h = link_host_open("READ", 4, 1);
    if (h < 0) return h;
    enqueue(LINK_OP_ACK, 0, link_epoch, link_h[h].rid, 0, 0, 0, 0);
    foreground();
    return h;
}

static int slow_host(void)
{
    fresh_session();
    int h = acked_request();
    CHECK(h >= 0 && link_h[h].req_acked);
    u8 pl[LINK_RESP_LEN] = {0};
    le_write16(pl, LINK_CTL_PROCESSING);
    unsigned asked = 0;
    for (unsigned i = 0; i < 200; i++) {          /* a two-second job */
        now++;
        last_op = 0;
        foreground();
        CHECK(link_host_status(h, 0, 0, 1) == OS32_ERR_AGAIN);
        if (last_op == LINK_OP_STATUS && asked++)  /* the first STATUS is lost */
            enqueue(LINK_OP_RESPONSE, LINK_F_CTRL, link_epoch, link_h[h].rid, 0, 0, pl, sizeof(pl));
    }
    foreground();
    int rc = response(h, (const u8 *)"done", 4);
    if (rc) return rc;
    enqueue(LINK_OP_ACK, LINK_F_RELACK, link_epoch, link_h[h].rel_rid, 0, 0, 0, 0);
    foreground();
    CHECK(!link_h[h].rel_pending);
    return 0;
}

/* The peer dies while it holds an accepted request: HOSTDOWN after one second,
 * a new HELLO after six, however often STATUS asks in between. */
static int dead_host(void)
{
    fresh_session();
    int h = acked_request();
    CHECK(h >= 0);
    u32 start = now, resyncs = link_resyncs, failed = 0;
    while (link_resyncs == resyncs) {
        now++;
        foreground();
        if (!failed && link_host_status(h, 0, 0, 1) == OS32_ERR_HOSTDOWN) failed = now - start;
        CHECK(now - start < 1000);
    }
    CHECK(failed == 100 && now - start == 600);
    return 0;
}

int operator_ready(void);
static int ready_handle;

i32 model_ready_open(const char *request, u32 len)
{
    static const char expected[] = "RSH READY 00000000000000000000000000000000 cui 1 none idle";
    if (len != sizeof(expected) - 1) return OS32_ERR_INVAL;
    for (u32 i = 0; i < len; i++) if (request[i] != expected[i]) return OS32_ERR_INVAL;
    ready_handle = link_host_open(request, len, 1);
    return ready_handle;
}

i32 model_ready_yield(void)
{
    static const u8 reply[] = "gen 1 svc 65534";
    struct link_handle *e = &link_h[ready_handle];
    now++;
    if (!net_rx_queued(NET_RX_LINK)) {
        if (e->state == LINK_H_SENT) {
            u8 pl[LINK_RESP_LEN] = {0};
            le_write16(pl, 200);
            le_write32(pl + LINK_RESPONSE_LENGTH_OFF, sizeof(reply) - 1);
            enqueue(LINK_OP_RESPONSE, 0, link_epoch, e->rid, 0, 0, pl, sizeof(pl));
        } else if (e->ring_owner && !e->recv_bytes) {
            enqueue(LINK_OP_DATA, 0, link_epoch, e->rid, 1, 0, reply, sizeof(reply) - 1);
        }
    }
    foreground();
    return 0;
}

int main(void)
{
    link_init(local);
    foreground();
    CHECK(sent == 1 && last_op == LINK_OP_HELLO);
    now += LINK_RTO_TICKS;
    foreground();
    foreground();
    CHECK(sent == 2 && last_op == LINK_OP_HELLO);
    /* A late agent misses every boot HELLO. It must hear another SYN
     * while the resident shell keeps yielding with no incoming frames. */
    for (; now < 300; now++) foreground();
    u32 before = sent;
    for (unsigned i = 0; i <= LINK_HELLO_IDLE_TICKS + 1; i++, now++)
        foreground();
    CHECK(sent > before && last_op == LINK_OP_HELLO);
    int rc;
    if ((rc = expiry(ADVANCE, 0))) return rc;
    if ((rc = expiry(OLD_EPOCH, 1))) return rc;
    if ((rc = expiry(OTHER_RID, 1))) return rc;
    if ((rc = expiry(DUPLICATE, 1))) return rc;
    if ((rc = expiry(SILENT, 0))) return rc;

    now += 200;
    CHECK(operator_ready());
    int h = link_host_open("READ", 4, 1);
    CHECK(h >= 0);
    if ((rc = response(h, (const u8 *)"text", 4))) return rc;
    if ((rc = close_refused())) return rc;

    u8 pl[LINK_NOTIFY_DATA_OFF] = {0};
    le_write32(pl + LINK_NOTIFY_HOST_GEN_OFF, 1);
    le_write16(pl + LINK_NOTIFY_SERVICE_OFF, 1);
    for (unsigned attempt = 0; attempt < 2; attempt++) {
        enqueue(LINK_OP_NOTIFY, 0, link_epoch, LINK_NOTIFY_RID, 1, 0, pl, sizeof(pl));
        u32 before = sent;
        foreground();
        foreground();
        CHECK(mailbox == 1 && sent > before);
    }
    /* A refused notification ACK alone is also a wait for the NIC. */
    enqueue(LINK_OP_NOTIFY, 0, link_epoch, LINK_NOTIFY_RID, 2, 0, pl, sizeof(pl));
    tx_refuse = ~0u;
    CHECK(link_dispatch_fg(1) == IO_WAIT);
    tx_refuse = 0;
    foreground();
    foreground();
    if ((rc = slow_host())) return rc;
    if ((rc = dead_host())) return rc;
    host_owner_calls();
    return 0;
}
