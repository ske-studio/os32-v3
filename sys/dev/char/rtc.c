/* ======================================================================== */
/*  RTC.C — µPD4990A カレンダ時計ドライバ                                   */
/*                                                                          */
/*  PC-98内蔵RTC (µPD4990A) をI/Oポート直接制御で操作                        */
/*                                                                          */
/*  ■ ポート0x20 ビットレイアウト (PC9800Bible §4-3):                       */
/*    D7 D6 D5  D4  D3  D2 D1 D0                                           */
/*     x  x  DI CLK STB C2 C1 C0                                           */
/*                                                                          */
/*  Commands: serial C2C1C0=111, four bits via DI/CLK, latched by STB.
 *  Parallel commands have only 40 bits, without year (IC-1755 p.6).
 *  Read: 3 -> 1 -> 20 us -> 48 bits -> 0. Write: 1 -> 48 bits -> 2 -> 0.
 *  Reference: FreeBSD stable/11 sys/pc98/cbus/pcrtc.c (BSD-2-Clause). */
/*  ■ データ形式 (LSBファースト, 各4ビット):                                */
/*    1秒, 10秒, 1分, 10分, 1時, 10時, 1日, 10日, 曜日, 月, 1年, 10年       */
/*                                                                          */
/*  出典: PC9800Bible §2-4, §4-3                                           */
/* ======================================================================== */

#include "rtc.h"
#include "io.h"

/* ======== I/Oウェイト ======== */
/* io_wait()×2回で約1.2µsの遅延 (µPD4990A最小CLKパルス幅: 0.9µs) */
static void rtc_wait(void)
{
    io_wait();
    io_wait();
}

static void rtc_serial_bit(u8 bit)        /* DI を出し、CLK を上げて下げる */
{
    u8 v = (u8)(RTC_MODE_SERIAL | (bit ? RTC_DI : 0));
    outp(RTC_SET, v);
    rtc_wait();
    outp(RTC_SET, v | RTC_CLK);
    rtc_wait();
    outp(RTC_SET, v);
    rtc_wait();
}
static void rtc_serial_byte(u8 value)
{
    for (int i = 0; i < 8; i++) rtc_serial_bit((value >> i) & 1);
}
static void rtc_serial_cmd(u8 cmd)        /* 4bit を LSB から送り、STB で確定 */
{
    for (int i = 0; i < 4; i++) rtc_serial_bit((cmd >> i) & 1);
    outp(RTC_SET, RTC_MODE_SERIAL);
    rtc_wait();
    outp(RTC_SET, RTC_MODE_SERIAL | RTC_STB);
    rtc_wait();
    outp(RTC_SET, RTC_MODE_SERIAL);
    rtc_wait();
}
static void rtc_read_48bits(u8 *nibbles)  /* シフトの命令の後に呼ぶ。1 bit ごとに「読む → CLK を上げて下げる」 */
{
    for (int i = 0; i < RTC_READ_BITS; i++) {
        u8 bit = (u8)(inp(RTC_READ) & 0x01);
        if ((i % RTC_NIBBLE_BITS) == 0)
            nibbles[i / RTC_NIBBLE_BITS] = bit;
        else
            nibbles[i / RTC_NIBBLE_BITS] |= (u8)(bit << (i % RTC_NIBBLE_BITS));
        outp(RTC_SET, RTC_MODE_SERIAL | RTC_CLK);
        rtc_wait();
        outp(RTC_SET, RTC_MODE_SERIAL);
        rtc_wait();
        rtc_wait();
    }
}
void rtc_init(void)
{
    rtc_serial_cmd(RTC_MODE_HOLD);
}
void rtc_read(RTC_Time *t)
{
    u8 nib[RTC_NIBBLE_COUNT];
    rtc_serial_cmd(RTC_MODE_TIMEREAD);
    rtc_serial_cmd(RTC_MODE_SHIFT);
    for (int i = 0; i < RTC_TIMEREAD_WAITS; i++) rtc_wait();
    rtc_read_48bits(nib);
    rtc_serial_cmd(RTC_MODE_HOLD);

    /*
     * ニブル配置 (LSBファースト):
     *  nib[0]  = 1秒    nib[1]  = 10秒
     *  nib[2]  = 1分    nib[3]  = 10分
     *  nib[4]  = 1時    nib[5]  = 10時
     *  nib[6]  = 1日    nib[7]  = 10日
     *  nib[8]  = 曜日   nib[9]  = 月
     *  nib[10] = 1年    nib[11] = 10年
     */
    t->sec   = (nib[RTC_NIB_SEC_TENS] & RTC_SECMIN_TENS_MASK) * 10 + (nib[RTC_NIB_SEC_ONES] & RTC_DIGIT_MASK);
    t->min   = (nib[RTC_NIB_MIN_TENS] & RTC_SECMIN_TENS_MASK) * 10 + (nib[RTC_NIB_MIN_ONES] & RTC_DIGIT_MASK);
    t->hour  = (nib[RTC_NIB_HOUR_TENS] & RTC_HOURDAY_TENS_MASK) * 10 + (nib[RTC_NIB_HOUR_ONES] & RTC_DIGIT_MASK);
    t->day   = (nib[RTC_NIB_DAY_TENS] & RTC_HOURDAY_TENS_MASK) * 10 + (nib[RTC_NIB_DAY_ONES] & RTC_DIGIT_MASK);
    t->wday  = nib[RTC_NIB_WDAY] & RTC_WDAY_MASK;
    t->month = nib[RTC_NIB_MONTH] & RTC_DIGIT_MASK;
    t->year  = (nib[RTC_NIB_YEAR_TENS] & RTC_DIGIT_MASK) * 10 + (nib[RTC_NIB_YEAR_ONES] & RTC_DIGIT_MASK);

    /* 範囲チェック */
    if (t->sec > RTC_SECMIN_MAX) t->sec = 0;
    if (t->min > RTC_SECMIN_MAX) t->min = 0;
    if (t->hour > 23) t->hour = 0;
    if (t->day < 1 || t->day > 31) t->day = 1;
    if (t->month < 1 || t->month > 12) t->month = 1;
}

/* PC-9821 calendar adapter: one hardware read, one two-digit year pivot. */
void rtc_read_date(ClockDate *date)
{
    RTC_Time time;
    rtc_read(&time);
    date->year = time.year + (time.year < RTC_YEAR_PIVOT ?
                             RTC_YEAR_BASE_NEW : RTC_YEAR_BASE_OLD);
    date->month = time.month;
    date->day = time.day;
    date->wday = time.wday;
    date->hour = time.hour;
    date->min = time.min;
    date->sec = time.sec;
}

static u8 rtc_bcd(u8 v)
{
    return (u8)((v / 10) << 4 | v % 10);
}
void rtc_write_date(const ClockDate *date)
{
    rtc_serial_cmd(RTC_MODE_SHIFT);
    rtc_serial_byte(rtc_bcd(date->sec));
    rtc_serial_byte(rtc_bcd(date->min));
    rtc_serial_byte(rtc_bcd(date->hour));
    rtc_serial_byte(rtc_bcd(date->day));
    rtc_serial_byte((u8)(date->month << 4 | date->wday));
    rtc_serial_byte(rtc_bcd((u8)(date->year % 100)));
    rtc_serial_cmd(RTC_MODE_TIMESET);
    rtc_serial_cmd(RTC_MODE_HOLD);   /* HOLD で計時を再開 */
}
