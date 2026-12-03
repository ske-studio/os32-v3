#include "shell.h"
#include "cmd_output.h"
#include "config.h"
#include "kbd_watch.h"
#ifndef SH_SYS_MINIMAL
#include "sys/include/platform_hd_drive.h"
#include "memmap.h"
#ifndef SHELL_AS_APP
extern void os32_resident_sbrk_stats(u32 out[3]); /* private resident CRT */
#endif

/* ======================================================================== */
/*  システム操作モジュール (cmd_sys.c)                                      */
/* ======================================================================== */

/* I-1: sys/dev/ata/ide.h の IdeInfo と**同じ並び**でなければならない。
 * ide_identify はカーネル側の定義 (96B) で書くので、ここが 92B のままだと
 * phys_sector_size の 2 バイトが呼び手のスタックを踏む (`ide 0` で発現)。
 * sys/dev/ata/ide.h はカーネル内部ヘッダで外部プログラムからは引けないため、
 * 写しをここに置く — ide.h を変えたら必ず一緒に直すこと。 */
typedef struct {
    u32 total_sectors;
    u16 cylinders;
    u16 heads;
    u16 sectors;
    u32 size_mb;
    char model[41];
    char serial[21];
    char firmware[9];
    int  lba_supported;
    u16  phys_sector_size;   /* 物理セクタサイズ (SASI=256, IDE=512) */
} IdeInfo;


