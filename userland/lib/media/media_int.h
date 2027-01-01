#ifndef MEDIA_INT_H
#define MEDIA_INT_H

#include "sndl.h"
#include "os32_media.h"
#include "os32_gfx2_video.h"
#include <stdlib.h>
#include <string.h>

extern KernelAPI *kapi;
typedef unsigned long long u64;
typedef long long s64;
typedef short s16;
#define MP_NOPTS (-9223372036854775807LL - 1)
#define MEDIA_PICS 18u
#define MEDIA_CUE 18u
#define MEDIA_FRAMES 20u
_Static_assert(MEDIA_CUE >= 1 && MEDIA_CUE <= MEDIA_PICS, "cue");
#define MEDIA_AHEAD_MS 751u
#define SHEET_FRAMES 1024u
typedef struct { int fd; u64 size, base; u32 len; u8 pump; u8 buf[32768]; } Mio;                 /* 塊 1 つ */
typedef struct { Mio *f; u64 pos; } MPull;
u32 mpull_read(MPull *p, void *dst, u32 n);
int mpull_seek(MPull *p, s64 off, int whence);
const u8 *mio_at(Mio *f, u64 off, u32 n);              /* 頭を読む用。n ≤ 4096 が続いて見える。端にかかれば off から 32 KiB 読み直す。0 = ファイルの外・読めない */
int       mio_copy(Mio *f, u64 off, void *dst, u32 n); /* 中身を運ぶ用。塊にある分は写し、残りは 32 KiB ずつ dst へ直に読む (間に sndl_pump)。0 / OS32_ERR_IO。数を読むのは mio_be32 など、バイトから組む関数 (整列を仮定しない) */
typedef struct { u32 off, len; s64 pts; u64 pos; u8 key, ref, more, rsv; } MMark;       /* pts は µs、無ければ MP_NOPTS。pos = ファイルの位置 (PS・TS だけ)。more = 次の印へ続く (PS・TS の集め) */
typedef struct { u8 *base; u32 cap, r, w; MMark *mk; u32 mcap, mr, mw; u8 eof; } MQueue;  /* 続いたバイト列 + 印。尻に入らない時は残りを頭へ詰める */
void mq_finish(MQueue *q);
u8  *mq_room(MQueue *q, u32 n);                        /* 続いた n バイトの書き先。0 = 満杯 (バイトか印のどちらかが尽きた) */
int  mq_grow(MQueue *q);                               /* 尽きた方 (バイトか印) を 2 倍に取り直す。0 / OS32_ERR_NOSPC */
#define MEDIA_QMAX (4u << 20)                          /* 超えるまで 2 倍 (映像は 1 回伸びて 4,864 KiB で止まる) */
void mq_put(MQueue *q, u32 n, s64 pts, u32 flags);  void mq_eat(MQueue *q, u32 bytes);   /* 直前の mq_room の分を確定 / 頭から返す (印も進む) */
typedef struct { u32 codec, why, hz, ch, bits, w, h, par_n, par_d, fps1000, extra_len, nal_len;
                 const u8 *extra;                       /* avcC・esds など。読み手が malloc し、Media が閉じるまで持つ */
                 s64 start, period; u64 pos;            /* start = 最初の時刻 (読み手が 0 に直す元)、pos = この流れの読む位置 */
                 s64 disp, hold_pts, shift; u32 hold_dur; u16 tr_ref; u8 held, ilace;
                 u8 seq[12 + 2*64 + 10], seq_len;      /* MPEG sequence header, matrices and sequence extension */
                 MQueue q; u8 used, pull, cut, be; } MStream;   /* cut = 0 続いたバイト、1 MPEG の開始符号、3 印 1 つが 1 単位 */
