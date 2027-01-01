#include "mpeg_int.h"

static inline u32 ld(const u8 *p) { u32 v = 0; __builtin_memcpy(&v, p, 4); return v; }
static inline void st(u8 *p, u32 v) { __builtin_memcpy(p, &v, 4); }
#define AVG(a, b) (((a) | (b)) - ((((a) ^ (b)) & 0xfefefefeu) >> 1))
#define M03 0x03030303u
#define M3F 0x3f3f3f3fu

/* mode: bit0 = 横の半画素、bit1 = 縦の半画素、bit2 = dst と平均。w は 4 の倍数のバイト数。 */
static void mc_c(u8 *d, u32 ds, const u8 *s, u32 ss, u32 w, u32 h, u32 mode, u32 step)
{
    u32 avg = mode & 4;
    switch (mode & 3) {
    case 0:
        for (; h; h--, d += ds, s += ss)
            for (u32 x = 0; x < w; x += 4) {
                u32 p = ld(s + x);
                if (avg) { u32 q = ld(d + x); p = AVG(p, q); }
                st(d + x, p);
            }
        break;
    case 1: case 2: {
        u32 off = (mode & 3) == 1 ? step : ss;
        for (; h; h--, d += ds, s += ss)
            for (u32 x = 0; x < w; x += 4) {
                u32 a = ld(s + x), b = ld(s + x + off), p = AVG(a, b);
                if (avg) { u32 q = ld(d + x); p = AVG(p, q); }
                st(d + x, p);
            }
        break;
    }
    default:
        for (; h; h--, d += ds, s += ss)
            for (u32 x = 0; x < w; x += 4) {
                u32 a = ld(s + x), b = ld(s + x + step), c = ld(s + x + ss), e = ld(s + x + ss + step);
                u32 lo = (a & M03) + (b & M03) + (c & M03) + (e & M03) + 0x02020202u;
                u32 p = ((a >> 2) & M3F) + ((b >> 2) & M3F) + ((c >> 2) & M3F) + ((e >> 2) & M3F) + ((lo >> 2) & M03);
                if (avg) { u32 q = ld(d + x); p = AVG(p, q); }
                st(d + x, p);
            }
    }
}

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define LANE(k) (8 * (k))
#else
#define LANE(k) (24 - 8 * (k))
#endif
/* 4 画素を 32 bit で読み、語の中で足して切り、32 bit で書く。rb があれば (ra, rb) の交互 (NV12 の色差)。 */
static inline u32 clip8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
#define ADD4(p, a, b, c, e) (clip8((a) + (int)((p) >> LANE(0) & 255)) << LANE(0) | clip8((b) + (int)((p) >> LANE(1) & 255)) << LANE(1) | \
                             clip8((c) + (int)((p) >> LANE(2) & 255)) << LANE(2) | clip8((e) + (int)((p) >> LANE(3) & 255)) << LANE(3))
static void add_c(u8 *d, u32 ds, const short *ra, const short *rb, u32 pred)
{
    for (u32 j = 0; j < 8; j++, d += ds, ra += 8) {
        if (!rb) {
            u32 p = pred ? ld(d) : 0, q = pred ? ld(d + 4) : 0;
            st(d, ADD4(p, ra[0], ra[1], ra[2], ra[3]));
            st(d + 4, ADD4(q, ra[4], ra[5], ra[6], ra[7]));
            continue;
        }
        for (u32 w = 0; w < 4; w++) {
            u32 p = pred ? ld(d + 4 * w) : 0;
            st(d + 4 * w, ADD4(p, ra[2*w], rb[2*w], ra[2*w+1], rb[2*w+1]));
        }
        rb += 8;
    }
}

static void mc(u8 *d, u32 ds, const u8 *s, u32 ss, u32 w, u32 h, u32 mode, u32 step)
{
    if (!mpeg_mc_fast(d, ds, s, ss, w, h, mode, step)) mc_c(d, ds, s, ss, w, h, mode, step);
}

