#include "media_int.h"
#include "os32_cpu.h"

int media_close(Media *m)
{
    if (!m) return 0;
    if (m->vdec) m->vdec->close(m->vd);
    if (m->has_vo) vout_close(&m->vo);
    if (m->has_ao) aout_close(&m->ao);
    if (m->adec && m->adec->close) m->adec->close(m->ad);
    if (m->rd) m->rd->close(m);
    for (u32 i = 0; i < m->nst; i++) {
        free(m->st[i].q.base);
        free(m->st[i].q.mk);
        free((void *)m->st[i].extra);
    }
    if (m->f.fd >= 0) kapi->sys_close(m->f.fd);
    free(m);
    return 0;
}

static int prepare(Media *m, const char *path)
{
    OS32_Stat64 st;
    int rc = kapi->sys_stat64(path, &st, sizeof(st));
    if (rc < 0) return rc == OS32_ERR_NOTFOUND ? rc : OS32_ERR_IO;
    m->f.size = ((u64)st.st_size_hi << 32) | st.st_size_lo;
    m->f.fd = kapi->sys_open(path, O_RDONLY | KAPI_O_LARGEFILE);
    if (m->f.fd < 0) return OS32_ERR_IO;
    u32 n = m->f.size < 4096 ? m->f.size : 4096;
    const u8 *p = mio_at(&m->f, 0, n);
    if (!p) return OS32_ERR_IO;
    const char *ext = strrchr(path, '.');
    int best = 0;
    for (int i = 0; media_readers[i]; i++) {
        int score = media_readers[i]->probe(p, n, ext ? ext : "");
        if (score > best) {
            best = score;
            m->rd = media_readers[i];
        }
    }
    if (!m->rd) return OS32_ERR_IO;
    strcpy(m->info.container, m->rd->name);
    rc = m->rd->open(m);
    if (rc) return rc;
    for (u32 i = 0; i < m->nst; i++) {
        MStream *s = &m->st[i];
        int video = s->codec == MC_MPEG1 || s->codec == MC_MPEG2 || s->codec == MC_H264;
        int *index = video ? &m->vi : &m->ai;
        if (*index >= 0) continue;
        const MDecoder *dec = NULL;
        for (int j = 0; media_decoders[j]; j++)
            if (media_decoders[j]->codec == s->codec && media_decoders[j]->video == video)
                dec = media_decoders[j];
        if (video) {
            m->info.v_codec = s->codec;
            int enabled = dec && !s->why && !(m->flags & MEDIA_NOVIDEO);
            if (enabled) {
                rc = dec->open(m, s, &m->vd);
                if (rc == OS32_ERR_NOSYS) {
                    m->info.v_why = s->why ? s->why : MW_UNKNOWN;
                    continue;
                }
                if (rc) return rc;
                m->vdec = dec;
            }
            m->info.v_w = s->w;
            m->info.v_h = s->h;
            m->info.v_fps1000 = s->fps1000;
            m->info.v_why = s->why ? s->why : dec ? MW_OK : MW_NOTBUILT;
            if (!enabled) continue;
        } else {
            void *ad = NULL;
            rc = dec ? dec->open(m, s, &ad) : OS32_ERR_NOSYS;
            m->info.a_codec = s->codec;
            m->info.a_ch = s->ch;
            m->info.a_hz = s->hz;
            m->info.a_why = rc == OS32_ERR_NOSYS ?
                (!dec && s->codec == MC_AAC ? MW_NOTBUILT :
                 s->why ? s->why : MW_UNKNOWN) : s->why;
            if (rc && ad && dec->close) dec->close(ad);
            if (rc == OS32_ERR_NOSYS) continue;
            if (rc) return rc;
            m->adec = dec;
            m->ad = ad;
            if (s->pull && m->info.dur_ms)
                m->info.bitrate = m->f.size * 8000 / m->info.dur_ms;
            if (m->flags & MEDIA_NOAUDIO) continue;
        }
        *index = i;
        s->used = 1;
    }
    if (m->ai < 0 && m->vi < 0) return OS32_ERR_NOSYS;
    for (u32 i = 0; i < m->nst; i++) {
        MStream *s = &m->st[i];
        if (!s->used || s->pull) continue;
        s->q.cap = (int)i == m->vi ? 2432 * 1024 : m->vi >= 0 ? 1024 * 1024 : 64 * 1024;
        s->q.mcap = 2048;
        s->q.base = malloc(s->q.cap + 8);
        s->q.mk = malloc(s->q.mcap * sizeof(MMark));
        if (!s->q.base || !s->q.mk) return OS32_ERR_NOSPC;
    }
    if (m->ai >= 0) {
        MStream *s = &m->st[m->ai];
        m->next_pts = s->start;
        rc = aout_open(&m->ao, s->hz, s->ch > 2 ? 2 : s->ch,
                       s->codec == MC_ADPCM ? 9216 : 4096);
        if (rc) return rc;
        m->f.pump = m->has_ao = 1;
    }
    m->skip_key = 1;
    m->state = 1;
    return 0;
}

