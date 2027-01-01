#include "media_int.h"

u8 *mq_room(MQueue *q, u32 n)
{
    if (q->mw == q->mcap && q->mr) {
        q->mw -= q->mr;
        memmove(q->mk, q->mk + q->mr, q->mw * sizeof(MMark));
        q->mr = 0;
    }
    if (q->mw == q->mcap || n > q->cap - (q->w - q->r)) return 0;
    if (n > q->cap - q->w) {
        q->w -= q->r;
        memmove(q->base, q->base + q->r, q->w);
        for (u32 i = q->mr; i < q->mw; i++) q->mk[i].off -= q->r;
        q->r = 0;
    }
    return q->base + q->w;
}

int mq_grow(MQueue *q)
{
    if (q->mw == q->mcap) {
        MMark *p = realloc(q->mk, 2 * q->mcap * sizeof(MMark));
        if (!p) return OS32_ERR_NOSPC;
        q->mk = p;
        q->mcap *= 2;
    } else {
        u8 *p = realloc(q->base, 2 * q->cap + 8);
        if (!p) return OS32_ERR_NOSPC;
        q->base = p;
        q->cap *= 2;
    }
    return 0;
}

void mq_put(MQueue *q, u32 n, s64 pts, u32 flags)
{
    q->mk[q->mw++] = (MMark){q->w, n, pts, 0, flags & 1, (flags >> 1) & 1, (flags >> 2) & 1, 0};
    q->w += n;
}

void mq_eat(MQueue *q, u32 bytes)
{
    q->r += bytes;
    while (q->mr < q->mw) {
        MMark *m = &q->mk[q->mr];
        if (m->off >= q->r) break;
        if (m->off + m->len > q->r) {
            m->len -= q->r - m->off;
            m->off = q->r;
            break;
        }
        q->mr++;
    }
    if (q->r == q->w) q->r = q->w = q->mr = q->mw = 0;
}

void mq_finish(MQueue *q)
{
    if (q->base) __builtin_memset(q->base + q->w, 0, 8);
    q->eof = 1;
}
