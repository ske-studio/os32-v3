#include "wall_time.h"
#include "platform_host.h"
#include "kernel_tick.h"
#include "kstring.h"

#define TIME_SYNC_PERIOD_TICKS (300u * OS32_TICK_HZ)   /* 合った後、次に問うまで */
#define TIME_SYNC_RETRY_TICKS  (10u * OS32_TICK_HZ)    /* 合わなかった時、次に問うまで */
static i32 handle = -1;
static u32 due;   /* 問い合わせ中のハンドル、次に問う tick */
static u32 got;
static char text[OS32_TIME_TEXT_LEN + 1];
static void finish(u32 wait)
{
    (void)platform_host_close(handle, 0);
    handle = -1;
    due = tick_count + wait;
}
void time_sync_poll(void)
{
    u32 status = 0, length = 0;
    const u8 *data;
    i32 rc;
    if (handle < 0) {
        if ((i32)(tick_count - due) < 0) return;
        rc = platform_host_open("TIME", 4, 0);
        if (rc < 0) {
            due = tick_count + TIME_SYNC_RETRY_TICKS;
        } else {
            handle = rc;
            got = 0;
        }
        return;
    }
    rc = platform_host_status(handle, &status, &length, 0);
    if (rc == 0 && (status != 200 || length != OS32_TIME_TEXT_LEN)) rc = OS32_ERR_INVAL;
    if (rc == 0) rc = platform_host_read_stage(handle, OS32_TIME_TEXT_LEN - got, &data, 0);
    if (rc > 0) {
        kmemcpy(text + got, data, (u32)rc);
        got += (u32)rc;
        if (got < OS32_TIME_TEXT_LEN) return;
        text[OS32_TIME_TEXT_LEN] = 0;
        finish(wall_time_set_text(text) == 0 ? TIME_SYNC_PERIOD_TICKS : TIME_SYNC_RETRY_TICKS);
        return;
    }
    if (rc == OS32_ERR_AGAIN) return;     /* 返事待ち。独自の期限は持たない */
    finish(TIME_SYNC_RETRY_TICKS);        /* link が畳んだ問い合わせ (HOSTDOWN) と断り */
}
