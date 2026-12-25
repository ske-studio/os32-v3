/* 要求行の解析と非同期ホスト API・所有者回収。link.c から取り込む。 */
#include "remote_control.h"

/* 100Hz: 1000ms without peer progress (NET_HOSTSVC_DESIGN §6).
 * Separate from last_rx_tick, which the old STATUS scheduler also writes.
 * A8 wires these hooks into RX/timers; API calls never advance the machine.
 * Slot keys prevent a freed/reused handle inheriting a terminal result. */
#define LINK_HOST_SILENCE_TICKS 100u
struct link_host_deadline {
    u32 progress_tick, rid;
    u16 gen, epoch;
    int expired;
};
static struct link_host_deadline link_deadline[LINK_HANDLES];

static struct link_host_deadline *link_deadline_for(struct link_handle *e)
{
    struct link_host_deadline *d = &link_deadline[e - link_h];
    return d->rid == e->rid && d->gen == e->gen && d->epoch == e->epoch ? d : 0;
}

void link_host_progress(i32 h)
{
    if (h < 0 || h >= LINK_HANDLES) return;
    struct link_handle *e = &link_h[h];
    struct link_host_deadline *d = link_deadline_for(e);
    if (d && !d->expired && e->state != LINK_H_FREE && e->state != LINK_H_STALE)
        d->progress_tick = link_platform_now();
}

static int link_deadline_step(enum link_step step)
{
    for (int i = 0; i < LINK_HANDLES; i++) {
        struct link_handle *e = &link_h[i];
        struct link_host_deadline *d = link_deadline_for(e);
        if (!d || d->expired || e->state == LINK_H_FREE ||
            e->state == LINK_H_STALE || e->state == LINK_H_DONE) continue;
        /* All bytes received means only the local reader remains. */
        if (e->state == LINK_H_RESP && e->recv_bytes >= e->length) continue;
        if ((u32)(link_platform_now() - d->progress_tick) < LINK_HOST_SILENCE_TICKS) continue;
        if (step == LINK_PROBE) return 1;
        d->expired = 1;
        /* Keep the existing session failure detector alive after local expiry
         * (N4). RELEASE replaces request/body retransmission, and RELACK can
         * still prove the peer is alive even though STALE rejects late data.
         * Its dedicated slot survives close/owner exit and cannot be reused
         * before RELACK or resync. Do not restart or shorten the old budget. */
        e->rel_pending = 1;
        e->rel_rid = e->rid;
        e->rel_epoch = e->epoch;
        if (!e->req_acked || e->wlen) {
            e->rel_interval = LINK_RTO_TICKS;
            e->rel_tick = e->last_tx_tick;
            e->rel_tries = e->retries;
            e->rel_due = e->req_due || e->w_due;
        } else {
            e->rel_interval = LINK_PROBE_TICKS;
            e->rel_tick = e->last_rx_tick;
            e->rel_tries = e->probes;
            e->rel_due = 0;
        }
        /* STALE excludes this slot from existing RX/TX/timers; the API maps
         * this local terminal cause to HOSTDOWN until the session changes. */
        e->state = LINK_H_STALE;
        e->req_due = e->w_due = e->wlen = 0;
        e->want_ack = e->want_window = e->want_status = 0;
        if (e->ring_owner) {
            e->ring_owner = 0;
            if (link_ring_owner == i) { link_ring_owner = -1; link_stream_reset(); }
        }
        return 1;
    }
    return 0;
}

static i32 link_host_terminal(struct link_handle *e)
{
    struct link_host_deadline *d = link_deadline_for(e);
    return d && d->expired && e->epoch == link_epoch ? OS32_ERR_HOSTDOWN : OS32_ERR_STALE;
}

