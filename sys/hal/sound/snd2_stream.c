#ifdef SND2_WRITER_DIAG
#include "snd_writer_probe.h"
#endif
#include "snd2_refill_diag.h"
#include "snd2.h"
#include "io.h"
#include "sys/hal/time/tick_clock.h"
#include "kstring.h"
#ifdef SND_GAP_DIAG
#include "snd_gap_contract.h"
#endif

/* Include time spent in backend calls even when an IRQ entered with IF clear. */
#ifdef TICK_PROBE
#include "sys/kern/time/tick_probe.h"
static unsigned stream_lock(unsigned metric)
{
    unsigned flags = irq_save();
    tick_probe_sound_begin(metric);
    return flags;
}
static void stream_unlock(unsigned flags)
{
    tick_probe_sound_end();
    irq_restore(flags);
}
#define stream_metric(metric) tick_probe_sound_metric(metric)
#else
#define stream_lock(metric) irq_save()
#define stream_unlock(flags) irq_restore(flags)
#define stream_metric(metric) ((void)0)
#endif

#ifdef SND2_REFILL_DIAG
/* Only the stream armed by the foreground diagnostic owns the capture. */
static struct {
    Snd2Stream *stream;
    u32 count;
    u32 samples[SND2_PI_RING];
    int frozen;
    u32 *current; /* Only while the IRQ-disabled PI observation runs. */
} pi_trace;

void snd2_pi_margin_break(unsigned int lead)
{
    if (pi_trace.current) {
        *pi_trace.current |= SND2_PI_MARGIN;
        if (lead > 1) *pi_trace.current |= SND2_PI_SKIP_LATER;
    }
}
#endif

extern int res_owner_get(void);
extern i32 exec_sys_yield(void);

/* Four slot bits match the sixteen PCM registry entries. */
static u32 handle(const Snd2Device *d)
{
    return (d->stream.gen << 4) | d->info.dev;
}

static int lookup(u32 id, Snd2Device **out)
{
    Snd2Device *d = snd2_device(id & 15U);
    if (!d || !d->stream.owner || d->stream.closing || handle(d) != id)
        return OS32_ERR_STALE;
    if (d->stream.owner != res_owner_get())
        return OS32_ERR_INVAL;
    *out = d;
    return 0;
}

int snd2_owned_device(u32 id, Snd2Device **out)
{
    int rc = lookup(id, out);
    if (rc == 0 && (*out)->stream.state == SND2_ST_FAULTED)
        return OS32_ERR_IO;
    return rc;
}

/* Enter locked. Consume the caller's saved flags before releasing resources.
 * A failed resync stop supplies its proof result directly (never retry it). */
static int teardown(Snd2Device *d, unsigned flags, int stop_failed, int opened)
{
    Snd2Stream *s = &d->stream;
    stream_metric(TP_SND_TEARDOWN);
#ifdef TICK_PROBE
    tick_probe_soft_close(s->played, s->written, s->underruns);
#endif
#ifdef SND_GAP_DIAG
    snd_gap_snapshot(s);
#endif
    s->closing = 1;
    int leak = stop_failed || (opened && d->be->hw_stop(d->ctx, 1) < 0);
    stream_unlock(flags);
    if (opened && d->be->hw_release(d->ctx, leak) < 0) leak = 1;
    if (!d->writing) snd2_stg_free(s);
    flags = stream_lock(TP_SND_TEARDOWN);
    s->render = 0;
    s->source = 0;
    s->ring = 0;
    ++s->gen;
    s->owner = 0;
    s->closing = d->writing;
    if (leak) {
        s->state = SND2_ST_FAULTED;
        snd2_fault(d);
    } else {
        s->state = SND2_ST_IDLE;
    }
    stream_unlock(flags);
    return leak ? OS32_ERR_IO : 0;
}

void snd2_teardown_device(Snd2Device *d)
{
    unsigned flags = stream_lock(TP_SND_OTHER);
    if (d->stream.owner && !d->stream.closing)
        teardown(d, flags, 0, 1);
    else
        stream_unlock(flags);
}

int snd2_owner_holds(int owner)
{
    SND2_DevInfo info;
    for (u32 i = 0; owner && snd2_dev_info(i, &info) == 0; ++i) {
        Snd2Stream *s = &snd2_device(info.dev)->stream;
        if (s->owner == owner && !s->closing) return 1;
    }
    return 0;
}

