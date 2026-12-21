#include "shell.h"
#include "cmd_output.h"
#include "../../sys/include/usb_stat_contract.h"
#include "../../sys/include/perf_contract.h"
#include "config.h"
#include "../lib/snd/sndreset.h"
#include "os32/help.h"

/* ======================================================================== */
/*  基本コマンドモジュール (cmd_base.c)                                     */
/* ======================================================================== */

static int cmd_help(int argc, char **argv)
{
    int count, i;
    const ShellCmd *cmds;
    
    if (argc > 1) {
        /* manページを参照 */
        if (os32_help_show(argv[1]) != 0) {
            g_api->kprintf(ATTR_RED, "No manual entry for %s\n", argv[1]);
            g_api->kprintf(ATTR_WHITE, "%s", "  Use 'help' to list available commands.\n");
            return SH_STATUS_ERROR;
        }
        return 0;
    }

    g_api->kprintf(ATTR_CYAN, "%s", "OS32 Shell Commands:\n");
    cmds = shell_get_cmds(&count);
    
    for (i = 0; i < count; i++) {
        if (exec_cmd_interrupted()) return SH_STATUS_ABORTED;
        char pad[12];
        int len = str_len(cmds[i].name);
        int p = 0;
        while (len < 10 && p < 11) { pad[p++] = ' '; len++; }
        pad[p] = '\0';
        g_api->kprintf(ATTR_WHITE, "  %s%s", cmds[i].name, pad);
        /* manページ有無チェック */
        if (os32_help_exists(cmds[i].name)) {
            g_api->kprintf(ATTR_GREEN, "%s", "[man]\n");
        } else {
            g_api->kprintf(ATTR_WHITE, "%s", "\n");
        }
    }
    g_api->kprintf(ATTR_WHITE, "%s", "\n  Use 'help <cmd>' or 'man <cmd>' for details.\n");
    return 0;
}

static int cmd_sndreset(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    int rc = sndreset_hardware(g_api);
    if (rc == OS32_ERR_NOTFOUND)
        g_api->kprintf(ATTR_WHITE, "%s", "sndreset: no device\n");
    else if (rc)
        g_api->kprintf(ATTR_RED, "sndreset: failed (rc=%d)\n", rc);
    else
        g_api->kprintf(ATTR_WHITE, "%s", "sndreset: OK\n");
    return rc ? SH_STATUS_ERROR : 0;
}

static int cmd_clear(int argc, char **argv)
{
    (void)argc; (void)argv;
    g_api->tvram_clear();
    return 0;
}

static int cmd_perfstat(int argc, char **argv)
{
    static const char *const reasons[] = {
        [PERF_COMPAT] = "compat", [PERF_OFFLINE] = "offline",
        [PERF_NO_DMA] = "pio-or-unknown", [PERF_AUTO_UNKNOWN] = "auto-unconfirmed",
        [PERF_STANDARD] = "standard"
    };
    struct perf_info s = { .version = PERF_VERSION, .size = sizeof(s) };
    (void)argv;
    if (argc != 1) {
        g_api->kprintf(ATTR_RED, "%s", "Usage: perfstat\n");
        return SH_STATUS_USAGE;
    }
    int rc = g_api->kdebug_call ? g_api->kdebug_call(PERF_QUERY, &s, sizeof(s)) : OS32_ERR_NOSYS;
    if (rc) {
        g_api->kprintf(ATTR_RED, "perfstat: %s (rc=%d)\n",
                       rc == OS32_ERR_NOSYS ? "kdebug unavailable" : "failed", rc);
        return SH_STATUS_ERROR;
    }
    g_api->kprintf(ATTR_WHITE, "perf v%u size=%u request=%u bound=%u caps=%x\n",
                   s.version, s.size, s.request, s.bound, s.caps);
    g_api->kprintf(ATTR_WHITE, "next=%s scan=%u rto=%u %s reason=%s\n",
                   s.standard ? "standard" : "compat", s.scan, s.deadline.value,
                   s.deadline.unit == PERF_TICKS ? "tick" : "?", reasons[s.reason]);
    return 0;
}

