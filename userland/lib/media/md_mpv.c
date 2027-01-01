/* 表は pl_mpeg (MIT、Dominic Szablewski) を引き、流れは同作の plm_video_decode_slice・plm_video_decode_macroblock・plm_video_decode_motion_vector・plm_video_decode_block を手本にした。 */
#include "mpv_vlc.h"
#include "gfx/v2/mpeg_int.h"

typedef struct {
    GFX2_MpegHead head;
    u32 start, count;
    const u32 *level;
    int type;
} Part;

typedef struct {
    Part part[2];
    int parts;
    MVout *vo;
    MStream *s;
    MpvTable vlc[MPV_TREES];
    MpvNode intra[256]; /* B-15, two branches per internal node */
    const u8 *scan, *order;
    u8 mpeg1, full[2];
    u8 top_first, frame_only, conceal, nonlinear, intra_vlc;
    GFX2_MpegHead head;
    GFX2_MpegItem *item;
    u32 *level, *next;
    u32 cols, rows, count;
    int type, scale, dc[3], fcode[2][2];
    u8 have, end, broken, nref, bwd, ret;
    s64 pts, prev, bwd_pts;
    MFrame out;
} Mpv;

static void defaults(Mpv *d)
{
    memcpy(d->head.matrix[0], mpv_plm_tree(MPV_MATRIX), 64);
    memset(d->head.matrix[1], 16, 64);
}

static void mpv_close(void *ctx)
{
    Mpv *d = ctx;
    free(d->item);
    free(d->level);
    free(d);
}

static int mpv_open(Media *m, MStream *s, void **out)
{
    Mpv *d = calloc(1, sizeof(*d));
    if (!d) return OS32_ERR_NOSPC;
    d->vo = &m->vo;
    d->s = s;
    d->cols = (s->w + 15) / 16;
    d->rows = s->ilace ? 2 * ((s->h + 31) / 32) : (s->h + 15) / 16;
    u32 n = d->cols * d->rows;
    d->item = malloc(n * sizeof(*d->item));
    d->level = malloc(n * 384 * sizeof(*d->level));
    if (!d->item || !d->level) {
        mpv_close(d);
        return OS32_ERR_NOSPC;
    }
    mpv_expand(d->vlc, d->intra);
    d->scan = (const u8 *)mpv_plm_tree(MPV_SCAN);
    d->mpeg1 = s->codec == MC_MPEG1;
    if (d->mpeg1) {
        d->frame_only = 1;
        d->order = d->scan;
        d->head.flags = GFX2_MPEG_HEAD_MPEG1;
    }
    defaults(d);
    *out = d;
    return 0;
}

static void matrices(Mpv *d, MpvBits *b, int count)
{
    for (int i = 0; i < count; i++) {
        if (!mpv_read(b, 1)) continue;
        if (i >= 2) {
            b->pos += 512;
            if (b->pos > b->end) b->bad = 1;
            continue;
        }
        for (int j = 0; j < 64; j++)
            d->head.matrix[i][d->scan[j]] = mpv_read(b, 8);
    }
}

static void reset_dc(Mpv *d)
{
    d->dc[0] = d->dc[1] = d->dc[2] = 128 << d->head.dc_precision;
}

static int blocks(Mpv *d, MpvBits *b, GFX2_MpegItem *it)
{
    int table = !it->pred && d->intra_vlc ? MPV_INTRA : MPV_COEFF;
    for (int i = 0; i < 6; i++) {
        if (!(it->cbp & (32 >> i))) continue;
        int *dc = NULL;
        if (!it->pred) {
            dc = &d->dc[i < 4 ? 0 : i - 3];
            int size = mpv_dc(b, i >= 4);
            if (size) {
                int v = mpv_read(b, size);
                *dc += v < (1 << (size - 1)) ? v + 1 - (1 << size) : v;
            }
        }
        int n = mpv_block(b, &d->vlc[table], d->order, d->mpeg1, dc, d->next);
        if (!n) return 0;
        it->n[i] = n;
        d->next += n;
    }
    return 1;
}

