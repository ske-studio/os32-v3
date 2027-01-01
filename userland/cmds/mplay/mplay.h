#ifndef MPLAY_H
#define MPLAY_H

#include "sndl.h"
#include "os32_gfx2_draw.h"
#include "os32_media.h"
GX *screen_open(Media *m, u32 width);
#include "msg/os32_msg.h"
#include "msg_mplay.h"
#include "rt/out.h"
#include <stdio.h>

int out_open(unsigned long hz);
/* userland/cmds/mplay/mplay.h。開く側は失敗の文を自分で出して 1、使い方の誤りは 2、成功は 0 */
typedef struct {
    int  (*step)(unsigned long *wait_ms);      /* media_step と同じ戻り値。CD は cdp_pump → sndl_pump。再生中は 2 (wait 0)、終わりは 1、誤りは負 */
    int  (*pause)(int on);
    int  (*skip)(int dir);                     /* +1・-1。1 = 中で移った、0 = 端 (mplay がファイルを替える)、負 = 誤り */
    int  (*seek)(int relative, long ms);       /* 1 = 続行、0 = 次の FILE、負 = 誤り */
    int  (*line)(char *buf, unsigned cap);     /* 表示の「曲 05/29  01:23 / 04:11」か「01:23 / 04:56  PCM …」。毎回書く。前の行と比べて出し直すのは mplay.c */
    int (*volume)(long cb);
    void (*close)(void);
} Source;
void print_info(const char *path, unsigned long ms, const char *detail);
void play_error(unsigned long id, const char *en, ...) __attribute__((format(printf, 2, 3)));
void unsupported(const char *path, const char *name);
void src_media_summary(void);
int src_media_info(const char *path);
int src_cd_info(const char *path, unsigned first, unsigned last);
int src_media_open(const char *path, unsigned long flags, Source *s);
int src_cd_open(const char *path, unsigned first, unsigned last, int repeat, int previous, Source *s);

#endif