/* ======================================================================== */
/*  要求行の宣言長 (ECHO / CLIP PUT / PRINT DATA / PUT)                      */
/* ======================================================================== */
static int tok(const char *s, u32 len, int n, u32 *start, u32 *end)
{
    u32 i = 0;
    int k = 0;
    for (;;) {
        while (i < len && s[i] == ' ') i++;
        if (i >= len) return 0;
        *start = i;
        while (i < len && s[i] != ' ') i++;
        *end = i;
        if (k == n) return 1;
        k++;
    }
}

static int tok_eq(const char *s, u32 a, u32 b, const char *lit)
{
    u32 i;
    for (i = a; i < b; i++) {
        if (lit[i - a] == '\0' || s[i] != lit[i - a]) return 0;
    }
    return lit[b - a] == '\0';
}

static u32 tok_num(const char *s, u32 a, u32 b)
{
    u32 v = 0, i;
    if (a >= b) return 0;
    for (i = a; i < b; i++) {
        if (s[i] < '0' || s[i] > '9') return 0;
        v = v * 10 + (u32)(s[i] - '0');
        if (v > LINK_DECL_MAX) return 0;
    }
    return v;
}

u32 link_decl_len(const char *req, u32 len)
{
    u32 a0, b0, a1, b1, a, b;
    int which = -1;

    if (!tok(req, len, 0, &a0, &b0)) return 0;
    if (tok_eq(req, a0, b0, "ECHO")) which = 1;
    else if (tok_eq(req, a0, b0, "PUT")) which = 2;
    else if (tok_eq(req, a0, b0, REMOTE_REQ_LOG)) which = 6;
    else if (tok(req, len, 1, &a1, &b1)) {
        if (tok_eq(req, a0, b0, "SFS") && tok_eq(req, a1, b1, "CALL")) {
            if (!tok(req, len, 2, &a, &b)) return 0;
            u32 length = tok_num(req, a, b);
            return length <= REMOTE_SFS_CALL_MAX ? length : 0;
        }
        if ((tok_eq(req, a0, b0, "RSH") || tok_eq(req, a0, b0, "GS") ||
             tok_eq(req, a0, b0, "PDIAG")) && tok_eq(req, a1, b1, "OUT")) which = 5;
        else if (tok_eq(req, a0, b0, "RSH") && tok_eq(req, a1, b1, "ACCEPT")) which = 4;
        else if ((tok_eq(req, a0, b0, "CLIP") || tok_eq(req, a0, b0, "os32.clip")) && tok_eq(req, a1, b1, "PUT")) which = 2;
        else if ((tok_eq(req, a0, b0, "PRINT") || tok_eq(req, a0, b0, "os32.print")) && tok_eq(req, a1, b1, "DATA")) which = 3;
    }
    if (which < 0) return 0;
    if (which == 1) {
        if (!tok(req, len, 1, &a, &b)) return 0;
        return tok_num(req, a, b);
    }
    /* 末尾の語を宣言長とする (PUT /file/x <len> / CLIP PUT <len> / PRINT DATA <id> <len>) */
    {
        int n = 0;
        u32 la = 0, lb = 0;
        while (tok(req, len, n, &a, &b)) { la = a; lb = b; n++; if (n > 16) break; }
        if (n < which + 1) return 0;
        return tok_num(req, la, lb);
    }
}

/* ======================================================================== */
/*  KAPI v51 の実体 — どれも待たない。排他は短い cli 区間。                   */
/* ======================================================================== */
static struct link_handle *link_slot(i32 h, int owner)
{
    struct link_handle *e;
    if (h < 0 || h >= LINK_HANDLES) return (struct link_handle *)0;
    e = &link_h[h];
    if (e->state == LINK_H_FREE) return (struct link_handle *)0;
    if (e->owner != owner) return (struct link_handle *)0;
    return e;
}