int media_open(const char *path, unsigned long flags, Media **out)
{
    if (!out) return OS32_ERR_INVAL;
    *out = 0;
    if (!path || ((flags & MEDIA_NOAUDIO) && (flags & MEDIA_NOVIDEO))) return OS32_ERR_INVAL;
    Media *m = calloc(1, sizeof(*m));
    if (!m) return OS32_ERR_NOSPC;
    m->ai = m->vi = m->f.fd = -1;
    m->flags = flags;
    m->info.size = sizeof(MediaInfo);
    m->info.cpu_ok = 1;
#if defined(__i386__) || defined(__x86_64__)
    unsigned long need = OS32_CPU_FPU | OS32_CPU_MMX;
    m->info.cpu_ok = (os32_cpu_caps() & need) == need;
#endif
    int rc = m->info.cpu_ok ? prepare(m, path) : OS32_ERR_NOSYS;
    if (rc && rc != OS32_ERR_NOSYS) media_close(m);
    else *out = m;
    return rc;
}

int media_info(Media *m, MediaInfo *o)
{
    if (!m || !o || o->size != sizeof(*o)) return OS32_ERR_INVAL;
    *o = m->info;
    o->shown = m->shown;
    o->dropped = m->dropped;
    return 0;
}

int media_fits(Media *m, int sw, int sh)
{
    if (!m || m->vi < 0 || sw <= 0 || sh <= 0) return 0;
    const MStream *s = &m->st[m->vi];
    GXRect target;
    return !vout_target(s, sw, sh, &target) && target.w >= (s->w & ~1u) && target.h >= (s->h & ~1u);
}

int media_video(Media *m, GX *g)
{
    if (!m || !g || m->vi < 0 || m->state != 1 || m->has_vo) return OS32_ERR_INVAL;
    int rc = vout_open(&m->vo, g, &m->st[m->vi]);
    if (rc) return rc;
    m->vo.pump = m->f.pump;
    m->has_vo = 1;
    m->info.how = (m->vo.dec == 1 || m->vo.hw) ? GFX2_HOW_HW : GFX2_HOW_SW;
    return 0;
}

static int read_time(s64 *us)
{
    u32 lo, hi;
    int rc;
    do rc = kapi->sys_time_now(&lo, &hi); while (rc == OS32_ERR_AGAIN);
    if (!rc) *us = ((u64)hi << 32) | lo;
    return rc;
}

static int start_clock(Media *m)
{
    int rc = read_time(&m->base_time);
    if (rc) return rc;
    m->base_pts = m->now;
    m->clock = 2;
    return 0;
}

/* Play and seek begin here: show the first picture at once, and let the clock
   run once the queue is primed or the video ends. */
static void cue(Media *m)
{
    m->peek = m->ao.hold = m->vi >= 0;
}

int media_play(Media *m)
{
    if (!m || !m->state) return OS32_ERR_INVAL;
    m->state = 2;
    if (m->vi >= 0 && !m->has_vo) {
        m->vdec->close(m->vd);
        m->vdec = NULL;
        m->st[m->vi].used = 0;
        m->vi = -1;
    }
    m->clock = m->ai >= 0;
    cue(m);
    return 0;
}

int media_pause(Media *m, int on)
{
    if (!m || !m->state) return OS32_ERR_INVAL;
    if (m->ai >= 0) aout_pause(&m->ao, on);
    if (m->clock == 1) {
        m->paused = !!on;
        return 0;
    }
    if (on) m->clock = 0;
    else if (m->paused && !m->ao.hold && !m->clock) {
        int rc = start_clock(m);
        if (rc) return rc;
    }
    m->paused = !!on;
    return 0;
}

