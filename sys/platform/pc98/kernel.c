#include "gfx_config.h"
#include "display_provider.h"
#include "platform_kernel_entry.h"
#include "usb_resident.h"
#include "kernel_start.h"
/* ============================================================
 * kernel.c — PC-9801 32ビットOS カーネル
 * プロテクトモードで動作、テキストVRAMに直接書き込む
 * リニアアドレス 0x100000 (1MB) に配置される
 *
 * Phase 2+: IDT/PIC/PIT + キーボード + ミニシェル
 * ============================================================ */

#include "shell_loop.h"
#include "gui_fallback.h"
#include "serial_diag.h"
#include "boot_cpu.h"
#include "platform_boot.h"
#include "../../arch/x86/kernel/idt.h"
#include "io.h"
#include "fatfs/diskio_os32.h"   /* diskio_print_fdd_cache */
/* fs.h 削除 — レガシーFS廃止 */
#include "palette.h"
#include "gfx.h"
#include "gf_production.h"
#include "gfx_hal.h"
#include "../../dev/video/kcg/kcg_module.h"
#include "boot_splash.h"
#include "console.h"
#include "../../kern/console/console_dual.h"
#ifdef TICK_PROBE
#include "tick_probe.h"
#endif
#include "../../hal/time/cpu_calibrate.h"
#include "kernel_tick.h"
#include "wall_time.h"
#include "../../kern/mm/paging.h"
#include "../../kern/mm/memory_boot.h"
#include "../../kern/mm/pgalloc.h"     /* ledger_resource_import_pci (T1d ⑥-0) */
#include "../../kern/mm/shlib.h"
#include "utf8.h"
#include "system_surface.h"
#include "../../kern/kselftest.h"
#include "../../kern/kstack_hw.h"
#include "exec.h"
#include "../../kern/irq/irq.h"        /* irq_line_quarantined / irq_storm_masked (§1-1、結線表の line_state に差す) */
#include "../../kern/mm/dma_pool.h"   /* DMA プール (同 §1-3) */
#include "bootinfo.h"
#include "../../dev/ata/atapi_module.h"
#include "iso9660.h"
#include "vfs.h"
#include "../../fs/serialfs/serialfs.h"


#include "dev.h"
#include "text_screen.h"
#include "pc98.h"
#include "memmap.h"
#include "config.h"
#include "../../kern/init/sysconfig.h"
#include "machcfg_contract.h"
#include "kstring.h"
#include "kprintf.h"   /* kutoa_dec / kutoa_hex (状態行の数値) */
#include "sys.h"
#include "sys/dev/block/netcd.h"
#include "host_mailbox.h"
#include "e82557_dma_layout.h"
#include "pcm_cs4231.h"
#include "sys/dev/video/geforce/command.h"
#include "../../dev/sound/fm/fm_module.h"
#include "../../hal/sound/snd2_int.h"
#include "../../dev/sound/pcm86/pcm86_module.h"
#include "../../dev/sound/cs4231/pcm_module.h"
#include "../../dev/net/e82557/e82557_module.h"
#include "../../dev/video/geforce/geforce_module.h"
#include "os32_sqlite_vfs.h"
#include "os32_sqlite_outer.h"
#include "../../arch/x86/kernel/double_fault.h"
#include "kapi_db.h"
#include "bootlog.h"
#include "idle_work.h"
#include "../../kern/module/module.h"

#define SHELL_RELOAD_DELAY 10

/* tvram_clear は console.c 側に実装済みのため削除 */
extern void console_hw_cursor_enable(void);   /* console.c */
extern void console_text_gdc_stop(void);      /* console.c (K4): GUI 時にカーソルを消す */
extern void console_text_gdc_start(void);     /* console.c (K4): CUI 復帰でカーソル再表示 */

#include "boot.h"
#include "boot_disk.h"
#include "boot_names.h"
#include "boot_display.h"

/* 文字列表示 */
static void __attribute__((cold)) boot_diag_exec(const char *path, int rc, int gui, int streak)
{
    if (serial_gate_active()) return;
    if (path) {
        serial_puts_polled("[boot] exec "); serial_puts_polled(path);
    } else {
        serial_puts_polled("[boot] exec ret rc="); serial_diag_i32(rc);
        serial_puts_polled(" gui="); serial_diag_i32(gui);
        serial_puts_polled(" streak="); serial_diag_i32(streak);
    }
    serial_puts_polled("\r\n");
}

