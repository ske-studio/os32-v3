#ifndef OS32_WALL_TIME_H
#define OS32_WALL_TIME_H
#include "clock_service.h"
#include "os32_kapi_shared.h"
#define WALL_YEAR_MIN 2000
#define WALL_YEAR_MAX 2039
void wall_time_start(void);               /* 起動時に 1 回: RTC を基点にし、見回りを登録 */
void wall_time_rebase_rtc(void);          /* RTC と現在の tick で基点を取り直す */
os_time_t wall_time_now(void);            /* ローカル時刻、1970 起点の秒 */
void wall_time_date(ClockDate *date);     /* 曜日つきの日付 */
void wall_time_legacy(RTC_Time *time);    /* KAPI rtc_read の 7 バイト */
int wall_time_set_text(const char *text); /* "YYYY-MM-DD HH:MM:SS"。0 / OS32_ERR_INVAL */
void time_sync_poll(void);                /* 実体は time_sync.c */
#endif