void snd2_reclaim(int owner)
{
    SND2_DevInfo info;
    for (u32 i = 0; snd2_dev_info(i, &info) == 0; ++i) {
        Snd2Device *d = snd2_device(info.dev);
        if (owner && d->stream.owner == owner) snd2_teardown_device(d);
    }
}

int snd2_open_mode(const SND2_StreamDesc *desc, u32 *id, int v1)
{
    u32 period, lead, cap;
    int rc = snd2_validate_open(desc, v1, &period, &lead, &cap);
    if (rc < 0) return rc;
    Snd2Device *d = snd2_device(desc->dev);
    Snd2Stream *s = &d->stream;
    int owner = res_owner_get();
    if (!id || !owner || !desc->fmt.channels || desc->fmt.bits < 8)
        return OS32_ERR_INVAL;
    if (s->closing) return OS32_ERR_BUSY;
    u32 gen = s->gen;
    kmemset(s, 0, sizeof(*s));
    s->gen = gen;
#ifdef TICK_PROBE
    d->gap_active = 0;
#endif
    s->fmt = desc->fmt;
#ifdef SND2_REFILL_DIAG
    if (pi_trace.stream == s) pi_trace.stream = 0;
    s->min_stg = ~0U;
#ifdef SND2_WRITER_DIAG
    sw_reset();
#endif
#endif
    s->period = period;
    s->margin = period / 2 < 512 ? period / 2 : 512;
    s->nseg = d->caps.ring_frames / period;
    s->lead = lead;
    s->cap = cap;
    s->v1 = v1;
    s->owner = owner;
    s->closing = 1;
    rc = snd2_stg_alloc(s);
    if (rc < 0) {
        teardown(d, stream_lock(TP_SND_OTHER), 0, 0);
        return rc;
    }
    rc = d->be->hw_open(d->ctx, &s->fmt, period, &s->ring);
    if (rc < 0 || !s->ring) {
        teardown(d, stream_lock(TP_SND_OTHER), 0, 1);
        return rc < 0 ? rc : OS32_ERR_IO;
    }
    s->closing = 0;
    *id = handle(d);
    return 0;
}

int snd2_stream_open(const SND2_StreamDesc *desc, u32 *id)
{
    return snd2_open_mode(desc, id, 0);
}

/* Chip reclaim may run in the parent. Abort before releasing the IRQ source. */
void snd2_source_abort(u32 id)
{
    Snd2Device *d = snd2_device(id & 15U);
    if (d && handle(d) == id && d->stream.render)
        snd2_teardown_device(d);
}

int snd2_source_open(u32 dev, Snd2Render render, void *source, u32 *id)
{
    SND2_StreamDesc desc = {
        .size = sizeof(desc), .dev = dev, .fmt = {22050, 16, 2, SND2_ENC_S16LE, 0},
        .period_frames = 256, .lead_periods = 1
    };
    int rc = snd2_stream_open(&desc, id);
    if (rc < 0) return rc;
    Snd2Device *d = snd2_device(dev);
    d->stream.render = render;
    d->stream.source = source;
    d->be->hw_volume(d->ctx, d->caps.volume_steps, d->caps.volume_steps);
    return 0;
}

int snd2_stream_write(u32 id, const void *buf, u32 bytes)
{
    return snd2_write_checked(id, buf, bytes, 0);
}

int snd2_write_checked(u32 id, const void *buf, u32 bytes,
                       void (*check)(const void *, u32))
{
    Snd2Device *d;
    unsigned flags = stream_lock(TP_SND_OTHER);
    int rc = snd2_owned_device(id, &d);
    if (!rc) {
        Snd2Stream *s = &d->stream;
        if (s->state == SND2_ST_DRAIN || !buf) rc = OS32_ERR_INVAL;
        else {
            u32 epoch = s->epoch;
            u32 off, stride = snd2_frame_bytes(s);
            u32 n = snd2_stg_reserve(s, bytes / stride, &off);
            if (n) {
                /* A range fault can exit the caller. Leave teardown free to
                 * reclaim staging until the copy actually begins. */
                if (check) {
                    stream_unlock(flags);
                    check(buf, n * stride);
                    flags = stream_lock(TP_SND_OTHER);
                    rc = snd2_owned_device(id, &d);
                    if (rc) {
                        stream_unlock(flags);
                        return rc;
                    }
                }
                d->writing = 1;
                stream_unlock(flags);
                snd2_stg_write(s, off, buf, n);
                flags = stream_lock(TP_SND_OTHER);
                d->writing = 0;
                if (s->closing) {
                    snd2_stg_free(s);
                    s->closing = 0;
                    rc = OS32_ERR_STALE;
                } else {
                    snd2_stg_publish(s, n);
                    u32 hw;
                    if (s->state == SND2_ST_RUN && !s->stop_pending && !s->restart_pending &&
#ifdef TICK_PROBE
                        !d->gap_active &&
#endif
                        s->epoch == epoch && d->be->hw_pos(d->ctx, &hw) >= 0)
                        snd2_seg_after_publish(s, hw, tick_clock_ms());
                    rc = n * stride;
#ifdef TICK_PROBE
                    tick_probe_soft_supply();
#endif
                }
            }
        }
    }
    stream_unlock(flags);
    return rc;
}

