#ifndef SNDL_LIVE_H
#define SNDL_LIVE_H
#include "sndl.h"
#include "mix.h"
extern KernelAPI *sound_api;
uint32_t sndl_mix_generation(uint32_t id);
int sndl_mix_queued(void);
int sndl_mix_can_drain(void);
int sndl_mix_pending(void);
void sndl_mix_abort(void);
#endif