/* H.262 Fig. 7-3 and Table 7-6. Matrix loading always uses zigzag. */
static const u8 alternate[64] = {
    0,8,16,24,1,9,2,10,17,25,32,40,48,56,57,49,
    41,33,26,18,3,11,4,12,19,27,34,42,50,58,35,43,
    51,59,20,28,5,13,6,14,21,29,36,44,52,60,37,45,
    53,61,22,30,7,15,23,31,38,46,54,62,39,47,55,63
};

static int scale(Mpv *d, MpvBits *b)
{
    static const u8 nonlinear[] = {
        0,1,2,3,4,5,6,7,8,10,12,14,16,18,20,22,
        24,28,32,36,40,44,48,52,56,64,72,80,88,96,104,112
    };
    int code = mpv_read(b, 5);
    return d->nonlinear ? nonlinear[code] : 2 * code;
}

typedef struct { int x, y; } Vector;

static int reference(Mpv *d, int dir, int parity)
{
    int own = (int)d->head.picture - 1;
    if (d->type == MPV_P && d->parts == 2 && parity != own) return 2;
    return dir + 1;
}

static int dmvector(MpvBits *b)
{
    if (!mpv_read(b, 1)) return 0;
    return mpv_read(b, 1) ? -1 : 1;
}

static int half(int a)
{
    return (a + (a > 0)) >> 1;
}

/* H.262 §7.6. Each parity also samples the opposite field. */
static void dual_prime(Mpv *d, GFX2_MpegItem *it, int x, int y, int dx, int dy)
{
    int field = d->head.picture != 0;
    for (int k = 0; k < (field ? 1 : 2); k++) {
        int own = field ? (int)d->head.picture - 1 : k;
        int m = field || k != d->top_first ? 1 : 3;
        it->tap[k][0] = (GFX2_MpegTap){1, own, x, y};
        it->tap[k][1] = (GFX2_MpegTap){reference(d, 0, own ^ 1), own ^ 1,
                                      half(m*x) + dx, half(m*y) + dy + (own ? 1 : -1)};
    }
}

/* PMV is in picture units. Only frame pictures scale field vectors. */
static void vectors(Mpv *d, MpvBits *b, Vector mv[2], int dir,
                    int pred, GFX2_MpegItem *it, int tap)
{
    int dual = pred == GFX2_MPEG_PRED_DUAL_PRIME;
    int scale_y = !d->head.picture && pred != GFX2_MPEG_PRED_FRAME;
    int pair = pred == GFX2_MPEG_PRED_SPLIT16X8 || (scale_y && !dual);
    for (int k = 0; k <= pair; k++) {
        int parity = !dual && pred != GFX2_MPEG_PRED_FRAME ? mpv_read(b, 1) : 0;
        int x = mpv_motion(b, &d->vlc[MPV_MOVE], d->fcode[dir][0], mv[k].x);
        int dx = dual ? dmvector(b) : 0;
        int y = mpv_motion(b, &d->vlc[MPV_MOVE], d->fcode[dir][1], mv[k].y >> scale_y);
        mv[k] = (Vector){x, scale_y ? 2*y : y};
        if (dual) dual_prime(d, it, x, y, dx, dmvector(b));
        else if (it) it->tap[k][tap] = (GFX2_MpegTap){reference(d, dir, parity), parity, x, y};
    }
    if (!pair) mv[1] = mv[0];
}

