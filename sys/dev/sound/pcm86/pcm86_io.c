/* Register sequences: docs/design/drivers/sound/pcm86.md (F, O and A0). */
#include "pcm86.h"
#include "io.h"

enum { DAC = 0xa466, CONTROL = 0xa468, FORMAT = 0xa46a, FIFO = 0xa46c };

void pcm86_reset(u8 rate)
{
    outp(CONTROL, rate);
    outp(CONTROL, rate | 8);
    outp(CONTROL, rate);
}

void pcm86_prepare(u8 rate)
{
    pcm86_reset(rate);
    outp(DAC, 0xa0);
    outp(FORMAT, (inp(FORMAT) & 0x88) | 0x32);
    outp(CONTROL, rate);
    outp(CONTROL, rate | 0x10);
    outp(CONTROL, rate | 0x30);
    outp(FORMAT, 0x06);
}

void pcm86_ack(u8 rate)
{
    outp(CONTROL, rate | 0xa0);
    outp(CONTROL, rate | 0xb0);
}

void pcm86_run(u8 rate)
{
    outp(CONTROL, rate | 0xb0);
    pcm86_ack(rate);  /* IRQ enable while empty can leave a stale request. */
}

int pcm86_requested(void)
{
    return (inp(CONTROL) & 0x30) == 0x30;
}

void pcm86_disable_irq(u8 rate)
{
    outp(CONTROL, rate | 0x80);
}

void pcm86_wait_empty(void)
{
    while (!(inp(DAC) & 0x40)) {}
}

static inline void sample(int x, int q)
{
    u16 word = q == 65536 ? x : (x * q) >> 16;
    outp(FIFO, word >> 8);
    outp(FIFO, word & 255);
}

void pcm86_push(const short *src, int left, int right)
{
    for (unsigned i = 0; i < PCM86_BLOCK; ++i) {
        sample(*src++, left);
        sample(*src++, right);
    }
}
