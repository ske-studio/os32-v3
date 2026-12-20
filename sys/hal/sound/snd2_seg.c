#include "snd2_int.h"
#include "snd2_ring_math.h"
#ifdef SND2_REFILL_DIAG
#include "snd2_refill_diag.h"
#endif
#include "kstring.h"
#ifdef SND_GAP_DIAG
#include "snd_gap_contract.h"
#endif

static u8 *segment(const Snd2Stream *s, u32 seg)
{
    return s->ring + seg * s->period * snd2_frame_bytes(s);
}

static void clear_segment(Snd2Stream *s, u32 seg)
{
    kmemset(segment(s, seg), 0, s->period * snd2_frame_bytes(s));
    s->seg_n[seg] = 0;
    s->resume_silence &= ~(1U << seg);
#ifdef SND2_REFILL_DIAG
    s->refill_tried &= ~(1U << seg);
#endif
#ifdef SND_GAP_DIAG
    snd_gap_clear(s, seg);
#endif
}

static void append(Snd2Stream *s, u32 seg)
{
    u32 used = s->seg_n[seg];
    /* Generate only the next uncommitted period, under the advance lock. */
    if (s->render && !used && s->written == s->copied) {
        u32 off = s->written % s->stg_frames;
        s->render(s->source, (short *)s->stg + 2 * off, s->period);
        snd2_stg_publish(s, s->period);
    }
    u32 n = s->written - s->copied;
#ifdef SND2_REFILL_DIAG
    if (s->state == SND2_ST_RUN && used < s->period) {
        s->refill_tried |= 1U << seg;
        if (n < s->min_stg) s->min_stg = n;
    }
#endif
    if (n > s->period - used) n = s->period - used;
    if (!n) return;
    if (!used) s->seg_first[seg] = s->copied;
    snd2_stg_read(s, s->copied, segment(s, seg) + used * snd2_frame_bytes(s), n);
    s->seg_n[seg] += n;
    s->copied += n;
}

#ifdef SND_GAP_DIAG
static void append_observed(Snd2Stream *s, u32 seg, u32 now, u32 hw, u32 flags)
{
    u32 used = s->seg_n[seg];
    append(s, seg);
    if (s->seg_n[seg] != used) snd_gap_append(s, seg, now, hw, flags);
}
#endif

void snd2_seg_reset(Snd2Stream *s, u32 now)
{
    for (u32 i = 0; i < s->nseg; ++i)
        clear_segment(s, i);
    s->copied = s->played;
    s->last_hw = 0;
    s->last_progress_ms = s->last_obs_ms = now;
}

void snd2_seg_prime(Snd2Stream *s)
{
    for (u32 i = 0; i <= s->lead; ++i)
#ifdef SND_GAP_DIAG
        append_observed(s, i, s->last_obs_ms, s->last_hw, 0);
#else
        append(s, i);
#endif
}

void snd2_seg_resync(Snd2Stream *s, u32 now)
{
    ++s->epoch;
    snd2_seg_reset(s, now);
    if (!s->paused) snd2_seg_prime(s);
}

static int inside_margin(const Snd2Stream *s, u32 hw)
{
    return hw % s->period >= s->period - s->margin;
}

static u32 protected_count(const Snd2Stream *s)
{
    return inside_margin(s, s->last_hw) ? 2 : 1;
}

void snd2_seg_pause(Snd2Stream *s)
{
    u32 p = s->last_hw / s->period;
    u32 keep = protected_count(s);
    s->paused = 1;
    s->copied = s->played;
    for (u32 i = 0; i < s->nseg; ++i) {
        u32 seg = (p + i) % s->nseg;
        if (i >= keep) clear_segment(s, seg);
        else if (s->seg_n[seg])
            s->copied = s->seg_first[seg] + s->seg_n[seg];
    }
}

void snd2_seg_resume(Snd2Stream *s)
{
    if (!s->paused) return;
    u32 p = s->last_hw / s->period;
    u32 keep = protected_count(s);
    for (u32 i = 0; i < keep; ++i) {
        u32 seg = (p + i) % s->nseg;
        if (!s->seg_n[seg]) s->resume_silence |= 1U << seg;
    }
    s->paused = 0;
}

u32 snd2_seg_played_now(const Snd2Stream *s)
{
    u32 n = s->seg_n[s->last_hw / s->period];
    u32 offset = s->last_hw % s->period;
    return s->played + (offset < n ? offset : n);
}

