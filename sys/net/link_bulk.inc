/* LAN_STREAM_DESIGN §2. One stream survives successive foreground calls. */
#include "bulk_wire.h"
#include "net_eth.h"

enum { XS_IDLE, XS_OPENING, XS_RUN };
static struct link_xs {
    u8 state;            /* XS_IDLE / XS_OPENING / XS_RUN */
    u8 kind, oflags, shift, ra;   /* shift: 0 = バイト、9 = セクタ。ra: 先読みの枚数 (4 か 16) */
    u8 tries, hole_sent, reopened, opened, pending, wide; u16 name_len;
    u64 org;
    u32 rid, pos_app, pos_rx, grant, end;  /* 読み: 読み手の次 / 順に受けた次。書き: 送る次 / 確認済み */
    u32 size_lo, size_hi, mtime_lo, mtime_hi; i32 status;
    u32 due_us, rto_us;
    u8 *buf; u32 want, done;      /* 付いている読み手・書き手 (buf=0: 居ない) */
    u32 pf_head, pf_len;          /* 読みだけ。pf は [pos_app, pos_rx) のバイト */
    char name[255];
    u8 pf[XS_PF_BYTES];
} xs;

/* LGY-98 uses five pages per DATA. GEM and 82557 report fixed slots. */
static u32 xs_window(void)
{
    u32 bytes = net_rx_credit_bytes();
    u32 frames = bytes / ETH_FRAME_MAX;
    if (!net_rx_fixed_frames()) {
        u32 pages = bytes / LINK_PAGE_BYTES;
        frames = pages > LINK_CREDIT_MARGIN ? (pages - LINK_CREDIT_MARGIN) / 5 : 0;
    }
    return frames < XS_PF_FRAMES ? frames : XS_PF_FRAMES;
}

static u32 xs_now(void)
{
    unsigned f = LINK_IRQ_SAVE();
    u32 lo, hi;
    int rc = io_clock_us(&lo, &hi);
    LINK_IRQ_RESTORE(f);
    return rc ? link_platform_now() * 10000u : lo;
}

static void xs_progress(void)
{
    xs.tries = xs.hole_sent = xs.pending = 0;
    xs.rto_us = 30000;
    xs.due_us = xs_now() + xs.rto_us;
}

static u32 xs_min(u32 a, u32 b) { return a < b ? a : b; }

static u32 xs_limit(void)
{
    u32 unit = XS_DATA_BYTES >> xs.shift;
    u32 cap = XS_PF_BYTES >> xs.shift;
    u32 left = (xs.want - xs.done) >> xs.shift;
    u32 ahead = xs_min(cap, xs_min(left, cap) + xs.ra * unit);
    u32 room = xs_min(xs_window() * unit, U32_MAX - xs.pos_rx);
    u32 limit = xs.pos_app + xs_min(ahead, U32_MAX - xs.pos_app);
    limit = xs_min(xs.end, xs_min(limit, xs.pos_rx + room));
    return limit > xs.grant ? limit : xs.grant;
}

u32 link_xs_session(void) { return xs_session; }

void link_xs_end(void)
{
    xs.buf = 0;
    xs.want = xs.done = 0;
}

void link_xs_drop(void)
{
    xs.state = XS_IDLE;
    xs.status = OS32_ERR_HOSTDOWN;
    link_xs_end();
}

static void xs_open(u32 pos)
{
    xs_progress();
    xs.state = XS_OPENING;
    xs.pending = 1;
    xs.rid++;
    xs.pos_rx = xs.pos_app = pos;
    xs.end = U32_MAX;
    xs.grant = xs.pf_len = xs.pf_head = 0;
    xs.ra = xs.shift ? 4 : XS_PF_FRAMES;
}

/* Copy directly to the caller before retaining any surplus. */
static u32 xs_deliver(const u8 *src, u32 n)
{
    n = xs_min(n, xs.want - xs.done);
    if (n) kmemcpy(xs.buf + xs.done, src, n);
    xs.done += n;
    xs.pos_app += n >> xs.shift;
    return n;
}