static int slice(Mpv *d, MpvBits *b, u32 row)
{
    int field = d->head.picture != 0;
    if (row >= (d->rows >> field)) return 0;
    u32 start = d->part[d->parts-1].start;
    u32 base = start + row * d->cols;
    u32 limit = d->mpeg1 ? start + d->cols * d->rows : base + d->cols;
    int first = 1, direction = 0;
    Vector mv[2][2] = {0};
    reset_dc(d);
    d->scale = scale(d, b);
    while (mpv_read(b, 1)) mpv_read(b, 8);
    do {
        int inc, skip = 0;
        do {
            inc = mpv_symbol(b, &d->vlc[MPV_ADDR]);
            if (inc == 35) skip += 33;
        } while (inc == 35 || (d->mpeg1 && inc == 34));
        if (inc < 1 || inc > 33) return 0;
        skip += inc - 1;
        if (first) {
            if (base + skip != d->count) return 0;
            first = skip = 0;
        }
        if (d->count + skip >= limit ||
            (skip && (d->type == MPV_I || (d->type == MPV_B && !direction)))) return 0;
        for (; skip >= 0; skip--) {
            GFX2_MpegItem *it = d->item + d->count;
            int flags = 0;
            int pred = field ? GFX2_MPEG_PRED_FIELD : GFX2_MPEG_PRED_FRAME;
            it->dct = field;
            if (!skip) {
                flags = mpv_symbol(b, &d->vlc[d->type]);
                direction = flags & 12;
                if (field || !d->frame_only) {
                    if (direction) {
                        int motion = mpv_read(b, 2);
                        if (!motion || (motion == 3 && d->type != MPV_P)) return 0;
                        if (motion == 3) pred = GFX2_MPEG_PRED_DUAL_PRIME;
                        else if (motion == 1) pred = GFX2_MPEG_PRED_FIELD;
                        else if (field) pred = GFX2_MPEG_PRED_SPLIT16X8;
                    }
                    if (!field && (flags & 3)) it->dct = mpv_read(b, 1);
                }
                if (flags & 16) d->scale = scale(d, b);
                if (!flags || !d->scale) return 0;
            }
            u32 at = d->count - start;
            it->mbx = at % d->cols;
            it->mby = at / d->cols;
            it->scale = d->scale;
            if (flags & 1) {
                if (d->conceal) {
                    vectors(d, b, mv[0], 0, pred, NULL, 0);
                    if (!mpv_read(b, 1)) return 0;
                } else {
                    mv[0][0] = mv[0][1] = mv[1][0] = mv[1][1] = (Vector){0};
                }
                it->cbp = 63;
            } else {
                reset_dc(d);
                it->pred = pred;
                if (d->type == MPV_P && !(flags & 8)) {
                    direction = 8;
                    mv[0][0] = mv[0][1] = (Vector){0};
                }
                int tap = 0;
                for (int i = 0; i < 2; i++) {
                    if (!(direction & (8 >> i))) continue;
                    if (flags & (8 >> i))
                        vectors(d, b, mv[i], i, pred, it, tap);
                    else
                        it->tap[0][tap] = (GFX2_MpegTap){i+1, field ? d->head.picture-1 : 0, mv[i][0].x, mv[i][0].y};
                    tap++;
                }
                if (flags & 2) it->cbp = mpv_symbol(b, &d->vlc[MPV_PATTERN]);
            }
            if (b->bad || !blocks(d, b, it)) return 0;
            d->count++;
        }
    } while (b->pos < b->end && mpv_peek(b, 23));
    return !b->bad;
}

static void head1(Mpv *d, MpvBits *b)
{
    b->pos = 29;
    d->full[0] = d->full[1] = 0;
    for (int i = 0; i < d->type - MPV_I; i++) {
        d->full[i] = mpv_read(b, 1);
        d->fcode[i][0] = d->fcode[i][1] = mpv_read(b, 3);
    }
}