static void refill(Snd2Stream *s, u32 p, u32 hw, int publishing, int from_pi
#ifdef SND_GAP_DIAG
                   , u32 now
#endif
                   )
{
    /* A 384-frame DMA step can pass the next short period between
     * observations. Publish two 256-frame periods within one 512-frame copy
     * budget. Larger periods retain their single-copy bound. */
    unsigned copies = s->period <= 256 ? 2 : 1;
    for (u32 i = 1; i <= s->lead; ++i) {
        u32 seg = (p + i) % s->nseg;
        /* Publish cannot reuse a segment before advance retires it. */
        if (publishing && seg == s->last_hw / s->period) break;
        if (s->seg_n[seg] == s->period) continue;
        if (i == 1 && inside_margin(s, hw) && !(from_pi && (s->render || s->written != s->copied))) {
#ifdef SND2_REFILL_DIAG
            snd2_pi_margin_break(s->lead);
#endif
            break;
        }
#ifdef SND_GAP_DIAG
        u32 flags = from_pi ? SND_GAP_APPEND_PI : 0;
        if (i == 1 && inside_margin(s, hw)) flags |= SND_GAP_APPEND_MARGIN;
        append_observed(s, seg, now, hw, flags);
#else
        append(s, seg);
#endif
        if (publishing && (--copies == 0 || s->copied == s->written)) break;
    }
}

void snd2_seg_after_publish(Snd2Stream *s, u32 hw, u32 now)
{
    /* Leave retirement and ambiguous samples to advance. */
    u32 p = hw / s->period;
    if (p >= s->nseg || snd2_backtracked(s->last_hw / s->period, s->last_hw, p, hw) ||
        now - s->last_progress_ms >= s->period * s->nseg * 1000U / s->fmt.rate)
        return;
#ifdef SND_GAP_DIAG
    refill(s, p, hw, 1, 0, now);
#else
    refill(s, p, hw, 1, 0);
#endif
}

int snd2_seg_observe(Snd2Stream *s, int have_pos, u32 hw, u32 now, int from_pi)
{
    u32 ring = s->period * s->nseg;
    if (!s->fmt.rate) return -1;
    /* Integer timestamps can hide a full turn at its rounded-down duration. */
    u32 revolution_ms = ring * 1000U / s->fmt.rate;
    u32 prev = s->last_hw / s->period;
    if (now - s->last_obs_ms >= revolution_ms) return -1;
    if (!have_pos || hw == s->last_hw) {
        if (now - s->last_progress_ms >= revolution_ms) return -1;
        if (!have_pos) return 0;
    }
    if (hw >= ring) return -1;
    u32 p = hw / s->period;
    /* Retiring the old segment would clear the protected next segment. */
    if (snd2_backtracked(prev, s->last_hw, p, hw) ||
        (prev == (p + 1) % s->nseg && inside_margin(s, hw))) {
        ++s->repeats;
        return -1;
    }
    if (hw != s->last_hw) s->last_progress_ms = now;
    s->last_obs_ms = now;
#ifdef SND2_REFILL_DIAG
    u32 step = (hw + ring - s->last_hw) % ring;
    if (step > s->max_dma_step) s->max_dma_step = step;
#endif
#ifdef SND_GAP_DIAG
    u32 before = s->last_hw;
#endif
    s->last_hw = hw;
    for (; prev != p; prev = (prev + 1) % s->nseg) {
        u32 n = s->seg_n[prev];
        s->played += n;
        if (n) s->had_data = 1;
        if (s->state == SND2_ST_RUN && !s->paused && s->had_data &&
            !(s->resume_silence & (1U << prev)) && n < s->period) {
#ifdef SND2_REFILL_DIAG
            if (!s->underruns) {
                u32 next = (prev + 1) % s->nseg;
                s->gap_tried = (s->refill_tried >> prev) & 1U;
                s->gap_frame = s->played;
                s->gap_n = n;
                s->gap_next = s->seg_n[next] ? s->seg_first[next] : ~0U;
                s->gap_stg = s->written - s->copied;
            }
#endif
            ++s->underruns;
        }
#ifdef SND_GAP_DIAG
        snd_gap_retire(s, prev, segment(s, prev), before, now, from_pi);
#endif
        clear_segment(s, prev);
    }
    if (!s->paused)
#ifdef SND_GAP_DIAG
        refill(s, p, hw, 0, from_pi, now);
#else
        refill(s, p, hw, 0, from_pi);
#endif
    return 0;
}
