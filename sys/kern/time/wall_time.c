#include "wall_time.h"
#include "os_time.h"
#include "kernel_tick.h"
#include "idle_work.h"
#include "kstring.h"

static os_time_t wall_base;
static u32 wall_tick;   /* 基点の時刻と、基点を取った時の tick_count */

static void rebase(os_time_t t)
{
    wall_base = t;
    wall_tick = tick_count;
}
void wall_time_rebase_rtc(void)
{
    ClockDate d;
    clock_read_date(&d);
    rebase(datetime_to_epoch(d.year, d.month, d.day, d.hour, d.min, d.sec));
}
void wall_time_start(void)
{
    wall_time_rebase_rtc();
    (void)idle_work_register(time_sync_poll);
}
os_time_t wall_time_now(void)
{
    return wall_base + (tick_count - wall_tick) / OS32_TICK_HZ;
}
void wall_time_date(ClockDate *date)
{
    os_seconds_to_date(wall_time_now(), 1970, 4, date);
}
void wall_time_legacy(RTC_Time *time)
{
    ClockDate d;
    wall_time_date(&d);
    *time = (RTC_Time){ .year = (u8)(d.year % 100), .month = d.month,
        .day = d.day, .wday = d.wday, .hour = d.hour, .min = d.min, .sec = d.sec };
}
static int digits(const char *text, int at, int n)    /* n 桁の 10 進。数字でなければ -1 */
{
    int v = 0;
    while (n--) {
        char c = text[at++];
        if (c < '0' || c > '9') return -1;
        v = v * 10 + (c - '0');
    }
    return v;
}
int wall_time_set_text(const char *text)
{
    ClockDate d;
    if (kstrlen(text) != OS32_TIME_TEXT_LEN || text[4] != '-' || text[7] != '-' ||
        text[10] != ' ' || text[13] != ':' || text[16] != ':') return OS32_ERR_INVAL;
    int y = digits(text, 0, 4), mo = digits(text, 5, 2), dd = digits(text, 8, 2), h = digits(text, 11, 2), mi = digits(text, 14, 2), s = digits(text, 17, 2);
    if (y < WALL_YEAR_MIN || y > WALL_YEAR_MAX || mo < 1 || mo > 12 || dd < 1 ||
        dd > os_month_days(y, mo) ||
        h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59) return OS32_ERR_INVAL;
    rebase(datetime_to_epoch(y, mo, dd, h, mi, s));
    wall_time_date(&d);   /* 曜日つきに直して */
    clock_write_date(&d);
    return 0;
}