static i32 link_slot_pick(void)
{
    int i, busy_rel = 0;
    if (link_state != LINK_S_UP) return OS32_ERR_HOSTDOWN;
    if (link_next_rid >= U32_MAX) {          /* rid 枯渇 = 新セッションへ */
        link_resync();
        return OS32_ERR_HOSTDOWN;
    }
    for (i = 0; i < LINK_HANDLES; i++) {
        if (link_h[i].state != LINK_H_FREE) continue;
        if (link_h[i].rel_pending) { busy_rel = 1; continue; }
        return i;
    }
    return busy_rel ? OS32_ERR_AGAIN : OS32_ERR_FULL;
}

static void link_slot_commit(int hh, int owner, u16 len)
{
    struct link_handle *e = &link_h[hh];
    e->state = LINK_H_SENT;
    e->owner = owner;
    e->rid = link_next_rid++;
    e->epoch = link_epoch;
    e->req_len = (u16)len;
    e->req_acked = 0;
    e->req_due = 1;
    e->status = e->length = e->recv_bytes = e->read_bytes = 0;
    e->ring_owner = 0;
    e->wseq = 1;
    e->wlen = 0;
    e->w_due = 0;
    e->decl_len = len ? link_decl_len((const char *)e->req_copy, len) : 0;
    e->wsent_total = 0;
    e->last_rx_tick = link_platform_now();
    link_deadline[hh] = (struct link_host_deadline){
        .progress_tick = link_platform_now(), .rid = e->rid,
        .gen = e->gen, .epoch = e->epoch, .expired = 0
    };
    e->retries = 0;
    e->probes = 0;
    e->ack_seq = 0;
    e->window_sent = 0;
    e->want_ack = e->want_window = e->want_status = 0;
    e->ctrl_cursor = 0;
}

i32 link_host_open(const char *req, u32 len, int owner)
{
    unsigned int f;
    int hh;
    u16 gen;
    u8 mac[ETH_ALEN];

    if (!link_ready) return OS32_ERR_NOSYS;
    if (net_mac(mac) != 0) return OS32_ERR_HOSTDOWN;
    if (req == 0 || len == 0 || len > LINK_MAX_PAYLOAD) return OS32_ERR_INVAL;

    f = LINK_IRQ_SAVE();
    hh = link_slot_pick();
    gen = (hh >= 0) ? link_h[hh].gen : 0;
    LINK_IRQ_RESTORE(f);
    if (hh < 0) return hh;

    /* FREE のハンドルは link_dispatch_fg が触らないので、写しは IF=1 で作ってよい。 */
    kmemcpy(link_h[hh].req_copy, req, len);

    f = LINK_IRQ_SAVE();
    if (link_h[hh].state != LINK_H_FREE || link_h[hh].gen != gen ||
        link_h[hh].rel_pending) {
        LINK_IRQ_RESTORE(f);
        return OS32_ERR_AGAIN;
    }
    if (link_state != LINK_S_UP) { LINK_IRQ_RESTORE(f); return OS32_ERR_HOSTDOWN; }
    link_slot_commit(hh, owner, (u16)len);
    link_tx_kick();
    LINK_IRQ_RESTORE(f);
    return hh;
}

i32 link_host_status(i32 h, u32 *status, u32 *length, int owner)
{
    unsigned int f;
    struct link_handle *e;
    i32 rc;

    f = LINK_IRQ_SAVE();
    e = link_slot(h, owner);
    if (!e) rc = OS32_ERR_INVAL;
    else if (e->state == LINK_H_STALE) rc = link_host_terminal(e);
    else if (e->state == LINK_H_SENT) rc = OS32_ERR_AGAIN;
    else {
        if (status) *status = e->status;
        if (length) *length = e->length;
        rc = 0;
    }
    LINK_IRQ_RESTORE(f);
    return rc;
}

/* The reader changes the credit outside a foreground round, and an
 * interrupt-driven NIC has no round until its next event or the tick:
 * advertise here, as open/write/close send their own frame (cli held). */
static void link_window_now(struct link_handle *e)
{
    if (e->state != LINK_H_RESP || e->recv_bytes >= e->length) return;
    if (e->window_sent && e->window_credit == link_credit_pages(e)) return;
    e->want_window = 1;
    link_tx_kick();
}