/* ============================================================
 * カーネルメイン — エントリポイント
 * ============================================================ */
extern u32 sys_mem_kb;


/* 起動段の補助は同じ翻訳単位の .inc に置く。 */
static int boot_legacy_started;
static void kernel_gfx_config(void);
static void kernel_boot_serial(void);

static struct boot_context boot;

void __cdecl kernel_main(u32 mem_kb, u32 boot_drive)
{
    kstack_hw_init();
    boot.drive = boot_drive;
    if (boot_drive == BOOT_DRIVE_FDD || boot_drive == BOOT_DRIVE_FDD_144) {
        boot.root_dev = "fd0";
        boot.root_fs = "fat";
    } else {
        boot.root_dev = "hd0";
        boot.root_fs = "ext2";
    }
    pc98_d2_bind();
    pc98_boot_disk_bind();
    pc98_boot_names_bind();

    /* **最初に** ブート情報域 (0x7E00、ローダが INT 1Bh AH=84h の結果を
     * 書いた) を写す。0x7E00 はフォントキャッシュの内側で、フォント・
     * ヒープ・その他の低位の再利用より前でなければ上書きされる。
     * memory_boot_detect も保存した BDA (0594h) を読むので、順序を固定する
     * ためここに置く。以後は写しだけを使う (bootinfo_get / _hdd_geom)。 */
    platform_boot_capture();

    /* ローダの 512KB プローブは 16MB 手前までしか見ない (その先は PC-98 の
     * 16MB システム空間で、書き込みプローブが VRAM を壊す)。16MB 超は BIOS
     * ワークエリア 0594h を正典に、1MB ごとの再確認を通して足す (K6-RAM)。
     * **paging_init より前** に済ませる: ページングを張る範囲も pgalloc の
     * 表の大きさも、ここで決まった量から導かれる。 */
    mem_kb = memory_boot_detect(mem_kb);
    sys_mem_kb = mem_kb;

    char tmp[BOOT_STATUS_NUM_BUFSIZE];
    int mb = mem_kb / KIB;

    tvram_clear();
    console_hw_cursor_enable();   /* GDC カーソル表示 ON (以後は出力に追従) */

    tvram_print(0, 0, "PC-9801 OS32 booting...", TATTR_CYAN);

    /* メモリ量表示 (例: " (16MB)") */
    {
        int i, digit, scale = 1000, seen = 0;
        tmp[0] = ' '; tmp[1] = '(';
        /* 16MB 上限を撤廃したので 4 桁ぶん取る (先行ゼロ抑制)。 */
        for (i = 0; i < 4; i++) {
            digit = (mb / scale) % 10;
            if (digit) seen = 1;
            tmp[2 + i] = (seen || i == 3) ? (char)('0' + digit) : ' ';
            scale /= 10;
        }
        tmp[6] = 'M'; tmp[7] = 'B'; tmp[8] = ')'; tmp[9] = '\0';
    }
    tvram_print(24, 0, tmp, TATTR_CYAN);

    /* GDT 再構築 (ブートローダーのGDTから安全な場所へ移行) */
    tvram_print(0, 1, "GDT...", TATTR_GREEN);
    arch_boot_segments();
    tvram_print(6, 1, "OK  ", TATTR_WHITE);

    /* TSS (V86 モードに必須: #GP 時の Ring0 スタックと I/O 許可ビットマップ)
     * GDT のエントリ3を使うので gdt_init の直後に呼ぶ。
     * ESP0 は V86 突入直前に v86_enter が実際の ESP へ差し替える。 */
    arch_boot_exception_stack();

    /* IDT 初期化 */
    tvram_print(12, 1, "IDT...", TATTR_GREEN);
    arch_boot_vectors();
    tvram_print(18, 1, "OK  ", TATTR_WHITE);

    /* ページング初期化 (メモリ保護有効化) */
    tvram_print(37, 2, "PAGE...", TATTR_GREEN);
    paging_init(mem_kb);
    tvram_print(44, 2, "OK", TATTR_WHITE);

    /* コンベンショナルメモリ再利用 (ブート後のローダー領域等を解放) */
    paging_reclaim_conventional();

    pc98_boot_font();

    /* Preserve the x86 CR0/x87 initialization after paging and fonts. */
    arch_boot_after_paging();

    kernel_start(mem_kb);
}