i32 link_xs_begin(const struct link_xs_req *q)
{
    if (!q || !q->name || !q->name_len || q->name_len > sizeof(xs.name) ||
        (q->size && !q->buf) || q->kind < XS_FILE_R || q->kind > XS_FILE_W ||
        (q->kind == XS_IMAGE_R && (q->wide || (q->size & 511))) ||
        (!q->wide && q->pos > U32_MAX - (q->size >> (q->kind == XS_IMAGE_R ? 9 : 0))))
        return OS32_ERR_INVAL;
    if (link_state != LINK_S_UP) return OS32_ERR_AGAIN;
    u64 rel = q->pos - xs.org;
    int same = xs.wide == q->wide && xs.state == XS_RUN && xs.kind == q->kind &&
               xs.name_len == q->name_len && !kstrncmp(xs.name, q->name, q->name_len);
    xs.buf = q->buf;
    xs.want = q->size;
    xs.done = xs.opened = xs.reopened = 0;
    xs.status = 0;
    if (!same || q->reopen || q->pos < xs.org ||
        (q->wide && rel >= 0x80000000u) || (q->kind == XS_FILE_W ?
        (q->oflags & XS_TRUNC) || rel != xs.pos_rx :
        rel < xs.pos_app || rel > xs.pos_rx)) {
        xs.kind = q->kind;
        xs.shift = q->kind == XS_IMAGE_R ? 9 : 0;
        xs.oflags = q->oflags;
        xs.name_len = q->name_len;
        kmemcpy(xs.name, q->name, q->name_len);
        xs.wide = q->wide;
        xs.org = q->wide ? q->pos : 0;
        xs_open(q->pos - xs.org);
    } else {
        xs_progress();
        xs.ra = XS_PF_FRAMES;
        if (xs.kind == XS_FILE_W) xs.pos_app = xs.pos_rx;
        else {
            u32 skip = ((u32)rel - xs.pos_app) << xs.shift;
            xs.pos_app = (u32)rel;
            xs.pf_head = (xs.pf_head + skip) % XS_PF_BYTES;
            xs.pf_len -= skip;
            while (xs.pf_len && xs.done < xs.want) {
                u32 n = xs_deliver(xs.pf + xs.pf_head,
                                   xs_min(xs.pf_len, XS_PF_BYTES - xs.pf_head));
                xs.pf_head = (xs.pf_head + n) % XS_PF_BYTES;
                xs.pf_len -= n;
            }
        }
    }
    return 0;
}

static int xs_complete(void)
{
    return xs.state == XS_RUN && (xs.done == xs.want ||
           (xs.kind != XS_FILE_W && xs.pos_app >= xs.end));
}

i32 link_xs_poll(u32 *done, struct link_xs_info *info)
{
    if (xs.state == XS_IDLE) return xs.status ? xs.status : OS32_ERR_INVAL;
    if (!xs_complete()) return OS32_ERR_AGAIN;
    if (done) *done = xs.done;
    if (info) *info = (struct link_xs_info){ xs.size_lo, xs.size_hi,
                                            xs.mtime_lo, xs.mtime_hi, xs.opened };
    return 0;
}