static int cmd_mem(int argc, char **argv)
{
    u32 pmem_kb;
    u32 ram_kb;
    (void)argc; (void)argv;
    pmem_kb = g_api->sys_get_mem_kb();
    /* sys_get_mem_kb は RAM 上端アドレス / 1024 なので、PC-98 の 15-16MB
     * システム空間を RAM として数えてしまう (15MB 機が 17408 KB を名乗る)。
     * sys_ram_kb (KAPI v46) は起動時に実際に登録した span の合計。RAM が
     * 15MB より下で止まる機械では両者が一致する。 */
    ram_kb = g_api->sys_ram_kb();
    g_api->kprintf(ATTR_CYAN, "%s", "Memory Info:\n");
    g_api->kprintf(ATTR_WHITE, "  Physical : %u KB (%u MB)\n", pmem_kb, pmem_kb / 1024);
    g_api->kprintf(ATTR_WHITE,
                   "  RAM      : %u KB (%u MB)  usable (15-16MB system space excluded)\n",
                   ram_kb, ram_kb / 1024);
    g_api->kprintf(ATTR_WHITE, "  Paging   : %s\n",
                   g_api->paging_enabled() ? "ENABLED" : "DISABLED");
    g_api->kprintf(ATTR_WHITE, "  Heap Tot : %u B, Used: %u B, Free: %u B\n",
                   g_api->kmalloc_total(), g_api->kmalloc_used(), g_api->kmalloc_free());
    MemStat stat;
    int rc = g_api->mem_stat(0, &stat, sizeof(stat));
    if (rc < 0) g_api->kprintf(ATTR_WHITE, "  mem_stat system: error=%d\n", rc);
    else g_api->kprintf(ATTR_WHITE,
        "  実測: phys pages total=%u free=%u; resident heap total=%u used=%u B\n",
        stat.phys_total_pages, stat.phys_free_pages,
        stat.resident_heap_total, stat.resident_heap_used);
    if (rc >= (int)sizeof(stat)) {
#ifndef SHELL_AS_APP
        u32 sbrk[3];
        os32_resident_sbrk_stats(sbrk);
        g_api->kprintf(ATTR_WHITE, "  diag: sbrk_used=%u sbrk_peak=%u sbrk_capacity=%u exec_peak=%u exec_capacity=%u\n",
            sbrk[0], sbrk[1], sbrk[2], stat.resident_heap_peak, stat.resident_heap_total);
#endif
        g_api->kprintf(ATTR_WHITE,
            "  diag: kstack=%u shell_stack=%u kheap_peak=%u resident_peak=%u resident_fail=%u\n",
            stat.kstack_high_water & 0xffffU, stat.kstack_high_water >> 16, stat.kheap_peak, stat.resident_heap_peak, stat.resident_heap_fail);
        g_api->kprintf(ATTR_WHITE,
            "  diag: leftover=%u irq_ops=%u exc_ops=%u bad_free=%u fault=%u reclaim=%u stop_park=%u\n",
            stat.leftover_pages, stat.ledger_irq_ops, stat.ledger_exc_ops, stat.ledger_bad_free,
            stat.fault_kill_count, stat.reclaim_count, stat.stop_park_count);
        g_api->kprintf(ATTR_WHITE,
            "  diag: lease=%u audit_runs=%u audit_fail=%u selftest_pass=%u selftest_fail=%u\n",
            stat.lease_active, stat.audit_runs, stat.audit_fail, stat.kselftest_pass, stat.kselftest_fail);
    }
    g_api->kprintf(ATTR_CYAN, "%s", "Memory Map (ranges: [base,end)):\n");
    g_api->kprintf(ATTR_WHITE, "  定数: %08X-%08X NULL guard; %08X-%08X V86 窓\n",
        0U, (u32)(MEM_NULL_GUARD_END + 1), 0U, (u32)MEM_CONV_END);
    g_api->kprintf(ATTR_WHITE, "  定数: %08X-%08X VRAM; %08X-%08X Kernel band\n",
        (u32)MEM_CONV_END, (u32)MEM_BIOS_ROM_START,
        (u32)KERNEL_LOAD_ADDR, (u32)(MEM_KERNEL_BAND_END + 1));
    g_api->kprintf(ATTR_WHITE, "  定数: %08X-%08X paging guard/PT; DMA pool %08X-%08X\n",
        (u32)MEM_FIXED_PAGING_GUARD_BASE, (u32)MEM_FIXED_PAGING_FRAME_END,
        (u32)MEM_DMA_POOL_BASE, (u32)(MEM_DMA_POOL_END + 1));
    g_api->kprintf(ATTR_WHITE, "  定数: %08X-%08X kstack guard; %08X-%08X kstack\n",
        (u32)MEM_STACK_GUARD, (u32)(MEM_STACK_GUARD_END + 1),
        (u32)MEM_KSTACK_BASE, (u32)MEM_SHELL_LOAD_ADDR);
    g_api->kprintf(ATTR_WHITE, "  定数: Shell band load=%08X sbrk上限=%08X stack=%08X-%08X\n",
        (u32)MEM_SHELL_LOAD_ADDR, (u32)MEM_SHELL_HEAP_BASE,
        (u32)(MEM_SHELL_STACK_TOP - MEM_SHELL_STACK_SIZE), (u32)MEM_SHELL_STACK_TOP);
#ifndef SHELL_AS_APP
    g_api->kprintf(ATTR_WHITE, "  実測: Shell band sbrk上限=%08X\n", g_api->sbrk_heap_limit);
#endif
    g_api->kprintf(ATTR_WHITE, "  定数: Shell exec_heap 予約=%08X-%08X (%u KiB)\n",
        (u32)MEM_SHELL_HEAP_BASE, (u32)MEM_SHELL_HEAP_END, (u32)(MEM_SHELL_HEAP_SIZE / 1024));
    g_api->kprintf(ATTR_WHITE, "  定数: shlib=%08X-%08X image起点=%08X\n",
        (u32)MEM_SHLIB_BASE, (u32)MEM_SHLIB_END, (u32)MEM_EXEC_LOAD_ADDR);
    g_api->kprintf(ATTR_WHITE, "  定数: exec_heap 予約起点=%08X; stack top=%08X 既定=%u B; lease=%08X-%08X\n",
        (u32)MEM_EXEC_HEAP_BASE, (u32)MEM_APP_STACK_TOP, (u32)MEM_EXEC_STACK_SIZE,
        (u32)MEM_LEASE_BASE, (u32)MEM_LEASE_END);
    int found = 0;
#ifdef SHELL_AS_APP
    int first = -1, last = -1;
#else
    int first = 2, last = 5;
#endif
    for (int id = first; id <= last; id++) {
        rc = g_api->mem_stat(id, &stat, sizeof(stat));
        if (rc < 0) {
#ifndef SHELL_AS_APP
            if (rc == OS32_ERR_NOTFOUND) continue;
#endif
            g_api->kprintf(ATTR_WHITE, "  mem_stat app=%d: error=%d\n", id, rc);
            continue;
        }
        found++;
        /* st=state, fl=flags, ext=extent, ar=arena, heap=heap_used.
         * 主端=primary_end, libc初=libc initial end, 窓0=flags=0 window.
         * 端/TD=exec_heap current end (TOPDOWN start) through guard_b;
         * stk=stack range/size, 初=initial exec_heap base+size. */
        g_api->kprintf(ATTR_WHITE,
            "  実測: app=%d st=%u fl=%u ext=%u [%u,%u,%u,%u,%u] free=%u ar=%u heap=%uB\n",
            stat.app_id, stat.state, stat.flags, stat.extents_total,
            stat.extents[0], stat.extents[1], stat.extents[2], stat.extents[3], stat.extents[4],
            stat.extents_free, stat.arenas, stat.exec_heap_used);
        g_api->kprintf(ATTR_WHITE,
            "  img=%08X-%08X 主端=%08X libc初=%08X 窓0=%08X-%08X\n",
            (u32)MEM_EXEC_LOAD_ADDR, stat.img_end, stat.primary_mapped_end, stat.sbrk_heap_limit,
            (stat.img_end + (u32)MEM_PAGE_SIZE - 1) & ~((u32)MEM_PAGE_SIZE - 1),
            (u32)MEM_EXEC_HEAP_BASE);
        g_api->kprintf(ATTR_WHITE,
            "  端/TD=%08X-%08X stk=%08X-%08X/%uB 初=%08X+%uB\n",
            stat.exec_heap_cur_end, stat.guard_b,
            stat.stack_top - stat.stack_size, stat.stack_top, stat.stack_size,
            stat.exec_heap_base, stat.exec_heap_size);
        if (rc >= (int)sizeof(stat))
            g_api->kprintf(ATTR_WHITE, "  owner_pages=%u\n", stat.owner_pages);
    }
    if (!found) g_api->kprintf(ATTR_WHITE, "%s", "  (app なし)\n");
    return 0;
}