typedef struct { const u8 *p; u32 n, eat, dur; s64 pts, prev; u8 key, ref; } MUnit;                /* 復号単位。絵は 1 枚 (場 2 つ・スライス全部)、音は続いたバイト。eat = 置き場の頭からこの単位の終わりまで (mq_eat に渡す数) */
u32 start_code(const u8 *p, u32 n, u32 i);
int h264_nal(const u8 *p, u32 n, u32 width, u32 *at, const u8 **nal);
int media_unit(MStream *s, MUnit *u);                  /* 1 = ある、0 = もっと要る、2 = 終わり。置き場からは取り除かない (使った後に枠が mq_eat) */
typedef struct MReader { const char *name;              /* コンテナの読み手 */
    int  (*probe)(const u8 *head, u32 n, const char *ext);   /* 先頭 4 KiB と拡張子。0〜100 点。一番高い読み手が開く */
    int  (*open)(Media *m);                             /* st[] を埋める。0 / 負。失敗しても close が呼ばれる */
    int  (*fill)(Media *m, int want);                   /* want = 足りない流れ。1 = 積んだ、0 = 置き場に入らない (入らなかった流れを m->full に書く)、2 = 終わり、負 = 誤り */
    int  (*seek)(Media *m, s64 us, int back, s64 *got); /* 鍵の位置へ。1 = 終端。置き場を空にするのは枠。NOSYS = 送れない */
    void (*close)(Media *m);
} MReader;
typedef struct { s16 *pcm; u32 cap, frames, hz, ch, skip; u8 le; } MPcmOut;   /* 1 か 2 ch・16 bit。skip = 平均する元のフレーム数。frames = 枚にもう入っている数 (続きはその後ろへ書く)。le: 1 = 中身は LE のバイト列 (WAV の 16 bit を写しただけの時)、0 = ネイティブの並び (デコーダーが計算した値) */
typedef struct { s64 pts; u8 slot; } MPic;
typedef struct MFrame { const u8 *pl[3]; u32 pitch[3]; s64 pts; } MFrame;
typedef struct MDecoder { u32 codec; u8 video;          /* デコーダー (表の 1 行) */
    int  (*open)(Media *m, MStream *s, void **d);       /* 0 / NOSYS (s->why を書く) / NOSPC */
    int  (*audio)(void *d, const u8 *p, u32 n, int eof, MPcmOut *o);  /* o->frames の後ろへ足す。枚が 1,024 フレームに届いたら戻る。使ったバイト数。0 = もっと要る、負 = 誤り。pull の流れは p = 0 で、mpull_read で読み、1 = 進んだ、0 = 終わり */
    int  (*put)(void *d, const MUnit *u);               /* 絵 1 枚を渡す (読み解きまで)。u = 0 は終わり。0 = 受けた、1 = 先に get を、負 = 誤り */
    int  (*get)(void *d, MPic *o);                      /* 復元して、表示順の 1 枚。1 = ある、0 = 無い、負 = 誤り */
    int  (*seek)(void *d, s64 us, s64 *got);            /* pull の流れ (FLAC・Ogg のファイル) だけ */
    void (*flush)(void *d);  void (*close)(void *d);
} MDecoder;
typedef struct { s16 *pcm; unsigned long id; u32 frames, hz; s64 pts; u8 le; } MSheet;  typedef struct { unsigned long voice; SND2_Fmt fmt; MSheet *sh; u32 n, r, w, cap, span, skip; s64 last; u8 started, done, paused, hold; } MAout;  /* 音の出口 (ML/aout.c)。hold = 始めと送りの後、時計を動かす前 */
int  aout_open(MAout *a, u32 hz, u32 ch, u32 cap);     /* sndl_voice_new(&fmt, &voice) と音の枚。NOSPC。sndl が開いているかは見ない (呼び手が NOAUDIO を渡す) */
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
static inline void aout_swap16(s16 *pcm, u32 samples)
{
    u32 i = 0;
    for (; i + 1 < samples; i += 2) {
        uint32_t v;
        __builtin_memcpy(&v, pcm + i, 4);
        v = ((v & 0x00ff00ffu) << 8) | ((v >> 8) & 0x00ff00ffu);
        __builtin_memcpy(pcm + i, &v, 4);
    }
    if (i < samples) pcm[i] = __builtin_bswap16(pcm[i]);
}
#endif
u32  aout_reduce(s16 *pcm, u32 frames, u32 ch, u32 skip);
u32  aout_ahead(const MAout *a);
int  aout_room(MAout *a, MPcmOut *o);                  /* sndl_voice_done で返った枚を空きにし、1 枚貸す (作りかけの枚があればその続き)。0 = span 以上積んである */
int  aout_push(MAout *a, const MPcmOut *o, s64 pts, int eof);  /* 1,024 未満で eof でなければ、数を控えるだけで出さない (pts は枚が空の時の物を使う)。出す時: 並びが違えば入れ替え → sndl_voice_submit。span の半分たまるか eof で sndl_voice_play (paused・hold の間は呼ばない) */
int  aout_clock(MAout *a, s64 *us);                    /* sndl_voice_pos の枚の番号を sh[] で引く。無ければ last のまま。1 = 全部返った (音の終わり) */
int  aout_release(MAout *a);                           /* hold を外し、鳴らし始めの条件を満たしていれば sndl_voice_play */
void aout_pause(MAout *a, int on);                     /* on: sndl_voice_stop。off: 鳴らし始めの条件 (span の半分か eof) を満たしていれば sndl_voice_play */
void aout_reset(MAout *a, s64 got);                    /* sndl_voice_reset → 枚を全部回収 (作りかけも捨てる)、last = got、started = done = 0。paused はそのまま */
void aout_close(MAout *a);
typedef struct MVout {
    GX *g;
    u32 a, ag, sid, sgen, sw, sh, fmt, cpp, w, h;
    GXRect target;
    GFX2_VideoAllocation fa[MEDIA_FRAMES];
    MPic pq[MEDIA_PICS];
    u8 head, n;
    GXSurface *screen;
    GFX2_VideoBlitArgs blit;
    u8 dec, whole;
    struct {
        GFX2_VideoRef packet;
        u32 cap, codec, count, ref;
        u8 first;
        int error;
        s64 pts[16];
    } mpv;
    GFX2_VideoAllocation up[3];
    u8 up_i, hw, pump;
    u8 *line, *out;
    u16 *xmap;
} MVout;
enum { MPV_DROP = 2 };  /* put: discard this picture and resume at the next key */
int whole_start(MVout *v);
void whole_close(MVout *v);
void whole_flush(MVout *v);
int whole_put(MVout *v, const MStream *s, const MUnit *u);
int whole_get(MVout *v, MPic *out);
int vout_target(const MStream *s, int sw, int sh, GXRect *target);
int vout_open(MVout *v, GX *g, const MStream *s);
int vout_take(const MVout *v, int a, int b);
int vout_show(MVout *v, int slot);
void vout_close(MVout *v);
struct Media { Mio f; const MReader *rd; void *rs; MStream st[8]; u32 nst; int ai, vi, full;   /* ai・vi = 選んだ流れ (無ければ -1)。full = fill が 0 を返した時に入らなかった流れ */
    const MDecoder *adec, *vdec; void *ad, *vd; MAout ao; MVout vo; u8 has_ao, has_vo;
    u64 samples; s64 next_pts, video_end, base_pts, base_time, now; u8 clock;   /* next_pts = 次の音の時刻、video_end = 最後の絵の表示期限。clock: 0 止めてある、1 音、2 sys_time_now */
    u8 state, paused, peek, a_end, v_end, skip_key, catching_up, pending;           /* state: 0 開けなかった (情報だけ)、1 開いた、2 再生中、3 終わった。v_end: 1 = put(0) を渡した、2 = 残りも列へ入れた */
    u32 flags, shown, dropped; MediaInfo info; };

