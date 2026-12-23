#include "awacs.h"
#include "endian_dma.h"
#include "sys/hal/time/tick_clock.h"

static struct awacs_context *current;
static u32 next;

static int caps(void *ctx, SND2_Caps *out)
{
    (void)ctx;
    /* snd2_register and snd2_refill_caps supply a zeroed record. */
    out->fmt_count = 2;
    out->fmt[0] = (SND2_Fmt){44100, 16, 2, SND2_ENC_S16LE, 0};
    out->fmt[1] = (SND2_Fmt){22050, 16, 2, SND2_ENC_S16LE, 0};
    out->period_min = AW_BLOCK;
    out->period_max = 2048;
    out->ring_frames = AW_RING;
    out->volume_steps = 100;
    return 0;
}

static int hw_open(void *ctx, const SND2_Fmt *f, u32 period, u8 **ring)
{
    struct awacs_context *c = ctx;
    (void)period;
    mmio_wr32_le(c->odma + DMA_CONTROL, 0xFC000000);
    while (mmio_rd32_le(c->odma + DMA_STATUS) & DMA_RUN) {}
    awacs_codec_open(c, f->rate);
    *ring = c->ring;
    return 0;
}

static void awacs_tick(void)
{
    snd2_advance(current->dev);
}

/* §4-1. The ring occupies the four pages following the command page. */
static int hw_start(void *ctx)
{
    struct awacs_context *c = ctx;
    current = c;
    next = 0;
    for (u32 i = 0; i <= AW_SLOTS; ++i) {
        u8 *cmd = c->cmd + i * AW_CMD_SIZE;
        int branch = i == AW_SLOTS;
        mmio_wr32_le(cmd, branch ? NOP_BRANCH : OUT_MORE);
        mmio_wr32_le(cmd + 4, branch ? 0 : c->cmd_pa + AW_PAGE + i * AW_BYTES);
        mmio_wr32_le(cmd + 8, branch ? c->cmd_pa : 0);
        mmio_wr32_le(cmd + 12, 0);
    }
    mmio_wr32_le(c->odma + INTSELECT, 0xFF000000);
    mmio_wr32_le(c->odma + CMDPTR_HI, 0);
    mmio_wr32_le(c->odma + CMDPTR_LO, c->cmd_pa);
    /* PowerPC mmio_wr32_le issues sync before the RUN store. */
    mmio_wr32_le(c->odma + DMA_CONTROL, 0xD8008000);
    tick_pcm_set(awacs_tick);
    return 0;
}

/* §4-2. Only retire completed blocks, including across the branch. */
static int hw_pos(void *ctx, u32 *frame)
{
    struct awacs_context *c = ctx;
    for (;;) {
        u8 *status = c->cmd + next * AW_CMD_SIZE + 12;
        if (!(mmio_rd32_le(status) >> 16)) break;
        mmio_wr32_le(status, 0);
        next = (next + 1) % AW_SLOTS;
    }
    *frame = next * AW_BLOCK;
    return 0;
}

static int hw_ack(void *ctx)
{
    (void)ctx;
    return 0;
}

/* §4-3. Resync retries from advance. Close waits in release. */
static int busy(struct awacs_context *c)
{
    return (mmio_rd32_le(c->odma + DMA_STATUS) & ACTIVE_FLUSH) != 0;
}

static int hw_stop(void *ctx, int closing)
{
    struct awacs_context *c = ctx;
    /* Stop once. A resync retry only watches ACTIVE and FLUSH fall. */
    if (closing || (mmio_rd32_le(c->odma + DMA_STATUS) & DMA_RUN))
        mmio_wr32_le(c->odma + DMA_CONTROL, 0xA0002000);
    if (!closing) return busy(c);
    tick_pcm_set(0);
    return 0;
}

static int hw_release(void *ctx, int leak)
{
    (void)leak;
    while (busy(ctx)) {}
    return 0;
}

const SndBackend awacs_backend = {
    .abi = SND_HAL2_ABI, .caps = caps, .hw_open = hw_open, .hw_start = hw_start,
    .hw_pos = hw_pos, .hw_ack = hw_ack, .hw_stop = hw_stop,
    .hw_release = hw_release, .hw_volume = awacs_volume
};