#endif /* !SH_SYS_MINIMAL */
static int cmd_reboot(int argc, char **argv)
{
    (void)argc; (void)argv;
    g_api->sys_reboot();
    return 0;
}

#ifndef SH_SYS_MINIMAL
static int cmd_dev(int argc, char **argv)
{
    int i, n = g_api->dev_count();
    (void)argc; (void)argv;
    g_api->kprintf(ATTR_CYAN, "%s", "Devices:\n");
    for (i=0; i<n; i++) {
        char name[32]; int type; u32 sects;
        if (g_api->dev_get_info(i, name, 32, &type, &sects) == 0) {
            if (type == 1) g_api->kprintf(ATTR_WHITE, "  %s: block %u sects\n", name, sects);
            else g_api->kprintf(ATTR_WHITE, "  %s: char\n", name);
        }
    }
    return 0;
}

static int cmd_ide(int argc, char **argv)
{
    int drv = 0, i;
    IdeInfo info;
    if (argc > 1 && argv[1][0] >= '0' && argv[1][0] <= '3') {
        drv = argv[1][0] - '0';
    }
    if (!g_api->ide_drive_present(drv)) {
        g_api->kprintf(ATTR_RED, "IDE drive %d not present.\n", drv);
        return SH_STATUS_ERROR;
    }
    if (g_api->ide_identify(drv, &info) == 0) {
        char model[41];
        for (i = 0; i < 40; i++) model[i] = info.model[i];
        model[40] = '\0';
        g_api->kprintf(ATTR_WHITE, "IDE %d: %s\n  C/H/S: %u/%u/%u\n  LBA Segs: %u\n",
                       drv, model, info.cylinders, info.heads, info.sectors, info.total_sectors);
    } else {
        g_api->kprintf(ATTR_RED, "IDE %d: Identify fail\n", drv);
        return SH_STATUS_ERROR;
    }
    return 0;
}

static const char *format_reason(int rc)
{
    switch (rc) {
    case -1:  return "I/O error";
    case -5:  return "insufficient space";
    case -10: return "invalid partition or length";
    case -13: return "no approved partition";
    case -17: return "device busy or reservation unavailable";
    default:  return "unknown error";
    }
}

static int cmd_format(int argc, char **argv)
{
    int drv = 0;
    u32 sects = 2880;
    int ret;
    const char *p;

    if (argc < 2 || argc > 3) goto usage;
    p = argv[1];
    if (p[0] == 'l' && p[1] == 'o') {
        p += 2;
        if (*p < '0' || *p > '3' || p[1]) goto usage;
        drv = OS32_DRV_LOOP(*p - '0');
    } else {
        drv = hd_drive_number(p);
        if (drv < 0) goto usage;
    }
    if (argc == 3) {
        sects = 0;
        for (p = argv[2]; *p; ++p) {
            if (*p < '0' || *p > '9') goto usage;
            u32 digit = *p - '0';
            if (sects > (0xffffffffu - digit) / 10) goto usage;
            sects = sects * 10 + digit;
        }
        if (!sects) goto usage;
    }
    if (argv[1][0] == 'h') {
        HdDriveTarget target;
        platform_hd_drive_lookup(drv, &target);
        g_api->kprintf(ATTR_RED, "%s", "format: refused: drive not supported\n");
        return SH_STATUS_ERROR;
    }
    if (drv < OS32_DRV_LOOP(0) && g_api->ide_write_sectors(drv, 0, 0, NULL)) {
        g_api->kprintf(ATTR_RED, "%s", "Format failed: disk write not allowed (-1)\n");
        return SH_STATUS_ERROR;
    }
    g_api->kprintf(ATTR_YELLOW, "Formatting %s...\n", argv[1]);
    ret = g_api->ext2_format(drv, sects);
    if (ret != 0) {
        g_api->kprintf(ATTR_RED, "Format failed: %s (%d)\n", format_reason(ret), ret);
        return SH_STATUS_ERROR;
    }
    g_api->kprintf(ATTR_GREEN, "%s", "Format complete.\n");
    return 0;

usage:
    shell_print_help(argv[0]);
    return SH_STATUS_USAGE;
}

#endif /* !SH_SYS_MINIMAL */

