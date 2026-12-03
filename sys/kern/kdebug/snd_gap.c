#include "types.h"
#include "snd_gap_contract.h"
#include "arch_tick_budget.h"
#include "kstring.h"
#include "memmap.h"
#include "pgalloc.h"
#include "snd2_int.h"

/* 617 periods in the finite fixture, plus room for gaps and stop latency. */
#define GAP_PERIODS 640U
#define GAP_PCM_BYTES (GAP_PERIODS * SND_GAP_PERIOD_BYTES)
#define GAP_PAGES ((sizeof(struct gap_storage) + MEM_PAGE_SIZE - 1) / MEM_PAGE_SIZE)

struct gap_storage {
    u8 submitted[GAP_PCM_BYTES];
    u8 dma[GAP_PCM_BYTES];
    struct snd_gap_period periods[GAP_PERIODS];
    struct snd_gap_append append[SND2_MAX_SEGMENTS];
};

static struct gap_storage *storage;
static const Snd2Stream *stream;
static u32 stream_id;
static int armed, ready;
static struct snd_gap_info info;

static i32 read_capture(struct snd_gap_read *request)
{
    const void *src;
    u32 length;
    switch (request->kind) {
    case SND_GAP_SUBMITTED:
        src = storage->submitted;
        length = info.submitted_bytes;
        break;
    case SND_GAP_DMA:
        src = storage->dma;
        length = info.periods * SND_GAP_PERIOD_BYTES;
        break;
    case SND_GAP_PERIODS:
        src = storage->periods;
        length = info.periods * sizeof(storage->periods[0]);
        break;
    default:
        return OS32_ERR_INVAL;
    }
    if (request->count > sizeof(request->data) || request->offset > length ||
        request->count > length - request->offset)
        return OS32_ERR_INVAL;
    kmemcpy(request->data, (const u8 *)src + request->offset, request->count);
    return 0;
}

i32 snd_gap_call(u32 op, void *buf, u32 size)
{
    if (op == SND_GAP_ARM) {
        if (buf || size) return OS32_ERR_INVAL;
        if (stream) return OS32_ERR_BUSY;
        /* Reuse the diagnostic allocation across the eight foreground runs. */
        if (!storage) {
            u32 phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, GAP_PAGES);
            if (!phys) return OS32_ERR_NOSPC;
            storage = P2V(phys);
        }
        info = (struct snd_gap_info){.rc = OS32_ERR_IO};
        kmemset(storage->append, 0, sizeof(storage->append));
        ready = 0;
        armed = 1;
        return 0;
    }
    if (!buf || (op == SND_GAP_INFO ? size != sizeof(info) :
                                    size != sizeof(struct snd_gap_read)))
        return OS32_ERR_INVAL;
    if (!ready) return OS32_ERR_BUSY;
    if (op == SND_GAP_INFO) {
        kmemcpy(buf, &info, sizeof(info));
        return 0;
    }
    return read_capture(buf);
}

void snd_gap_bind(u32 id, struct Snd2Stream *s)
{
    if (!armed) return;
    armed = 0;
    stream = s;
    stream_id = id;
    info.rate = s->fmt.rate;
    info.period = s->period;
    info.lead = s->lead;
    if (s->period != SND_GAP_PERIOD || snd2_frame_bytes(s) != SND_GAP_FRAME_BYTES ||
        s->fmt.enc != SND2_ENC_S16LE)
        ++info.lost;
}

void snd_gap_submit(u32 id, const void *pcm, u32 bytes)
{
    if (!stream || stream_id != id) return;
    if (bytes > GAP_PCM_BYTES - info.submitted_bytes) {
        ++info.lost;
        return;
    }
    kmemcpy(storage->submitted + info.submitted_bytes, pcm, bytes);
    info.submitted_bytes += bytes;
}

void snd_gap_clear(const struct Snd2Stream *s, u32 seg)
{
    if (stream == s) storage->append[seg] = (struct snd_gap_append){0};
}

void snd_gap_append(const struct Snd2Stream *s, u32 seg, u32 now, u32 hw, u32 flags)
{
    if (stream != s) return;
    /* A later append can finish the period without taking the exception. */
    flags |= storage->append[seg].flags & SND_GAP_PERIOD_MARGIN;
    if (flags & SND_GAP_APPEND_MARGIN) flags |= SND_GAP_PERIOD_MARGIN;
    storage->append[seg] = (struct snd_gap_append){now, s->last_hw, hw, flags};
}

void snd_gap_retire(const struct Snd2Stream *s, u32 seg, const void *pcm,
                    u32 before, u32 now, int from_pi)
{
    if (stream != s) return;
    if (info.periods == GAP_PERIODS || s->period != SND_GAP_PERIOD ||
        snd2_frame_bytes(s) != SND_GAP_FRAME_BYTES) {
        ++info.lost;
        return;
    }
    u32 index = info.periods++;
    u32 begin = arch_tick_budget_base();
    kmemcpy(storage->dma + index * SND_GAP_PERIOD_BYTES, pcm, SND_GAP_PERIOD_BYTES);
    u32 copy_us = arch_tick_budget_elapsed(begin);
    storage->periods[index] = (struct snd_gap_period){
        s->seg_n[seg], s->seg_n[seg] ? s->seg_first[seg] : ~0U,
        before, s->last_hw, now, from_pi, copy_us, storage->append[seg]
    };
    if (s->seg_n[seg]) info.data_periods = index + 1;
    if (from_pi && copy_us > info.max_pi_copy_us) info.max_pi_copy_us = copy_us;
}

void snd_gap_lost(const struct Snd2Stream *s)
{
    if (stream == s) ++info.lost;
}

void snd_gap_snapshot(const struct Snd2Stream *s)
{
    if (stream != s) return;
    info.played = s->played;
    info.written = s->written;
    info.underruns = s->underruns;
    info.epoch = s->epoch;
    stream = 0;
    ready = 1;
}

void snd_gap_finish(u32 id, int drain, int rc)
{
    if (!ready || stream_id != id) return;
    info.drain = drain;
    info.rc = rc;
}
