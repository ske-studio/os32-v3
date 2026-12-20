#ifndef PCM86_H
#define PCM86_H
#include "sys/hal/sound/snd2_int.h"

enum { PCM86_RING = 4096, PCM86_BLOCK = 256 };

struct pcm86_context {
    u32 dev;
};
extern const SndBackend pcm86_backend;

void pcm86_reset(u8 rate);
void pcm86_prepare(u8 rate);
void pcm86_run(u8 rate);
void pcm86_disable_irq(u8 rate);
void pcm86_wait_empty(void);
int pcm86_requested(void);
void pcm86_ack(u8 rate);
void pcm86_push(const short *src, int left, int right);
#endif