/* ------------------------------------------------------------------------ */
/*  os32gui — CUI ⇄ GUI シェル切替 (契約 T9 / TASK_K4 作業 0・3)             */
/* ------------------------------------------------------------------------ */

/* system.cfg 書き換え時に KEY=VALUE 1 行分として確保しておく余白 (バイト)。
 * キーも値も 16 バイト未満の短い識別子しか使わない。 */
#define CFG_LINE_RESERVE 64
/* /etc/system.cfg の読み書きバッファ幅 ([C4])。読みは実効 CFG_READ_MAX - 1。 */
#define CFG_READ_MAX     1024
#define CFG_OUT_MAX      1152
/* 起動パーサ (sys/kern/init/sysconfig.c) が読める全体の長さ。ホスト試験で照合。 */
#define CFG_WRITE_MAX    (CFG_READ_MAX - 1)
/* 秒×100 tick の期限を符号付き差分で比較できる範囲。 */
#define GSERIAL_TIMEOUT_MAX (0x7FFFFFFFUL / 100UL)

/* 行 [p, p+len) が "KEY=" (前後空白許容) の代入行か判定する。 */
static int cfg_line_is_key(const char *p, int len, const char *key)
{
    int i = 0;
    int k = 0;
    while (i < len && (p[i] == ' ' || p[i] == '\t')) i++;
    while (key[k]) {
        if (i >= len || p[i] != key[k]) return 0;
        i++; k++;
    }
    while (i < len && (p[i] == ' ' || p[i] == '\t')) i++;
    return (i < len && p[i] == '=');
}

/* /etc/system.cfg の KEY= 行を val に差し替える (無ければ追記)。
 * only_existing なら、キーが無いときはファイルを変えない。
 * 既存の他キー行は保存する。成功で 0、失敗で -1。
 * K4 の os32gui on/off と H2b の gfxmode が共用する。 */
static int cfg_update_key(const char *key, const char *val, int only_existing)
{
    char buf[CFG_READ_MAX];
    char out[CFG_OUT_MAX];
    int fd, n, i, o, found = 0;

    /* 既存内容を読む (無ければ空から作る)。
     * T22: **読み切れなければ書き戻さない**。以前は 1023 バイトで切って
     * そのまま O_TRUNC で書き戻していたので、1KB を超える設定が消えた。 */
    n = 0;
    fd = g_api->sys_open(SYS_SYSTEM_CFG, KAPI_O_RDONLY);
    if (fd >= 0) {
        int r = g_api->sys_read(fd, buf, (int)sizeof(buf) - 1);
        int more = 0;
        if (r == (int)sizeof(buf) - 1) {
            char probe;
            int extra = g_api->sys_read(fd, &probe, 1);
            if (extra < 0) r = extra;
            else if (extra > 0) more = 1;
        }
        g_api->sys_close(fd);
        if (r < 0) return -1;
        if (more) {
            sh_refuse("system.cfg", (int)sizeof(buf) - 1);
            return -1;
        }
        if (r > 0) n = r;
    } else if (fd != OS32_ERR_NOTFOUND) return -1;

    /* 行ごとにコピー。旧 KEY= 行は捨てる。 */
    o = 0;
    i = 0;
    while (i < n) {
        int ls = i;
        int len;
        while (i < n && buf[i] != '\n') i++;
        len = i - ls;          /* 改行を含まない行長 */
        if (i < n) i++;        /* 改行を飛ばす */
        if (cfg_line_is_key(&buf[ls], len, key)) {
            found = 1;
            continue;
        }
        {
            int k;
            /* T22: 収まらない行を切って書き戻すと、その行の設定が変わる。 */
            if (o + len >= (int)sizeof(out) - CFG_LINE_RESERVE) {
                sh_refuse("system.cfg", (int)sizeof(out) - CFG_LINE_RESERVE);
                return -1;
            }
            for (k = 0; k < len; k++) out[o++] = buf[ls + k];
            out[o++] = '\n';
        }
    }

    /* 引数なし os32gui は、既存のタイムアウトだけ解除する。 */
    if (only_existing && !found) return 0;

    /* 新しい KEY=VALUE 行を追記 */
    {
        int k;
        int need = 2;                    /* '=' と '\n' */
        for (k = 0; key[k]; k++) need++;
        for (k = 0; val[k]; k++) need++;
        if (o + need > CFG_WRITE_MAX) {
            sh_refuse("system.cfg", CFG_WRITE_MAX);
            return -1;
        }
        for (k = 0; key[k]; k++) out[o++] = key[k];
        out[o++] = '=';
        for (k = 0; val[k]; k++) out[o++] = val[k];
        out[o++] = '\n';
    }

    fd = g_api->sys_open(SYS_SYSTEM_CFG, KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC);
    if (fd < 0) return -1;
    {
        int w = g_api->sys_write(fd, out, o);
        g_api->sys_close(fd);
        if (w != o) return -1;
    }
    return 0;
}

