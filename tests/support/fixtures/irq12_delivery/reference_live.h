#ifndef SNDL_LIVE_H
#define SNDL_LIVE_H
#include "sndl.h"
#include "userland/lib/snd/mix.h"
extern KernelAPI *sound_api;
int sndl_pcm_release(u32 how);
int sndl_pcm_active(void);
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
int sndl_pcm_clock_close(u32 how);
int sndl_frame_claim(u32 handle);
struct FmVoice *sndl_frame_voice(u32 handle);
u32 sndl_pcm_rate(void);
int sndl_pcm_submit(const unsigned char *pcm, u32 frames);
/* DRAIN retires accepted PCM. ABORT stops the device and releases the chip. */
int sndl_frame_close(u32 handle, u32 how);

/* Select the sample clock on a fresh, exclusive SOFT chip. The rate is
 * 44100 or 22050. Register I/O and ADPCM writes now return the causes on
 * a rising IRQ (A=1, B=2, EOS=4), zero for no edge, or a negative error.
 * reg includes the bank bit. Set status to 1 to read that bank's status. */
int sndl_clock_begin(u32 handle, u32 *rate);
int sndl_sync_write(u32 handle, u32 reg, u32 value);
#include "os32_opna_snapshot.h"
int sndl_clock_snapshot(u32 handle, OS32_OpnaSnapshot *out);
int sndl_sync_read(u32 handle, u32 reg, u32 status, u32 *value);
/* Supply room for 1..256 stereo output frames. The clock stops after the
 * first event sample. Even a discarded half-rate sample advances samples.
 * Returns the rising IRQ causes. Append at the current PCM buffer offset. */
int sndl_clock_render(u32 handle, unsigned char *pcm, u32 room, u32 *samples, u32 *frames);
/* Available output frames for an exclusive sample-clock chip. */
int sndl_clock_room(u32 handle);
/* Submit complete stereo frames. Retry the unaccepted suffix on short
 * writes. Zero means FULL. The first positive write starts the stream.
 * Use frame_close with DRAIN after submitting the final partial buffer,
 * or ABORT to discard pending output. */
int sndl_clock_submit(u32 handle, const unsigned char *pcm, u32 frames);
#endif

