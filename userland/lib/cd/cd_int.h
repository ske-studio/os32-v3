#ifndef CD_INT_H
#define CD_INT_H

#include "os32_cd.h"
#include "os32_kapi_shared.h"

typedef unsigned long long u64;

enum { CD_S_AUDIO, CD_S_RAW, CD_S_2048, CD_S_2336, CD_S_FLAC };
typedef struct { u32 lba, count, stride; u64 off; u16 file; u8 form, mode, swap, track; } CdSpan;
typedef struct { char *name; u64 size; } CdFile;
struct CD {
    CD_Toc toc; CdSpan *span; u32 nspan; CdFile *file; u32 nfile; int fd, cur; void *flac;
    u16 ext[100], ext_count; /* 曲番号 → ファイル番号 + 1、外の曲数 */
};

char *cd_word(char **line);
int cd_number(char *s, unsigned limit);
int cd_timestamp(char *s, u32 *out);
int cd_companion(CD *cd, const char *path, const char *ext);
u8 *cd_descriptor(const char *path, u64 size, int footer, u64 *start, u32 *len);
u32 cd_session_gap(const CD *cd);
int cd_append(CD *cd, CdSpan s, int session, u32 gap, u32 recorded);
int cd_name_add(CD *cd, const char *desc_path, const char *name);
int cd_span_add(CD *cd, const CdSpan *s);
int cd_track_add(CD *cd, const CD_Track *t);
char *cd_text_load(const char *path, u32 *len);
int cd_wave_open(const char *path, u64 *off, u32 *bytes);
void cd_swap_pcm(u8 *p, u32 bytes);
/* cd_flac_open が cd->fd を開き、cd_flac_close が閉じて cd->fd = -1・cd->flac = NULL にする */
int cd_flac_open(CD *cd, unsigned file, u32 *frames);
int cd_flac_read(CD *cd, u32 frame, u32 frames, void *pcm);
void cd_flac_close(CD *cd);

int cd_open_bare(CD *cd, const char *path);
int cd_open_cue(CD *cd, const char *path);
int cd_open_toc(CD *cd, const char *path);
int cd_open_ccd(CD *cd, const char *path);
int cd_open_mds(CD *cd, const char *path);
int cd_open_nrg(CD *cd, const char *path);
int cd_open_cdi(CD *cd, const char *path);
int cd_open_gdi(CD *cd, const char *path);

#endif