/* Enter locked and restore flags on every path. */
static int start_hw(Snd2Device *d, unsigned flags, int resync)
{
    Snd2Stream *s = &d->stream;
    s->restart_pending = 0;
    int rc = d->be->hw_start(d->ctx);
    if (rc == SND2_START_STOPPED) {
        snd2_seg_reset(s, tick_clock_ms());
        if (resync) s->restart_pending = 1;
        else s->state = SND2_ST_IDLE;
    } else if (rc) {
        teardown(d, flags, 0, 1);
        return OS32_ERR_IO;
    } else {
        u32 hw;
        if (d->be->hw_pos(d->ctx, &hw) >= 0)
            snd2_seg_observe(s, 1, hw, tick_clock_ms(), 0);
    }
    stream_unlock(flags);
    return rc ? OS32_ERR_IO : 0;
}

/* Keep the ring untouched until the backend proves that DMA stopped. */
static int resync_hw(Snd2Device *d, unsigned flags)
{
    int rc = d->be->hw_stop(d->ctx, 0);
    d->stream.stop_pending = rc > 0;
    if (rc < 0) return teardown(d, flags, 1, 1);
    if (rc > 0) {
        stream_unlock(flags);
        return 0;
    }
    snd2_seg_resync(&d->stream, tick_clock_ms());
    return start_hw(d, flags, 1);
}

#ifdef SND_GAP_DIAG
void snd_gap_stream(u32 id)
{
    Snd2Device *d;
    unsigned flags = irq_save();
    if (!snd2_owned_device(id, &d)) snd_gap_bind(id, &d->stream);
    irq_restore(flags);
}
#endif

static int stream_start(u32 id, int draining)
{
    Snd2Device *d;
    unsigned flags = stream_lock(TP_SND_START);
    int rc = snd2_owned_device(id, &d);
    if (!rc) {
        Snd2Stream *s = &d->stream;
        if (s->state == SND2_ST_IDLE) {
            snd2_seg_reset(s, tick_clock_ms());
            snd2_seg_prime(s);
            s->state = draining ? SND2_ST_DRAIN : SND2_ST_RUN;
            return start_hw(d, flags, 0);
        }
        if (s->state == SND2_ST_DRAIN) rc = OS32_ERR_INVAL;
        else {
            snd2_seg_resume(s);
            s->state = SND2_ST_RUN;
        }
    }
    stream_unlock(flags);
    return rc;
}

int snd2_stream_start(u32 id)
{
    return stream_start(id, 0);
}

#ifdef SND2_REFILL_DIAG
int snd2_pi_caps(Snd2Device *d, u32 request, SND2_Caps *out)
{
    Snd2Stream *s = &d->stream;
    unsigned flags = irq_save();
    int rc = OS32_ERR_STALE;
    if (s->owner && s->owner == res_owner_get() && !s->closing) {
        if (request & SND2_PI_ARM) {
            *out = d->caps;
            pi_trace.stream = s;
            pi_trace.count = 0;
            pi_trace.frozen = 0;
            rc = 0;
        } else if (pi_trace.stream == s) {
            u32 first = (request >> 8) % SND2_PI_RING;
            pi_trace.frozen = 1;
            *out = d->caps;
            out->reserved[0] = pi_trace.count;
            out->reserved[1] = s->max_dma_step;
            out->reserved[2] = s->gap_stg;
            out->reserved[3] = s->gap_tried;
            out->reserved[4] = s->underruns;
            for (u32 i = 0; i < SND2_PI_BATCH; ++i) {
                u32 slot = (first + i) % SND2_PI_RING;
                out->reserved[5 + i] = slot < pi_trace.count ? pi_trace.samples[slot] : 0;
            }
            rc = 0;
        }
    }
    irq_restore(flags);
    return rc;
}