static inline s64 mx_at(const Media *m)
{
    return m->vi >= 0 ? m->st[m->vi].disp : m->next_pts;
}

typedef struct { u64 start, end; u32 stride, spb; } Wav;
#define MEDIA_KEYSPAN (4u << 20)
#define MX_MOOV_MAX (16u << 20)
int mx_push(Media *m, int i, u64 off, u32 n, s64 pts, u32 flags);
int mx_audio_head(Media *m, MStream *s, const u8 *p, u32 n, u32 codec);  /* 1 成功、0 頭なし、AAC は NOSPC も返す */
int mx_known(u32 codec);
void mx_other(Media *m, int video, u32 codec, u32 why, const char *name);
void mx_audio_at(Media *m, s64 t);
s64 mx_rate(Media *m, s64 pos);

static inline s64 mx_us(u64 v, u32 scale) { return v * 1000000 / scale; }

u32 mpv_fields(const MStream *s, u32 structure, u8 flags);
u32 mpv_key(const u8 *p, u32 n);
int raw_key(Media *m, u64 g, u64 lim, u64 *key_pos);
typedef struct { u32 rate, ch, size, head, type; } Adts;
extern const u32 aac_rates[12];
int adts_config(Media *m, MStream *s, Adts h);
int adts_header(const u8 *p, u32 n, Adts *h);
u32 adts_sync(const u8 *p, u32 n, Adts *h);
int mpv_header(Media *m, MStream *s, const u8 *p, u32 n);
extern const MReader mr_wav, *const media_readers[];
extern const MDecoder md_pcm, *const media_decoders[];

#endif