static int cmd_usbstat(int argc, char **argv)
{
    struct usb_stat s;
    (void)argv;
    if (argc != 1) {
        g_api->kprintf(ATTR_RED, "%s", "Usage: usbstat\n");
        return SH_STATUS_USAGE;
    }
    int rc = g_api->kdebug_call ? g_api->kdebug_call(USB_STAT_OP, &s, sizeof(s)) : OS32_ERR_NOSYS;
    if (rc) {
        if (rc == OS32_ERR_NOSYS)
            g_api->kprintf(ATTR_RED, "%s", "usbstat: この版には USB 統計の診断機能がありません\n");
        else
            g_api->kprintf(ATTR_RED, "usbstat: failed (rc=%d)\n", rc);
        return SH_STATUS_ERROR;
    }
    g_api->kprintf(ATTR_WHITE, "USB hosts=%u ports=%u connected=%u devices=%u hid=%u failed=%u\n",
                   s.hosts, s.ports, s.connected, s.devices, s.hid, s.failed);
    return 0;
}

static int cmd_tick(int argc, char **argv)
{
    (void)argc; (void)argv;
    g_api->kprintf(ATTR_WHITE, "Timer ticks: %u (%u sec)\n", g_api->get_tick(), g_api->get_tick()/100);
    return 0;
}

/* Names for the standalone kdebug command (TASK_DBGREF §3-7). */
static const char *const kdebug_state_names[] = {
    "OFF", "RUNNING", "NOT_FOUND", "BAD_HEADER", "PAIR_MISMATCH",
    "NO_IMAGE_CRC", "ABI_MISMATCH", "NO_PAGES", "SHORT_READ", "BAD_CRC",
    "INIT_FAILED", "RELOC_INVALID", "IMPORT_INVALID",
    "RECORD_FULL", "BAD_DEPENDENCY", "BUSY", "QUARANTINED"
};

int shell_print_kdebug(int detail)
{
    MemStat st;
    int rc;
    if (g_api->version < 75) {
        if (detail) g_api->kprintf(ATTR_RED, "%s", "kdebug: requires KAPI v75\n");
        return SH_STATUS_ERROR;
    }
    rc = g_api->mem_stat(0, &st, sizeof(st));
    if (rc != sizeof(st)) {
        g_api->kprintf(ATTR_RED, "kdebug: mem_stat failed (rc=%d)\n", rc);
        return SH_STATUS_ERROR;
    }
    if (st.kdebug_state == 0)
        g_api->kprintf(ATTR_WHITE, "%s", "kdebug: off\n");
    else if (st.kdebug_state == 1)
        g_api->kprintf(ATTR_WHITE, "kdebug: on (pair %08x, body %u pages, owner %u pages)\n",
                       st.kdebug_pair_crc, st.kdebug_pages, st.kdebug_owner_pages);
    else {
        const char *name = st.kdebug_state < sizeof(kdebug_state_names) / sizeof(kdebug_state_names[0]) ?
            kdebug_state_names[st.kdebug_state] : "UNKNOWN";
        g_api->kprintf(ATTR_WHITE, "kdebug: rejected (%u %s, file pair %08x)\n",
                       st.kdebug_state, name, st.kdebug_pair_crc);
    }
    if (detail)
        g_api->kprintf(ATTR_WHITE, "  state=%u pair=%08x body=%u owner=%u open_count=%u\n",
                       st.kdebug_state, st.kdebug_pair_crc, st.kdebug_pages,
                       st.kdebug_owner_pages, st.kdebug_open_count);
    return 0;
}