int snd2_refill_caps(Snd2Device *d, SND2_Caps *out)
{
    unsigned flags = irq_save();
    Snd2Stream *s = &d->stream;
    SND2_Caps snapshot = {0};
    int rc = s->owner && s->owner == res_owner_get() && !s->closing
           ? d->be->caps(d->ctx, &snapshot) : OS32_ERR_STALE;
    if (!rc) {
#ifdef SND2_WRITER_DIAG
        sw_snapshot(snapshot.reserved);
#endif
        snapshot.reserved[SND2_DIAG_MIN_STG] = s->min_stg;
        snapshot.reserved[SND2_DIAG_FRAME] = s->underruns ? s->gap_frame : ~0U;
        snapshot.reserved[SND2_DIAG_SEG_N] = s->underruns ? s->gap_n : ~0U;
        snapshot.reserved[SND2_DIAG_NEXT_FIRST] = s->underruns ? s->gap_next : ~0U;
        snapshot.reserved[SND2_DIAG_EVENT_STG] = s->gap_stg;
        snapshot.reserved[SND2_DIAG_REFILL_TRIED] = s->gap_tried;
        snapshot.reserved[SND2_DIAG_DMA_STEP] = s->max_dma_step;
    }
    irq_restore(flags);
    if (!rc) {
        *out = d->caps;
        kmemcpy(out->reserved, snapshot.reserved, sizeof(out->reserved));
    }
    return rc;
}
#endif

#ifdef TICK_PROBE
int snd2_arm_observation_gap(Snd2Device *d)
{
    unsigned flags = irq_save();
    Snd2Stream *s = &d->stream;
    int rc = OS32_ERR_BUSY;
    if (s->owner && s->owner == res_owner_get() && !s->closing &&
        s->state == SND2_ST_RUN && !s->stop_pending && !s->restart_pending && !d->gap_active) {
        d->gap_start_ms = tick_clock_ms();
        d->gap_active = 1;
        rc = 0;
    }
    irq_restore(flags);
    return rc;
}
#endif

void snd2_advance(u32 dev)
{
    int from_pi = (dev & SND2_ADVANCE_PI) != 0;
    dev &= ~SND2_ADVANCE_PI;
    Snd2Device *d = snd2_device(dev);
    unsigned flags = stream_lock(TP_SND_ADVANCE);
    if (d && d->stream.owner && !d->stream.closing) {
        Snd2Stream *s = &d->stream;
        if (s->state == SND2_ST_RUN || s->state == SND2_ST_PAUSE ||
            s->state == SND2_ST_DRAIN) {
            u32 hw = 0, now = tick_clock_ms();
#ifdef SND2_REFILL_DIAG
            u32 *pi_event = 0;
            if (from_pi && pi_trace.stream == s && !pi_trace.frozen) {
                pi_event = &pi_trace.samples[pi_trace.count++ % SND2_PI_RING];
                *pi_event = SND2_PI_NO_POS;
            }
#endif
#ifdef TICK_PROBE
            if (d->gap_active) {
                if (now - d->gap_start_ms < 150U) {
                    stream_unlock(flags);
                    return;
                }
                d->gap_active = 0;
            }
#endif
            if (s->stop_pending) {
                (void)resync_hw(d, flags);
                return;
            }
            if (s->restart_pending) {
                stream_metric(TP_SND_RESYNC);
                snd2_seg_reset(s, now);
                if (!s->paused) snd2_seg_prime(s);
                (void)start_hw(d, flags, 1);
                return;
            }
            int valid = d->be->hw_pos(d->ctx, &hw) >= 0;
#ifdef SND2_REFILL_DIAG
            if (pi_event && valid && hw < s->period * s->nseg)
                *pi_event = hw % s->period;
            pi_trace.current = pi_event;
#endif
            int observed = snd2_seg_observe(s, valid, hw, now, from_pi);
#ifdef SND2_REFILL_DIAG
            pi_trace.current = 0;
#endif
            if (observed < 0) {
#ifdef SND_GAP_DIAG
                snd_gap_lost(s);
#endif
                stream_metric(TP_SND_RESYNC);
                (void)resync_hw(d, flags);
                return;
            }
            /* The foreground close observes played and performs teardown
             * with interrupts enabled for the backend's DRS wait. */
        }
    }
    stream_unlock(flags);
}

