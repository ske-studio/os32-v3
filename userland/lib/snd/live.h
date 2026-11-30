#ifndef SNDL_LIVE_H
#define SNDL_LIVE_H
#include "sndl.h"
#include "mix.h"
extern KernelAPI *sound_api;
int sndl_pcm_release(u32 how);
int sndl_pcm_active(void);
int sndl_slice_pending(void);
#define SNDL_SOFT_PERIOD 256U
struct SndlWindow { u32 now, frames, offset, render_limit; };
int sndl_chip_prepare(struct SndlWindow *window);
int sndl_chip_mix(int32_t *stereo, unsigned frames, unsigned rate, const struct SndlWindow *window);
int sndl_soft_pcm_acquire(const SND2_Fmt *fmt);
uint32_t sndl_mix_generation(uint32_t id);
int sndl_mix_queued(void);
int sndl_mix_can_drain(void);
int sndl_mix_pending(void);
void sndl_mix_abort(void);
extern u32 sndl_frame_owner;
int sndl_frame_release(u32 how);
int sndl_frame_claim(u32 handle);
int sndl_frame_space(u32 *frames, u32 *hz);
unsigned char *sndl_frame_buffer(void);
void sndl_frame_buffered(u32 frames);
struct FmVoice *sndl_frame_voice(u32 handle);
u32 sndl_pcm_rate(void);
int sndl_pcm_submit(const unsigned char *pcm, u32 frames);
#endif