static int mpv_put(void *ctx, const MUnit *u)
{
    Mpv *d = ctx;
    if (d->have) return 1;
    if (!u) {
        d->end = 1;
        return 0;
    }
    d->next = d->level;
    d->count = 0;
    d->type = 0;
    d->parts = 0;
    Part *part = NULL;
    int ready = 0;
    u32 pos = 0;
    while ((pos = start_code(u->p, u->n, pos)) < u->n) {
        int code = u->p[pos+3];
        pos += 4;
        MpvBits bits = {u->p + pos, 0, (u->n - pos) * 8, 0};
        MpvBits *b = &bits;
        if (code == 0xb3) {
            u32 w = mpv_read(b, 12), h = mpv_read(b, 12);
            if (w != (d->s->w & 4095) || h != (d->s->h & 4095)) return OS32_ERR_NOSYS;
            b->pos = 62;
            defaults(d);
            matrices(d, b, 2);
        } else if (!code) {
            b->pos = 10;
            d->type = mpv_read(b, 3);
            if (d->type < MPV_I || d->type > MPV_B) goto broken;
            if (part) {
                if (d->parts == 2 || part->count != d->cols * d->rows / 2 ||
                    !part->head.picture ||
                    (part->type != d->type && !(part->type == MPV_I && d->type == MPV_P)))
                    goto broken;
            } else if (d->type == MPV_I) d->broken = 0;
            if (d->broken || (!part && d->type == MPV_P && !d->nref) ||
                (d->type == MPV_B && d->nref < 2)) return 0;
            if (!part) memset(d->item, 0, d->cols * d->rows * sizeof(*d->item));
            part = &d->part[d->parts++];
            part->start = d->count;
            part->count = 0;
            part->type = d->type;
            part->level = d->next;
            ready = 0;
            if (d->mpeg1) {
                head1(d, b);
                ready = 1;
            }
        } else if (code == 0xb5) {
            int id = mpv_read(b, 4);
            if (id == 1) {
                b->pos += 8;
                if (mpv_read(b, 1) == d->s->ilace || mpv_read(b, 2) != 1 ||
                    mpv_read(b, 2) != d->s->w >> 12 || mpv_read(b, 2) != d->s->h >> 12)
                    return OS32_ERR_NOSYS;
                b->pos = 48;
            } else if (id == 3) matrices(d, b, 4);
            else if (id == 8) {
                for (int i = 0; i < 2; i++)
                    for (int j = 0; j < 2; j++) d->fcode[i][j] = mpv_read(b, 4);
                d->head.dc_precision = mpv_read(b, 2);
                int picture = mpv_read(b, 2);
                if (picture != 3 && !d->s->ilace) return OS32_ERR_NOSYS;
                if (!picture || (part && part->count)) goto broken;
                d->head.picture = picture == 3 ? 0 : picture;
                if (d->parts == 2 && d->head.picture + d->part[0].head.picture != 3)
                    goto broken;
                d->top_first = mpv_read(b, 1);
                d->frame_only = mpv_read(b, 1);
                d->conceal = mpv_read(b, 1);
                d->nonlinear = mpv_read(b, 1);
                d->intra_vlc = mpv_read(b, 1);
                d->order = mpv_read(b, 1) ? alternate : d->scan;
                ready = 1;
            } else if (id == 5 || id == 9 || id == 10) return OS32_ERR_NOSYS;
        } else if (code <= 0xaf) {
            if (!ready || !d->type) goto broken;
            if (!part->count) part->head = d->head;
            int rc = slice(d, b, code - 1);
            if (rc < 0) return rc;
            if (!rc) goto broken;
            part->count = d->count - part->start;
            if (d->vo->dec == 2 && d->vo->pump && sndl_pump()) return OS32_ERR_IO;
        }
        if (b->bad || b->pos > b->end) goto broken;
        pos += (b->pos + 7) / 8;
    }
    if (d->count != d->cols * d->rows) goto broken;
    if (d->full[0] || d->full[1]) {
        for (u32 i = 0; i < d->count; i++) {
            for (int j = 0; j < 2; j++) {
                GFX2_MpegTap *t = &d->item[i].tap[0][j];
                if (!t->ref || !d->full[t->ref - 1]) continue;
                t->dx *= 2;
                t->dy *= 2;
            }
        }
    }
    d->have = 1;
    d->pts = u->pts;
    d->prev = u->prev;
    return 0;
broken:
    d->broken = 1;
    d->nref = 0;
    return 0;
}