int snd2_stream_pause(u32 id)
{
    Snd2Device *d;
    unsigned flags = stream_lock(TP_SND_PAUSE);
    int rc = snd2_owned_device(id, &d);
    if (!rc && d->stream.state == SND2_ST_RUN) {
        /* A failed position read cannot identify the DMA-protected segments. */
        u32 hw;
        if (d->stream.stop_pending || d->stream.restart_pending) {
            d->stream.paused = 1;
            d->stream.state = SND2_ST_PAUSE;
        } else if (d->be->hw_pos(d->ctx, &hw) < 0) rc = OS32_ERR_IO;
        else if (snd2_seg_observe(&d->stream, 1, hw, tick_clock_ms(), 0) < 0) {
            d->stream.paused = 1;
            d->stream.state = SND2_ST_PAUSE;
            return resync_hw(d, flags);
        } else {
            snd2_seg_pause(&d->stream);
            d->stream.state = SND2_ST_PAUSE;
        }
    } else if (!rc && d->stream.state != SND2_ST_PAUSE) rc = OS32_ERR_INVAL;
    stream_unlock(flags);
    return rc;
}

int snd2_stream_volume(u32 id, u32 left, u32 right)
{
    Snd2Device *d;
    unsigned flags = stream_lock(TP_SND_OTHER);
    int rc = snd2_owned_device(id, &d);
    if (!rc) {
        if (left > d->caps.volume_steps || right > d->caps.volume_steps)
            rc = OS32_ERR_INVAL;
        else rc = d->be->hw_volume(d->ctx, left, right);
    }
    stream_unlock(flags);
    return rc;
}

int snd2_stream_close(u32 id, u32 how)
{
    return snd2_stream_close_interruptible(id, how, 0, 0);
}

int snd2_stream_close_interruptible(u32 id, u32 how, const volatile int *stop, int *owned)
{
    Snd2Device *d;
    unsigned flags = stream_lock(TP_SND_OTHER);
    int rc = lookup(id, &d);
    if (rc && owned) *owned = 0;
    if (!rc && how > SND2_CLOSE_ABORT) rc = OS32_ERR_INVAL;
    if (rc) {
        stream_unlock(flags);
        return rc;
    }
    Snd2Stream *s = &d->stream;
    if ((stop && *stop) || how == SND2_CLOSE_ABORT || s->state == SND2_ST_FAULTED ||
        (s->state == SND2_ST_IDLE && s->written == s->played)) {
        int faulted = how == SND2_CLOSE_DRAIN && s->state == SND2_ST_FAULTED;
        rc = teardown(d, flags, 0, 1);
        if (owned) *owned = 0;
        return faulted ? OS32_ERR_IO : rc;
    }
    if (s->state == SND2_ST_DRAIN) {
        stream_unlock(flags);
        return 0;
    }
    if (s->state == SND2_ST_IDLE) {
        rc = stream_start(id, 1);
        if (rc) {
            if (owned && lookup(id, &d)) *owned = 0;
            stream_unlock(flags);
            return rc;
        }
    }
    s->paused = 0;
    s->state = SND2_ST_DRAIN;
    /* pcm_close_ticks: queued periods + three periods, rounded up to a
     * logical 10 ms tick, plus three ticks for the stop sequence. */
    u32 periods = (s->written - s->played + s->period - 1) / s->period;
    u32 ms = ((periods + 3) * s->period * 1000U - 1) / s->fmt.rate + 1;
    u32 timeout = ((ms + 9) / 10 + 3) * 10;
    u32 begin = tick_clock_ms(), gen = s->gen;
    stream_unlock(flags);
    for (;;) {
        flags = stream_lock(TP_SND_OTHER);
        if (s->gen != gen || s->closing) {
            if (owned) *owned = 0;
            /* Only this foreground loop can complete a normal drain. */
            rc = OS32_ERR_IO;
            break;
        }
        if ((stop && *stop) || s->state != SND2_ST_DRAIN || s->played == s->written ||
            tick_clock_ms() - begin >= timeout) {
            int completed = s->state == SND2_ST_DRAIN && (s->played == s->written || (stop && *stop));
            rc = completed ? 0 : OS32_ERR_IO;
            int stop_rc = teardown(d, flags, 0, 1);
            if (owned) *owned = 0;
            return stop_rc ? stop_rc : rc;
        }
        stream_unlock(flags);
        exec_sys_yield();
    }
    stream_unlock(flags);
    return rc;
}