void platform_boot_reserve(void)
{
    /* D の予約・恒等写像確認の後だけ池を使う。PCI/PCM が span を取る前に
     * 自己診断で R4 の同居と回収後の空き数を確認する。 */
    if (memory_boot_dma_available()) {
        STATIC_ASSERT(E82557_DMA0_PAGES + E82557_DMA1_PAGES +
                      PC98_USB_HCS * USB_HC_DMA_MAX +
                      PCM_RING_BYTES / MEM_PAGE_SIZE +
                      GF2_STAGING_BYTES / MEM_PAGE_SIZE <= DMA_POOL_PAGES,
                      pc98_dma_pool_budget);
        dma_pool_init();
    } else {
        kprintf(KLOG_ATTR, "[dma] RAM short; pool/PCI/PCM skipped\n");
    }
}

int platform_boot_devices(void)
{
    /* CPU速度キャリブレーション (PITベース) */
    tvram_print(0, 2, "CPU...", TATTR_GREEN);
    cpu_calibrate();
    {
        u32 lpt = cpu_loops_per_tick();
        int k = (int)(lpt / 1000);
        char cpubuf[12];
        int pos = 0;
        /* 簡易数値→文字列変換 (0-999K) */
        if (k >= 100) { cpubuf[pos++] = '0' + (k / 100) % 10; }
        if (k >= 10)  { cpubuf[pos++] = '0' + (k / 10) % 10; }
        cpubuf[pos++] = '0' + k % 10;
        cpubuf[pos++] = 'K';
        cpubuf[pos] = '\0';
        tvram_print(6, 2, cpubuf, TATTR_WHITE);
    }
    pc98_boot_dma();
    pc98_boot_input();

    pc98_boot_floppy(boot.drive);

    pc98_boot_dev_fs();

    /* パレット初期化 */
    palette_init();


    pc98_boot_pci_enum();

    pc98_boot_disk();

    /* HDD の幾何: BIOS (ローダの AH=84h) と IDENTIFY を 1 行ずつ。
     * 段 1 の設計値はこの 2 つで決める (票 TASK_HDD_INSTALL 段 0)。 */
    bootinfo_report();
    /* Build (日時 + コミット ID) と、ローダが検査して起動したイメージの CRC
     * (票 TASK_SERIAL_HOSTFS A-4 — 更新の証拠は Build ではなくこの CRC)。 */
    bootinfo_report_image();

    return vfs_mount("/", boot.root_dev, boot.root_fs);
}

static void kernel_boot_hostsvc(void)
{
    char peer[32];
    if (sysconfig_get_int(SYS_NETCD_CFG, "SFS_LAN", 0) != 1 &&
        sysconfig_get_int(SYS_SYSTEM_CFG, "SFS_LAN", 0) != 1 &&
        sysconfig_get_str(SYS_NETCD_CFG, "SFS_LAN_PEER", peer, sizeof(peer)) <= 0)
        return;
    pc98_boot_nic_legacy();
    boot_legacy_started = 1;
    kprintf(KLOG_ATTR, "[hostsvc] start rc=%d\n", pc98_sfs_start());
}

static void kernel_boot_e82557(void)
{
    /* Allocate notification storage before either NIC can start link ticks. */
    int rc = host_mailbox_init();
    if (rc) kprintf(KLOG_ATTR, "[hostsvc] mailbox init rc=%d\n", rc);
    pc98_boot_resources();
    if (memory_boot_dma_available()) {
        e82557_boot();
    }
    e82557_pci_bind_fallback();
    kernel_boot_hostsvc();
}

void platform_boot_root_ready(void)
{
    machcfg_report("pc98", 0, 0);
    pc98_boot_auto_mount();

    /* POST_ROOT: the loader needs root, paging and the page ledger. CD is
     * independent of services_boot, so MINIMAL/SQLITE_ONLY can read packages. */
    char netcd_alias[64];
    int netcd_boot = sysconfig_get_str(SYS_NETCD_CFG, "NETCD",
                                      netcd_alias, sizeof(netcd_alias)) > 0;
    if (netcd_boot) {
        kernel_boot_e82557();
        int rc = netcd_register(netcd_alias);
        kprintf(KLOG_ATTR, "[netcd] register rc=%d\n", rc);
    }
    vfs_register_fs(&iso9660_ops);
    atapi_module_load();
    /* Page owners exist now; failure retains the TVRAM CUI. */
    kcg_module_load();

    if (!netcd_boot) {
        kernel_boot_e82557();
    }
}

