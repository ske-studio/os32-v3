#ifndef OS32_SNDL_H
#define OS32_SNDL_H

#include <stdint.h>
#include "os32api.h"
#include "os32_snd2.h"

#define SNDL_LOOP 1
#define SNDL_PLAYED 1
#define SNDL_RESET 2

/* Link libos32sndl.a. The first call binds the sound table in this AS.
 * sndl_render consumes an interval into interleaved stereo s16le PCM. */
int sndl_init(KernelAPI *api);
int sndl_voice_new(const SND2_Fmt *src, unsigned long *voice);
int sndl_voice_submit(unsigned long voice, const void *pcm, unsigned long bytes,
                      unsigned long flags, unsigned long *buf_id);
int sndl_voice_set(unsigned long voice, unsigned long hz, signed long vol_cb, signed long pan_cb);
int sndl_voice_play(unsigned long voice);
int sndl_voice_stop(unsigned long voice);
int sndl_voice_reset(unsigned long voice);
int sndl_voice_delete(unsigned long voice);
int sndl_voice_done(unsigned long voice, unsigned long *buf_id, unsigned long *how);
int sndl_render(short *pcm, unsigned long frames, unsigned long rate);

#define SNDL_POL_END 0
#define SNDL_POL_SOFT 1
#define SNDL_POL_FALLDOWN 2
#define SNDL_POL_FAIL 3
#define SNDL_REQ_PREFER_SOFT 1
#define SNDL_HW 1
#define SNDL_SOFT 2
#define SNDL_HW_FALL 3
typedef struct {
    u32 size, chip, need, flags;
    u8 fm_ch, ssg_ch, banks, rsv, pol[4];
} SNDL_ChipReq;
typedef struct {
    u32 size, backend, chip, fm_ch, ssg_ch, flags, lost_flags, lost_fm_ch;
} SNDL_ChipGot;

int sndl_open(const SND2_Fmt *fmt, u32 period, u32 lead);
/* Nonblocking. Call at least once every 10 ms for the low-latency stream. */
int sndl_pump(void);
/* Check the running software stream before a 10 ms DOS slice. */
int sndl_prime_slice(void);
/* End or reset unbounded loops before DRAIN. A stopped nonempty queue
 * must be resumed or reset. BUSY leaves the stream open. */
int sndl_close(u32 how);
int sndl_voice_pos(u32 voice, u32 *buffer, u32 *play, u32 *gen);
int sndl_chip_open(const SNDL_ChipReq *rq, u32 *handle, SNDL_ChipGot *got);
/* Read-only descriptors are borrowed for the duration of open. */
typedef struct {
    void *file;
    uint32_t length;
    int (*read_at)(void *, uint32_t, void *, uint32_t);
} SNDL_Sample;
int sndl_chip_open_rhythm(const SNDL_ChipReq *, u32 *, SNDL_ChipGot *,
                          const SNDL_Sample samples[6], int *bad_sample);
int sndl_chip_write(u32 handle, const SND2_RegW *w, u32 n, u32 at_us);
int sndl_chip_read(u32 handle, u32 bank, u32 what, u32 reg);
/* Legacy sessions write up to 256 KiB after a bank 1 status read has applied
 * setup writes and before acquiring a frame window. Upload mode is required
 * even for zero bytes. Success (0) consumes the data synchronously without
 * advancing time, submitting PCM or polling status. INVAL covers invalid
 * arguments, hardware handles and wrong mode. BUSY means queued writes or
 * legacy frame ownership. Sample-clock sessions upload after synchronous
 * setup writes and receive rising IRQ causes. An older table returns NOSYS. */
int sndl_adpcm_write(u32 handle, const unsigned char *data, u32 count);
int sndl_chip_close(u32 handle);

/* Exclusive soft chip after synchronous preloads. Window publishes retained PCM
 * and returns [first,end) in output frames from song start and the rate in Hz.
 * Call at least every 10 ms. Equal ends mean
 * retry later. Write all ticks in order, retry positive short counts at the
 * first unsent register, then commit the exclusive end. A shorter last interval
 * includes the final silence event at end-1. Commit advances first and attempts
 * publication. On device error use ABORT. On success close with DRAIN. */
int sndl_frame_window(u32 handle, uint64_t *first, uint64_t *end, u32 *hz);
int sndl_frame_write(u32 handle, const SND2_RegW *w, u32 n, uint64_t frame);
int sndl_frame_commit(u32 handle, uint64_t end);
/* DRAIN may return AGAIN. Check Esc, yield and retry, or close with ABORT.
 * TIMEOUT reports an aborted drain after 100 ms without PCM progress. */
int sndl_frame_close(u32 handle, u32 how);

/* Select the sample clock on a fresh, exclusive SOFT chip. The rate is
 * 44100 or 22050. Register I/O and ADPCM writes now return the causes on
 * a rising IRQ (A=1, B=2, EOS=4), zero for no edge, or a negative error.
 * reg includes the bank bit. Set status to 1 to read that bank's status. */
int sndl_clock_begin(u32 handle, u32 *rate);
int sndl_sync_write(u32 handle, u32 reg, u32 value);
int sndl_sync_read(u32 handle, u32 reg, u32 status, u32 *value);
/* Supply room for 1..256 stereo output frames. The clock stops after the
 * first event sample. Even a discarded half-rate sample advances samples.
 * Returns the rising IRQ causes. Append at the current PCM buffer offset. */
int sndl_clock_render(u32 handle, unsigned char *pcm, u32 room, u32 *samples, u32 *frames);
/* Submit complete stereo frames. Retry the unaccepted suffix on short
 * writes. Zero means FULL. The first positive write starts the stream.
 * Use frame_close with DRAIN after submitting the final partial buffer,
 * or ABORT to discard pending output. */
int sndl_clock_submit(u32 handle, const unsigned char *pcm, u32 frames);
#endif