static int cfg_set_key(const char *key, const char *val)
{
    return cfg_update_key(key, val, 0);
}

#ifndef SH_SYS_MINIMAL
int shell_sfs_lan(int argc, char **argv)
{
    const char *key, *value;
    int i;
    if (sh_in_sfs != 0) {
        g_api->kprintf(ATTR_RED, "%s", "sfs: settings refused inside 'sfs run'\n");
        return SH_STATUS_ERROR;
    }
    if (argc == 3 && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
        key = "SFS_LAN";
        value = !strcmp(argv[2], "on") ? "1" : "0";
    } else if (argc == 4 && !strcmp(argv[2], "peer")) {
        key = "SFS_LAN_PEER";
        value = argv[3];
        if (!strcmp(value, "auto")) value = "";
        else {
            if (strlen(value) != 17) return SH_STATUS_USAGE;
            for (i = 0; i < 17; i++) {
                char c = value[i];
                if (i % 3 == 2) { if (c != ':') return SH_STATUS_USAGE; }
                else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                           (c >= 'A' && c <= 'F'))) return SH_STATUS_USAGE;
            }
        }
    } else {
        g_api->kprintf(ATTR_YELLOW, "%s", "sfs lan on|off|peer MAC|peer auto\n");
        return SH_STATUS_USAGE;
    }
    if (cfg_set_key(key, value) != 0) {
        g_api->kprintf(ATTR_RED, "sfs: /etc/system.cfg に書けない (書込み禁止?)\n");
        return SH_STATUS_ERROR;
    }
    g_api->kprintf(ATTR_CYAN, "sfs: %s=%s (next session)\n", key, value);
    return SH_STATUS_OK;
}

#endif /* !SH_SYS_MINIMAL */

/* Match the boot parser: first KDEBUG assignment, default 0. */
static int cfg_get_kdebug(int *value)
{
    char buf[CFG_READ_MAX];
    int fd, n, i = 0;
    *value = 0;
    fd = g_api->sys_open(SYS_SYSTEM_CFG, KAPI_O_RDONLY);
    if (fd == OS32_ERR_NOTFOUND) return 0;
    if (fd < 0) return -1;
    n = g_api->sys_read(fd, buf, sizeof(buf) - 1);
    g_api->sys_close(fd);
    if (n < 0) return -1;
    while (i < n) {
        int start = i;
        while (i < n && buf[i] != '\n') i++;
        if (cfg_line_is_key(buf + start, i - start, "KDEBUG")) {
            int j = start, neg = 0;
            u32 number = 0;
            while (j < i && buf[j] != '=') j++;
            j++;
            while (j < i && (buf[j] == ' ' || buf[j] == '\t')) j++;
            if (j < i && (buf[j] == '-' || buf[j] == '+')) neg = buf[j++] == '-';
            while (j < i && buf[j] >= '0' && buf[j] <= '9')
                number = number * 10 + (u32)(buf[j++] - '0');
            *value = (int)(neg ? 0U - number : number);
            return 0;
        }
        if (i < n) i++;
    }
    return 0;
}

static int cmd_kdebug(int argc, char **argv)
{
    int rc = 0;
    if (argc > 2 || (argc == 2 && !str_eq(argv[1], "on") && !str_eq(argv[1], "off"))) {
        g_api->kprintf(ATTR_RED, "%s", "Usage: kdebug [on|off]\n");
        return SH_STATUS_USAGE;
    }
    if (argc == 2) {
        const char *value = str_eq(argv[1], "on") ? "1" : "0";
        if (cfg_set_key("KDEBUG", value) != 0) {
            g_api->kprintf(ATTR_RED, "%s", "kdebug: failed to write /etc/system.cfg\n");
            return SH_STATUS_ERROR;
        }
        g_api->kprintf(ATTR_GREEN, "KDEBUG=%s (system.cfg)\n", value);
    } else {
        int value;
        if (cfg_get_kdebug(&value) != 0) {
            g_api->kprintf(ATTR_RED, "%s", "kdebug: failed to read /etc/system.cfg\n");
            return SH_STATUS_ERROR;
        }
        g_api->kprintf(ATTR_WHITE, "KDEBUG=%d (system.cfg)\n", value);
        rc = shell_print_kdebug(1);
    }
    g_api->kprintf(ATTR_WHITE, "%s", "Actual state changes only after reboot.\n");
    return rc;
}