static u32 edge_word(const u8 *p, u32 step)
{
    if (step == 1) return *p * 0x01010101u;
    unsigned short pair;
    __builtin_memcpy(&pair, p, 2);
    return pair * 0x00010001u;
}

/* 1 口。絵の外にかかる時だけ、端を重ねた控えを作る (規格の外の動き)。 */
static int tap_run(u8 *d, u32 ds, const struct mpeg_view *v, const GFX2_MpegTap *t, int field,
                    int x0, int y0, u32 wpix, u32 h, int chroma, u32 mode)
{
    int dx = chroma ? t->dx / 2 : t->dx, dy = chroma ? t->dy / 2 : t->dy;
    int sx = x0 + (dx >> 1), sy = y0 + (dy >> 1);
    u32 hx = dx & 1, hy = dy & 1, step = v->step;
    u32 parity = field ? t->parity : 0, mul = field ? 2 : 1;
    int height = field ? (int)(v->h + 1 - parity) / 2 : (int)v->h;
    u32 ss = v->pitch * mul;
    mode |= hx | hy << 1;
    if (sx >= 0 && sx + (int)wpix + (int)hx <= (int)v->w && sy >= 0 && sy + (int)h + (int)hy <= height) {
        mc(d, ds, v->base + (sy * mul + parity) * v->pitch + sx * step, ss, wpix * step, h, mode, step);
        return 1;
    }
    if (wpix > (chroma ? 8u : 16u)) return 0;
    u8 pad[17][44];
    u32 n = wpix + hx;
    int lo = sx < 0 ? -sx : 0, hi = sx + (int)n > (int)v->w ? sx + (int)n - (int)v->w : 0;
    if (lo > (int)n) lo = n;
    if (hi > (int)n) hi = n;
    for (u32 j = 0; j < h + hy; j++) {
        int y = sy + (int)j;
        y = y < 0 ? 0 : y >= height ? height - 1 : y;
        const u8 *row = v->base + (y * mul + parity) * v->pitch;
        u8 *p = pad[j];
        u32 left = edge_word(row, step);
        u32 right = edge_word(row + (v->w - 1) * step, step);
        u32 at = 0, mid = (n - lo - hi) * step;
        for (; at < (u32)lo * step; at += 4) st(p + at, left);
        at = lo * step;
        const u8 *src = row + (mid ? (sx + lo) * (int)step : 0);
        u32 i = 0;
        for (; i + 4 <= mid; i += 4) st(p + at + i, ld(src + i));
        for (; i < mid; i++) p[at + i] = src[i];          /* 端の半端 */
        at += mid;
        for (u32 k = 0; k < (u32)hi * step; k += 4) st(p + at + k, right);
    }
    mc(d, ds, pad[0], sizeof(pad[0]), wpix * step, h, mode, step);
    return 1;
}

static int same_tap(const GFX2_MpegItem *a, const GFX2_MpegItem *b)
{
    const GFX2_MpegTap *x = &a->tap[0][0], *y = &b->tap[0][0];
    return a->mby == b->mby && a->mbx + 1 == b->mbx && !b->cbp && b->pred == a->pred &&
           !b->tap[0][1].ref && x->ref == y->ref && x->parity == y->parity &&
           x->dx == y->dx && x->dy == y->dy;
}

unsigned long long mbox_t[3][4][MB_N];
u32 mbox_pic[3][4], mbox_v, mbox_type;