void platform_boot_display(void)
{
    kernel_boot_serial();
    kernel_gfx_config();

    /* ⑥ gfx の識別 → 候補の窓の一括予約 (owner = DEVICE gfx) → 写像 → PEGC の
     * BB (池のアリーナ内の上端、owner = boot) → SURFACE → CPL=0 子のアリーナの
     * 上端の凍結 → ledger_selfcheck("gfx") (TASK_T1_LEDGER §3-3・§3-8)。
     * live AS 0 の起動文脈で、exec_init より前。probe は ⑦ のまま。 */
    gfx_boot_reserve();
    kaudit_boot_pages();
}

void platform_boot_peripherals(void)
{
    /* トランポリンページができてからでないと踏めない自己診断 (票 T9 §12 R1)。
     * kselftest_run() はここより前に走っている。 */
    kaudit_post_exec();
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_post_exec();
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_post_unicode();

    /* サウンドエンジン初期化 */
    tvram_print(9, 4, "SND..", TATTR_GREEN);
    kprintf(KLOG_ATTR, "[BOOT] fm_module_load...\n");
    int snd_rc = fm_module_load();
    if (!snd_rc && fm_boot_probe()->fifo_port && fm_boot_probe()->irq12)
        pcm86_module_load();
    if (memory_boot_dma_available()) {
        pcm_module_load();
    }
    snd2_refresh_fm_caps();
    tvram_print(14, 4, snd_rc ? "-- " : "OK ", TATTR_WHITE);
    kprintf(KLOG_ATTR, "[BOOT] snd module rc=%d\n", snd_rc);

    if (!boot_legacy_started) {
        pc98_boot_nic_legacy();
    }

    pc98_usb_boot();
}

static bool observe_first_display;

void display_provider_post_init(void)
{
    if (!observe_first_display) return;
    observe_first_display = false;
    kaudit_post_probe();
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_post_probe();
}

void platform_boot_finish(void)
{
    double_fault_test();

    /* autoexec: シェルスクリプト(/etc/autoexec.bat)に移行済み。
     * シェル起動後に ui.c から script_source_file() で実行される。 */

    /* ブートスプラッシュ表示 (カーネル内蔵) */
#ifdef TICK_PROBE
    tick_probe_boot();
    tick_probe_splash(1);
#endif
    boot_splash();
#ifdef TICK_PROBE
    tick_probe_splash(0);
#endif

    if (kdebug.ops.crt_diag_bootlog) kdebug.ops.crt_diag_bootlog();
    display_provider_load_modules();
    observe_first_display = true;
    pc98_usb_flush_boot_log();
}

#include "boot_serial.inc"
#include "kernel_gfx_config.inc"

/* 次の CUI 起動で表示する診断。 */
static const char *gshell_warning;
static const char *gshell_warning_help;

#include "kernel_gui_shlib.inc"
#include "kernel_shell_fdd.inc"

static int pc98_gui_default(void)
{
    return sysconfig_get_int(SYS_SYSTEM_CFG, "GUI", 0) == 1;
}

static int pc98_shell_prepare(int is_gui)
{
    if (is_gui && !kcg_module_ready()) return 1;
    if (is_gui && !kernel_gui_shlib_ready()) return 2;
    return 0;
}

static void clear_shell_warning(const char *previous_warning)
{
    if (!previous_warning) return;
    for (int y = 0; y < TVRAM_ROWS; y++) {
        int x = 0;
        while (previous_warning[x]) {
            u16 code = 0;
            u8 attr = 0;
            tvram_readchar_at(x, y, &code, &attr);
            if (code != (u8)previous_warning[x] || attr != TATTR_RED) break;
            x++;
        }
        if (!previous_warning[x]) {
            while (x > 0) tvram_putchar_at(--x, y, ' ', TATTR_GRAY);
            break;
        }
    }
}