#ifndef SH_SYS_MINIMAL
static int cmd_os32gui(int argc, char **argv)
{
    if (argc >= 2 && !str_eq(argv[1], "-t")) {
        /* on|off: system.cfg の GUI= を書き換える (次回起動から有効) */
        if (str_eq(argv[1], "on")) {
            if (cfg_set_key("GUI", "1") == 0)
                g_api->kprintf(ATTR_GREEN, "%s", "GUI enabled at next boot (system.cfg GUI=1)\n");
            else
                g_api->kprintf(ATTR_RED, "%s", "os32gui: failed to write /etc/system.cfg\n");
        } else if (str_eq(argv[1], "off")) {
            if (cfg_set_key("GUI", "0") == 0)
                g_api->kprintf(ATTR_GREEN, "%s", "GUI disabled at next boot (system.cfg GUI=0)\n");
            else
                g_api->kprintf(ATTR_RED, "%s", "os32gui: failed to write /etc/system.cfg\n");
        } else {
            shell_print_help(argv[0]);
            return SH_STATUS_USAGE;
        }
        return 0;
    }

    if (argc >= 2) {
        const char *s;
        unsigned long seconds = 0;
        if (argc != 3 || !argv[2][0]) {
            shell_print_help(argv[0]);
            return SH_STATUS_USAGE;
        }
        for (s = argv[2]; *s; s++) {
            if (*s < '0' || *s > '9' ||
                seconds > (GSERIAL_TIMEOUT_MAX - (unsigned long)(*s - '0')) / 10UL) {
                shell_print_help(argv[0]);
                return SH_STATUS_USAGE;
            }
            seconds = seconds * 10UL + (unsigned long)(*s - '0');
        }
    }
    if (sh_in_sfs) {
        g_api->kprintf(ATTR_RED, "%s", "os32gui: refused inside 'sfs run'\n");
        return SH_STATUS_ERROR;
    }
    if (argc >= 2 && cfg_set_key("GSERIAL_TIMEOUT", argv[2]) != 0) {
        g_api->kprintf(ATTR_RED, "%s", "os32gui: failed to write /etc/system.cfg\n");
        return SH_STATUS_ERROR;
    }
    if (argc == 1 && cfg_update_key("GSERIAL_TIMEOUT", "0", 1) != 0)
        g_api->kprintf(ATTR_YELLOW, "%s",
                       "os32gui: warning: failed to clear GSERIAL_TIMEOUT\n");

    /* 引数なし / -t: 今すぐ gshell へ切替。カーネルに次シェルを記録して自分は
     * 終了する → 起動ループが gshell を 0x300000 に載せる (契約 T9)。 */
    {
        int rc = g_api->sys_switch_shell(SYS_GSHELL_BIN);
        if (rc < 0) {
            g_api->kprintf(ATTR_RED, "os32gui: switch not permitted (rc=%d)\n", rc);
            return SH_STATUS_ERROR;
        }
        g_api->kprintf(ATTR_CYAN, "%s", "Switching to GUI shell...\n");
        g_api->sys_exit(0);
    }
    return 0;
}

/* ------------------------------------------------------------------------ */
/*  gfxmode — グラフィクスバックエンドの強制指定 (票 H2b、契約 G5)           */
/*                                                                          */
/*  /etc/system.cfg の GFX= を書く。カーネルが起動時に読み、最初の           */
/*  gfx_init より前に HAL へ渡すので **次回起動から** 有効。                  */
/*    pc98   9801 プレーン 16 色を強制 (NP21/W は常に PEGC 相当なので、       */
/*           プレーン経路の回帰試験にはこれが要る)                           */
/*    pegc   PEGC 256 色を強制 (probe が通らなければ 9801 へ落ちる)          */
/*    cirrus Cirrus GD54xx アクセラレータを強制 (票 H3。NP21/W では ini の    */
/*           USEGD5430 / GD5430TYPE で有効化していないと probe が落ちる)     */
/*    trident Trident 9682 を明示指定 (640x480x8)                       */
/*    geforce GeForce を明示指定 (GUI=1 では次回起動時に pc98 を選ぶ)       */
/*    auto   既定。probe 順 (Cirrus → PEGC → 9801)                           */
/* ------------------------------------------------------------------------ */
static int cmd_gfxmode(int argc, char **argv)
{
    if (argc < 2) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }
    if (str_eq(argv[1], "diag")) {
        if (argc != 3 || (!str_eq(argv[2], "stripes") &&
                         !str_eq(argv[2], "altwin") && !str_eq(argv[2], "off"))) {
            shell_print_help(argv[0]);
            return SH_STATUS_USAGE;
        }
        if (cfg_set_key("GFXDIAG", argv[2]) != 0) {
            g_api->kprintf(ATTR_RED, "%s", "gfxmode: failed to write /etc/system.cfg\n");
            return SH_STATUS_ERROR;
        }
        g_api->kprintf(ATTR_GREEN, "Graphics diagnostic = %s at next boot with a diagnostic image\n", argv[2]);
        return 0;
    }
    if (!str_eq(argv[1], "pc98") && !str_eq(argv[1], "pegc") &&
        !str_eq(argv[1], "cirrus") && !str_eq(argv[1], "geforce") &&
        !str_eq(argv[1], "trident") &&
        !str_eq(argv[1], "auto")) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }
    if (cfg_set_key("GFX", argv[1]) == 0)
        g_api->kprintf(ATTR_GREEN,
                       "Graphics backend = %s at next boot (system.cfg GFX=%s)\n",
                       argv[1], argv[1]);
    else {
        g_api->kprintf(ATTR_RED, "%s", "gfxmode: failed to write /etc/system.cfg\n");
        return SH_STATUS_ERROR;
    }
    if (str_eq(argv[1], "geforce"))
        g_api->kprintf(ATTR_YELLOW, "%s", "GUI=1 selects pc98 at next boot\n");
    return 0;
}