/* host_read の**成功確定点はこの cli 区間**。ここでリング → 中継バッファへ
 * 写し、read_bytes を進め、リングを消費する。戻ったあとユーザー領域へ写す
 * 間に再同期 / close が起きても戻り値は変えない (TASK_N0 §2a、往復 4 の R4)。 */
i32 link_host_read_stage(i32 h, u32 cap, const u8 **out, int owner)
{
    unsigned int f;
    struct link_handle *e;
    i32 rc;
    u32 n, chunk;

    f = LINK_IRQ_SAVE();
    e = link_slot(h, owner);
    if (!e) { LINK_IRQ_RESTORE(f); return OS32_ERR_INVAL; }
    if (e->state == LINK_H_STALE) { i32 rc = link_host_terminal(e); LINK_IRQ_RESTORE(f); return rc; }
    if (e->state == LINK_H_SENT) { LINK_IRQ_RESTORE(f); return OS32_ERR_AGAIN; }
    if (e->length == 0 || e->read_bytes >= e->length) {
        LINK_IRQ_RESTORE(f);
        return 0;                                   /* 完了 */
    }
    /* 小さい応答はハンドル内で完結し、他の owner の読出しを止めない。 */
    if (e->length <= LINK_MAX_PAYLOAD) {
        n = e->recv_bytes - e->read_bytes;
        if (n > cap) n = cap;
        if (!n) { link_window_now(e); LINK_IRQ_RESTORE(f); return OS32_ERR_AGAIN; }
        *out = e->relay + e->read_bytes;
        e->read_bytes += n;
        if (e->read_bytes == e->length) e->state = LINK_H_DONE;
        LINK_IRQ_RESTORE(f);
        return (i32)n;
    }
    if (link_ring_owner < 0) { link_ring_owner = (int)h; e->ring_owner = 1; }
    if (link_ring_owner != (int)h) { LINK_IRQ_RESTORE(f); return OS32_ERR_AGAIN; }

    n = cap;
    if (n > LINK_MAX_PAYLOAD) n = LINK_MAX_PAYLOAD;
    chunk = LINK_STREAM_BUF - link_stream_head;     /* リングの連続可用 */
    if (chunk > link_stream_count) chunk = link_stream_count;
    if (n > chunk) n = chunk;
    if (n == 0) { link_window_now(e); LINK_IRQ_RESTORE(f); return OS32_ERR_AGAIN; }

    kmemcpy(e->relay, link_stream_buf + link_stream_head, n);
    link_stream_head = (link_stream_head + n) % LINK_STREAM_BUF;
    link_stream_count -= n;
    e->read_bytes += n;
    if (e->read_bytes >= e->length) e->state = LINK_H_DONE;
    link_window_now(e);
    *out = e->relay;
    rc = (i32)n;
    LINK_IRQ_RESTORE(f);
    return rc;
}