int media_volume(Media *m, long vol_cb)
{
    if (!m || !m->has_ao || vol_cb < -6000 || vol_cb > 0) return OS32_ERR_INVAL;
    return sndl_voice_set(m->ao.voice, m->ao.fmt.rate, vol_cb, 0);
}

int media_pos(Media *m, unsigned long *ms)
{
    if (!m || !ms || !m->state) return OS32_ERR_INVAL;
    if (m->clock == 1 && aout_clock(&m->ao, &m->now)) m->now = m->next_pts;
    *ms = m->now / 1000;
    return 0;
}

int media_seek(Media *m, unsigned long ms, unsigned long *got_ms)
{
    if (!m || !m->state) return OS32_ERR_INVAL;
    if (!m->info.v_codec && m->info.dur_ms && ms > m->info.dur_ms) ms = m->info.dur_ms;
    s64 us = ms * 1000LL, got;
    MStream *s = m->ai >= 0 ? &m->st[m->ai] : NULL;
    int rc = s && s->pull ? m->adec->seek(m->ad, us, &got) : m->rd->seek(m, us, us < m->now, &got);
    if (rc < 0) return rc;
    for (u32 i = 0; i < m->nst; i++) {
        MQueue *q = &m->st[i].q;
        q->r = q->w = q->mr = q->mw = q->eof = 0;
        m->st[i].disp = got;
        m->st[i].held = 0;
    }
    if (s) {
        if (m->adec->flush) m->adec->flush(m->ad);
        aout_reset(&m->ao, got);
        m->samples = got * m->ao.fmt.rate / 1000000;
    }
    m->now = got;
    m->clock = s != NULL;
    if (m->vdec) m->vdec->flush(m->vd);
    m->vo.n = m->vo.head = 0;
    m->pending = 0;
    cue(m);
    m->next_pts = got + (s ? s->start : 0);
    m->video_end = got;
    m->skip_key = 1;
    m->catching_up = 0;
    m->a_end = m->v_end = 0;
    if (rc == 1) m->state = 3;
    else if (m->state == 3) m->state = 2;
    if (got_ms) *got_ms = got / 1000;
    return 0;
}

static int fill(Media *m, int want, int prefetch)
{
    int rc = m->rd->fill(m, want);
    if (rc == 2)
        for (u32 i = 0; i < m->nst; i++) mq_finish(&m->st[i].q);
    if (rc < 0 || prefetch) return rc;
    if (!rc) {
        MQueue *q = &m->st[m->full].q;
        if (want == m->full || q->cap < MEDIA_QMAX) return mq_grow(q);
        mq_finish(&m->st[want].q);
    }
    return 0;
}

static int put_video(Media *m, const MUnit *u)
{
    int rc = m->vdec->put(m->vd, u);
    if (rc == OS32_ERR_NOSYS && m->ai >= 0) {
        u32 why = m->st[m->vi].why;
        m->info.v_why = why ? why : MW_UNKNOWN;
        m->st[m->vi].used = 0;
        m->vi = -1;
        m->vo.n = m->pending = 0;
        return 0;
    }
    return rc;
}

static void drop_video(Media *m)
{
    m->vdec->flush(m->vd);
    m->dropped += m->pending - m->vo.n;
    m->pending = m->vo.n;
    m->skip_key = m->catching_up = 1;
}

static int feed_picture(Media *m, MStream *s, const MUnit *u)
{
    s64 late = m->now - u->pts;
    if (m->skip_key == 2 && !m->pending && (u->ref || late > 1000000))
        m->catching_up = 0;
    /* Flush once per delay, or the next I picture would be lost
       before the decoder can return it. */
    if (late > 1000000 && !m->catching_up) {
        drop_video(m);
    }
    if ((m->skip_key == 1 && (!u->key || late > 1000000)) ||
        (!u->ref && (m->skip_key || late >= s->period))) {
        if (!m->skip_key || m->catching_up) m->dropped++;
    } else {
        int rc = put_video(m, u);
        if (rc == MPV_DROP) {
            drop_video(m);
            m->dropped++;
        } else {
            if (rc || m->vi < 0) return rc < 0 ? rc : 0;
            m->pending++;
            if (m->skip_key) m->skip_key = m->skip_key == 1 && s->codec != MC_H264 ? 2 : 0;
        }
    }
    mq_eat(&s->q, u->eat);
    return 0;
}