static void xs_receive(u8 op, u8 flags, u32 rid, u32 seq, u32 ack, const u8 *pl, u16 len)
{
    if (xs.state == XS_IDLE || rid != xs.rid) return;
    if (op == LINK_OP_S_OPENED) {
        const struct xs_opened *o = (const void *)pl;
        i32 status = le32_rd(o->status);
        if (status < 0) {
            if (status == OS32_ERR_STALE && xs.buf && !xs.reopened) {
                xs.reopened = 1;
                xs.oflags &= ~XS_TRUNC;
                xs_open(xs.kind == XS_FILE_W ? xs.pos_rx : xs.pos_app);
            } else {
                xs.state = XS_IDLE;
                xs.status = status;
            }
        } else if (xs.state == XS_OPENING) {
            xs.opened = 1;
            xs.size_lo = le32_rd(o->size_lo);
            xs.size_hi = le32_rd(o->size_hi);
            xs.mtime_lo = le32_rd(o->mtime_lo);
            xs.mtime_hi = le32_rd(o->mtime_hi);
            u64 size = ((u64)xs.size_hi << 32) | xs.size_lo;
            u64 left = size > xs.org ? size - xs.org : 0;
            xs.end = xs.shift ? (xs.size_hi << 23) | (xs.size_lo >> 9) :
                     left > U32_MAX ? U32_MAX : (u32)left;
            if (xs.kind == XS_FILE_W) xs.grant = ack;
            xs.state = XS_RUN;
            xs_progress();
        }
        return;
    }
    if (xs.state != XS_RUN) return;
    if (xs.kind == XS_FILE_W) {
        if (op != LINK_OP_S_WANT || ack < xs.pos_rx) return;
        if (ack > xs.pos_rx) {
            xs.done += ack - xs.pos_rx;
            xs.pos_rx = ack;
            if (xs.pos_app < ack) xs.pos_app = ack;
            xs_progress();
        }
        if (le32_rd(pl) > xs.grant) xs.grant = le32_rd(pl);
        if (flags & XS_F_RESTART) xs.pos_app = ack;
    } else if (op == LINK_OP_S_DATA) {
        if (seq < xs.pos_rx) return;
        if (seq > xs.pos_rx) {
            if (!xs.hole_sent) xs.pending = 1;
            return;
        }
        xs_progress();
        xs.pos_rx += len >> xs.shift;
        if (len < XS_DATA_BYTES) xs.end = xs.pos_rx;
        u32 n = xs_deliver(pl, len);
        u32 tail = (xs.pf_head + xs.pf_len) % XS_PF_BYTES;
        u32 first = xs_min(len - n, XS_PF_BYTES - tail);
        kmemcpy(xs.pf + tail, pl + n, first);
        kmemcpy(xs.pf, pl + n + first, len - n - first);
        xs.pf_len += len - n;
    }
}

/* One attempt per turn. A refused frame remains pending. */
static int link_bulk_one(void)
{
    if (xs.state == XS_IDLE) return 0;
    int write = xs.kind == XS_FILE_W;
    if (xs.state == XS_RUN && !write && !xs.pending && xs.grant >= xs.end && xs_complete())
        return 0;
    if (!xs_complete() && (i32)(xs_now() - xs.due_us) >= 0) {
        if (++xs.tries == 5) { link_resync(); return 0; }
        xs.rto_us *= 2;
        xs.due_us = xs_now() + xs.rto_us;
        if (xs.state == XS_RUN && write) xs.pos_app = xs.pos_rx;
        else xs.pending = 1;
    }
    if (xs.state == XS_OPENING) {
        if (!xs.pending) return 0;
        u8 body[265] = { xs.kind, xs.oflags };
        u16 head = 2;
        if (xs.wide) {
            body[1] |= XS_ORG;
            le32_wr(body + 2, (u32)xs.org);
            le32_wr(body + 6, xs.org >> 32);
            head += 8;
        }
        kmemcpy(body + head, xs.name, xs.name_len);
        u32 grant = write ? 0 : xs_limit();
        if (!link_send(LINK_OP_S_OPEN, 0, xs.pos_app, grant, xs.rid,
                       body, xs.name_len + head)) return -1;
        xs.grant = grant;
        xs.pending = 0;
    } else if (write) {
        u32 offset = xs.done + xs.pos_app - xs.pos_rx;
        if (offset >= xs.want || xs.pos_app >= xs.grant) return 0;
        u32 n = xs_min(XS_DATA_BYTES, xs_min(xs.want - offset, xs.grant - xs.pos_app));
        u8 flags = offset + n == xs.want ? XS_F_PUSH : 0;
        if (!link_send(LINK_OP_S_DATA, flags, xs.pos_app, 0, xs.rid,
                       xs.buf + offset, n)) return -1;
        xs.pos_app += n;
    } else {
        u32 limit = xs_limit();
        if (!xs.pending) {
            if (limit == xs.grant) return 0;
            int stalled = !xs_complete() && xs.grant == xs.pos_rx;
            if (!stalled && limit != xs.end &&
                limit - xs.grant < (4 * XS_DATA_BYTES >> xs.shift)) return 0;
        }
        u8 body[4];
        le32_wr(body, limit);
        if (!link_send(LINK_OP_S_WANT, xs.pending ? XS_F_RESTART : 0,
                       0, xs.pos_rx, xs.rid, body, sizeof(body))) return -1;
        xs.grant = limit;
        if (xs.pending) xs.hole_sent = 1;
        xs.pending = 0;
    }
    return 1;
}