i32 link_host_write(i32 h, const void *buf, u32 len, int owner)
{
    unsigned int f;
    struct link_handle *e;
    u32 n, remain;
    u16 gen;

    if (buf == 0 || len == 0) return OS32_ERR_INVAL;

    f = LINK_IRQ_SAVE();
    e = link_slot(h, owner);
    if (!e) { LINK_IRQ_RESTORE(f); return OS32_ERR_INVAL; }
    if (e->state == LINK_H_STALE) { i32 rc = link_host_terminal(e); LINK_IRQ_RESTORE(f); return rc; }
    if (e->decl_len == 0) { LINK_IRQ_RESTORE(f); return OS32_ERR_INVAL; }
    if (e->state != LINK_H_SENT) { LINK_IRQ_RESTORE(f); return OS32_ERR_INVAL; }
    remain = e->decl_len - e->wsent_total;
    if (len > remain) { LINK_IRQ_RESTORE(f); return OS32_ERR_INVAL; }
    if (!e->req_acked) { LINK_IRQ_RESTORE(f); return OS32_ERR_AGAIN; }
    if (e->wlen) { LINK_IRQ_RESTORE(f); return OS32_ERR_AGAIN; }
    gen = e->gen;
    n = (len > LINK_MAX_PAYLOAD) ? LINK_MAX_PAYLOAD : len;
    LINK_IRQ_RESTORE(f);

    /* 未 ACK の WDATA が無い間 wcopy は link_dispatch_fg から読まれない。 */
    kmemcpy(link_h[h].wcopy, buf, n);

    f = LINK_IRQ_SAVE();
    e = link_slot(h, owner);
    if (!e || e->gen != gen) { LINK_IRQ_RESTORE(f); return OS32_ERR_INVAL; }
    if (e->state == LINK_H_STALE) { i32 rc = link_host_terminal(e); LINK_IRQ_RESTORE(f); return rc; }
    if (e->state != LINK_H_SENT || e->wlen || !e->req_acked) {
        LINK_IRQ_RESTORE(f);
        return OS32_ERR_AGAIN;
    }
    e->wlen = (u16)n;
    e->w_due = 1;
    e->retries = 0;
    e->wsent_total += n;
    link_tx_kick();
    LINK_IRQ_RESTORE(f);
    return (i32)n;
}

static void link_free_handle(struct link_handle *e, int idx)
{
    if (e->state != LINK_H_STALE && e->state != LINK_H_FREE) {
        /* 専用スロットの RELEASE (キューの容量に依らず必ず積める) */
        e->rel_pending = 1;
        e->rel_due = 1;
        e->rel_rid = e->rid;
        e->rel_epoch = e->epoch;
        e->rel_tries = (!e->req_acked || e->wlen) ? e->retries : 0;
        e->rel_interval = LINK_RTO_TICKS;
        e->rel_want_ack = e->want_ack;
        e->rel_ack_seq = e->ack_seq;
    }
    if (e->ring_owner) {
        e->ring_owner = 0;
        if (link_ring_owner == idx) { link_ring_owner = -1; link_stream_reset(); }
    }
    e->state = LINK_H_FREE;
    e->owner = -1;
    e->gen++;
    e->req_due = e->w_due = 0;
    e->wlen = 0;
    e->want_ack = e->want_window = e->want_status = 0;
    e->recv_bytes = e->read_bytes = e->length = e->status = 0;
    e->decl_len = e->wsent_total = 0;
    e->ack_seq = 0;
}

i32 link_host_close(i32 h, int owner)
{
    unsigned int f;
    struct link_handle *e;

    f = LINK_IRQ_SAVE();
    e = link_slot(h, owner);
    if (!e) { LINK_IRQ_RESTORE(f); return OS32_ERR_INVAL; }
    link_free_handle(e, (int)h);
    /* Like open and write: the caller may not reach a foreground round for
     * a long time (BSD: tcp_disconnect calls tcp_output itself). */
    link_tx_kick(); /* close: ACK then RELEASE now */
    LINK_IRQ_RESTORE(f);
    return 0;
}

int link_host_owner_holds(int owner)
{
    unsigned int f = LINK_IRQ_SAVE();
    int held = 0;
    for (int i = 0; owner && i < LINK_HANDLES; ++i) {
        if (link_h[i].owner == owner && link_h[i].state != LINK_H_FREE &&
            link_h[i].state != LINK_H_STALE) {
            held = 1;
            break;
        }
    }
    LINK_IRQ_RESTORE(f);
    return held;
}

void link_host_owner_exit(int owner)
{
    unsigned int f;
    int i;
    f = LINK_IRQ_SAVE();
    for (i = 0; i < LINK_HANDLES; i++) {
        if (link_h[i].state != LINK_H_FREE && link_h[i].owner == owner)
            link_free_handle(&link_h[i], i);
    }
    LINK_IRQ_RESTORE(f);
}

