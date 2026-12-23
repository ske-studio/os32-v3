#include "userland/shell/cmd_base.c"

static int reads, sets, invalid, errors, usage;
static char passed[OS32_TIME_TEXT_LEN + 1];
static void read_rtc(void *out)
{
    ++reads;
    *(RTC_Time_Ext *)out = (RTC_Time_Ext){26, 12, 21, 1, 16, 11, 36};
}
static int set_time(const char *text)
{
    ++sets;
    memcpy(passed, text, sizeof(passed));
    return invalid ? OS32_ERR_INVAL : 0;
}
static void print(u8 attr, const char *fmt, ...)
{
    if (attr != ATTR_RED || strcmp(fmt, "%s")) return;
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    const char *s = __builtin_va_arg(args, const char *);
    errors += !strcmp(s, "date: invalid date (YYYY-MM-DD HH:MM:SS, 2000-2039)\n");
    usage += !strcmp(s, "Usage: date [-s \"YYYY-MM-DD HH:MM:SS\"]\n");
    __builtin_va_end(args);
}
void sh_msg(u8 attr, unsigned long id, const char *en, ...)
{
    print(attr, "%s", en);
}
static KernelAPI api = {.rtc_read = read_rtc, .sys_time_set = set_time, .kprintf = print};
KernelAPI *g_api = &api;
int exec_cmd_interrupted(void) { return 0; }
int main(void)
{
    char *split[] = {"date", "-s", "2026-12-21", "16:11:36"};
    char *quoted[] = {"date", "-s", "2026-12-21 16:11:36"};
    char *bad[] = {"date", "-x"};
    char *short_text[] = {"date", "-s", "2026-12-21 16:11:3"};
    char *many[] = {"date", "-s", "a", "b", "c"};
    if (cmd_date(1, split) || reads != 1) return __LINE__;
    if (cmd_date(4, split) || sets != 1 || strcmp(passed, quoted[2])) return __LINE__;
    if (cmd_date(3, quoted) || sets != 2 || strcmp(passed, quoted[2])) return __LINE__;
    invalid = 1;
    if (cmd_date(3, quoted) != SH_STATUS_USAGE || sets != 3 || errors != 1) return __LINE__;
    if (cmd_date(3, short_text) != SH_STATUS_USAGE || sets != 3 || errors != 2) return __LINE__;
    if (cmd_date(2, bad) != SH_STATUS_USAGE || cmd_date(2, split) != SH_STATUS_USAGE ||
        cmd_date(5, many) != SH_STATUS_USAGE || usage != 3 || sets != 3) return __LINE__;
    return 0;
}