#endif /* !SH_SYS_MINIMAL */

/* ------------------------------------------------------------------------ */
/*  kbdstat — キーボード 8251 の診断カウンタ (KAPI v62 kbd_diag)              */
/*                                                                          */
/*  実機で本体キーボードの打鍵が届かないときの切り分け用。rshell (シリアル) */
/*  から打って読む前提なので 1 行で出す。読み方は docs/POLICY_DEBUG.md#4-57-キーボード-8251-の信号線:*/
/*    irq=0 かつ now の RxRDY (bit1) = 1 → 8251 は受けている = PIC / IRQ1 側  */
/*    irq=0 かつ RxRDY = 0              → キーボードが送っていない           */
/*    irq>0 なのに文字が出ない          → 配送側 (リング / GUI / rshell)      */
/*    同じ code で irq が暴走            → 再送ストーム                       */
/*                                                                          */
/*  kbdstat -w — 受信 1 バイトごとの行 (KAPI v67 kbd_diag_log、票           */
/*  docs/tasks/gui/TASK_KBD_NAV.md §3)。カナ / CAPS が「ロックで make、解除で */
/*  break」か「押すたびに make だけ」かを見る。毎 tick リングの新しい分を読み、 */
/*  seq が飛んだら LOST 行 (取りこぼし — その区間は判定不能) を出す。         */
/*  ESC (本体でもシリアルでも) か KBDW_TIMEOUT_SEC 秒で終わる。本体の ESC は  */
/*  それ自身も make の行として出る (観測の邪魔にならないよう、終える前に     */
/*  リングをもう一度読む)。出力は kprintf なので rshell ではシリアルにも出る。 */
/* ------------------------------------------------------------------------ */
static int kbdstat_error(int rc)
{
    if (rc == OS32_ERR_NOSYS)
        g_api->kprintf(ATTR_RED, "%s", "kbdstat: unavailable (requires diagnostic image and supported keyboard)\n");
    else
        g_api->kprintf(ATTR_RED, "kbdstat: diagnostic read failed (rc=%d)\n", rc);
    return SH_STATUS_ERROR;
}

static int kbdstat_watch(void)
{
    KbdDiagLogEnt ents[KBD_DLOG_CAP];
    KbdDiag d0, d1;
    char line[KBDW_LINE_MAX];
    u32 last = 0;
    u32 shown = 0;
    u32 lost = 0;
    u32 lost_now;
    u32 t_end;
    int esc = 0;
    int n, i, k;

    n = g_api->kbd_diag(&d0);
    if (n < 0) return kbdstat_error(n);
    /* 基準: 始める前に溜まっている分は出さず、最後の seq だけ覚える */
    n = g_api->kbd_diag_log(0, ents, KBD_DLOG_CAP);
    if (n < 0) return kbdstat_error(n);
    if (n > 0) last = ents[n - 1].seq;
    (void)kbdw_fmt_mods(line, (int)sizeof(line), g_api->kbd_get_modifiers());
    g_api->kprintf(ATTR_CYAN, "kbdstat -w: ESC or %us to stop. start seq=%u mods=%s\n",
                   (u32)KBDW_TIMEOUT_SEC, last, line);

    t_end = g_api->get_tick() + (u32)(KBDW_TIMEOUT_SEC * KBDW_TICK_HZ);
    for (;;) {
        if (exec_cmd_interrupted()) break;
        /* 先にキーを読む。IRQ1 は cooked リングへ積んだ同じ割り込みの中で
         * 記録リングへも積むので、ここで見えた ESC は下の読みで必ず行になる。
         * ESC 以外のキーは捨てる (終わった後のシェルに残さない)。 */
        while (!exec_cmd_interrupted() && (k = g_api->kbd_trygetkey()) >= 0) {
            if ((k & 0xFF) == KBDW_KEY_ESC) esc = 1;
        }
        n = g_api->kbd_diag_log(last, ents, KBD_DLOG_CAP);
        if (n < 0) return kbdstat_error(n);
        if (n > 0) {
            lost_now = kbdw_lost(last, ents[0].seq);
            if (lost_now != 0) {
                (void)kbdw_fmt_lost(line, (int)sizeof(line), last, ents[0].seq);
                g_api->kprintf(ATTR_YELLOW, "%s\n", line);
                lost += lost_now;
            }
            for (i = 0; i < n; i++) {
                (void)kbdw_fmt_ent(line, (int)sizeof(line), &ents[i]);
                g_api->kprintf(ATTR_WHITE, "%s\n", line);
            }
            last = ents[n - 1].seq;
            shown += (u32)n;
        }
        if (esc) break;
        if ((int)(g_api->get_tick() - t_end) >= 0) break;
        {   /* 1 tick 待つ (rshell の待ちと同じ形) */
            u32 w = g_api->get_tick() + 1;
            while (g_api->get_tick() < w) g_api->sys_halt();
        }
    }

    n = g_api->kbd_diag(&d1);
    if (n < 0) return kbdstat_error(n);
    (void)kbdw_fmt_mods(line, (int)sizeof(line), g_api->kbd_get_modifiers());
    /* EMPTY / ERROR で捨てたバイトはリングに積まれないので、増えた数を添える */
    g_api->kprintf(ATTR_CYAN, "kbdstat -w: end (%s) shown=%u lost=%u mods=%s"
                   " empty+%u err+%u ovr+%u\n",
                   esc ? "ESC" : "timeout", shown, lost, line,
                   d1.empty_count - d0.empty_count, d1.err_count - d0.err_count,
                   (u32)d1.overrun_count - (u32)d0.overrun_count);
    return 0;
}

