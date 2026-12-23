#define DOS_YEAR_BASE 1980
#define DOS_DATE_WORD_SHIFT 16
#define DOS_DATE_YEAR_SHIFT 9
#define DOS_DATE_MONTH_SHIFT 5
#define DOS_TIME_HOUR_SHIFT 11
#define DOS_TIME_MIN_SHIFT 5
#define DOS_TIME_SECOND_UNIT 2

/* ======================================================================== */
/*  get_fattime — FAT時刻取得 (RTCから)                                     */
/* ======================================================================== */

DWORD get_fattime(void)
{
    ClockDate t;
    DWORD fattime;
    int year;

    wall_time_date(&t);
    year = t.year;

    /* FAT時刻フォーマット:
     *   bit[31:25] = 年 (1980年起点, 0-127)
     *   bit[24:21] = 月 (1-12)
     *   bit[20:16] = 日 (1-31)
     *   bit[15:11] = 時 (0-23)
     *   bit[10:5]  = 分 (0-59)
     *   bit[4:0]   = 秒/2 (0-29)
     */
    fattime = ((DWORD)(year - DOS_YEAR_BASE) << (DOS_DATE_WORD_SHIFT + DOS_DATE_YEAR_SHIFT))
            | ((DWORD)t.month << (DOS_DATE_WORD_SHIFT + DOS_DATE_MONTH_SHIFT))
            | ((DWORD)t.day << DOS_DATE_WORD_SHIFT)
            | ((DWORD)t.hour << DOS_TIME_HOUR_SHIFT)
            | ((DWORD)t.min << DOS_TIME_MIN_SHIFT)
            | ((DWORD)(t.sec / DOS_TIME_SECOND_UNIT));

    return fattime;
}
