#include "soft_opna_contract.h"
#include "kstring.h"
#include "exec.h"
#include "tick_clock.h"
#ifdef SND_GAP_DIAG
#include "snd_gap_contract.h"
#endif

static int pcm_submit(struct soft_opna *fm, const unsigned char *pcm, u32 frames)
{
    int bytes = snd2_stream_write(fm->stream, pcm, frames * 4);
    if (bytes <= 0) return bytes;
    if ((bytes & 3) || (u32)bytes > frames * 4) return OS32_ERR_IO;
#ifdef SND_GAP_DIAG
    if (!fm->started) snd_gap_stream(fm->stream);
    snd_gap_submit(fm->stream, pcm, (u32)bytes);
#endif
    if (!fm->started) {
        int rc = snd2_stream_start(fm->stream);
#ifdef SND_GAP_DIAG
        if (rc) snd_gap_finish(fm->stream, 0, rc);
#endif
        if (rc) return rc;
        fm->started = 1;
    }
    return bytes / 4;
}

int soft_opna_room(struct soft_opna *fm)
{
    SND2_Pos pos;
    int rc = snd2_stream_pos(fm->stream, &pos);
    if (rc) return rc;
    u32 queued = pos.written - pos.played;
    if ((pos.state != SND2_ST_IDLE && pos.state != SND2_ST_RUN) || queued > pos.cap)
        return OS32_ERR_IO;
    return pos.cap - queued;
}

int soft_opna_supply(struct soft_opna *fm)
{
    /* Take one demand snapshot per turn, after publishing any retained suffix. */
    int room = -1;
    while (!fm->stop) {
        if (fm->filled == FM_FRAMES) {
            int n = pcm_submit(fm, fm->pcm + 4 * fm->sent,
                               FM_FRAMES - fm->sent);
            if (n <= 0) return n;
            fm->sent += n;
            if (fm->sent < FM_FRAMES) return 0;
            fm->sent = fm->filled = 0;
            if (room >= 0) room -= n;
        }
        if (room < 0) {
            room = soft_opna_room(fm);
            if (room < 0) return room;
        }
        if (fm->stop || room <= (int)fm->filled) return 0;
        u32 limit = room < FM_FRAMES ? (u32)room : FM_FRAMES;
        u32 samples, frames;
        int edge = soft_opna_render(fm, fm->pcm + 4 * fm->filled,
                                     limit - fm->filled, &samples, &frames);
        if (edge < 0) return edge;
        if (!samples || frames > limit - fm->filled) return OS32_ERR_IO;
        fm->filled += frames;
        if (fm->stop) return 0;
        if (edge) return edge;
    }
    return 0;
}

/* After normal termination, silence fills the unused end of the last
 * device buffer. Only its unaccepted suffix is retried. */
static int fm_drain(struct soft_opna *fm)
{
    if (!fm->filled) return 0;
    kmemset(fm->pcm + 4 * fm->filled, 0, 4 * (FM_FRAMES - fm->filled));
    u32 begin = tick_clock_ms();
    while (!fm->stop && fm->sent < FM_FRAMES) {
        int n = pcm_submit(fm, fm->pcm + 4 * fm->sent, FM_FRAMES - fm->sent);
        if (n < 0) return n;
        fm->sent += n;
        if (n) begin = tick_clock_ms();
        /* A running stream accepts frames well within a second. */
        else if (tick_clock_ms() - begin >= 1000) return OS32_ERR_IO;
        else if (!fm->stop) exec_sys_yield();
    }
    return 0;
}

int soft_opna_finish(struct soft_opna *fm, int normal)
{
    if (!fm->opened) return 0;
    int rc = normal && !fm->stop ? fm_drain(fm) : 0;
    u32 how = normal && !rc && !fm->stop ? SND2_CLOSE_DRAIN : SND2_CLOSE_ABORT;
    int closed = snd2_stream_close_interruptible(fm->stream, how, &fm->stop, &fm->opened);
#ifdef SND_GAP_DIAG
    snd_gap_finish(fm->stream, how == SND2_CLOSE_DRAIN && !fm->stop, rc ? rc : closed);
#endif
    return rc ? rc : closed;
}
