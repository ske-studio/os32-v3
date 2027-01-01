/* ES1370_DESIGN §§3–4. ENSONIQ CONCERT rev 2.3 and AK4531.
 * Sequence references: NetBSD/OpenBSD eap.c (DAC2), FreeBSD es137x.c (codec). */
#include "es1370.h"
#include "io.h"
#include "sys/hal/time/cpu_calibrate.h"
#include "sys/kern/irq/irq.h"

enum {
    CONTROL = 0, STATUS = 4, PAGE_SELECT = 0x0c, CODEC = 0x10,
    SERIAL = 0x20, SAMPLES = 0x28, ADDRESS = 0x38, COUNT = 0x3c,
    CODEC_ENABLE = 1 << 1, DAC2_ENABLE = 1 << 5, CODEC_BUSY = 1 << 10,
    DAC2_IRQ = 1 << 9, DAC2_PENDING = (1U << 31) | (1 << 1),
    DAC2_S16_STEREO = (2 << 19) | (1 << 3) | (1 << 2)
};

static int es_codec(struct es1370_context *c, u32 number, u32 value)
{
    for (unsigned i = 0; i < 4096; i++) {
        if (!(inpd(c->io + STATUS) & CODEC_BUSY)) {
            outpw(c->io + CODEC, (number << 8) | value);
            return 0;
        }
        cpu_delay_us(1);
    }
    return -1;
}

static int es_volume(void *ctx, u32 l, u32 r)
{
    if (es_codec(ctx, 0, l ? 32 - l : 0x80)) return -1;
    return es_codec(ctx, 1, r ? 32 - r : 0x80);
}

static int es_caps(void *ctx, SND2_Caps *out)
{
    (void)ctx;
    out->fmt_count = 2;
    out->fmt[0] = (SND2_Fmt){44100, 16, 2, SND2_ENC_S16LE, 0};
    out->fmt[1] = (SND2_Fmt){22050, 16, 2, SND2_ENC_S16LE, 0};
    out->period_min = 256;
    out->period_max = 2048;
    out->ring_frames = ES_FRAMES;
    out->volume_steps = 32;
    return 0;
}

static int es_open(void *ctx, const SND2_Fmt *f, u32 period, u8 **ring)
{
    struct es1370_context *c = ctx;
    c->ctrl = CODEC_ENABLE | ((1411200 / f->rate - 2) << 16);
    outpd(c->io + CONTROL, c->ctrl);
    c->period = period;
    if (es_volume(c, 32, 32)) return -1;
    *ring = c->ring;
    return 1;
}

static void enable_irq(struct es1370_context *c)
{
    outpd(c->io + SERIAL, c->sic & ~DAC2_IRQ);
    outpd(c->io + SERIAL, c->sic);
}

static int es_start(void *ctx)
{
    struct es1370_context *c = ctx;
    c->sic = DAC2_S16_STEREO | DAC2_IRQ;
    enable_irq(c);
    outpd(c->io + PAGE_SELECT, 0x0c);
    outpd(c->io + ADDRESS, c->ring_bus);
    outpd(c->io + COUNT, ES_FRAMES - 1);
    outpd(c->io + SAMPLES, c->period - 1);
    outpd(c->io + CONTROL, c->ctrl | DAC2_ENABLE);
    return 0;
}

static int es_irq(unsigned int irq, void *arg)
{
    struct es1370_context *c = arg;
    (void)irq;
    if ((inpd(c->io + STATUS) & DAC2_PENDING) != DAC2_PENDING) return IRQ_NONE;
    enable_irq(c);
    snd2_advance(c->dev);
    return IRQ_HANDLED;
}

static int es_pos(void *ctx, u32 *frame)
{
    struct es1370_context *c = ctx;
    *frame = inpd(c->io + COUNT) >> 16;
    return 0;
}

static int es_stop(void *ctx, int closing)
{
    struct es1370_context *c = ctx;
    (void)closing;
    outpd(c->io + CONTROL, c->ctrl);
    outpd(c->io + SERIAL, c->sic & ~DAC2_IRQ);
    return 0;
}

static int es_release(void *ctx, int leak)
{
    (void)ctx;
    (void)leak;
    return 0;
}

const SndBackend *es1370_module_init(struct es1370_context *c)
{
    static const SndBackend backend = {
        .abi = SND_HAL2_ABI, .caps = es_caps, .hw_open = es_open,
        .hw_start = es_start, .hw_pos = es_pos, .hw_stop = es_stop,
        .hw_release = es_release, .hw_volume = es_volume
    };
    outpd(c->io + CONTROL, CODEC_ENABLE);
    outpd(c->io + SERIAL, 0);
    /* Normal power, clock 0, voice only. Voice 6 and master 0 give 0 dB. */
    if (es_codec(c, 0x16, 3) || es_codec(c, 0x17, 0) ||
        es_codec(c, 0x10, 0) || es_codec(c, 0x11, 0x0c) ||
        es_codec(c, 2, 6) || es_codec(c, 3, 6) || es_volume(c, 32, 32)) return 0;
    c->isr = es_irq;
    return &backend;
}
