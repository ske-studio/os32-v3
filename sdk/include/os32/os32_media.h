#ifndef OS32_MEDIA_H
#define OS32_MEDIA_H

#include "os32_gfx2_draw.h"                             /* GX */
#define MEDIA_NOAUDIO 1
#define MEDIA_NOVIDEO 2
enum { MC_NONE, MC_PCM, MC_ADPCM, MC_MPA, MC_AC3, MC_AAC, MC_VORBIS, MC_FLAC, MC_MPEG1, MC_MPEG2, MC_H264, MC_OTHER };
enum { MW_OK, MW_UNKNOWN, MW_NOTBUILT, MW_PROFILE, MW_SIZE };   /* 流れを解けない理由: 知らない形式、この版に入っていない、Baseline と確認できない、大きすぎる */
typedef struct { unsigned long size, dur_ms, bitrate, frames;                 /* frames = 絵の総数。0 = 分からない */
                 unsigned long a_codec, a_why, a_hz, a_ch, v_codec, v_why, v_w, v_h, v_fps1000, shown, dropped, how, cpu_ok;
                 char container[8], a_name[12], v_name[12]; } MediaInfo;      /* how = GFX2_HOW_HW・SW、3 = 圧縮のまま */
typedef struct Media Media;
int media_open(const char *path, unsigned long flags, Media **m);  /* 見分け → 流れを選ぶ → デコーダーを用意。音の声もここで作る */
int media_info(Media *m, MediaInfo *o);
int media_fits(Media *m, int sw, int sh);              /* 縮めずに画面に入る時は真 */
int media_video(Media *m, GX *g);                       /* 絵を全画面の g に出す。media_play の前に 1 回。呼ばなければ絵は解かない */
int media_play(Media *m);  int media_pause(Media *m, int on);
int media_seek(Media *m, unsigned long ms, unsigned long *got_ms);
int media_pos(Media *m, unsigned long *ms);
int media_step(Media *m, unsigned long *wait_ms);
int media_volume(Media *m, long vol_cb);                /* −6000〜0 (1/100 dB) */
int media_close(Media *m);

#endif
