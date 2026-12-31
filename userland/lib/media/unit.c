#include "media_int.h"

/* A start code can straddle two words. Test the four possible starts
   only in words containing a zero byte. */
u32 start_code(const u8 *p, u32 n, u32 i)
{
    while (i + 4 <= n) {
        uint32_t v;
        __builtin_memcpy(&v, p + i, 4);
        if ((v - 0x01010101u) & ~v & 0x80808080u) {
            for (u32 j = i; j < i + 4 && j + 4 <= n; j++)
                if (!p[j] && !p[j+1] && p[j+2] == 1) return j;
        }
        i += 4;
    }
    return n;
}

u32 mpv_key(const u8 *p, u32 n)
{
    u32 i = start_code(p, n, 0);
    while (i < n && p[i+3] != 0xb3 && p[i+3] != 0xb8)
        i = start_code(p, n, i + 4);
    return i;
}

u32 mpv_fields(const MStream *s, u32 structure, u8 flags)
{
    if (structure == 1 || structure == 2) return 1;
    if (structure == 3 && (flags & 2))
        return s->ilace ? 3 : (flags & 128) ? 6 : 4;
    return 2;
}

static int picture(MStream *s, MUnit *u)
{
    MQueue *q = &s->q;
    const u8 *p = u->p;
    u32 n = u->n, pos = 0, end;
    int gop = 0;
    for (;;) {
        pos = start_code(p, n, pos);
        if (pos == n) return q->eof ? 2 : 0;
        if (!p[pos+3]) break;
        if (p[pos+3] == 0xb8) gop = 1;
        pos += 4;
    }
    if (pos + 6 > n) return q->eof ? 2 : 0;
    u32 fields = 2, second = 0, parity = 0;
    end = pos + 6;
    while ((end = start_code(p, n, end)) < n) {
        u8 code = p[end+3];
        if (code == 0xb3 || code == 0xb8) break;
        if (!code) {
            if (!parity || second) break;
            if (end + 6 > n) {
                if (!q->eof) return 0;
                break;
            }
            if (p[end+4] != p[pos+4] || (p[end+5] ^ p[pos+5]) & 0xc0) break;
            second = end;
        }
        if (code == 0xb5 && end + 8 <= n && p[end+4] >> 4 == 8) {
            u8 flags = p[end+7];
            u32 structure = p[end+6] & 3;
            if (second) {
                if (structure + parity != 3) break;
                parity = 0;
            } else if (structure == 1 || structure == 2) {
                parity = structure;
            } else fields = mpv_fields(s, structure, flags);
        }
        end += 4;
    }
    if (end == n && !q->eof) return 0;
    if (second && parity) end = second;
    u32 type = (p[pos+5] >> 3) & 7;
    u->key = type == 1;
    u->ref = type != 3;
    u->n = u->eat = end;
    u->dur = s->period * fields / 2;
    MMark *mark = q->mk + q->mr;
    while (mark->off + mark->len <= q->r + pos) mark++;
    s64 pts = mark->pts;
    mark->pts = MP_NOPTS;
    if (second && second < end) {
        while (mark->off + mark->len <= q->r + second) mark++;
        mark->pts = MP_NOPTS;
    }
    if (pts != MP_NOPTS) pts += s->shift;
    int first = !s->held;
    u->prev = MP_NOPTS;
    s64 next = s->disp;
    if (u->ref) {
        /* Intervening B pictures now give the previous reference its exact time. */
        if (s->held) {
            if (s->hold_pts != MP_NOPTS) s->disp = s->hold_pts;
            u->prev = s->disp;
            s->disp += s->hold_dur;
        }
        u32 tr = p[pos+4] * 4 + (p[pos+5] >> 6);
        u32 nb = first || gop ? tr : (tr - s->tr_ref - 1) & 1023;
        if (nb > 63) nb = 0;  /* A cut stream can lose its GOP header. */
        if (first && pts != MP_NOPTS) s->disp = pts - nb * s->period;
        next = s->disp + nb * s->period;
        s->tr_ref = tr;
    }
    /* A joined stream can jump either way while the audio clock continues. */
    if (!first && pts != MP_NOPTS && (pts < next - 1000000 || pts > next + 1000000)) {
        s->shift += next - pts;
        pts = next;
    }
    u->pts = pts != MP_NOPTS ? pts : next;
    if (u->ref) {
        s->hold_pts = pts;
        s->hold_dur = u->dur;
        s->held = 1;
    } else s->disp = u->pts + u->dur;
    return 1;
}

/* Length-prefixed samples, or start codes for Annex B. -1 ends the sample, 0 is an empty NAL. */
int h264_nal(const u8 *p, u32 n, u32 width, u32 *at, const u8 **nal)
{
    u32 i = *at, size = 0;
    if (width) {
        if (n - i < width) return -1;
        for (u32 j = 0; j < width; j++) size = size * 256 + p[i++];
        if (size > n - i) return -1;
        *at = i + size;
    } else {
        i = start_code(p, n, i);
        if (i == n) return -1;
        i += 3;
        *at = start_code(p, n, i);
        size = *at - i;
    }
    *nal = p + i;
    return size;
}

static void h264_flags(MStream *s, MUnit *u)
{
    const u8 *p;
    int first = 1;
    u32 at = 0;
    int n;
    while ((n = h264_nal(u->p, u->n, s->nal_len, &at, &p)) >= 0) {
        if (!n) continue;
        u32 type = *p & 31;
        if (type == 5) u->key = 1;
        if (first && (type == 1 || type == 5)) {
            u->ref = (*p & 96) != 0;
            first = 0;
        }
    }
    if (u->pts == MP_NOPTS) u->pts = s->disp;
    u->dur = s->period;
    s->disp = u->pts + s->period;
}

int media_unit(MStream *s, MUnit *u)
{
    MQueue *q = &s->q;
    if (q->r == q->w) return q->eof ? 2 : 0;
    *u = (MUnit){.p = q->base + q->r, .n = q->w - q->r, .pts = q->mk[q->mr].pts};
    if (s->cut == 3) u->n = u->eat = q->mk[q->mr].len;
    if (s->codec == MC_H264) h264_flags(s, u);
    return s->cut == 1 ? picture(s, u) : 1;
}
