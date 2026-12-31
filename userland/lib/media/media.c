#include "media_int.h"
#include "os32_cpu.h"

int media_close(Media *m)
{
    if (!m) return 0;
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
    MStream *s = m->st;
    for (int i = 0; media_decoders[i]; i++)
        if (media_decoders[i]->codec == s->codec) m->adec = media_decoders[i];
    rc = m->adec ? m->adec->open(m, s, &m->ad) : OS32_ERR_NOSYS;
    m->info.a_codec = s->codec;
    m->info.a_ch = s->ch;
    m->info.a_hz = s->hz;
    m->info.a_why = m->adec ? s->why : MW_UNKNOWN;
    if (s->pull && m->info.dur_ms)
        m->info.bitrate = m->f.size * 8000 / m->info.dur_ms;
    if (rc) return rc;
    if (m->flags & MEDIA_NOAUDIO) return OS32_ERR_NOSYS;
    m->ai = 0;
    s->used = 1;
    if (!s->pull) {
        s->q.cap = 65536;
        s->q.mcap = 256;
        s->q.base = malloc(s->q.cap);
        s->q.mk = malloc(s->q.mcap * sizeof(MMark));
        if (!s->q.base || !s->q.mk) return OS32_ERR_NOSPC;
    }
    rc = aout_open(&m->ao, s->hz, s->ch > 2 ? 2 : s->ch);
    if (rc) return rc;
    m->has_ao = m->state = 1;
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
    return 0;
}

int media_play(Media *m)
{
    if (!m || !m->state) return OS32_ERR_INVAL;
    m->state = 2;
    m->clock = 1;
    return 0;
}

int media_pause(Media *m, int on)
{
    if (!m || !m->state) return OS32_ERR_INVAL;
    aout_pause(&m->ao, on);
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
    if (aout_clock(&m->ao, &m->now)) m->now = m->next_pts;
    *ms = m->now / 1000;
    return 0;
}

int media_seek(Media *m, unsigned long ms, unsigned long *got_ms)
{
    if (!m || !m->state) return OS32_ERR_INVAL;
    if (m->info.dur_ms && ms > m->info.dur_ms) ms = m->info.dur_ms;
    s64 us = ms * 1000LL, got;
    MStream *s = &m->st[m->ai];
    int rc = s->pull ? m->adec->seek(m->ad, us, &got) : m->rd->seek(m, us, us < m->now, &got);
    if (rc) return rc;
    if (!s->pull) {
        MQueue *q = &s->q;
        q->r = q->w = q->mr = q->mw = q->eof = 0;
    }
    if (m->adec->flush) m->adec->flush(m->ad);
    aout_reset(&m->ao, got);
    m->samples = got * m->ao.fmt.rate / 1000000;
    m->next_pts = got;
    m->a_end = 0;
    if (m->state == 3) m->state = 2;
    if (got_ms) *got_ms = got / 1000;
    return 0;
}

int media_step(Media *m, unsigned long *wait_ms)
{
    if (!m || m->state < 2) return OS32_ERR_INVAL;
    if (m->state == 3) return 1;
    if (sndl_pump()) return OS32_ERR_IO;
    MPcmOut o;
    if (!m->a_end && aout_room(&m->ao, &o)) {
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
                m->next_pts = m->samples * 1000000 / o.hz;
                return aout_push(&m->ao, &o, pts, 0);
            }
            if (s->pull) unit = 2;
        }
        if (unit == 2) {
            m->a_end = 1;
            return aout_push(&m->ao, &o, m->next_pts, 1);
        }
        int rc = m->rd->fill(m, m->ai);
        if (rc < 0) return rc;
        if (!rc) return mq_grow(&m->st[m->full].q);
        if (rc == 2) s->q.eof = 1;
        return 0;
    }
    if (aout_clock(&m->ao, &m->now)) {
        m->state = 3;
        m->now = m->next_pts;
        return 1;
    }
    if (wait_ms) *wait_ms = 10;
    return 2;
}
