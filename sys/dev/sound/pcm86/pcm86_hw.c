#include "pcm86.h"
#include "../fm/fm_module.h"
#include "irq_math.h"
#include "pgalloc.h"
#include "paging.h"

enum { RING_PAGES = PCM86_RING * 4 / PAGE_SIZE };
static struct pcm86_context *active;
static u32 phys, sent;
static int left_q, right_q;
static u8 rate, running, draining;

static int caps(void *ctx, SND2_Caps *out)
{
    (void)ctx;
    *out = (SND2_Caps){
        .fmt_count = 2,
        .fmt = {{44100, 16, 2, SND2_ENC_S16LE, 0},
                {22050, 16, 2, SND2_ENC_S16LE, 0}},
        .period_min = PCM86_BLOCK, .period_max = 2048,
        .ring_frames = PCM86_RING, .volume_steps = 100
    };
    return 0;
}

static void push(void)
{
    pcm86_push((const short *)P2V(phys) + sent * 2, left_q, right_q);
    sent = (sent + PCM86_BLOCK) % PCM86_RING;
}

static int refill(int no_timer)
{
    if (!running || !(no_timer || pcm86_requested())) return IRQ_NONE;
    push();
    pcm86_ack(rate);
    return IRQ_HANDLED;
}

static int hw_ack(void *ctx)
{
    (void)ctx;
    return refill(0);
}

static int service(int no_timer)
{
    /* NP21/W pcm86_cb can deliver the last FIFO request with IRQ disabled.
     * Leave run alone until empty, without refilling or advancing playback. */
    if (draining && no_timer) return IRQ_HANDLED;
    int rc = refill(no_timer);
    if (rc == IRQ_HANDLED) snd2_advance(active->dev);
    return rc;
}

static int hw_volume(void *ctx, u32 left, u32 right)
{
    (void)ctx;
    left_q = left * 65536 / 100;
    right_q = right * 65536 / 100;
    return 0;
}

static void free_ring(void)
{
    pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, phys / PAGE_SIZE, RING_PAGES);
    phys = 0;
}

static int hw_open(void *ctx, const SND2_Fmt *fmt, u32 period, u8 **ring)
{
    struct pcm86_context *adapter = ctx;
    (void)period;
    phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, RING_PAGES);
    if (!phys) return OS32_ERR_NOSPC;
    int rc = fm_pcm86_open(service);
    if (rc) {
        free_ring();
        return rc;
    }
    active = adapter;
    rate = fmt->rate == 44100 ? 0 : 2;
    hw_volume(ctx, 100, 100);
    *ring = P2V(phys);
    return 0;
}

static int hw_start(void *ctx)
{
    (void)ctx;
    pcm86_prepare(rate);
    sent = 0;
    push();
    push();
    pcm86_run(rate);
    running = 1;
    fm_pcm86_ready();
    return 0;
}

static int hw_pos(void *ctx, u32 *frame)
{
    (void)ctx;
    /* Keep the most recently sent block protected until the next push. */
    *frame = (sent + PCM86_RING - PCM86_BLOCK) % PCM86_RING;
    return 0;
}

static int hw_stop(void *ctx, int closing)
{
    (void)ctx;
    if (!running) return 0;
    running = 0;
    draining = closing;
    if (closing) pcm86_disable_irq(rate);
    else pcm86_reset(rate);
    return 0;
}

static int hw_release(void *ctx, int leak)
{
    (void)ctx;
    (void)leak;
    if (!active) return 0;
    if (draining) {
        pcm86_wait_empty();
        pcm86_reset(rate);
    }
    fm_pcm86_close();
    draining = 0;
    active = 0;
    free_ring();
    return 0;
}

const SndBackend pcm86_backend = {
    .abi = SND_HAL2_ABI, .caps = caps, .hw_open = hw_open,
    .hw_start = hw_start, .hw_pos = hw_pos, .hw_ack = hw_ack,
    .hw_stop = hw_stop, .hw_release = hw_release, .hw_volume = hw_volume
};