void mpeg_cpu(const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, const u32 *level,
              struct mpeg_view views[3][3])
{
    u32 pic = head->picture;
    int nv12 = head->dst.fmt == GFX2_VIDEO_FMT_NV12, yv12 = head->dst.fmt == GFX2_VIDEO_FMT_YV12;
    u32 groups = nv12 ? 2 : 3;
    for (u32 i = 0; i < n;) {
        const GFX2_MpegItem *c = &mb[i];
        u32 parts = mpeg_parts(head, c), run = 1;
        int field = c->pred != GFX2_MPEG_PRED_FRAME;
        int direct = parts == 1 && !c->cbp && !c->tap[0][1].ref;
        if (direct) while (i + run < n && same_tap(&mb[i + run - 1], &mb[i + run])) run++;
        const u32 *lv[6];
        for (u32 b = 0; b < 6; b++) { lv[b] = level; if (c->n[b]) level += c->n[b]; }
        for (u32 g = 0; g < groups; g++) {
            u32 plane = g;
            if (g && yv12) plane = 3 - g;
            const struct mpeg_view *dv = &views[0][plane];
            u32 step = dv->step, W = g ? 8 : 16, H = g ? 8 : 16, wb = W * step;
            int x0 = W * c->mbx, y0 = H * c->mby;
            u32 dstride = pic ? 2 * dv->pitch : dv->pitch;
            u8 *dbase = dv->base + (pic ? 2 * y0 + pic - 1 : y0) * dv->pitch + x0 * step;
            u32 tb = mbox_tb();
            if (direct) {
                const GFX2_MpegTap *t = &c->tap[0][0];
                if (!tap_run(dbase, dstride, &views[t->ref][plane], t, field, x0, y0, W * run, H, g != 0, 0))
                    for (u32 m = 0; m < run; m++)
                        tap_run(dbase + m * wb, dstride, &views[t->ref][plane], t, field, x0 + m * W, y0, W, H, g != 0, 0);
                MBOX(MB_OUT, tb);
                continue;
            }
            /* PowerPC の GCC は引数の多い関数を呼ぶ関数のスタック変数を 8 B までしか揃えない。 */
            static u8 temp[16 * 16] __attribute__((aligned(16)));
            for (u32 k = 0; k < parts; k++) {
                int split = c->pred == GFX2_MPEG_PRED_SPLIT16X8, weave = field && !pic;
                u32 h = split || weave ? H / 2 : H;
                u8 *td = temp + (weave ? k : split ? k * h : 0) * 16;
                u32 ts = weave ? 32 : 16;
                int yorg = weave ? y0 / 2 : y0 + (split ? (int)(k * h) : 0);
                for (u32 j = 0; j < 2; j++) {
                    const GFX2_MpegTap *t = &c->tap[k][j];
                    if (!t->ref) continue;
                    tap_run(td, ts, &views[t->ref][plane], t, field, x0, yorg, W, h, g != 0, j ? 4 : 0);
                }
            }
            MBOX(MB_TAP, tb);
            static const short none[64];
            if (g && nv12) {
                if (c->n[4] || c->n[5]) {
                    short rc[2][64] __attribute__((aligned(16)));
                    for (u32 q = 0; q < 2; q++)
                        if (c->n[4 + q]) mpeg_residual(head, c, 4 + q, lv[4 + q], rc[q]);
                    add_c(temp, 16, c->n[4] ? rc[0] : none, c->n[5] ? rc[1] : none, c->pred);
                }
            } else {
                u32 first = g ? g + 3 : 0, last = g ? g + 4 : 4;
                for (u32 b = first; b < last; b++) {
                    short res[64] __attribute__((aligned(16)));
                    if (!c->n[b]) continue;
                    tb = mbox_tb();
                    mpeg_residual(head, c, b, lv[b], res);
                    MBOX(MB_RES, tb);
                    tb = mbox_tb();
                    u8 *td = temp + (b < 4 ? (b & 1) * 8 : 0);
                    u32 ts = 16;
                    if (b < 4 && !pic && c->dct) { td += (b / 2) * 16; ts = 32; }
                    else if (b < 4) td += (b / 2) * 8 * 16;
                    if (!mpeg_add_fast(td, ts, res, c->pred)) add_c(td, ts, res, NULL, c->pred);
                    MBOX(MB_ADD, tb);
                }
            }
            tb = mbox_tb();
            mc(dbase, dstride, temp, 16, wb, H, 0, 1);
            MBOX(MB_OUT, tb);
        }
        i += run;
    }
}
