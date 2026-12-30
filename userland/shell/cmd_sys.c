#include "shell.h"
#include "msg_sh.h"
#include "../lib/msg/os32_msg.h"
#include "cmd_output.h"
#include "config.h"
#include "bootcfg.h"
#include "sys/kern/init/sysconfig.h"
#include "memmap.h"
#include "kbd_watch.h"
#include "sys/include/platform_hd_drive.h"
#include "sys/include/platform_install_boot.h"
#ifndef SHELL_AS_APP
extern void os32_resident_sbrk_stats(u32 out[3]); /* private resident CRT */
#include "sys/kern/exec/shell_service.h"
extern void *__os32_aux;
#endif

/* ======================================================================== */
/*  システム操作モジュール (cmd_sys.c)                                      */
/* ======================================================================== */


static int cmd_mem(int argc, char **argv)
{
    (void)argc; (void)argv;
    MemStat stat;
    int rc = g_api->mem_stat(0, &stat, sizeof(stat));
    if (rc < (int)sizeof(stat)) {
        g_api->kprintf(ATTR_RED, "  mem_stat system: error=%d\n", rc);
        return SH_STATUS_ERROR;
    }
    int legacy = stat.flags & MEMSTAT_LEGACY_LOW;
    u32 pmem_kb = stat.phys_top_kb;
    u32 ram_kb = stat.ram_kb;
    g_api->kprintf(ATTR_CYAN, "%s", "Memory Info:\n");
    g_api->kprintf(ATTR_WHITE, "  Physical : %u KB (%u MB)\n", pmem_kb, pmem_kb / 1024);
    g_api->kprintf(ATTR_WHITE,
                   legacy && pmem_kb > MEM_SYSTEM_SPACE_END / 1024 && ram_kb == pmem_kb ?
                   "  RAM      : %u KB (%u MB)  usable\n" :
                   legacy ? "  RAM      : %u KB (%u MB)  usable (15-16MB system space excluded)\n" :
                   "  RAM      : %u KB (%u MB)  usable (firmware and page-table areas excluded)\n",
                   ram_kb, ram_kb / 1024);
    g_api->kprintf(ATTR_WHITE, "  Heap Tot : %u B, Used: %u B, Free: %u B\n",
                   stat.kheap_total, stat.kheap_used, stat.kheap_free);
    g_api->kprintf(ATTR_WHITE,
        "  実測: phys pages total=%u free=%u; resident heap total=%u used=%u B\n",
        stat.phys_total_pages, stat.phys_free_pages,
        stat.resident_heap_total, stat.resident_heap_used);
    {
#ifndef SHELL_AS_APP
        u32 sbrk[3];
        os32_resident_sbrk_stats(sbrk);
        g_api->kprintf(ATTR_WHITE, "  diag: sbrk_used=%u sbrk_peak=%u sbrk_capacity=%u exec_peak=%u exec_capacity=%u\n",
            sbrk[0], sbrk[1], sbrk[2], stat.resident_heap_peak, stat.resident_heap_total);
#endif
        if (stat.flags & MEMSTAT_STACK_VALID)
            g_api->kprintf(ATTR_WHITE, "  diag: kstack=%u shell_stack=%u",
                stat.kstack_high_water & 0xffffU, stat.kstack_high_water >> 16);
        else
            g_api->kprintf(ATTR_WHITE, "%s", "  diag: kstack=unmeasured shell_stack=unmeasured");
        g_api->kprintf(ATTR_WHITE, " kheap_peak=%u resident_peak=%u resident_fail=%u\n",
            stat.kheap_peak, stat.resident_heap_peak, stat.resident_heap_fail);
        g_api->kprintf(ATTR_WHITE,
            "  diag: leftover=%u irq_ops=%u exc_ops=%u bad_free=%u fault=%u reclaim=%u stop_park=%u\n",
            stat.leftover_pages, stat.ledger_irq_ops, stat.ledger_exc_ops, stat.ledger_bad_free,
            stat.fault_kill_count, stat.reclaim_count, stat.stop_park_count);
        g_api->kprintf(ATTR_WHITE, "  diag: lease=%u", stat.lease_active);
        if (stat.flags & MEMSTAT_AUDIT_VALID)
            g_api->kprintf(ATTR_WHITE, " audit_runs=%u audit_fail=%u", stat.audit_runs, stat.audit_fail);
        else
            g_api->kprintf(ATTR_WHITE, "%s", " audit_runs=unmeasured audit_fail=unmeasured");
        g_api->kprintf(ATTR_WHITE, " selftest_pass=%u selftest_fail=%u\n",
            stat.kselftest_pass, stat.kselftest_fail);
    }
    g_api->kprintf(ATTR_CYAN, "%s", "Memory Map (ranges: [base,end)):\n");
    if (legacy) {
        g_api->kprintf(ATTR_WHITE, "  定数: %08X-%08X NULL guard; %08X-%08X V86 窓\n",
            0U, (u32)(MEM_NULL_GUARD_END + 1), 0U, (u32)MEM_CONV_END);
        g_api->kprintf(ATTR_WHITE, "  定数: %08X-%08X VRAM; %08X-%08X Kernel band\n",
            (u32)MEM_CONV_END, (u32)MEM_BIOS_ROM_START,
            (u32)KERNEL_LOAD_ADDR, (u32)(MEM_KERNEL_BAND_END + 1));
    } else {
        g_api->kprintf(ATTR_WHITE, "  定数: %08X-%08X NULL guard; %08X-%08X unused (not mapped)\n",
            0U, (u32)(MEM_NULL_GUARD_END + 1), 0U, (u32)KERNEL_LOAD_ADDR);
        g_api->kprintf(ATTR_WHITE, "  定数: %08X-%08X Kernel band\n",
            (u32)KERNEL_LOAD_ADDR, (u32)(MEM_KERNEL_BAND_END + 1));
    }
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
    g_api->kprintf(ATTR_WHITE, "  定数: image起点=%08X\n",
        (u32)MEM_EXEC_LOAD_ADDR);
    g_api->kprintf(ATTR_WHITE, "  定数: exec_heap 予約起点=%08X; stack 上限=%08X 既定=%u B; lease=%08X-%08X\n",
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

static int cmd_reboot(int argc, char **argv)
{
    if (argc > 1) {
        if (argc != 2 || !str_eq(argv[1], "rescue")) {
            shell_print_help(argv[0]);
            return SH_STATUS_USAGE;
        }
#ifndef SHELL_AS_APP
        const ShellService *service = __os32_aux;
        if (service && service->magic == SHELL_SERVICE_MAGIC &&
            service->version == SHELL_SERVICE_VERSION)
            (void)service->boot_rescue();
#endif
        sh_msg(ATTR_RED, M_REBOOT_RESCUE_REFUSED); /* 成功なら戻らない */
        return SH_STATUS_ERROR;
    }
    g_api->sys_reboot();
    return 0;
}

static int cmd_lsblk(int argc, char **argv)
{
    int i, n = g_api->dev_count();
    (void)argc; (void)argv;
    g_api->kprintf(ATTR_CYAN, "%s", "Devices:\n");
    for (i=0; i<n; i++) {
        OS32_DevInfo info;
        if (g_api->dev_info(i, &info, sizeof(info)) == 0) {
            if (info.type == 1) g_api->kprintf(ATTR_WHITE, "  %s: block %u sects\n", info.name, info.total_sects_lo);
            else g_api->kprintf(ATTR_WHITE, "  %s: char\n", info.name);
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
        sh_msg(ATTR_RED, M_IDE_ABSENT, drv);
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
    case -19:
    case -1:  return os32_msg(M_FS_IO);
    case -5:  return os32_msg(M_FORMAT_SPACE);
    case -10: return os32_msg(M_FORMAT_PARTITION);
    case -13: return os32_msg(M_FORMAT_APPROVED);
    case -17: return os32_msg(M_FORMAT_BUSY);
    case OS32_ERR_STALE:    return os32_msg(M_FORMAT_CHANGED);
    case OS32_ERR_NOTFOUND: return os32_msg(M_FORMAT_MISSING);
    default:  return os32_msg(M_FORMAT_UNKNOWN);
    }
}

static int format_partition(const char *name, const char *fs)
{
    int part = hd_partition_number(name + 3);
    if (part < 0 || (fs && strcmp(fs, "fat") && strcmp(fs, "ext2"))) return -1;
    int fat = fs && !strcmp(fs, "fat");
    if (fat && (g_api->version < 114 || !g_api->fat_format)) {
        sh_msg(ATTR_RED, M_FORMAT_UNAVAILABLE);
        return SH_STATUS_ERROR;
    }
    int unit = name[2] - '0';
    if (g_api->ide_write_sectors(unit, 0, 0, NULL)) {
        if (sh_terminal_input) sh_msg(ATTR_RED, M_FORMAT_CUI);
        else sh_msg(ATTR_RED, M_FORMAT_DENIED);
        return SH_STATUS_ERROR;
    }
#if defined(OS32_FEATURE_IDE) && !OS32_FEATURE_IDE
    return SH_STATUS_ERROR;
#else
    unsigned sectors;
    int kind = platform_format_info(g_api, unit, part, &sectors);
    int rc = kind;
    if (kind < 0) goto result;
    if (fat != (kind != 0)) {
        rc = -18;
        goto result;
    }
    sh_msg(ATTR_YELLOW, M_FORMAT_DETAIL, kind == 32 ? "FAT32" : kind ? "FAT16" : "ext2",
           sectors / 2048);
    if (!sh_ask_yes(M_FORMAT_CONFIRM, name)) {
        sh_msg(ATTR_WHITE, M_FORMAT_CANCEL);
        return SH_STATUS_ERROR;
    }
    int drv = OS32_DRV_HDPART(unit, part);
    rc = fat ? g_api->fat_format(drv) : g_api->ext2_format(drv, 0);
result:
    if (!rc) sh_msg(ATTR_GREEN, M_FORMAT_DONE);
    else if (fat && rc == -21) sh_msg(ATTR_RED, M_FORMAT_UNAVAILABLE);
    else if (fat && rc == -4) sh_msg(ATTR_RED, M_FORMAT_MODULE);
    else if (fat && rc == -18) sh_msg(ATTR_RED, M_FORMAT_PART_EXT2, part);
    else if (fat && rc == -13) sh_msg(ATTR_RED, M_FORMAT_FAT_UNKNOWN, part);
    else if (rc == -18 && !fs) sh_msg(ATTR_RED, M_FORMAT_FAT, part, name);
    else if (rc == -18) sh_msg(ATTR_RED, M_FORMAT_PART_FAT, part);
    else if (rc == -13) sh_msg(ATTR_RED, M_FORMAT_PART_UNKNOWN, part);
    else if (rc == -3) sh_msg(ATTR_RED, M_FORMAT_PART_MISSING, part);
    else sh_msg(ATTR_RED, M_FORMAT_FAILED, format_reason(rc), rc);
    return rc ? SH_STATUS_ERROR : 0;
#endif
}

static int cmd_format(int argc, char **argv)
{
    int drv = 0;
    u32 sects = 2880;
    int ret;
    const char *p;

    if (argc < 2 || argc > 3) goto usage;
    p = argv[1];
    if (p[0] == 'h' && p[1] == 'd' && p[2] >= '0' && p[2] <= '3' && p[3] == 'p') {
        ret = format_partition(p, argc == 3 ? argv[2] : NULL);
        if (ret < 0) goto usage;
        return ret;
    }
    if (p[0] == 'h' && p[1] == 'd' && p[2] >= '0' && p[2] <= '3' && !p[3]) {
        sh_msg(ATTR_RED, M_FORMAT_NUMBER, p[2]);
        return SH_STATUS_USAGE;
    }
    if (p[0] == 'l' && p[1] == 'o') {
        p += 2;
        if (*p < '0' || *p > '3' || p[1]) goto usage;
        drv = OS32_DRV_LOOP(*p - '0');
    } else if (p[0] == 'u' && p[1] == 'd') {
        if ((p[2] != '0' && p[2] != '1') || p[3]) goto usage;
        drv = OS32_DRV_USB(p[2] - '0');
        sects = 0;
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
        sh_msg(ATTR_RED, M_FORMAT_UNSUPPORTED);
        return SH_STATUS_ERROR;
    }
    /* A zero sector count checks disk write permission before dispatch. */
    if ((drv < OS32_DRV_LOOP(0) || drv >= OS32_DRV_USB(0)) &&
        g_api->ide_write_sectors(drv, 0, 0, NULL)) {
        sh_msg(ATTR_RED, M_FORMAT_DENIED);
        return SH_STATUS_ERROR;
    }
    if (drv >= OS32_DRV_USB(0)) {
        int mounts = g_api->dev_mount_count(drv);
        if (mounts) {
            ret = mounts > 0 ? -17 : -1;
            goto failed;
        }
        /* A zero-length read detects detach or reattachment (size discovery
         * may report STALE before yes). A medium swap in the same reader
         * reports 28h on the first WRITE, which aborts format. */
        ret = g_api->dev_blk_read(argv[1], 0, 0, NULL);
        if (ret && ret != OS32_ERR_STALE) goto failed;
        if (!sh_ask_yes(M_FORMAT_CONFIRM, argv[1])) {
            sh_msg(ATTR_WHITE, M_FORMAT_CANCEL);
            return SH_STATUS_ERROR;
        }
        ret = g_api->dev_blk_read(argv[1], 0, 0, NULL);
        if (ret) goto failed;
    }
    sh_msg(ATTR_YELLOW, M_FORMATTING, argv[1]);
    ret = g_api->ext2_format(drv, sects);
    if (ret) goto failed;
    sh_msg(ATTR_GREEN, M_FORMAT_DONE);
    return 0;

failed:
    sh_msg(ATTR_RED, M_FORMAT_FAILED, format_reason(ret), ret);
    return SH_STATUS_ERROR;

usage:
    shell_print_help(argv[0]);
    return SH_STATUS_USAGE;
}


/* ------------------------------------------------------------------------ */
/*  os32gui — CUI ⇄ GUI シェル切替 (契約 T9 / TASK_K4 作業 0・3)             */
/* ------------------------------------------------------------------------ */

/* 秒×100 tick の期限を符号付き差分で比較できる範囲。 */
#define GSERIAL_TIMEOUT_MAX (0x7FFFFFFFUL / 100UL)

static int cfg_update_key(const char *key, const char *val, int only_existing)
{
    int rc = bootcfg_save(g_api, key, val, only_existing);
    if (rc == BOOTCFG_TOO_LONG)
        sh_refuse("system.cfg", SYS_CFG_BYTES - 1);
    return rc;
}

static int cfg_set_key(const char *key, const char *val)
{
    return cfg_update_key(key, val, 0);
}

int shell_sfs_lan(int argc, char **argv)
{
    const char *key, *value;
    int i;
    if (sh_in_sfs != 0) {
        sh_msg(ATTR_RED, M_SFS_SETTINGS);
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
    g_api->kprintf(ATTR_CYAN, "sfs: %s=%s (next boot)\n", key, value);
    return SH_STATUS_OK;
}


static int cmd_lang(int argc, char **argv)
{
    char value[4];
    if (argc > 2 || (argc == 2 && !str_eq(argv[1], "en") && !str_eq(argv[1], "ja"))) {
        g_api->kprintf(ATTR_RED, "%s", "Usage: lang [en|ja]\n");
        return SH_STATUS_USAGE;
    }
    if (argc == 2) {
        if (cfg_set_key("LANG", argv[1]) != 0) {
            sh_msg(ATTR_RED, M_LANG_WRITE);
            return SH_STATUS_ERROR;
        }
        g_api->kprintf(ATTR_GREEN, "LANG=%s (system.cfg)\n", argv[1]);
    } else {
        int rc = g_api->bootcfg_get("LANG", value, sizeof(value));
        g_api->kprintf(ATTR_WHITE, "LANG=%s (system.cfg)\n", rc == 1 ? value : "en");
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
        if (bootcfg_read_kdebug(g_api, &value) < 0) {
            g_api->kprintf(ATTR_RED, "%s", "kdebug: failed to read /etc/system.cfg\n");
            return SH_STATUS_ERROR;
        }
        g_api->kprintf(ATTR_WHITE, "KDEBUG=%d (system.cfg)\n", value);
        rc = shell_print_kdebug(1);
    }
    g_api->kprintf(ATTR_WHITE, "%s", "Actual state changes only after reboot.\n");
    return rc;
}

static int cmd_os32gui(int argc, char **argv)
{
    const char *timeout = "0";
    if (argc >= 2 && str_eq(argv[1], "mouse")) {
        if (argc == 2) {
            char value[5];
            int keys = g_api->bootcfg_get("GUI_MOUSE", value, sizeof(value)) == 1 &&
                       str_eq(value, "KEYS");
            g_api->kprintf(ATTR_GREEN, "%s\n", keys ? "keys" : "real");
            return SH_STATUS_OK;
        }
        if (argc != 3 || (!str_eq(argv[2], "real") && !str_eq(argv[2], "keys"))) {
            shell_print_help(argv[0]);
            return SH_STATUS_USAGE;
        }
        const char *value = str_eq(argv[2], "keys") ? "KEYS" : "REAL";
        int rc = cfg_set_key("GUI_MOUSE", value);
        if (rc == 0) {
            g_api->kprintf(ATTR_GREEN, "GUI_MOUSE=%s (system.cfg)\n", value);
            sh_msg(ATTR_GREEN, M_GUI_MOUSE_NEXT);
        } else {
            sh_msg(ATTR_RED, M_GUI_WRITE);
        }
        return rc == BOOTCFG_TOO_LONG ? SH_STATUS_ERROR : SH_STATUS_OK;
    }
    if (argc >= 2 && !str_eq(argv[1], "-t")) {
        int rc;
        if (argc != 2) {
            shell_print_help(argv[0]);
            return SH_STATUS_USAGE;
        }
        if (str_eq(argv[1], "on")) {
            rc = cfg_set_key("GUI", "1");
            if (rc == 0)
                sh_msg(ATTR_GREEN, M_GUI_ON);
            else
                sh_msg(ATTR_RED, M_GUI_WRITE);
        } else if (str_eq(argv[1], "off")) {
            rc = cfg_set_key("GUI", "0");
            if (rc == 0)
                sh_msg(ATTR_GREEN, M_GUI_OFF);
            else
                sh_msg(ATTR_RED, M_GUI_WRITE);
        } else {
            shell_print_help(argv[0]);
            return SH_STATUS_USAGE;
        }
        return rc == BOOTCFG_TOO_LONG ? SH_STATUS_ERROR : SH_STATUS_OK;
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
        timeout = argv[2];
        while (*timeout == '0' && timeout[1]) ++timeout;
    }
    if (sh_in_sfs) {
        sh_msg(ATTR_RED, M_GUI_SFS);
        return SH_STATUS_ERROR;
    }
    int rc = cfg_update_key("GSERIAL_TIMEOUT", timeout, argc == 1);
    if (rc == BOOTCFG_TOO_LONG) return SH_STATUS_ERROR;
    if (argc >= 2 && rc != 0) {
        sh_msg(ATTR_RED, M_GUI_WRITE);
        return SH_STATUS_ERROR;
    }
    if (argc == 1 && rc != 0)
        sh_msg(ATTR_YELLOW, M_GUI_TIMEOUT);

    /* 引数なし / -t: 今すぐ gshell へ切替。カーネルに次シェルを記録して自分は
     * 終了する → 起動ループが gshell を 0x300000 に載せる (契約 T9)。 */
    {
        int rc = g_api->sys_switch_shell(SYS_GSHELL_BIN);
        if (rc < 0) {
            g_api->kprintf(ATTR_RED, "os32gui: switch not permitted (rc=%d)\n", rc);
            return SH_STATUS_ERROR;
        }
        sh_msg(ATTR_CYAN, M_GUI_SWITCH);
        rsh_lan_reset(); /* The next shell must not run a re-sent copy of this command. */
        g_api->sys_exit(0);
    }
    return 0;
}

/* ------------------------------------------------------------------------ */
/*  gfxmode — グラフィクスバックエンドの強制指定 (票 H2b、契約 G5)           */
/*                                                                          */
/*  /etc/system.cfg の GFX を書く。カーネルが起動時に読み、最初の           */
/*  gfx_init より前に HAL へ渡すので **次回起動から** 有効。                  */
/*    pc98   9801 プレーン 16 色を強制 (NP21/W は常に PEGC 相当なので、       */
/*           プレーン経路の回帰試験にはこれが要る)                           */
/*    pegc   PEGC 256 色を強制 (probe が通らなければ 9801 へ落ちる)          */
/*    cirrus Cirrus GD54xx アクセラレータを強制 (票 H3。NP21/W では ini の    */
/*           USEGD5430 / GD5430TYPE で有効化していないと probe が落ちる)     */
/*    trident Trident 9682 を明示指定 (640x480x8)                       */
/*    geforce GeForce を明示指定 (GUI が 1 なら自動起動時は pc98)       */
/*    auto   既定。probe 順 (Cirrus → PEGC → 9801)                           */
/* ------------------------------------------------------------------------ */
static int gfx_usage(const char *name)
{
    shell_print_help(name);
    if (!bootcfg_gfx_option(0))
        g_api->kprintf(ATTR_YELLOW, "%s\n", bootcfg_gfx_reason());
    for (int i = 0; bootcfg_gfx_option(i); ++i)
        g_api->kprintf(ATTR_YELLOW, "%s%s", bootcfg_gfx_option(i), bootcfg_gfx_option(i+1) ? " " : "\n");
    return SH_STATUS_USAGE;
}

static int cmd_gfxmode(int argc, char **argv)
{
    if (argc < 2) return gfx_usage(argv[0]);
    int test = str_eq(argv[1], "test"), set = str_eq(argv[1], "set");
    if (str_eq(argv[1], "list") || test || set || str_eq(argv[1], "monitor") ||
        str_eq(argv[1], "vblank") || str_eq(argv[1], "second") ||
        str_eq(argv[1], "gamma") || str_eq(argv[1], "dpms")) {
        char cmd[64] = "/bin/gfxmodes.bin ";
        unsigned pos = sizeof("/bin/gfxmodes.bin ") - 1;
        for (int i = 1; i < argc; i++) {
            if (!*argv[i] || pos >= sizeof(cmd)-1) return gfx_usage(argv[0]);
            if (i > 1) cmd[pos++] = ' ';
            for (const char *p = argv[i]; *p; p++) {
                if (pos >= sizeof(cmd)-1 || *p <= ' ') return gfx_usage(argv[0]);
                cmd[pos++] = *p;
            }
        }
        cmd[pos] = 0;
        int kind, code;
        (void)sh_exec_result(cmd, &kind, &code);
        if (test && kind == EXEC_KIND_EXITED && code >= 10 && code <= 12) {
            if (argc >= 5 && str_eq(argv[argc-2], "on")) {
                cmd[pos - strlen(argv[argc-1]) - 4] = 0;
                argc -= 2;
            }
            const char *depth = argc >= 4 ? argv[3] : argv[2];
            while (*depth == '0') depth++;
            if (code != 10 || str_eq(depth, "4")) return 0;
            sh_msg(ATTR_WHITE, M_GFX_KEEP);
            int ch = g_api->kbd_getkey() & 255;
            g_api->kprintf(ATTR_WHITE, "\n");
            if (ch != 'y' && ch != 'Y') return 0;
            char *op = cmd + sizeof("/bin/gfxmodes.bin ") - 1;
            memcpy(op,"set ",4);
            /* Keep all arguments, including an explicit refresh rate. */
            char *src = op + 5;
            if (argc == 3) while (*src == '0') src++;
            for (char *dst = op+4; (*dst++ = *src++);) {}
            (void)sh_exec_result(cmd, &kind, &code);
        }
        if (kind == EXEC_KIND_NONE) return SH_STATUS_USAGE;
        if (kind != EXEC_KIND_EXITED)
            g_api->kprintf(ATTR_RED, "gfxmode: %s\n",
                           kind == EXEC_KIND_ABORTED ? os32_msg(M_GFX_ABORT) : os32_msg(M_GFX_FAILED));
        return sh_status_from_kind(kind, code);
    }
    if (str_eq(argv[1], "diag")) {
        if (argc != 3 || (!str_eq(argv[2], "stripes") &&
                         !str_eq(argv[2], "altwin") && !str_eq(argv[2], "off"))) {
            shell_print_help(argv[0]);
            return SH_STATUS_USAGE;
        }
        int i = 0;
        while (bootcfg_gfx_option(i) && !str_eq(bootcfg_gfx_option(i), "pegc")) ++i;
        if (!bootcfg_gfx_option(i)) {
            g_api->kprintf(ATTR_RED, "%s", "gfxmode: diag requires PEGC\n");
            return SH_STATUS_ERROR;
        }
        if (cfg_set_key("GFXDIAG", argv[2]) != 0) {
            g_api->kprintf(ATTR_RED, "%s", "gfxmode: failed to write /etc/system.cfg\n");
            return SH_STATUS_ERROR;
        }
        g_api->kprintf(ATTR_GREEN, "Graphics diagnostic = %s at next boot with a diagnostic image\n", argv[2]);
        return 0;
    }
    const char *step = argc == 3 && str_eq(argv[1], "rage128") ? argv[2] : 0;
    if (argc != 2 && (!step || step[0] < '1' || step[0] > '4' || step[1])) return gfx_usage(argv[0]);
    int i = 0;
    while (bootcfg_gfx_option(i) && !str_eq(argv[1], bootcfg_gfx_option(i))) ++i;
    if (!bootcfg_gfx_option(i)) return gfx_usage(argv[0]);
    if ((!step || cfg_set_key("RAGE128_STEP", step) == 0) && cfg_set_key("GFX", argv[1]) == 0)
        sh_msg(ATTR_GREEN, M_GFX_SET, argv[1], argv[1]);
    else {
        sh_msg(ATTR_RED, M_GFX_WRITE);
        return SH_STATUS_ERROR;
    }
    if (bootcfg_gfx_note(i))
        g_api->kprintf(ATTR_YELLOW, "%s\n", bootcfg_gfx_note(i));
    return 0;
}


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
    { "mem",    cmd_mem,    "",              M_HELP_MEM },
    { "heap",   cmd_mem,    "",              M_HELP_HEAP },
    { "reboot", cmd_reboot, "[rescue]",      M_HELP_REBOOT },
    { "lsblk",  cmd_lsblk,    "",              M_HELP_LSBLK },
    { "dev",    cmd_lsblk,    "",              M_HELP_DEV },
    { "ide",    cmd_ide,    "[0-3]",         M_HELP_IDE },
    { "format", cmd_format, "<0-3|hdN|lo0-lo3|ud0-ud1> [SECTORS] | hdUpN [ext2|fat]", M_HELP_FORMAT },
    { "os32gui",cmd_os32gui,"[on|off|-t seconds|mouse [real|keys]]", M_HELP_OS32GUI },
    { "gfxmode",cmd_gfxmode,"<backend>|rage128 [1-4]|list [bpp] [on <n>] | monitor [<h-h> <v-v> <MHz>|none] | test <bpp>|<WxH> [bpp] [Hz] [on <n>] | set <bpp>|<WxH> [bpp] [Hz]|default | second <n> <WxH> [bpp] [Hz] | vblank | gamma <r> <g> <b> | dpms standby|suspend|off|diag stripes|altwin|off (PEGC)",M_HELP_GFXMODE },
    { "gfinit", shell_cmd_gfinit, "inspect <sid> | abort <sid> --allow-write", M_HELP_GFINIT },
    { "gf2", shell_cmd_gf2, "status|start|reference|stop|recover|cycle|bad-handle|bad-method|vblank", M_HELP_GF2 },
    { "tri", shell_cmd_tri, "all|modes|mode <n>|dpms|cursor|cpu32|poll|ge mask <n>", M_HELP_TRI },
    { "hw", shell_cmd_hw, "<instruction>|reset|run|load|step|continue|abort", M_HELP_HW },
    { "gf1", shell_cmd_gf1, "status|instmem|vblank|cycle", M_HELP_GF1 },
    { "recover", shell_cmd_recover, "status | now <session> | virtual begin <case> | virtual step|end <session>", M_HELP_RECOVER },
    { "peek",   shell_cmd_peek, "[-k|-p|-m] [-w1|-w2|-w4] addr [len]", M_HELP_PEEK },
    { "lang",   cmd_lang, "[en|ja]",           M_HELP_LANG },
    { "kdebug", cmd_kdebug, "[on|off]",       M_HELP_KDEBUG },
    { "kbdstat",cmd_kbdstat,"[-w]",          M_HELP_KBDSTAT },
    { (const char *)0, 0, 0, 0, 0 }
};

void shell_cmd_sys_init(void)
{
    shell_register_cmds(sys_cmds);
}
