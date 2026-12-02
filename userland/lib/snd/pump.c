#include "live.h"

static u32 stream, rate, written, sent, buffered;
static int opened;
static int16_t scratch[2048];
static int32_t stereo[2048];
static SndlMixSpan records[512];
static uint32_t generations[512];
static unsigned count;
static struct { u32 voice, buffer, frame, generation; } cursor[SNDL_VOICE_MAX];

int sndl_open(const SND2_Fmt *fmt, u32 period, u32 lead)
{
    if (!sound_api || !fmt || fmt->channels != 2 || fmt->bits != 16 ||
        fmt->enc != SND2_ENC_S16LE || !fmt->rate || fmt->flags) return OS32_ERR_INVAL;
    if (opened) return OS32_ERR_BUSY;
    int failure = OS32_ERR_NOSYS;
    int devices = sound_api->snd2_dev_count();
    for (int i = 0; i < devices; ++i) {
        SND2_DevInfo info;
        if (sound_api->snd2_dev_info(i, &info) || info.kind != SND2_KIND_PCM_OUT) continue;
        SND2_StreamDesc d = {.size=sizeof d, .dev=info.dev, .fmt=*fmt,
                             .period_frames=period, .lead_periods=lead};
        int rc = sound_api->snd2_stream_open(&d, &stream);
        if (rc) {
            failure = rc;
            continue;
        }
        rate = fmt->rate;
        opened = 1;
        written = count = buffered = sent = 0;
        __builtin_memset(cursor, 0, sizeof cursor);
        return 0;
    }
    return failure;
}

static int record(void *ctx, const SndlMixSpan *s)
{
    (void)ctx;
    if (count == 512) return 0;
    generations[count] = sndl_mix_generation(s->voice);
    records[count] = *s;
    records[count++].offset += written + buffered - sent;
    return 1;
}

static u32 frame_at(const SndlMixSpan *s, u32 distance)
{
    uint64_t frame = s->first + (((uint64_t)distance*s->step16 + s->phase16) >> 16);
    return s->loop_len ? frame % s->loop_len : frame;
}

static void retire(u32 played)
{
    unsigned keep = 0;
    for (unsigned i = 0; i < count; ++i) {
        SndlMixSpan *s = &records[i];
        if ((int32_t)(played - s->offset - s->count) < 0) {
            generations[keep] = generations[i];
            records[keep++] = *s;
            continue;
        }
        unsigned k = (s->voice-1) % SNDL_VOICE_MAX;
        cursor[k].voice = s->voice;
        cursor[k].generation = generations[i];
        cursor[k].buffer = s->buf_id;
        cursor[k].frame = frame_at(s, s->count);
        if (s->last) sndl_mix_played(s->voice, s->buf_id);
    }
    count = keep;
}

int sndl_voice_pos(u32 voice, u32 *buffer, u32 *play, u32 *gen)
{
    if (!opened || !play || sndl_mix_position(voice, buffer, gen)) return OS32_ERR_INVAL;
    SND2_Pos p;
    int rc = sound_api->snd2_stream_pos(stream, &p);
    if (rc) return rc;
    retire(p.played);
    unsigned k = (voice-1) % SNDL_VOICE_MAX;
    *play = 0;
    if (cursor[k].voice == voice && cursor[k].generation == sndl_mix_generation(voice)) {
        *play = cursor[k].frame;
        *buffer = cursor[k].buffer;
    }
    for (unsigned i = 0; i < count; ++i) {
        SndlMixSpan *s = &records[i];
        u32 distance = p.played - s->offset;
        if (s->voice != voice) continue;
        if (distance < s->count) {
            *buffer = s->buf_id;
            *play = frame_at(s, distance);
        } else if (cursor[k].voice == voice && generations[i] != sndl_mix_generation(voice)) {
            /* A pre-reset span still lies beyond this silent gap. */
            *buffer = cursor[k].buffer;
            *play = cursor[k].frame;
        }
        break;
    }
    return 0;
}

/* Render after the preceding buffer has been accepted in full. */
static int render(u32 n)
{
    __builtin_memset(stereo, 0, n * 2 * sizeof(*stereo));
    int rc = sndl_mix_render(stereo, n, rate, record, 0);
    if (rc) return rc;
    sndl_mix_finish(stereo, scratch, n);
    sent = 0;
    buffered = n;
    return 0;
}

static int publish_frames(u32 n)
{
    int bytes = sound_api->snd2_stream_write(stream, scratch + 2 * sent, n * 4);
    if (bytes <= 0) return bytes;
    if ((bytes & 3) || (u32)bytes > n * 4) return OS32_ERR_IO;
    sent += bytes / 4;
    written += bytes / 4;
    return bytes / 4;
}

static int pump(int draining)
{
    if (!opened) return OS32_ERR_INVAL;
    SND2_Pos pos;
    int rc = sound_api->snd2_stream_pos(stream, &pos);
    if (rc) return rc;
    retire(pos.played);
    if (pos.state == SND2_ST_FAULTED) return OS32_ERR_IO;
    u32 queued = written - pos.played;
    if (queued > pos.cap) return -1;
    u32 space = pos.cap - queued;
    while (space) {
        if (sent == buffered) {
            if (draining && pos.state != SND2_ST_IDLE && !sndl_mix_queued()) break;
            u32 n = space > 1024 ? 1024 : space;
            rc = render(n);
            if (rc) return rc;
        }
        u32 n = buffered - sent;
        if (n > space) n = space;
        int accepted = publish_frames(n);
        if (accepted <= 0) return accepted;
        space -= accepted;
    }
    if (pos.state == SND2_ST_IDLE && pos.cap)
        return sound_api->snd2_stream_start(stream);
    return 0;
}

int sndl_pump(void)
{
    return pump(0);
}

static int close_stream(u32 how)
{
    int rc = sound_api->snd2_stream_close(stream, how);
    SND2_Pos pos;
    if (!rc || sound_api->snd2_stream_pos(stream, &pos) == OS32_ERR_STALE) {
        opened = 0;
        if (how == SND2_CLOSE_ABORT || rc) sndl_mix_abort();
    }
    return rc;
}

int sndl_close(u32 how)
{
    if (!opened || how > SND2_CLOSE_ABORT) return OS32_ERR_INVAL;
    int drain_error = 0;
    if (how == SND2_CLOSE_DRAIN) {
        /* A stopped queue or an unbounded loop needs an application decision. */
        if (!sndl_mix_can_drain()) return OS32_ERR_BUSY;
        while (sndl_mix_pending() || sent < buffered) {
            int rc = pump(1);
            if (rc == OS32_ERR_IO || rc == OS32_ERR_STALE) {
                drain_error = rc;
                how = SND2_CLOSE_ABORT;
                break;
            }
            if (rc && rc != OS32_ERR_AGAIN) return rc;
            sound_api->sys_yield();
        }
    }
    int rc = close_stream(how);
    return drain_error ? drain_error : rc;
}