#ifndef SH_BASE_MINIMAL
static int cmd_ver(int argc, char **argv)
{
    OS32_VerInfo report;
    u32 i;
    (void)argc; (void)argv;

    if (g_api->sys_ver_info(&report, sizeof(report)) != 0) {
        g_api->kprintf(ATTR_RED, "%s", "ver: sys_ver_info failed\n");
        return SH_STATUS_ERROR;
    }
    for (i = 0; i < report.count; i++) {
        const OS32_VerLine *line = &report.lines[i];
        u8 attr = ATTR_WHITE;
        switch (line->kind & OS32_VER_KIND_MASK) {
        case OS32_VER_HEAD: attr = ATTR_GREEN; break;
        case OS32_VER_DEVICE: attr = ATTR_CYAN; break;
        }
        if (line->kind & OS32_VER_INDENT)
            g_api->kprintf(attr, "%s", "  ");
        g_api->kprintf(attr, "%s", line->text);
        g_api->kprintf(attr, "%s", "\n");
    }
    return 0;
}

#endif

static const char *wday_names[] = {
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
};

static int cmd_date(int argc, char **argv)
{
    RTC_Time_Ext t;
    const char *w;
    if (argc > 1) {
        char text[OS32_TIME_TEXT_LEN + 1];
        int n, ok;
        if (!str_eq(argv[1], "-s") || argc < 3 || argc > 4) {
            g_api->kprintf(ATTR_RED, "%s", "Usage: date [-s \"YYYY-MM-DD HH:MM:SS\"]\n");
            return SH_STATUS_USAGE;
        }
        n = (int)str_len(argv[2]);
        ok = n + (argc == 4 ? 1 + (int)str_len(argv[3]) : 0) == OS32_TIME_TEXT_LEN;
        if (ok) {
            memcpy(text, argv[2], (size_t)n);
            if (argc == 4) {
                text[n] = ' ';
                memcpy(text + n + 1, argv[3], str_len(argv[3]));
            }
            text[OS32_TIME_TEXT_LEN] = '\0';
            ok = g_api->sys_time_set(text) == 0;
        }
        if (!ok) {
            g_api->kprintf(ATTR_RED, "%s", "date: invalid date (YYYY-MM-DD HH:MM:SS, 2000-2039)\n");
            return SH_STATUS_USAGE;
        }
    }
    g_api->rtc_read(&t);
    w = (t.wday < 7) ? wday_names[t.wday] : "???";
    g_api->kprintf(ATTR_WHITE, "20%02u-%02u-%02u %02u:%02u:%02u (%s)\n",
                   (u32)t.year, (u32)t.month, (u32)t.day,
                   (u32)t.hour, (u32)t.min, (u32)t.sec,
                   w);
    return 0;
}

static int cmd_uptime(int argc, char **argv)
{
    u32 s = g_api->get_tick() / 100;
    (void)argc; (void)argv;
    g_api->kprintf(ATTR_WHITE, "up %u min %u sec\n", s / 60, s % 60);
    return 0;
}

#ifndef SH_BASE_MINIMAL
static int cmd_np2(int argc, char **argv)
{
    (void)argc; (void)argv;
    if (g_api->np2_detect()) {
        char buf[64];
        g_api->kprintf(ATTR_GREEN, "%s", "NP21/W detected!\n");
        g_api->np2_get_version(buf, sizeof(buf));
        g_api->kprintf(ATTR_WHITE, "  Ver: %s\n", buf);
    } else {
        g_api->kprintf(ATTR_RED, "%s", "Not NP21/W.\n");
    }
    return 0;
}

#endif

