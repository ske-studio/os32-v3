#include "wall_time.h"
#include "platform_host.h"
#include "kernel_tick.h"
#include "idle_work.h"
#include "kstring.h"

volatile u32 tick_count;
u32 ext2_current_time(void);
static int registered, writes, opens, closes, connected, ready;
static ClockDate written;
static ClockDate rtc = {2026, 5, 17, 0, 10, 20, 30};
static void read_date(ClockDate *date)
{
    *date = rtc;
}
static void write_date(const ClockDate *date) { written = *date; ++writes; }
int idle_work_register(void (*fn)(void))
{
    registered += fn == time_sync_poll;
    return 0;
}
i32 platform_host_open(const char *req, u32 len, int owner)
{
    ++opens;
    if (len != 4 || kstrcmp(req, "TIME") || owner) return OS32_ERR_INVAL;
    return connected ? 1 : OS32_ERR_HOSTDOWN;
}
i32 platform_host_status(i32 h, u32 *status, u32 *length, int owner)
{
    if (!ready) return OS32_ERR_AGAIN;
    *status = 200;
    *length = 19;
    return 0;
}
i32 platform_host_read_stage(i32 h, u32 cap, const u8 **out, int owner)
{
    *out = (const u8 *)"2030-01-02 03:04:05";
    return 19;
}
i32 platform_host_close(i32 h, int owner) { ++closes; return 0; }
int main(void)
{
    static const ClockOps ops = {.read_date = read_date, .write_date = write_date};
    ClockDate d;
    RTC_Time legacy;
    clock_register(&ops);
    wall_time_start();
    if (registered != 1 || wall_time_now() != 1779013230u) return __LINE__;
    tick_count += 250;
    if (wall_time_now() != 1779013232u) return __LINE__;
    wall_time_date(&d);
    if (d.year != 2026 || d.month != 5 || d.day != 17 || d.wday != 0 ||
        d.hour != 10 || d.min != 20 || d.sec != 32) return __LINE__;
    wall_time_legacy(&legacy);
    if (legacy.year != 26 || legacy.month != 5 || legacy.day != 17 || legacy.wday != 0) return __LINE__;
    /* 起動中に RTC は 8 秒進んだが、PIT は 2 秒分しか受けなかった。 */
    rtc.sec = 38;
    wall_time_rebase_rtc();
    if (registered != 1 || writes || wall_time_now() != 1779013238u) return __LINE__;
    tick_count += 100;
    if (wall_time_now() != 1779013239u) return __LINE__;
    if (ext2_current_time() != 1779013239u) return __LINE__;
    if (wall_time_set_text("2026-12-21 16:11:36") || wall_time_now() != 1797869496u ||
        writes != 1 || written.year != 2026 || written.month != 12 || written.day != 21 ||
        written.wday != 1 || written.hour != 16 || written.min != 11 || written.sec != 36) return __LINE__;
    const char *invalid[] = {"2026/12/21 16:11:36", "2027-02-29 00:00:00", "2040-01-01 00:00:00"};
    for (int i = 0; i < 3; ++i)
        if (wall_time_set_text(invalid[i]) != OS32_ERR_INVAL ||
            wall_time_now() != 1797869496u || writes != 1) return __LINE__;
    if (wall_time_set_text("2028-02-29 00:00:00") || wall_time_now() != 1835395200u) return __LINE__;
    time_sync_poll();
    if (opens != 1) return __LINE__;
    connected = 1;
    tick_count += 999;
    time_sync_poll();
    if (opens != 1) return __LINE__;
    ++tick_count;
    time_sync_poll();
    if (opens != 2) return __LINE__;
    time_sync_poll();
    if (closes || writes != 2) return __LINE__;
    ready = 1;
    time_sync_poll();
    if (wall_time_now() != 1893553445u || closes != 1 || writes != 3) return __LINE__;
    tick_count += 29999;
    time_sync_poll();
    if (opens != 2) return __LINE__;
    ++tick_count;
    time_sync_poll();
    if (opens != 3) return __LINE__;
    return 0;
}