static void pc98_shell_loading(const char *cur_shell, int is_gui)
{
    /* dual のテキスト面はセッションを越えて残り、出力でスクロールもする。 */
    static const char *previous_warning, *previous_help;
    clear_shell_warning(previous_warning);
    clear_shell_warning(previous_help);
    previous_warning = is_gui ? NULL : gshell_warning;
    previous_help = is_gui ? NULL : gshell_warning_help;

    /* GUI は全画面 GFX を握るのでテキストカーソルを消す。CUI は出す。 */
    if (is_gui) {
        /* Graphics boundary, master PD; all windows were mapped by ⑥. */
        gfx_prepare_backend();
        /* ⑨ 選択中 backend の CLIENT を boot → gshell へ (2 回目以降は
         * 無操作) → ledger_selfcheck("gui")。TASK_T1_LEDGER §3-3 ⑨。 */
        gfx_client_to_gshell();
        if (con_dual_cfg())
            shell_print("Loading gshell...\n", TATTR_GRAY);
        console_text_gdc_stop();
        if (!con_dual_cfg())
            tvram_print(0, 0, "Loading gshell...", TATTR_GRAY);
    } else {
        /* prepare が TVRAM を消さなくなった (PEGC、2026-09-24) ので、
         * 0 行目には起動ログが残っている。文言の後ろを空白で消す。 */
        static const char loading[] = "Loading shell...";
        int col;
        console_text_gdc_start();
        if (con_dual_cfg()) {
            if (gshell_warning) {
                tvram_print(0, 0, gshell_warning, TATTR_RED);
                int row = 1;
                if (gshell_warning_help)
                    tvram_print(0, row++, gshell_warning_help, TATTR_RED);
                tvram_print(0, row++, loading, TATTR_GRAY);
                console_set_cursor(0, row);
            } else {
                shell_print("Loading shell...\n", TATTR_GRAY);
            }
        } else {
            if (gshell_warning) {
                tvram_print(0, 1, gshell_warning, TATTR_RED);
                if (gshell_warning_help) tvram_print(0, 2, gshell_warning_help, TATTR_RED);
                console_set_cursor(0, gshell_warning_help ? 3 : 2);
            }
            tvram_print(0, 0, loading, TATTR_GRAY);
            for (col = (int)sizeof(loading) - 1; col < TVRAM_COLS; col++)
                tvram_putchar_at(col, 0, ' ', TATTR_GRAY);
        }
    }

    gshell_warning = NULL;
    gshell_warning_help = NULL;
    if (!is_gui) geforce_heat_notice();
    boot_diag_exec(cur_shell, 0, 0, 0);
}

static void pc98_shell_result(const char *path, int rc, int gui, int streak)
{
    (void)path;
    if (gui && devres_current() && devres_current() == display_provider_key(g_backend))
        (void)shutdown_display(gfx_is_started());
    boot_diag_exec(0, rc, gui, streak);
}

static void pc98_shell_failure(int gui, int rc, int streak)
{
    (void)streak;
    if (!gui) {
        kernel_shell_fdd_fallback(exec_layout_rejected());
    } else {
        struct gui_fallback notice;
        if (rc != EXEC_ERR_FAULT) {
            console_text_gdc_start();
            tvram_clear();
        }
        gui_fallback_exec(rc, exec_layout_rejected(), &notice);
        gshell_warning = notice.warning;
    }
}

static void pc98_shell_delay_clear(void)
{
    /* シェルが終了 (切替 or exit) またはクラッシュ復帰。
     * FDD負荷軽減用ウェイト (約100ms) の後、画面クリアして再起動。
     * tick_count は 100Hz で回る u32 で 497 日で一周する。差分を
     * 符号付きで見れば一周しても正しい (待ち << 2^31 tick である限り)。 */
    {
        u32 start = tick_count;
        while ((i32)(tick_count - start) < (i32)SHELL_RELOAD_DELAY) {
            _halt();
        }
    }
    console_session_clear();
}

const struct shell_loop_ops platform_shell_ops = {
    .gui_default = pc98_gui_default,
    .run = exec_run_shell,
    .prepare = pc98_shell_prepare,
    .loading = pc98_shell_loading,
    .result = pc98_shell_result,
    .failure = pc98_shell_failure,
    .delay_clear = pc98_shell_delay_clear,
};

/* The resident Rust OPNA panic handler cannot return to its caller. */
__attribute__((noreturn)) void synth_panic(void)
{
    kprintf(KLOG_ATTR, "[OPNA] kernel synthesizer panic\n");
    for (;;) _stop();
}