static int cmd_time(int argc, char **argv)
{
    u32 start, end, elapsed_ms;
    char cmd_buf[TIME_CMD_MAX];
    int i, bp;
    int inner;

    if (argc < 2) {
        g_api->kprintf(ATTR_RED, "%s", "Usage: time COMMAND [ARGS...]\n");
        return SH_STATUS_USAGE;
    }

    /* T3: 溢れた引数を落として計測すると、意図と違う行が走る。組み立てる
     * 前に数えて断る。`time` はクォートを付け直さないので、数えるのは本体と
     * 区切りの空白だけ ([C4] 上限は TIME_CMD_MAX から出す)。 */
    {
        int need = 0;
        for (i = 1; i < argc; i++) {
            const char *s = argv[i];
            if (i > 1) need++;                 /* 区切りの空白 */
            while (*s++) need++;
        }
        if (need > TIME_CMD_MAX - 2) {
            sh_refuse("time: command line", TIME_CMD_MAX - 2);
            return SH_STATUS_USAGE;
        }
    }

    /* argv[1..] からコマンドライン文字列を再構築 */
    bp = 0;
    for (i = 1; i < argc && bp < TIME_CMD_MAX - 2; i++) {
        const char *s = argv[i];
        if (i > 1 && bp < TIME_CMD_MAX - 2) cmd_buf[bp++] = ' ';
        while (*s && bp < TIME_CMD_MAX - 2) cmd_buf[bp++] = *s++;
    }
    cmd_buf[bp] = '\0';

    start = g_api->get_tick();
    /* 票 §2-3: `time` の値は **内側の値**。 */
    inner = execute_command(cmd_buf);
    end = g_api->get_tick();

    elapsed_ms = (end - start) * 10; /* 1ティック = 10ms */
    g_api->kprintf(ATTR_CYAN, "\nreal  %u.%03us\n",
                   elapsed_ms / 1000, elapsed_ms % 1000);
    return inner;
}

#ifdef SHELL_AS_APP
/* exit [N] — sh.bin (端末の子) を終わらせる (D2(d))。常駐シェルには登録
 * しない (表は先勝ちなので、常駐側は cmd_script.c が別の `exit` を登録する。
 * 票 §2-5)。N は sh_exit_code と main の戻り値に載る。
 *
 * 往復 5 の注意 1: **値を書いてから要求を立てる**。`exit 3 | echo tail` で
 * 段ループがこの要求を見て抜けたあとも、その値が行の `$?` として残る。 */
static int cmd_exit(int argc, char **argv)
{
    int code = 0;

    if (sh_exit_arg(argc, argv, &code) < 0) {
        /* 不正な引数では **終わらせない** (票 §2-5-1)。 */
        return SH_STATUS_USAGE;
    }
    sh_status_set(code);        /* 先に値 */
    sh_exit_code = code;
    sh_exit_flag = 1;           /* そのあと要求 */
    return code;
}
#endif

/* 登録用テーブル */
static const ShellCmd base_cmds[] = {
    { "help",   cmd_help,   "[cmd]", "Show help" },
    { "?",      cmd_help,   "[cmd]", "Alias for help" },
    { "clear",  cmd_clear,  "",      "Clear the screen" },
    { "cls",    cmd_clear,  "",      "Alias for clear" },
    { "perfstat", cmd_perfstat, "", "Show next LAN profile (kdebug)" },
    { "usbstat", cmd_usbstat, "", "Show OHCI status (kdebug)" },
    { "tick",   cmd_tick,   "",      "Show system uptime ticks" },
#ifndef SH_BASE_MINIMAL
    { "ver",    cmd_ver,    "",      "Show OS version" },
    { "uname",  cmd_ver,    "",      "Alias for ver" },
#endif
    { "date", cmd_date, "[-s DATE]", "Show or set date/time" },
    { "sndreset", cmd_sndreset, "", "Reset sound hardware" },
    { "uptime", cmd_uptime, "",      "Show sys uptime" },
#ifndef SH_BASE_MINIMAL
    { "np2",    cmd_np2,    "",      "Detect NP21/W emulator" },
#endif
    { "time",   cmd_time,   "CMD",   "Measure command time" },
#ifdef SHELL_AS_APP
    { "exit",   cmd_exit,   "[N]",   "Leave this shell" },
#endif
    { (const char *)0, 0, 0, 0 }
};

void shell_cmd_base_init(void)
{
    shell_register_cmds(base_cmds);
}

