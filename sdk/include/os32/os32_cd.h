#ifndef OS32_CD_H
#define OS32_CD_H

struct OS32_LoopCdMap;
#define CDP_REPEAT 1

enum { CD_AUDIO, CD_MODE1, CD_MODE2 };
typedef struct { unsigned char number, session, kind, rsv; unsigned long start, length, pregap; } CD_Track;
typedef struct { unsigned long data_end, tracks, sessions, leadout; CD_Track t[99]; } CD_Toc;
typedef struct CD CD;

int cd_open(const char *path, CD **cd);
void cd_close(CD *cd);
/* cue の外の曲 (1〜99) のパス。像の中の曲と範囲外は NULL。cd_close まで有効。外の曲だけの cue は TOC が 0 曲で開ける。 */
const char *cd_track_path(CD *cd, unsigned number);
int cd_toc(CD *cd, CD_Toc *toc);
int cd_read_raw(CD *cd, unsigned long lba, unsigned long count, void *buf);
int cd_read_data(CD *cd, unsigned long lba, unsigned long count, void *buf);
int cd_data_map(CD *cd, char *path, unsigned long cap, struct OS32_LoopCdMap *map);

int cdp_start(CD *cd, unsigned first, unsigned last, unsigned long flags);
int cdp_pump(void);
int cdp_pause(int on);
int cdp_seek(unsigned track);
int cdp_seek_to(unsigned long lba);
int cdp_pos(unsigned *track, unsigned long *lba);
int cdp_volume(long vol_cb);
int cdp_stop(void);

#endif