int media_step(Media *m, unsigned long *wait_ms)
{
    if (!m || m->state < 2) return OS32_ERR_INVAL;
    if (m->state == 3) return 1;
    if (m->ai >= 0 && sndl_pump()) return OS32_ERR_IO;
    MVout *v = &m->vo;
    int busy = 0;
    if (!m->paused) {
        if (m->ao.hold && (m->vi < 0 || m->v_end == 2 || v->n >= MEDIA_CUE)) {
            int rc = aout_release(&m->ao);
            if (!rc && !m->clock) rc = start_clock(m);
            if (rc) return rc;
        }
        if (m->clock == 1 && !m->ao.hold && aout_clock(&m->ao, &m->now)) {
            m->now = m->next_pts;
            if (m->vi < 0) m->clock = 0;
            else {
                int rc = start_clock(m);
                if (rc) return rc;
            }
        } else if (m->clock == 2) {
            s64 time;
            int rc = read_time(&time);
            if (rc) return rc;
            m->now = m->base_pts + time - m->base_time;
        }
    }
    MPic *head = &v->pq[v->head];
    if (v->n && (m->peek || (!m->paused && !m->ao.hold && m->now >= head->pts))) {
        int rc = vout_show(v, head->slot);
        if (rc) return rc;
        /* Count leading B pictures until the next reference after recovery. */
        if (!m->skip_key) m->catching_up = 0;
        m->pending--;
        m->shown++;
        m->peek = 0;
        m->video_end = head->pts + m->st[m->vi].period;
        v->head = (v->head + 1) % MEDIA_PICS;
        v->n--;
        return 0;
    }
    MPcmOut o;
    if (m->ai >= 0 && !m->a_end && !(m->peek && m->vi >= 0 && m->v_end != 2) &&
        aout_room(&m->ao, &o)) {
        MStream *s = &m->st[m->ai];
        MUnit u = {0};
        int unit = s->pull ? 1 : media_unit(s, &u);
        if (unit == 1) {
            u32 before = o.frames;
            int n = m->adec->audio(m->ad, u.p, u.n, s->pull ? 0 : s->q.eof, &o);
            if (n < 0) return n;
            if (n) {
                if (!s->pull) mq_eat(&s->q, n);
                s64 pts = m->next_pts;
                m->samples += o.frames - before;
                m->next_pts = s->start + m->samples * 1000000 / o.hz;
                return aout_push(&m->ao, &o, pts, 0);
            }
            if (s->pull) unit = 2;
        }
        if (unit == 2) {
            m->a_end = 1;
            return aout_push(&m->ao, &o, m->next_pts, 1);
        }
        int rc = fill(m, m->ai, 0);
        if (rc < 0) return rc;
        busy = 1;
    }
    if (m->vi >= 0 && m->v_end != 2) {
        while (v->n < MEDIA_PICS) {
            MPic *pic = &v->pq[(v->head + v->n) % MEDIA_PICS];
            int rc = m->vdec->get(m->vd, pic);
            if (rc < 0) return rc;
            if (!rc) break;
            v->n++;
            if (!m->clock && m->peek) m->now = pic->pts;
            if (m->peek || m->catching_up) return 0;
        }
        if (v->n < MEDIA_PICS) {
            MStream *s = &m->st[m->vi];
            MUnit u;
            int unit = media_unit(s, &u);
            if (!unit) return fill(m, m->vi, 0);
            if (unit == 2) {
                if (++m->v_end == 1) return put_video(m, NULL);
            } else return feed_picture(m, s, &u);
        }
    }
    if (m->vi >= 0) {
        MQueue *q = &m->st[m->vi].q;
        MStream *a = m->ai >= 0 ? &m->st[m->ai] : NULL;
        if (!q->eof && q->w - q->r < q->cap / 2 &&
            (!a || a->pull || a->q.w - a->q.r < a->q.cap / 2)) {
            int rc = fill(m, m->vi, 1);
            if (rc) return rc < 0 ? rc : 0;
        }
    }
    if (busy) return 0;
    if (m->paused) {
        if (wait_ms) *wait_ms = 10;
        return 2;
    }
    s64 left = (v->n ? head->pts : m->video_end) - m->now;
    if (m->clock != 1 && (m->vi < 0 || (m->v_end == 2 && !v->n && left <= 0))) {
        m->state = 3;
        return 1;
    }
    if (wait_ms) *wait_ms = left <= 0 || left > 10000 ? 10 : left / 1000;
    return 2;
}
