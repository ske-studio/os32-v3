#include "../media_int.h"

/* The SDK uses long, h264bsd uses int, including on the host. */
#define u32 avc_u32
#define i32 avc_i32
#include "h264bsd_decoder.h"
#undef i32
#undef u32

typedef struct {
    storage_t *st;
    MStream *s;
    MVout *vo;
    unsigned width, height, left, top, id, first, count, head;
    s64 pts[2];
    MFrame frame[2];
    int error;
} Avc;

static Avc *current;

void h264bsd_row(void)
{
    if (current->vo->pump && !current->error && sndl_pump())
        current->error = OS32_ERR_IO;
}

static int dimensions(Avc *d, int opening)
{
    storage_t *st = d->st;
    MStream *s = d->s;
    unsigned w = h264bsdPicWidth(st), h = h264bsdPicHeight(st);
    unsigned crop, x, y, cw, ch;
    h264bsdCroppingParams(st, &crop, &x, &cw, &y, &ch);
    if (!crop) {
        x = y = 0;
        cw = w*16;
        ch = h*16;
    }
    if (!opening)
        return d->width == w*16 && d->height == h*16 && d->left == x &&
               d->top == y && s->w == cw && s->h == ch ? 0 : OS32_ERR_NOSYS;
    if (w*h > 1620) {
        s->why = MW_SIZE;
        return OS32_ERR_NOSYS;
    }
    d->width = w*16;
    d->height = h*16;
    d->left = x;
    d->top = y;
    s->w = cw;
    s->h = ch;
    unsigned a, b;
    h264bsdSampleAspectRatio(st, &a, &b);
    s->par_n = a && b ? a : 1;
    s->par_d = a && b ? b : 1;
    vuiParameters_t *v = st->activeSps->vuiParameters;
    if (!s->period && v && v->timingInfoPresentFlag && v->timeScale)
        s->period = 2000000ULL * v->numUnitsInTick / v->timeScale;
    if (!s->period) s->period = 33333;
    if (!s->fps1000) s->fps1000 = 1000000000 / s->period;
    return 0;
}

static void output(Avc *d)
{
    unsigned id, intra, errors;
    u8 *base;
    while ((base = h264bsdNextOutputPicture(d->st, &id, &intra, &errors))) {
        if (id < d->first || d->count == 2) continue;
        unsigned w = d->width, area = w * d->height;
        unsigned offset = d->top * w + d->left;
        unsigned color = d->top / 2 * (w / 2) + d->left / 2;
        d->frame[(d->head + d->count++) & 1] = (MFrame){
            .pl = {base + offset, base + area + color, base + area + area/4 + color},
            .pitch = {w, w/2, w/2}, .pts = d->pts[id & 1]
        };
    }
}

static int decode(Avc *d, u8 *p, u32 n)
{
    unsigned used, type = *p & 31;
    if (type != 1 && type != 5 && type != 7 && type != 8) return 0;
    while (!p[n-1]) n--;
    do {
        current = d;
        unsigned rc = h264bsdDecode(d->st, p, n, d->id, &used);
        current = NULL;
        if (d->error) return d->error;
        if (rc == H264BSD_MEMALLOC_ERROR) return OS32_ERR_NOSPC;
        if (rc == H264BSD_ERROR || rc == H264BSD_PARAM_SET_ERROR) break;
        if (rc == H264BSD_HDRS_RDY && dimensions(d, 0)) return OS32_ERR_NOSYS;
        if (rc == H264BSD_PIC_RDY) output(d);
    } while (!used);
    return 0;
}

static int headers(Avc *d)
{
    MStream *s = d->s;
    const u8 *p = s->extra, *nal;
    if (s->extra_len < 7) return OS32_ERR_NOSYS;
    u32 at = 6, count = p[5] & 31;
    for (int group = 0; group < 2; group++) {
        if (group) {
            if (at == s->extra_len) return OS32_ERR_NOSYS;
            count = p[at++];
        }
        while (count) {
            int n = h264_nal(p, s->extra_len, 2, &at, &nal);
            if (n < 0) return OS32_ERR_NOSYS;
            count--;
            if (!n) continue;
            /* The reader owns a private copy. Only open consumes it. */
            int rc = decode(d, (u8 *)nal, n);
            if (rc) return rc;
        }
    }
    return 0;
}

static void decoder_close(void *ptr)
{
    Avc *d = ptr;
    h264bsdShutdown(d->st);
    h264bsdFree(d->st);
    free(d);
}

static int decoder_open(Media *m, MStream *s, void **out)
{
    strcpy(m->info.v_name, "H.264");
    s->why = MW_UNKNOWN;
    if (!s->nal_len) return OS32_ERR_NOSYS;
    s->why = MW_PROFILE;
    if (s->extra[1] != 66) return OS32_ERR_NOSYS;
    Avc *d = calloc(1, sizeof(*d));
    if (!d) return OS32_ERR_NOSPC;
    d->s = s;
    d->vo = &m->vo;
    d->st = h264bsdAlloc();
    if (!d->st) {
        free(d);
        return OS32_ERR_NOSPC;
    }
    int rc = h264bsdInit(d->st, 1) ? OS32_ERR_NOSPC : headers(d);
    if (!rc) {
        rc = OS32_ERR_NOSYS;
        for (unsigned i = 0; i < MAX_NUM_SEQ_PARAM_SETS; i++) {
            if (!d->st->sps[i]) continue;
            d->st->activeSps = d->st->sps[i];
            rc = dimensions(d, 1);
            d->st->activeSps = NULL;
            break;
        }
    }
    if (rc) decoder_close(d);
    else {
        s->why = MW_OK;
        *out = d;
    }
    return rc;
}

static int put(void *ptr, const MUnit *u)
{
    Avc *d = ptr;
    if (!u) return 0;
    if (d->error) return d->error;
    d->pts[++d->id & 1] = u->pts;
    const u8 *p;
    u32 at = 0;
    int n;
    while ((n = h264_nal(u->p, u->n, d->s->nal_len, &at, &p)) >= 0) {
        if (!n) continue;
        int rc = decode(d, (u8 *)p, n);
        if (rc) return rc;
    }
    return 0;
}

static int get(void *ptr, MPic *out)
{
    Avc *d = ptr;
    if (!d->count) return 0;
    MVout *v = d->vo;
    int slot = vout_take(v, -1, -1);
    if (slot < 0) return OS32_ERR_IO;
    const MFrame *f = &d->frame[d->head];
    for (int i = 0; i < 3; i++) {
        u32 sid = v->fa[slot].frame.p[i].sid;
        u32 w = i ? v->w / 2 : v->w, h = i ? v->h / 2 : v->h;
        u32 pitch;
        void *dst;
        int rc = kapi->gfx2_lock(sid, GFX2_LOCK_DISCARD, &dst, &pitch);
        if (rc) return rc;
        for (u32 y = 0; y < h; y++)
            memcpy((u8 *)dst + y * pitch, f->pl[i] + y * f->pitch[i], w);
        rc = kapi->gfx2_unlock(sid);
        if (rc) return rc;
    }
    *out = (MPic){f->pts, slot};
    d->head ^= 1;
    d->count--;
    return 1;
}

static void flush(void *ptr)
{
    Avc *d = ptr;
    d->head = d->count = 0;
    d->first = d->id + 1;
    d->st->aub->firstCallFlag = 1;
    d->error = 0;
}

const MDecoder md_h264 = {
    .codec = MC_H264, .video = 1, .open = decoder_open, .put = put,
    .get = get, .flush = flush, .close = decoder_close
};