static int frame(Mpv *d, MFrame **out, int index, s64 pts)
{
    d->out.vf = &d->vo->fa[index].frame;
    d->out.pts = pts;
    *out = &d->out;
    return 1;
}

static int mpv_get(void *ctx, MFrame **out)
{
    Mpv *d = ctx;
    if (!d->have) {
        if (!d->end || !d->nref || d->ret) return 0;
        d->ret = 1;
        return frame(d, out, d->bwd, d->s->hold_pts != MP_NOPTS ? d->s->hold_pts : d->s->disp);
    }
    int old = d->bwd, is_b = d->type == MPV_B;
    int dst = is_b ? 2 : d->nref ? old ^ 1 : 0;
    GFX2_VideoAllocation *fa = d->vo->fa;
    for (int k = 0; k < d->parts; k++) {
        Part *p = &d->part[k];
        GFX2_MpegHead *h = &p->head;
        h->dst = fa[dst].frame;
        h->src[0] = is_b ? fa[old ^ 1].frame :
                    p->type == MPV_P ? fa[dst ^ 1].frame : (GFX2_VideoFrame){0};
        h->src[1] = is_b ? fa[old].frame :
                    k && p->type == MPV_P ? fa[dst].frame : (GFX2_VideoFrame){0};
        int cpu = d->vo->dec == 2;
        static u32 pictures;      /* THROWAWAY */
        mbox_v = pictures++ & 1;
        mbox_type = !!h->src[0].fmt + !!h->src[1].fmt;
        mbox_pic[mbox_type][mbox_v]++;
        int rc = cpu ? mpeg_cpu_begin(d->vo->g, h) : 0;
        if (rc < 0) return rc;
        u32 step = cpu ? 4 * d->cols : p->count;
        const u32 *level = p->level;
        for (u32 i = p->start; i < p->start + p->count; i += step) {
            if (i && d->vo->pump && sndl_pump()) {
                rc = OS32_ERR_IO;
                break;
            }
            u32 left = p->start + p->count - i;
            if (step > left) step = left;
            if (cpu) {
                u32 tb = mbox_tb();
                level = mpeg_cpu_run(h, d->item + i, step, level);
                mbox_cpu[mbox_type][mbox_v] += mbox_tb() - tb;
            }
            else rc = gfx2_mpeg_items(d->vo->g, h, d->item + i, step, level);
        }
        if (cpu) mpeg_cpu_end();
        if (rc < 0) return rc;
    }
    d->have = 0;
    if (is_b) return frame(d, out, dst, d->pts);

    int had = d->nref && !d->ret;
    s64 pts = d->prev != MP_NOPTS ? d->prev : d->bwd_pts;
    d->ret = !d->nref;
    d->bwd = dst;
    d->bwd_pts = d->pts;
    if (d->nref < 2) d->nref++;
    if (d->ret) return frame(d, out, dst, d->pts);
    return had ? frame(d, out, old, pts) : 0;
}

static void mpv_flush(void *ctx)
{
    Mpv *d = ctx;
    d->nref = d->have = d->end = d->broken = 0;
}

const MDecoder md_mpv = {
    .codec = MC_MPEG2, .video = 1, .ahead = 1, .open = mpv_open, .put = mpv_put,
    .get = mpv_get, .flush = mpv_flush, .close = mpv_close
};

const MDecoder md_mpv1 = {
    .codec = MC_MPEG1, .video = 1, .ahead = 1, .open = mpv_open, .put = mpv_put,
    .get = mpv_get, .flush = mpv_flush, .close = mpv_close
};