static int cmd_kbdstat(int argc, char **argv)
{
    KbdDiag d;
    int rc;
    if (argc >= 2 && str_eq(argv[1], "-w")) {
        return kbdstat_watch();
    }
    if (argc >= 2) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }
    rc = g_api->kbd_diag(&d);
    if (rc < 0) return kbdstat_error(rc);
    g_api->kprintf(ATTR_WHITE,
                   "kbd irq=%u empty=%u err=%u ovr=%u flushed=%u init=%02x->%02x "
                   "cmd=%02x st=%02x code=%02x now=%02x\n",
                   d.irq_count, d.empty_count, d.err_count,
                   (u32)d.overrun_count, d.flushed,
                   (u32)d.init_st_before, (u32)d.init_st_after, (u32)d.cmd,
                   (u32)d.last_st, (u32)d.last_code, (u32)d.now_st);
    return 0;
}

/* 登録用テーブル */
static const ShellCmd sys_cmds[] = {
#ifndef SH_SYS_MINIMAL
    { "mem",    cmd_mem,    "",              "Show memory statistics" },
    { "heap",   cmd_mem,    "",              "Alias for mem" },
#endif
    { "reboot", cmd_reboot, "",              "Reboot the system" },
#ifndef SH_SYS_MINIMAL
    { "dev",    cmd_dev,    "",              "List block/char devices" },
    { "df",     cmd_dev,    "",              "Alias for dev" },
    { "ide",    cmd_ide,    "[0-3]",         "Show IDE drive geometry" },
    { "format", cmd_format, "<0-3|hdN|lo0-lo3> [SECTORS]", "Format a drive to ext2" },
    { "os32gui",cmd_os32gui,"[on|off|-t seconds]", "Switch to GUI shell now, or set GUI at boot" },
    { "gfxmode",cmd_gfxmode,"pc98|pegc|cirrus|geforce|trident|auto|diag stripes|altwin|off","Force the graphics backend at next boot" },
    { "gfinit", shell_cmd_gfinit, "inspect <sid> | abort <sid> --allow-write", "Inspect GF ROM or release the session" },
    { "gf2", shell_cmd_gf2, "status|start|reference|stop|recover|cycle|bad-handle|bad-method|vblank", "Observe the current GeForce layer-2 owner" },
    { "tri", shell_cmd_tri, "all|modes|mode <n>|dpms|cursor|cpu32|poll", "Run the Trident diagnostics (kdebug)" },
    { "hw", shell_cmd_hw, "<instruction>|reset|run|load|step|continue|abort", "Run HW-BASIC hardware observations" },
    { "gf1", shell_cmd_gf1, "status|instmem|vblank|cycle", "Observe the current GeForce layer-1 owner" },
    { "recover", shell_cmd_recover, "status | now <session> | virtual begin <case> | virtual step|end <session>", "Show recovery state or recover the current session" },
    { "peek",   shell_cmd_peek, "[-k|-p|-m] [-w1|-w2|-w4] addr [len]", "Read memory via kdebug (hex, KDEBUG=1)" },
#endif
    { "kdebug", cmd_kdebug, "[on|off]",       "Show debug module state or set it at next boot" },
    { "kbdstat",cmd_kbdstat,"[-w]",          "Show keyboard 8251 counters (-w: log each byte, ESC/30s)" },
    { (const char *)0, 0, 0, 0 }
};

void shell_cmd_sys_init(void)
{
    shell_register_cmds(sys_cmds);
}
