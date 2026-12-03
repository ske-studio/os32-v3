#ifndef SND_GAP_CONTRACT_H
#define SND_GAP_CONTRACT_H

/* Private PC-98 diagnostic protocol over kdebug_call. */
#define SND_GAP_ARM  0x53474101U
#define SND_GAP_INFO 0x53474102U
#define SND_GAP_READ 0x53474103U
#define SND_GAP_CHUNK 4096U
#define SND_GAP_PERIOD 256U
#define SND_GAP_FRAME_BYTES 4U
#define SND_GAP_PERIOD_BYTES (SND_GAP_PERIOD * SND_GAP_FRAME_BYTES)

enum snd_gap_data {
    SND_GAP_SUBMITTED, SND_GAP_DMA, SND_GAP_PERIODS
};

struct snd_gap_info {
    u32 rate, period, lead, drain;
    i32 rc;
    u32 played, written, underruns, epoch, lost;
    u32 submitted_bytes, periods, data_periods, max_pi_copy_us;
};

struct snd_gap_period {
    u32 seg_n, seg_first, hw_before, hw_after, ms, from_pi, copy_us;
};

struct snd_gap_read {
    u32 kind, offset, count;
    unsigned char data[SND_GAP_CHUNK];
};

struct Snd2Stream;
i32 snd_gap_call(u32 op, void *buf, u32 size);
void snd_gap_bind(u32 id, struct Snd2Stream *s);
void snd_gap_stream(u32 id);
void snd_gap_submit(u32 id, const void *pcm, u32 bytes);
void snd_gap_retire(const struct Snd2Stream *s, u32 seg, const void *pcm,
                    u32 before, u32 now, int from_pi);
void snd_gap_lost(const struct Snd2Stream *s);
void snd_gap_snapshot(const struct Snd2Stream *s);
void snd_gap_finish(u32 id, int drain, int rc);

#endif
