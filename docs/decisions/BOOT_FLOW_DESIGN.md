# カーネルの起動の流れを両機種で 1 本にする (票 TASK_PPC_ALIGN_X86 §7 の 18)
> 状態: **確定**。全 5 段の実装済み。関数の一覧は [BOOT_FLOW_STUBS](BOOT_FLOW_STUBS.md)。
> ユーザーの決定: 起動の流れを両機種で 1 本にする件に「なるべく機種依存のない形で。」。検査は「検査も前との比較をせず、増やさない」(U156)。目的は動作でなくソースを 1 本にし、手を入れる所を減らす事 (U155)。画面の段の行と止まる時の文は両機種で同じ (U158)。

基準は c4244714c (PowerMac の像を powermac と link-sh の 2 本にした後)。前提: 像は PC-98 (FD・HDD)、PowerMac の powermac (CD・HDD 用の再リンク・救助 CD) と link-sh だけ。PowerMac の `OS32_FEATURE_IDE`・`OS32_FEATURE_LOOP`・`OS32_FEATURE_EXEC`・`KBOOT_SH`・`KBOOT_LINK` はどの像でも 1 なので、この仕事で触る行の `#if` は消す。像で変わる旗は `PM_LOAD_KDEBUG`・`OS32_HOOK_KAPI_DB`・`OS32_HOOK_IME`・`PM_RH_BAND` (全ファイルに渡る) と、`PPC_FD_PROFILE`・`KBOOT_SHELL_LAYOUT_DIAG`・`PM_PRODUCT_BOOT` (ppc_kernel.o に渡る。ほかのファイルへ移した `#if` は黙って 0 になる)。

形: 起動の順は `sys/kern/init/kernel_start.c` だけが持つ。機種は (a) 入口 (b) 物理の理由がある口だけを書く。口は両機種とも必ず書く関数で、共通が直に呼ぶ。弱い既定・機種ごとの表・登録・空の実装は置かない。機能を外した像で無くなる `kdebug_load` と `services_boot` だけは、機能の旗でヘッダの空の inline にする。形は「段を足す・順を変える・直す時に何か所触るか」で選んだ (§3-4)。

略号。PC-98 は `sys/platform/pc98/` の K = kernel.c、C = kernel_boot_cpu.inc、M = kernel_boot_memory.inc、B = boot.c、S = clock_source.c。PowerMac は `sys/platform/powermac/` の E = kernel_boot.c、P = ppc_kernel.c、Q = pci_boot_memory.inc、R = root_boot.c、X = exec_boot.c、T = console_text.c、L = clock.c、O = shell_loop_ops.c。

## 1. 今の起動の順 (同じ役目を横に)
PC-98 は K の `platform_boot_machine` → `platform_boot_services` → `platform_boot_run`。PowerMac は E の `ppc_kernel_real_start` の後、P の同じ 3 局面。共通は `kernel_start` (3 局面と `_enable`)。下の「machine」「services」「run」はこの 3 局面。

| # | 役目 | PC-98 | PowerMac | 段 4 の後の置き場 |
|---|---|---|---|---|
| 1 | 引継ぎの写し | machine の頭: `kstack_hw_init`・`pc98_boot_bind`・`platform_boot_capture` | E の `ppc_kernel_start` (OF の木) → `ppc_kernel_real_start` (boot_info・PVR と CPU) | 入口 |
| 2 | メモリの量 | `memory_boot_detect` → `sys_mem_kb` (生の上端) | E の `memory_boot_detect` (戻り値は捨てる)、machine で `sys_mem_kb` = 使う上端 (台帳の後) | 入口 / PowerMac は reserve の口の 1 行目 |
| 3 | 画面を消す・表題 | C の `kernel_boot_cpu` の頭 | 無い (文字の画面は 26) | 入口 (PC-98) |
| 4 | CPU の表・例外 | `kernel_boot_cpu`: `arch_boot_segments`・`arch_boot_exception_stack`・`arch_boot_vectors` | `ppc_kernel_real_start`: ベクタの写し・セグメント・HPT・SDR1・例外 | 入口 |
| 5 | ページング | M の `kernel_boot_memory`: `paging_init`・`paging_reclaim_conventional`・`kcg_init`・`arch_boot_after_paging` | `ppc_kernel_real_start`: `paging_init`・`arch_boot_after_paging` | 入口 |
| 6 | ログの出口 | TVRAM は初めから | machine の頭 (観測の帯・ESCC・stream・LAN のログ・救助 CD の報告) | 入口 (PowerMac は `pm_boot_entry`) |
| 7 | ファームウェアの DMA を止める | 無い (USB は 24 の資源の取り込みの時) | Q の `pci_boot_memory` の頭: GMAC・最初の root bridge | 入口 (`pm_boot_entry`) |
| 8 | 設定の種 | `kernel_boot_memory` の `machcfg_begin` | `ppc_kernel_real_start` の `machcfg_begin` | 共通 1 |
| 9 | 台帳 | `kernel_boot_memory` の `memory_boot_init` | `pci_boot_memory` の `memory_boot_init` | 共通 1 |
| 10 | 決まった番地の頁 | `kernel_boot_memory` の `dma_pool_init` | `pci_boot_memory` の後半 (HPT の照合・GEM の池・USB の恒等)、machine (hwb の窓・配置の報告) | reserve の口 |
| 11 | SHM・KAPI の頁 | `kernel_boot_memory` の末尾 | machine | 共通 1 |
| 12 | ヒープ | machine、固定 192 KiB | machine、台帳から 1 MiB、取れなければ固定 | 共通 1 (`boot_heap_init`) |
| 13 | 起動時の実証 | 無い | machine (ヒープ・SHM・トラップ) | PowerMac の irq_controller の口の頭 |
| 14 | 割り込み制御器 | C の `kernel_boot_clock` → `platform_boot_irq_controller` (`pic_init`・カスケード)・`irq_topology_check` | `pm_mpic_init`・`irq_topology_check`・IPI の受け口 (**時計の後**) | irq_controller の口、topology は共通 2 |
| 15 | 時計 | `kernel_boot_clock` → S の `platform_clock_init` (検出・PIT・tick の線・`rtc_init`) | `pm_clock_bind`・`platform_clock_init`・`ppc_dec_start`・標本・`pm_via_prepare` | clock_init の口 |
| 16 | 割り込み許可 | machine と `kernel_start` (2 度) | `kernel_start` | 共通 2 (1 回) |
| 17 | パス・壁時計 | B の `pc98_boot_clock` (`path_init`・検証・`wall_time_start`) | R の `pm_root_boot` (root の後)、services の `wall_time_start` (PCI の列挙の後) | 共通 3 |
| 18 | 待ちの基準 | C の `kernel_boot_calibrate` (`cpu_calibrate`) | services の頭 (自己 IPI・tick・時計の速さの実証) | devices の口の頭 |
| 19 | 装置と FS の登録 | machine: B の 6 点 (8237・鍵盤とマウス・FDC・装置と FS・PCI・IDE)、`palette_init`、bootinfo の報告 | services: `pm_pci_enumerate`・`boot_token_get`・idle の登録・FB の行・`pm_ide_boot`、`pm_root_boot` の装置の名前 | devices の口 |
| 20 | root の mount | machine の `vfs_mount` (失敗は桁 (23,3) に `root panic`) | HDD は services → `pm_root_boot`。媒体は `start_media_root` → `pm_root_boot` → `boot_root_start_registered`。像が無ければ黙って LAN の待ち | devices の口 (戻り値) |
| 21 | 設定を読む | machine の `machcfg_load_root` | services (HDD) / `start_media_root` (媒体) | 共通 3 |
| 22 | kdebug・自己試験 | M の `kernel_boot_root_ready`: `legacy_init`・`kdebug_load`・自己試験 | `pm_root_boot` の `kdebug_load` (mount の直後)、run の自己試験 (**シェルの直前**) | 共通 4 |
| 23 | 設定を当てる | `kernel_boot_root_ready` の `machcfg_report` | `apply_machine_config` | root_ready の口の 1 行目 |
| 24 | root の後の装置 | B の `pc98_boot_auto_mount` (/host・RTC の表示)、`kernel_boot_root_ready` (netcd・ISO・ATAPI・字形の部品・82557 と LGY-98) | services: LAN の設定と開始・**固定 2 秒**・見回りの引き渡し・/host と netcd・IDE・CD・loop | root_ready の口 |
| 25 | 子の mount・Unicode | `kernel_boot_root_ready` の末尾 | services の `kernel_mount_children`、T の `pm_console_text_start` の頭 | 共通 4 |
| 26 | 文字の画面・面の予約 | machine (fd・pipe・直列・GFX の設定・`gfx_boot_reserve`・kaudit) | services (段の数字・`pm_console_text_start`・絵を始める・ポインタの範囲) | fd・pipe は共通 5、残りは display の口 |
| 27 | exec | machine の `exec_init`、監査と自己試験の続き | X の `pm_exec_boot` (**サービスの後**。fsck の時だけ前) | 共通 5、PC-98 の続きは peripherals の頭 |
| 28 | 周辺 | machine の末尾 (空の IME の表示・音・LGY-98・USB・soft OPNA) | services の末尾 (USB・PCI の行・音・soft OPNA・USB の見回り・入力) | peripherals の口、soft OPNA は共通 6 |
| 29 | fsck・/usr・サービス | services の頭 | run の頭 | 共通 7 |
| 30 | 絵・表示の部品 | services (二重例外の試験・絵・表示の部品 3 本) | run の `boot_splash_end` | finish の口 |
| 31 | 共有ライブラリ | services の `shlib_init` | `pm_exec_boot` の `shlib_init` (`exec_init` と一緒) | 共通 7 |
| 32 | 壁時計の取り直し・idle・boot.log | services の末尾 (idle の後に USB の行を吐く) | run の `idle_work_run`・`bootlog_save` | 共通 7 (USB の行は §11) |
| 33 | シェル | run → `kernel_shell_loop` (ops 7 本) → `shell_loop_run` | run → `pm_shell_loop_ops` (ops 7 本) → 同じ | 共通 8 |
| 34 | 止まる時 | machine の root の所、`kernel_boot_memory` の 2 か所、`kernel_shell_fdd_fallback` | P の `kboot_stop` (呼ぶ所は P と Q)、O の `failure` | `boot_stop` |

守る前後の決まりは §3-5 の 1 か所に置く。

## 2. 共通の起動の順 (`sys/kern/init/kernel_start.c` の全部、8 段)
```c
void kernel_start(u32 mem_kb)
{
    machcfg_begin(platform_machcfg_seed());
    /* 1 メモリ (割り込み禁止) */
    boot_stage("memory");
    if (!memory_boot_init(mem_kb)) boot_stop("memory setup failed");
    platform_boot_reserve();
    shm_init();
    exec_kapi_init();
    if (ring3_trampoline_init() || paging_boot_user_shared(exec_tramp_page_addr(), 2))
        boot_stop("shared user page failed");
    boot_heap_init();
    /* 2 割り込みと時計 */
    boot_stage("clock");
    platform_boot_irq_controller();
    irq_topology_check();
    if (platform_clock_init(TICK_IRQ_HZ)) boot_stop("clock failed");
    _enable();                           /* 割り込みを許可するのはここだけ */
    interrupts_enabled = 1;
    /* 3 装置と root → `/` が読める */
    boot_stage("devices");
    path_init();
    path_set_device_validator(dev_name_present);
    wall_time_start();
    int rc = platform_boot_devices();
    if (rc) {
        BOOT_SAY(KLOG_ATTR, "root: rc=%d\n", rc);
        boot_stop("root mount failed");
    }
    machcfg_load_root();
    /* 4 root の後 */
    boot_stage("root");
    legacy_init();
    kdebug_load();
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_run();
    else kselftest_skipped();
    platform_boot_root_ready();
    kernel_mount_children(vfs_devname("/"));
    unicode_file_load();
    /* 5 画面と exec */
    boot_stage("display");
    fd_redirect_init();
    pipe_buffer_init();
    platform_boot_display();
    exec_init();
    /* 6 周辺 */
    boot_stage("peripherals");
    platform_boot_peripherals();
    soft_opna_register();
    /* 7 サービス */
    boot_stage("services");
    boot_root_check();
    boot_usr_mount();
    services_boot();
    platform_boot_finish();
    shlib_init();
    wall_time_rebase_rtc();
    idle_work_run();
    bootlog_save();
    /* 8 シェル (戻らない) */
    shell_loop_run(&platform_shell_ops);
    for (;;) _halt();
}
```
- 自己試験の位置は両機種とも `kdebug_load` の直後で、文字の画面より前。`kdebug.state` は kdebug の無い像でも `KDEBUG_OFF` (0) のまま読める (`struct kdebug kdebug` は sys/kern/module/kdebug_call.c)。PowerMac の今の判定 (`kdebug.ops.selftest_run` が 0 でない) は消す。
- PC-98 の `selftest_post_exec`・`selftest_post_unicode`・`selftest_post_probe`・`crt_diag_bootlog` と kaudit は PC-98 の口の中に残す (PowerMac の kdebug の表は `selftest_run` と `dbg_call` だけ。票 §7 の 6)。
- `boot_stop(why)`: `FATAL: <why>` を出して止まる (§5)。外から呼べる関数にする (シェルと機種の口も呼ぶ)。割り込みを許可したかは `kernel_start.c` の中の旗 1 つで持つ (`_enable()` の次の行で 1)。
- `boot_heap_init` の中身 (この形で固定):

```c
u32 heap_pfn;
if (PLATFORM_KHEAP_ARENA_BYTES &&
    pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, PLATFORM_KHEAP_ARENA_BYTES / PAGE_SIZE,
        MEM_POOL_BASE / PAGE_SIZE, pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &heap_pfn))
    kmalloc_init(P2V(heap_pfn * PAGE_SIZE), PLATFORM_KHEAP_ARENA_BYTES);
else
    kmalloc_init((void *)KHEAP_BASE, KHEAP_SIZE);
```

  持ち主は LEDGER_OWNER_BOOT、返さない。呼ぶのは 1 回。`PLATFORM_KHEAP_ARENA_BYTES` は PowerMac が `PM_CONSOLE_HEAP_BYTES` (1 MiB)、PC-98 が 0。
- `platform_clock_init` の引数は `TICK_IRQ_HZ` (memmap.h の `PIT_IRQ_HZ` を改名。build/select.mk の `-DPIT_IRQ_HZ=1000` と pc98/kdebug/kselftest/pit_setup.inc も同じ段で)。PowerMac は `pm_tick_hz()` を消し、`platform_clock_init` は `PM_DEC_HZ` と比べる。
- `services_boot` は先頭を `if (services_stage != SERVICES_ROOT_READY) return; services_stage = SERVICES_UNICODE;` にする (ROOT_READY は列挙の先頭 = 初めの値)。`kernel_boot_root_ready` と P の `services_stage` への代入は消す。
- 段の行は `boot_stage(name)` が `boot_stop` と同じ `BOOT_SAY` で画面とログの両方に `[boot] <name>` を出す。注釈 1〜7 の頭で呼ぶ。名前は順に `memory`・`clock`・`devices`・`root`・`display`・`peripherals`・`services`。8 (シェル) の行は出さない (シェルの口が `Loading ...` を出す)。
- 消す呼び出し: K の空の `ime_init` の表示、P の `boot_token_init()` (`boot_token_get` が初回に作る)、`kernel_boot_clock` と P の `irq_topology_check`、K と P の `soft_opna_register`、E の `machcfg_begin`、K の `_enable`。

## 3. 機種の口
### 3-1. 入口の契約 (機種が `kernel_start(mem_kb)` を呼ぶ前に満たす)
C が走る。例外の入口が生きている。カーネルの写像でページングが有効。割り込み禁止。kprintf と console_printf の出口が開いている (PowerMac は起動時の画面へ描く `pm_rh_text_open` まで)。ファームウェアが残した DMA は止めてある (PC-98 の USB は root_ready の口の中で止める)。引継ぎは機種が写し終えている。
| 機種 | 入口の中の順 |
|---|---|
| PC-98 `kernel_main` | kstack_hw_init → pc98_boot_bind (段 4 で中身をここに直に書く) → platform_boot_capture → memory_boot_detect (戻り値を `sys_mem_kb` と `mem_kb` に) → 画面を消して表題 → arch_boot_segments・exception_stack・vectors → paging_init → paging_reclaim_conventional → kcg_init → arch_boot_after_paging → kernel_start(mem_kb) |
| PowerMac `ppc_kernel_real_start` | 今のまま (`machcfg_begin` を除く) の後ろで `pm_boot_entry()` を呼んで `kernel_start(PM_BOOT_MEM_KB)`。実モードの部分は 1 行も動かさない |

- `pm_boot_entry()` は P に置く。中身は P の `platform_boot_machine` の頭の順のまま: 観測の帯と段の数字 → `if (!info) arch_cpu_stop()` → **`pm_clock_bind(info)`** (待ちの基準 `bound_hz` をここで決める) → ESCC → stream → `pm_rh_text_open(dev->fb_va)` → `lan_log_rc = pm_lan_log_register()` → 救助 CD の報告 (`#if PPC_FD_PROFILE`) → `lan_boot = info->gmac` → `pm_lan_phy_observer` → `pci_boot_quiesce(info, dev)` (GMAC を止め、最初の root bridge を立てる)。E に置かない理由: `PPC_FD_PROFILE` は ppc_kernel.o だけに渡る旗で、E では黙って 0 になる。検査 ppc_fb_band の変異 `bind` と b04 の `log` の目印も P の文に掛かる。
- `sys_mem_kb` は機種が入れる。PC-98 は入口で detect の戻り値 (今のまま)。PowerMac は今の式 (`memory_boot_high_end()` があればその上端、無ければ `PM_BOOT_MEM_KB`) を変えず、`platform_boot_reserve()` の 1 行目に置く。E の `memory_boot_detect` の戻り値は使わない。定数は `PM_BOOT_MEM_KB` 1 つ (platform_memory_desc.h。E の `PPC_BOOT_MEM_KB` と P の `KBOOT_MEM_KB` を消す)。
- PC-98 の入口は `handoff_*` の 2 変数をやめ、`boot_context` をファイルの static にして、上の表の順を直に書く。`kernel_boot_cpu` は K へ移す。

入口を 1 本にしない理由: 表を作る順とページングを始める時点は CPU とファームウェアで決まる。PowerMac の実モードの順は G4 の実機でしか確かめられず、共通から呼ぶ形にすると実機でしか分からない順の変更になる。段を足す時に触る所ではない。

### 3-2. 口の一覧 (共通が呼ぶ物)
口の宣言 (`sys/include/platform_boot.h`。この 6 行と、今ある `platform_boot_irq_controller` だけにする。呼び手も定義も無い `platform_boot_clock_detect`・`platform_boot_irq_start` は段 2 で消し、`platform_boot_capture` の宣言は段 3 で pc98/boot.h へ移す):

```c
void platform_boot_reserve(void);      /* 禁止。memory_boot_init の直後。足りなければ中で止まる */
int  platform_boot_devices(void);      /* 有効。0 = `/` が載った。ほかは mount の失敗の番号 (共通が止める) */
void platform_boot_root_ready(void);   /* `/` と設定が読める。子の mount の前 */
void platform_boot_display(void);      /* Unicode の表は読み込み済み。exec_init の前 */
void platform_boot_peripherals(void);  /* exec が使える。サービスの前 */
void platform_boot_finish(void);       /* サービスの後。共有ライブラリの前 */
```

ほかに共通が呼ぶ今ある口: `platform_machcfg_seed()`、`platform_boot_irq_controller()`、`platform_clock_init(hz)`、`cpu_delay_us(us)` (いつでも、禁止でも使える。上限 100 ms)、`cpu_loops_per_tick()` (ループの校正が無い機種は 0。呼ぶのは表示の同期)、`platform_shell_ops`。どれも両機種が本体を書く。

起動の口が呼ばれるのは起動の 1 回だけ、前景、戻る。確保した物は返さない (起動の間の持ち主は LEDGER_OWNER_BOOT か、その装置)。口は機種のファイルに普通の関数として書く (弱い記号・表・登録なし)。PowerMac の口は、`platform_clock_init` (L) のほかは全部 P に置く (`PM_PRODUCT_BOOT`・`PPC_FD_PROFILE` が効くのは ppc_kernel.o。HDD 用に組み直すのは build/ppc-install-boot.mk の `HD_SPECIAL` の 4 本)。PC-98 の口は、`platform_boot_irq_controller` (boot_irq.c) と `platform_clock_init` (S) のほかは K に置く。任意の装置の失敗では止まらず、落として続ける。

各口の中身 (呼ぶ順):

| 口 | PC-98 | PowerMac |
|---|---|---|
| reserve | `kernel_boot_memory` の `dma_pool_init` か `[dma] RAM short` の行 | `sys_mem_kb` の式 → `pci_boot_reserve(info)` (`pci_boot_memory` の台帳より後ろ。止まる名前 4 つは今のまま) → hwb の窓・`PM_LOAD_KDEBUG` の資源・配置の報告 |
| irq_controller | 今のまま (`pic_init`・カスケード) | ヒープ・SHM・トラップの実証 (`shared_user` は共通が止めた後なので常に真。変数を消す) → `pm_mpic_init` (失敗は `mpic_init` で止まる) → `pm_mpic_set_ipi_handler`。mpic.c にある今の定義は消し、`pm_mpic_init` の中の呼び出しは `ppc_trap_set_handler(0x500, pm_mpic_external);` に替え、mpic.h の宣言は消す |
| clock_init(hz) | S の今のまま。戻り値だけ `return clock_config_rc;` に替える (0 = tick の線が動く。`platform_clock_info` の `ready` と同じ条件。今返している `pit_init` の番号は、頼んだ周期が組めず既定の周期で動いた時も 0 でない) | L の今の本体の末尾に `if (ppc_dec_start(bound_hz, tick_hz)) return OS32_ERR_INVAL;`・`ppc_dec_sample_enable(true);`・`pm_via_prepare();`・(`PM_RH_BAND == 2` なら `pm_rh_stage(11)`) を足す。`pm_clock_bind` は入口で済み |
| devices | 校正 (`cpu_calibrate`) → B の 6 点 (8237・鍵盤とマウス・FDC・装置と FS・PCI・IDE、今の順。`palette_init` は装置と FS の後) → `bootinfo_report`・`bootinfo_report_image` → `return vfs_mount("/", boot.root_dev, boot.root_fs);` | 自己 IPI・tick・時計の実証 (`no tick`・`clock_read`・`clock_rate` で止まる) → 段の数字 12 → `pm_pci_enumerate()` → `boot_token_get(lan_boot.boot_id)` → `work_rc = idle_work_register(pm_link_service_once)` と行 → FB の行 → HDD: `pm_ide_boot()`・`rc = pm_root_boot(0)`、失敗は `HDD root hd%d mount/path rc=%d` の行を出して `return rc`、成功は対の像の返却 → `return 0`。媒体: `return start_media_root(info)`。`PM_PRODUCT_BOOT` で HDD の root が無ければ `HDD boot path` で止まる |
| root_ready | `machcfg_report` → B の /host → netcd・ISO・ATAPI・字形の部品・82557 (netcd の時は 82557 を先、netcd でなければ最後) | `apply_machine_config()` → LAN の設定・`pm_lan_start` か `LAN OFF` の行 → 固定の 2 秒 (今のまま。下) → `if (lan_started) pm_link_enable_lan();` → `pm_hostfs_boot` → `if (pm_root_unit == -1) pm_ide_boot();` → `pm_cd_boot();` → `pm_loop_boot();` |
| display | `kernel_boot_serial`・`kernel_gfx_config` → `gfx_boot_reserve` → `kaudit_boot_pages` | 段の数字 13 → `if (!pm_console_text_start()) boot_splash_begin();` → ポインタの既定の範囲。`pm_console_text_start` の中の `unicode_file_load()` は消す (共通が先に呼ぶ) |
| peripherals | `kaudit_post_exec` → 自己試験の続き 2 本 → 音 → LGY-98 → `pc98_usb_boot` | `pm_exec_boot()` (`ppc_trap_set_resident_fault` の 1 行だけにする) → `pm_usb_boot(info->tb_hz)` → PCI の空の口の行 → `pm_snd_boot()` → `if (!work_rc) pm_link_enable_usb();` → `pm_input_boot();` → `if (boot_root_pending()) boot_splash_end();` |
| finish | `double_fault_test` → 絵 (`TICK_PROBE` の印を含む) → `crt_diag_bootlog` → 表示の部品 → `observe_first_display = true` → `pc98_usb_flush_boot_log()` | `boot_splash_end();` |

- **固定の 2 秒は段 2〜5 では動かさない。** root_ready の口の中の今の位置に置き、扱いは G4 の実機で起動した後に決める (票 §7 の 4)。
- PowerMac で口をまたぐ値は P の static にする: `lan_log_rc` (今もある)・`work_rc`・`lan_started`。`root_ready` は消す。
- `start_media_root` は、像が無ければ (`!info->root_frame_bytes`) 負の番号を返し、`pm_root_image` か `pm_root_boot` が失敗したらその番号を返す。成功の時だけ `pm_root_release(&img, 1, ...)` (失敗は `root page release` で止まる) と KBOOT ROOT の 2 行を出して 0 を返す。1 行目の書式は `KBOOT ROOT rc=0 registered=1 bytes=%u staging_pages=%u` (検査が読む頭をそのまま残す)。`machcfg_finish(0)`・`machcfg_load_root()`・`apply_machine_config()` の呼び出しは消す。
- `pm_root_boot(image)` は引数を 1 つにし (`registered` を消す。失敗は止まるので、頁を返す時の答えはいつも「登録済み」)、`path_init`・検証の登録・`kdebug_load` を消す。`path_set_drive`・その失敗の行・`fatx_resident_init`・装置の名前の表は残す。
- PC-98 の 11 点の表 (boot_platform.c/h と B の `pc98_boot_ops`) は段 4 で消し、B の関数を引数なしにして口から直に呼ぶ (`pc98_boot_floppy` だけ `u32 drive`)。`struct boot_context` は pc98/boot.h へ移す。
- 監査 (kaudit) と自己試験の続きは、票 §7 の 6 で PowerMac にも入れる時に共通へ移す。

シェルの ops (段 5。型・本体・呼び手を同じ段で替える):

```c
struct gui_fallback;
struct shell_loop_ops {
    int  (*prepare)(int gui, struct gui_fallback *notice);  /* 0 = 用意できた、1 = 字形が無い、2 = GUI を出せない (notice に理由) */
    void (*loading)(const char *path, int gui, const struct gui_fallback *notice);
    void (*result)(const char *path, int rc, int gui, int streak);
};
extern const struct shell_loop_ops platform_shell_ops;   /* 名前は段 4 で替える (今は K の kernel_shell_loop の中の static と pm_shell_loop_ops) */
```

3 本とも必須 (字形の出所、文を置く桁、ログの出口が物理で違う)。共通 (`shell_loop.c`) へ移す物と、その形:
- 初めのシェル: `sysconfig_get_int(SYS_SYSTEM_CFG, "GUI", 0) == 1` なら gshell。PowerMac の `OS32_C_GUI` (O の `gui_default`、build/targets/ppc-powermac.mk の旗の行と `c-gui.flags` の印) は消す。`PPC_C_GUI=1` の像には、`"GUI": 1` を入れた assets/ppc-gui-system.cfg を足し、旗の行があった `ifeq ($(PPC_C_GUI),1)` の中で `PPC_SYSTEM_CFG` に渡す (`PPC_SYSTEM_CFG` の既定は空で、空なら `/etc/system.cfg` を像に足さない)。`PPC_C_GUI` 自体は像の中身を選ぶのにも使うので残す。
- 案内の持ち回り: `struct gui_fallback notice` を `shell_loop_run` の中に 1 つ持つ。`loading` を呼んだ後で空にする。K の `gshell_warning`・`gshell_warning_help` と O の `pending` は消す (PC-98 の「前に出した案内を消す」ための 2 変数は K の `loading` の中に残す)。
- 読み込み: `exec_run_shell(...)` を直に呼ぶ (ops の `run` は両機種とも同じ関数)。
- 戻った後: `rshell_active = 0;` (O の `result` から。変数は console.c で共通) と、表示の解放 (K の `pc98_shell_result` と O の `result` が同じ 2 行) を共通に置き、その後で `result` を呼ぶ。
- GUI が載らない時 (rc < 0 で例外でない): `console_text_gdc_start(); tvram_clear();` (K の `pc98_shell_failure` から。PowerMac でも画面を消してから案内を出す) → `gui_fallback_exec(rc, exec_layout_rejected(), &notice)` → CUI へ。3 回続けて例外の時は `gui_fallback_exec` だけ。
- CUI が載らない時 (rc < 0 で例外でない): 2 度目の読み込みはしない (`SYS_SHELL_BIN_FDD` は同じパスなので消す)。`boot_stop` で止まる。文は §5。
- 載せ替えの間の待ち: `u32 start = tick_count; while ((i32)(tick_count - start) < SHELL_RELOAD_DELAY) idle_wait_step();` の後 `console_session_clear()`。`SHELL_RELOAD_DELAY` (10 tick = 100 ms) は K から config.h へ移す。PowerMac は 1 回の idle から 100 ms になる。

機種に残る 3 本の中身:

| op | PC-98 (K) | PowerMac (O) |
|---|---|---|
| prepare | GUI でなければ 0。`kcg_module_ready()` が偽なら 1。`gui_fallback_shlib(notice)` が真なら `kernel_gui_shlib_ready` にある直列の行と画面の消去をして 2 | 今のまま (`pending` を `*notice` に) |
| loading | `pc98_shell_loading` のまま (`gshell_warning` を `notice->warning`、`gshell_warning_help` を `notice->help` に)。末尾の `boot_diag_exec(path, 0, 0, 0)` も残す | 今のまま (`kprintf(0x07, "Loading %s\n", path)` は検査が待つ行。消さない) |
| result | `boot_diag_exec(0, rc, gui, streak)` だけ | `kprintf(0x07, "%s returned %d\n", path, rc)` だけ |

### 3-3. 次の機種を足す時に、起動のために書く物
| 書く物 | 物理の理由 |
|---|---|
| 入口 (§3-1 の契約まで) | ファームウェアと CPU |
| `platform_boot_irq_controller` | 割り込み制御器 |
| `platform_clock_init`・`cpu_delay_us`・`cpu_loops_per_tick` | tick の源と時間の基準 |
| `platform_boot_devices` | 起動の媒体と、それを読む装置 |
| `platform_shell_ops` の `prepare`・`loading`・`result` | 文字の画面とログの出し方 |
| reserve・root_ready・display・peripherals・finish・`platform_machcfg_seed`: 必須。することが無ければ空の本体を書く | 決まった番地の DMA、root の後に読む装置、字形と面、入力と音、起動の絵、CPU ごとの既定 |

一覧に入れない物 (物理の理由が言えない): 3 局面、`platform_boot_clock_detect`・`platform_boot_irq_start` (時計の口の中)、`platform_boot_capture` (PC-98 の入口の中だけ。PowerMac の boot_capture.c は呼び手が無い)、`cpu_calibrate` の口 (PC-98 の装置の口の先頭だけ)、PC-98 の 11 点の表、ops の残り 4 本、PowerMac の起動時の実証 (口を持たせず、割り込みの口の頭で呼ぶ。票 §7 の 6 で診断の部品へ移せば消える)。

### 3-4. 手を入れる所の数 (形を選んだ基準)
| する事 | 今 | この設計 |
|---|---|---|
| 共通の初期化を足す・外す・順を変える | 2〜4 (K か M、P か X) | 1 (kernel_start.c) |
| 口を 1 つ足す | 2〜3 | 宣言 1 + 機種の本体 |
| 止まる時の文を直す・足す | 5 | 1 (`boot_stop` の呼び手) |
| シェルが載らない時の次の手を直す | 3 (shell_loop.c・K・O) | 1 |
| 機能を外した像 | P の `#if` と absent の差し替え | ヘッダの inline 2 本 |
| root 無しの道 | P に 4 か所 | 0 |
| 機種の装置の初期化を 1 つ足す | 1 (その機種) | 1 (その機種の口) |
| 共通が呼ぶ口の数 | 22 と PC-98 の表 11 点 | 14 (関数 11 と ops 3)、表 0 |

限界: (1) 口は 6 本新設する。口を減らすと共通の段 (子の mount・`exec_init`・サービス) をまたぐので 1 本にできない。(2) 機種の側に残る行の多くは装置の立ち上げで、物理の差。(3) 試験がソースを関数の名前で切り出す所と、PowerMac の起動の文に差し込む試験は、機種の中の文に掛かる物がそのまま残る (§8)。(4) 偽の提供者で順を写す host の模型は作らない。段を足すたびに模型も直す事になるため。

### 3-5. 前後の決まり (破ると何が起きるか)
段を足す・順を変える時は、この表の行を破らない事だけを見る。「守る所」は段 4 の後の置き場。

| # | 決まり | 破ると | 守る所 | 根拠 |
|---|---|---|---|---|
| 時計 1 | PowerMac の DEC の受け口 (0x900) は `_enable` より前に置く | ファームウェアが残した DEC の例外が、受け口の無いベクタへ入る | `platform_clock_init` の中で `ppc_dec_start` | P の `ppc_dec_start` の前の注釈 |
| 時計 2 | PC-98 の `cpu_calibrate` は `_enable` の後 (tick を数える)、FDC・IDE・USB・直列の待ちより前 | `cpu_delay_us` が校正前のループ数で回り、待ちが足りない (5 µs が 0.5 µs) | PC-98 の devices の口の 1 行目 | kern/kdebug/kselftest/cpu_calibrate.inc |
| 時計 3 | `wall_time_start` は RTC の登録の後 (PC-98 は `pc98_d2_bind` と `rtc_init`、PowerMac は `pm_via_prepare`)、機種の idle の登録より前 | 壁時計が RTC を読めず既定の日付になる。idle の枠 (4 本) の順が変わり、b04 の `registration` (0・2) が落ちる | 共通 3 の先頭。機種の idle の登録は devices の口の中 | `wall_time_start`、b04_boot_lifetime.py の `instrument` |
| 時計 4 | `wall_time_rebase_rtc` は PC-98 の絵 (IF=0 の区間) の後 | 絵の間に落とした tick の分、壁時計が遅れる | 共通 7 (finish の口の後) | K の `wall_time_rebase_rtc` の前の注釈 |
| 時計 5 | 最初の `idle_work_run` は絵と共有ライブラリの読み込みの後 | TSC の校正 (最初の idle から 2 秒で打ち切る) が読み込みと重なって打ち切られる | 共通 7 の末尾。口の中で `idle_work_run` を呼ばない (PowerMac の 2 秒の中の呼び出しは今のまま。TSC は PC-98 だけ) | K の `idle_work_run` の前の注釈 |
| 時計 6 | PowerMac の `cpu_delay_us` は `pm_clock_bind` の後でだけ待つ | `bound_hz` が 0 で、待たずに戻る (止まりはしない) | `pm_boot_entry` の頭で bind | L の `pm_clock_bind` |
| メモリ 1 | PowerMac の GMAC の DMA は台帳より前に止める | ファームウェアが動かしたままの受信が、台帳が配った頁へ書く | `pm_boot_entry` の末尾 | `pci_boot_memory` の頭の注釈 |
| メモリ 2 | 決まった番地の頁 (PC-98 の DMA の池、PowerMac の GEM の池) は台帳の直後、ほかが頁を取る前 | 先に取られ、PowerMac は `gem_dma_reserve` で止まる。PC-98 は池が作れず PCI・PCM・USB が外れる | reserve の口 (SHM・KAPI・ヒープより前) | `pci_boot_memory`、`kernel_boot_memory` |
| メモリ 3 | PC-98 の低位メモリの写し (`platform_boot_capture`) は最初。低位の再利用 (`paging_reclaim_conventional`・フォント・ヒープ) より前 | 起動の情報が上書きされる。利用者は写しだけを読む | PC-98 の入口の先頭 | K の `platform_boot_capture` の前の注釈 |
| メモリ 4 | PC-98 の 16 MB 超の探り (`memory_boot_detect`) は `paging_init` の前 | 写像の範囲と台帳の大きさが、検出の前の量で決まる | PC-98 の入口 | pc98/memory.c の `memory_boot_detect` |
| 装置 1 | PC-98 の 8237 の初期化は FDC より前 | 1 MB 超への DMA が禁止のままで、FDC の転送が通らない | PC-98 の devices の口の順 | `platform_boot_devices` の `dma8237_init` の注釈 |
| 装置 2 | PC-98 の FDC・IDE は割り込みと tick が要る | 待ちが終わらない | devices の口は `_enable` の後 | `fdc_init`・`ide_detect_devices` |
| 装置 3 | PowerMac を媒体から起動した時も、`pm_ide_boot` で hdN を登録してから子を mount する | HDD が子として載らない | root_ready の口 (子の mount の前) | P の `pm_ide_boot` の呼び出し |
| 自己試験 1 | `kdebug_load` は台帳と DMA の池の後、root の後 | 部品の頁が取れない・ファイルが読めない | 共通 4 | kern/module/module.h の `kdebug_load` |
| 自己試験 2 | 自己試験は `kdebug_load` の直後、DMA の区画を取る装置 (PC-98 の 82557・PCM・USB) より前 | PC-98 の池の試験 (同居と回収後の空きの数) が、取られた区画で落ちる | 共通 4 (root_ready の口より前) | `kernel_boot_memory` の `dma_pool_init` の前の注釈 |
| 自己試験 3 | 自己試験は `bootlog_save` より前、シェルより前 | `bootlog still collecting`・鍵の差し込みの項目が落ちる | 共通 4 | kern/kdebug/kselftest/bootlog.inc、kern/kdebug/selftest_kbd_inject.c |
| 表示 1 | Unicode の表は子の mount の後、display の口の前 | PowerMac は `FB off step=unicode` で文字の画面なしになる | 共通 4 の末尾 | `pm_console_text_start` |
| 表示 2 | 面の予約 (`gfx_boot_reserve`) は `exec_init` より前 | 連続した頁が取れず GUI の面が出ない | display の口 → 共通 5 の `exec_init` | K の `gfx_boot_reserve` の前の注釈 |
| 表示 3 | PowerMac のポインタの既定の範囲は USB (マウスの初期化) より前 | カーソルが範囲の外から始まる | display の口の末尾 (USB は peripherals) | P の `pointer_set_default_bounds` の前の注釈 |
| 表示 4 | PowerMac の絵は fsck の文の前に消す | 絵の上に fsck の問いが出て読めない | peripherals の口の末尾 | P の `boot_root_check` の前 |
| 表示 5 | PC-98 の絵と表示の部品はサービスの後、共有ライブラリの前。起動では `gfx_prepare_backend` を呼ばない | 検査 gfx2_pegc_draw の「boot display order」 | finish の口 | tests/support/fixtures/gfx2/pc98_boot_display.c |
| exec 1 | `fd_redirect_init`・`pipe_buffer_init` → display → `exec_init` → peripherals → `boot_root_check` | fsck が要る起動で exec が無い (PowerMac は今そのために順を 2 通り持つ) | 共通 5〜7 | P の `platform_boot_run` |
| exec 2 | PowerMac の常駐の例外の受け口 (`pm_exec_boot`) は `exec_init` の後 | アプリの例外がシェルへ戻らず止まる | peripherals の口の 1 行目 | X の `pm_exec_boot` |
| LAN 1 | PowerMac の `idle_work_register(pm_link_service_once)` は LAN と USB を始める前 | b04 の「missing early registration」。枠が埋まると LAN は始めない (`LAN OFF code=`) | devices の口 | b04 の変異 late_registration・ignore_full |
| LAN 2 | PowerMac の LAN は root の後に始める (gem.mod と設定を root から読む)。root の mount の間は直に見回らない | b04 の「LAN before root completion」 | root_ready の口 | b04 の変異 direct_before_media_root |
| LAN 3 | 2 秒の直の見回りの後に `pm_link_enable_lan` で idle の口へ渡し、その後は直に見回らない | 直の見回りと idle の見回りが重なる (b04 の「late LAN ownership」「direct LAN poll」) | root_ready の口 | b04 の変異 late_lan |
| LAN 4 | `/host` と netcd の登録は ATAPI より前 | cd0 を実物の CD が先に取り、netcd が載らない | root_ready の口 (両機種) | `pm_cd_boot` の注釈、ppc_netcd の変異 atapi_first |
| LAN 5 | PC-98 の通知の置き場 (`host_mailbox_init`) は NIC より前、USB の静止 (`pc98_usb_early_quiesce`) は 82557 より前 | NIC の link の tick が置き場なしで走る | PC-98 の root_ready の口 | `kernel_boot_e82557`、`pc98_boot_resources` |
| USB 1 | PowerMac の USB は `/host` の後、`pm_link_enable_usb` は USB の初期化が終わった後 | 初期化の途中で USB の見回りが走る (b04 の「USB poll before initialization complete」「host and USB initialization order」) | root_ready → peripherals の順は共通が持つ | P の `pm_link_enable_usb` |
| USB 2 | PC-98 の USB の行は、boot.log を閉じる前に全部吐く | 起動の時の USB の行が boot.log に入らない | §11 | `pc98_usb_flush_boot_log`・`usb_idle` |
| 入力 | PC-98 の鍵盤は devices の口 (fsck の問いより前)。PowerMac の入力 (`pm_input_boot`) は USB の後 | fsck の問いに答えられない / 鍵盤の登録先が無い | devices / peripherals | `pc98_boot_input`、P の `pm_input_boot` |
| サービス | `boot_root_check` → `boot_usr_mount` → `services_boot` → finish → `shlib_init` | /usr の無いまま SQLite と FEP を始める。共有ライブラリが読めない | 共通 7 | K の `platform_boot_services` |
| シェル 1 | `bootlog_save` はシェルを載せる直前。以後の出力は boot.log に入らない | 起動の行が欠ける | 共通 7 の末尾 | `bootlog_save` |
| シェル 2 | 自動実行 (`/etc/autoexec.bat`) はシェルが自分で読む。カーネルの起動の列に置かない | 2 度走る | userland/shell | K の autoexec の注釈 |

FDC の DMA の窓は静的な BSS で、池を使わない。ページングを先にしても番地は変わらない。

## 4. 像ごとの違い
共通のファイルは像を知らない。違いの出所は 2 つだけ: 組む時の機能の旗 (繋がらない機能はヘッダの空の inline) と、機種の口の中の `#if`。
| 像 | 扱い |
|---|---|
| PC-98 の起動 FD・導入の媒体・HDD・計測 | 同じカーネル。候補が fd0/fat か hd0/ext2 か (`pc98_boot_bind`) だけ。計測 (`TICK_PROBE`・`KDEBUG_MEASURE`) は仕上げの口と画面の口の中に残る |
| PowerMac の CD と救助 CD (`PPC_FD_PROFILE`、`PM_RH_BAND`=2) | 候補は RAM の像。段の数字は口の中の同じ位置。SQLite・FEP・kdebug を外した像はヘッダの空の inline |
| PowerMac の HDD 用の再リンク (`PM_PRODUCT_BOOT`、build/ppc-install-boot.mk) | 候補は APM の区画。HDD が無ければ装置の口の中で `HDD boot path` で止まる |
| link-sh | CD と同じ (root の像を持つ) |

root の像を持たない起動は無い。像が無ければ止まる (§5)。

## 5. 失敗の時の道と画面の文 (両機種で同じ)
`boot_stop(why)` は `BOOT_SAY(TATTR_RED, "FATAL: %s\n", why);` で表示する。`console_printf` と、別の出口がある機種は `kprintf` に出す。段の行と root の rc も同じ。PowerMac で端末が開く前の `console_printf` は起動時の画面へ 5x7 の字で出る。割り込みを許可した後は `for (;;) idle_wait_step();` (LAN を始めた後なら、そのログも出る)、前は `for (;;) _stop();`。
| 場面 | 今 | 後 (両機種) |
|---|---|---|
| 台帳・KAPI の頁 | `[MEM] bootstrap/stage failed; boot halted`・`[MEM] shared USER boot failed; boot halted` / `FATAL kboot memory_boot_init`・`KAPI trampoline` | `FATAL: memory setup failed`・`FATAL: shared user page failed` |
| 時計 | 無い / `FATAL kboot clock_init` | `FATAL: clock failed` |
| root | 桁 (23,3) に `root panic` / `FATAL kboot HDD root`、RAM の像は黙って LAN の待ち | `root: rc=<番号>` の次に `FATAL: root mount failed` |
| CUI のシェルが載らない | `FATAL: shell.bin load failed` ほか 2 種 / `Cannot load /sys/shell.bin` | PC-98 の 3 種 (下)。案内は 2 行目まで (NHD・FD を名指す 3 行目は消す) |
| GUI が載らない | 両機種とも `gui_fallback.c` の文 | 文は変えない |
| 機種の中だけの停止 (MPIC・時計の実証・GMAC・HDD の区画) | `FATAL kboot <名>` | `FATAL: <名>` |

段ごとの扱い:
- 段 2 (PowerMac だけ): root の無い道を消す。媒体の像が無い時・mount の失敗は `kboot_stop("root")` (段 3 で共通の `FATAL: root mount failed` になる)。
- 段 3: `boot_stop` を置き、共通が出す 4 つ (`memory setup failed`・`shared user page failed`・`clock failed`・`root mount failed`) をこの形にする。PC-98 の `[MEM] ... boot halted` の 2 行と `root panic` は消える。PowerMac の中だけの停止は `kboot_stop` (`FATAL kboot <名>`) のまま。
- 段 5: `kboot_stop` を消し、P と Q の呼び出しを `boot_stop` にする (`FATAL: <名>`)。シェルの 3 つの文も `boot_stop`。
- CUI のシェルが載らない時の `why`: `exec_layout_rejected() & EXEC_REJECT_MIN_API` なら `shell.bin requires a newer kernel`、ほかの値なら `shell.bin: ABI or layout mismatch; rebuild required\n  rebuild /sys (make clean && make all) and deploy it` (1 つの文字列)、0 なら `shell.bin load failed`。
- PC-98 の時計: `platform_clock_init` が 0 でない番号を返したら `clock failed` で止まる (今は戻り値を捨てて進む)。返す番号は §3-2 の clock_init の行。

## 6. 残す違い (ARCH_COMPAT_CONTRACT §9 に足す行)
| 項目 | PC-98 | PowerMac | 状態・理由 |
|---|---|---|---|
| kernel_start の前の入口 | BIOS の写し、GDT・IDT、ページング | OF の木と別名、HPT、実モードからの切替 | 残す (物理) |
| µs の待ちの基準 | ループを tick で校正 | タイムベース | 残す (物理)。口は `cpu_delay_us` と `cpu_loops_per_tick` (hal/time/cpu_calibrate.h)。PowerMac はループの校正が無いので `cpu_loops_per_tick` は 0 (表示の同期の GAP は空けない)。`cpu_calibrate`・`cpu_calibrate_used_fallback`・`cpu_calib_rounds`・`cpu_calib_ticks` と pc98/time/cpu_calibrate.c は PC-98 だけ |
| 画面に文と絵が出る時点 | 文は電源投入から。絵はサービスの後にまとめて | 文は `pm_boot_entry` から (5x7 の ASCII だけ)。字形を root から読んで端末が開いた後は東雲 16。`pm_boot_entry` より前は、G4 の救助 CD だけ段の数字。絵は端末が開いてから装置の初期化と重ね、その間の段の行は画面に出ない | 残す (物理)。「端末と入力」「起動の絵の色」の行に足す |
| 起動時の実証 | 無い | 割り込みの口の頭 | 未揃え (票 §7 の 6) |
| LAN の固定 2 秒 | 無い | root_ready の口の中 | 未揃え (票 §7 の 4)。段 2〜5 では動かさず、G4 の起動の後に決める |
| 相対パスの既定のドライブ・`dev_init` | 既定のまま、`dev_init` を呼ぶ | `path_set_drive` を呼ぶ、`dev_init` は呼ばない | 未揃え (偶然)。この設計では変えない |
| 監査 (kaudit) と自己試験の続き | PC-98 の口の中 | 無い | 未揃え (票 §7 の 6)。自己試験の本体は両機種とも共通 4 |
| `sys_mem_kb` の出所 | 探りの上端そのまま | 台帳が使う上端 (`memory_boot_high_end()`、無ければ `PM_BOOT_MEM_KB`) | 未揃え。PowerMac の入口の探りは OF の表の穴と HPT を除く前の値で、検査 ppc_ram_sizes が `mem` の上端を OF と比べる。この設計では変えない |
| 起動の時の USB の行 | 割り込みから列に積み、idle で出す (boot.log を閉じる前に全部吐く) | その場で出す | 残す (PC-98 は割り込みの中で文字を出せない) |
| 文字の画面の案内の消し方 | 前に出した案内の行を次の読み込みの前に消す (K の `clear_shell_warning`) | 流れる画面なので消さない | 残す (画面の作り) |

## 7. ファイルと段
5 段。各段の後に両機種が起動する。振る舞いが変わるのは 2・5、3・4 は移動 (PC-98 の桁の表示と止まる文は段 3 から替わる)。ファイルを消すのと一覧の更新は、最後の呼び手を消す段で行う (片付けだけの段は置かない)。検査の直しは §8 のうち、その段の列。

| 段 | する事 (この順) | 触るファイル | 後の姿 |
|---|---|---|---|
| 1 PC-98 の並べ替え | **済み**。今のファイルの中で §2 の順に近づける。ページングと台帳を装置の前へ | K・C・M・B・S・boot_irq.c | 時計・校正・装置・root の順が §2 に揃う |
| 2 PowerMac の並べ替え | **済み**。(a) スタブを置く ([BOOT_FLOW_STUBS](BOOT_FLOW_STUBS.md))。(b) P に口 6 本と `pm_boot_entry` を §3 の中身で書き、3 局面を「共通の呼び出し + 口」の薄い列にする (下の形)。(c) root の無い道を消す。(d) 待ち 2 本を `cpu_delay_us` に。PC-98 の校正のソースを PowerMac の一覧から外し、`cpu_loops_per_tick` の答え (0) を L に置く。(e) 自己試験を `kdebug_load` の直後へ、`time_now` を PowerMac の自己試験に入れる。(f) 呼び手の無い powermac/boot_capture.c を消す。(g) boot_root.c から `boot_root_mount`・`boot_root_start_registered`・`mount_registered` を消し、`int boot_root_start(const struct boot_root_image *image)` 1 本にする (RAM の装置の登録 → `/` の mount → ramfs の登録 → `/tmp` の mount。失敗はその番号)。(h) `PM_BOOT_MEM_KB` を置き、`PPC_BOOT_MEM_KB`・`KBOOT_MEM_KB` を消す | P・Q・R・root_boot.h・X・T・L・E (定数だけ)・powermac/platform_memory_desc.h・sys/arch/ppc/kernel_boot.h・sys/kern/init/boot_root.c・sys/include/boot_root.h・mpic.c/h・ide_boot.c/h・powermac/platform_atapi_bus.h・powermac/usb_platform.c・pc98/usb_config.c・sys/dev/usb/usb_load.c・tools/prototypes/atapi_imports.powermac.def・kdebug の 5 本 (下)・build/arch/ppc-sources.mk・build/sources/ownership.mk・tools/ci/replay/move_map.json・K (スタブ 6 本)・sys/include/platform_boot.h | PowerMac の起動の順が §2 と同じ。PC-98 は動きが変わらない |
| 3 前半を共通へ | `kernel_start(u32 mem_kb)` に §2 の 1〜3 を書く。`boot_stop`・`boot_heap_init`・定数 2 つ。PC-98 は入口を §3-1 の形にし、口 6 本を全部 K に書いて (スタブを本体に替える)、残りを PowerMac と同じ文の薄い 2 局面にする (M の中身は全部 K へ移り、M は消える)。両機種の `platform_boot_machine` を消す。PowerMac は `platform_boot_services` の頭の 5 行 (`path_init` から `machcfg_load_root` まで) と E の `machcfg_begin` を消し、E で `pm_boot_entry` と `kernel_start` を呼ぶ。USB の行の吐き方を替える (§11) | kernel_start.c/.h・K・C と M (消す)・B・S・pc98/boot_capture.c・pc98/usb_resident.c・sys/kern/sqlite_engine.c・P・E・Q・L・kboot_info.h・memmap.h・build/select.mk・pit_setup.inc・両機種の platform_memory_desc.h・platform_boot.h・pc98/boot.h | 共通が 1〜3 を持つ。`_enable` は 1 回 |
| 4 後半を共通へ | **済み**。§2 の 4〜7 と自己試験の 2 行を `kernel_start.c` に書き、両機種の薄い 2 局面を消す。ops の名前を `platform_shell_ops` に (powermac/shell_loop_ops.h は消す)。PC-98 の 11 点の表を消す。ヘッダの inline 2 本 (§11) | kernel_start.c/.h・sys/include/shell_loop.h・sys/kern/sqlite_engine.h・sys/include/kdebug_resident_contract.h・build/sources/ownership.mk (`shell_loop.h` を契約に)・K・B・boot_platform.c/h (消す)・pc98/boot.h・P・O・shell_loop_ops.h (消す)・build/ppc.mk (`MMU_HEADERS` から shell_loop_ops.h を外す) | 起動の順を持つのは `kernel_start.c` だけ |
| 5 シェル・文・文書 | **済み**。ops を 3 本に (§3-2)。`kboot_stop` を `boot_stop` に。`[boot] <段>` の行を足し、PowerMac の起動時の画面へ端末の文を描く。PC-98 の 1〜4 行目の桁の表示を消す (下)。`OS32_C_GUI` を cfg に。文書を直す (下の「直す文書」) | kernel_start.c・rh_observe.c/.h・console_stream.c・console_text.c・gfx2_of_model.inc・gfx2_session_switch.c・shell_loop.c/.h・gui_fallback.c・K・kernel_shell_fdd.inc (消す)・kernel_gui_shlib.inc・O・P・Q・B・S・config.h・build/targets/ppc-powermac.mk・assets/ppc-gui-system.cfg・下の文書 | §2・§3・§5 の全部 |

段 5 で直す文書:

| 文書 | 直す事 |
|---|---|
| ARCH_BOOT_SKELETON_DESIGN.md (S4 root の行・像の表・root の出口・受入の表) | 「RAM の root の失敗は LAN poll」を「番号の行を出して `FATAL: root mount failed` で停止」に |
| docs/design/init/kernel_start.md | 全文を「共通の 8 段 + 共通が呼ぶ機種の起動の口 8 本 (reserve・irq_controller・clock_init・devices・root_ready・display・peripherals・finish) と入口」に書き直す。3 局面の説明を消す |
| docs/design/platform/pc98/boot_platform.md | 消す (11 点の表が無い)。docs/design/README.md と docs/design/platform/pc98/README.md の行も |
| docs/design/platform/pc98/sysclk.md・docs/design/kernel/time/README.md | kernel_boot_cpu.inc → kernel.c と clock_source.c、`PIT_IRQ_HZ` → `TICK_IRQ_HZ` |
| docs/design/drivers/block/netcd.md・fs/serialfs/serialfs_persistent.md・mm/memory_boot.md・mm/paging_map.md・net/host_mailbox.md・platform/pc98/README.md・platform/pc98/kernel.md (いずれも docs/design の下) | kernel_boot_memory.inc → kernel.c の口の名前 (reserve・root_ready) |
| docs/REALHW_FORMAT_UPDATE.md | `/boot` だけで再起動した時に止まる所を、kernel_shell_fdd.inc → shell_loop.c の `shell_stop` に。画面の文も `boot_stop` の形に |
| docs/decisions/ の NOFPU_DESIGN.md・mm/DMA_POOL_DESIGN.md | 今のソースの置き場を示す行だけ、消えるファイル → kernel.c。ほかの設計に残る古い名は当時の記録なので触らない |
| docs/design/build/pcat.md・docs/pcat/01-boot.md・docs/DEVELOPMENT.md | kernel_start の 3 局面の行を、口 8 本に |
| docs/design/platform/powermac/README.md・docs/design/kdebug/README.md・docs/design/fs/ext2/fsck.md | PowerMac の局面の表、自己試験の位置 (`kdebug_load` の直後)、fsck の時だけ `pm_exec_boot` が先になる説明を、§2 の順に |
| docs/decisions/ppc/PPC_ALIGN_B04_DESIGN.md | 媒体の root が無い時に LAN の待ちへ入る説明を「止まる」に (検査 b04_boot_lifetime の期待の出所) |
| docs/decisions/ARCH_COMPAT_CONTRACT.md §9 | この設計の §6 の行 |
| docs/tasks/agents/PORT_FLOW.md §2-1 | §3-3 の一覧への案内 |
| docs/design/tools/ppc_gui_accept.md | `PPC_C_GUI=1` の像は cfg の `GUI` で gshell から始まる、と 1 行 |

段 2 の後の P の 3 局面 (段 3・4 で、この行を上から順に `kernel_start.c` へ移して消す):

```c
void platform_boot_machine(void)
{
    pm_boot_entry();
    if (!memory_boot_init(PM_BOOT_MEM_KB)) kboot_stop("memory_boot_init");
    platform_boot_reserve();
    shm_init();
    exec_kapi_init();
    if (ring3_trampoline_init() || paging_boot_user_shared(exec_tramp_page_addr(), 2))
        kboot_stop("KAPI trampoline");
    /* 今のヒープの確保の文 (段 3 で boot_heap_init になる) */
    platform_boot_irq_controller();
    irq_topology_check();
    if (platform_clock_init(PM_DEC_HZ)) kboot_stop("clock_init");
}
void platform_boot_services(void)
{
    path_init();
    path_set_device_validator(dev_name_present);
    wall_time_start();
    if (platform_boot_devices()) kboot_stop("root");
    machcfg_load_root();
    legacy_init();
#if PM_LOAD_KDEBUG
    kdebug_load();
#endif
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_run();
    else kselftest_skipped();
    platform_boot_root_ready();
    kernel_mount_children(vfs_devname("/"));
    unicode_file_load();
    fd_redirect_init();
    pipe_buffer_init();
    platform_boot_display();
    exec_init();
    platform_boot_peripherals();
    soft_opna_register();
}
void platform_boot_run(void)
{
    boot_root_check();
    boot_usr_mount();
#if OS32_HOOK_KAPI_DB
    services_stage = SERVICES_UNICODE;   /* 段 3 で消す (services_boot の頭へ) */
    services_boot();
#endif
    platform_boot_finish();
    shlib_init();
    wall_time_rebase_rtc();
    idle_work_run();
    bootlog_save();
    shell_loop_run(&pm_shell_loop_ops);
}
```

段 2 で今と変わる PowerMac の動き (これ以外は変えない): MPIC が時計より前。壁時計の読みが PCI の列挙と tick の実証より前。`exec_init` が USB より前で、fsck の有無で順が分かれない。共有ライブラリがサービスの後。自己試験が文字の画面より前。`legacy_init` (無い機種の空の答え) と `wall_time_rebase_rtc` を新しく呼ぶ。`soft_opna_register` が入力の後。`boot_token_init()` の行が無い。KBOOT ROOT の 2 行が MACHCFG の 2 行と kdebug の行より前に出る。root の像が無い時は LAN の待ちに入らず止まる。`services_boot` の `#if` の `!PPC_FD_PROFILE` は消す (救助 CD は `FEATURE_SQLITE=0` で組むので同じ)。

段 2 の (d) 待ち:
- `void cpu_delay_us(u32 us)` を L に置く (宣言は今ある hal/time/cpu_calibrate.h): `if (us > CPU_DELAY_US_MAX) us = CPU_DELAY_US_MAX; u64 start = read_tb(); u64 ticks = ((u64)bound_hz * us + 999999) / 1000000; while (read_tb() - start < ticks) {}`。64 bit の TB、切り上げ、上限 100 ms、`us` が 0 なら待たない。割り込み禁止でも使える。
- `pm_atapi_delay` (ide_boot.c/h) を消す。platform_atapi_bus.h は PC-98 と同じ 2 行 (`#define atapi_bus_delay cpu_delay_us`・`#define ATAPI_DELAY_MAX CPU_DELAY_US_MAX`) にする。tools/prototypes/atapi_imports.powermac.def の `pm_atapi_delay` の行は `{"symbol": "cpu_delay_us", "source": "sys/hal/time/cpu_calibrate.h", ...}` に替える。ATAPI の待ちは今より短くなる (今は 1 µs あたりの TB の数を 1 つ多く取る)。
- `usbp_udelay` は名前を残す (ohci.mod の import)。定義を `sys/dev/usb/usb_load.c` の 1 行 `void usbp_udelay(u32 us) { cpu_delay_us(us); }` にし、pc98/usb_config.c と powermac/usb_platform.c の定義を消す。usb_platform.c の `tb()` と `usbp_ms` は残す (票 §8 の 13)。
- build/arch/ppc-sources.mk の `C_ARCH_EXEC` から `sys/platform/pc98/time/cpu_calibrate.c` を消す (L の `cpu_delay_us` と二重定義になる)。PowerMac は `cpu_calibrate` を呼ばないので、このファイルの `cpu_delay_us` は待たずに戻っていたが、それを呼ぶ PowerMac のソースは無かった (ATAPI は `pm_atapi_delay`、USB は usb_platform.c の `usbp_udelay` で、どちらも TB で待っていた)。「待たなかった物が待つようになる」呼び手は無く、変わるのは上の 2 本と (e) の `time_now` だけ。`sys/kern/time/cpu_calibrate_math.c` は build/sources/common.mk に残す (PowerMac では呼び手が無くなり、リンクの `--gc-sections` で落ちる)。build/kdebug.mk・tests/registry.toml・move_map.json・tests/infra/x86_pcat_common_compile.py は直さない (見ているのはヘッダ 2 本と PC-98・PC/AT の一覧だけ)。
- L の `cpu_delay_us` の次に `u32 cpu_loops_per_tick(void) { return 0; }` を置く (宣言は今ある hal/time/cpu_calibrate.h)。呼び手は sys/hal/gfx/sync/sync_bind.c の 3 か所だけ。0 は「校正したループが無い」で、書き込みの間の空け (GAP) は 0 周になる。今の PowerMac と同じ値 (`gfxsync_gap_loops(0, ns)` はどの ns でも 0)。PowerMac に GAP の設定は届かない: `/etc/gfx/sync.cfg` は PC-98 の像にだけ入り、`of_fb`・`rage128` の区画も無いので既定 (PLAIN・gap_ns 0) になる。`gfxsync_override` の呼び手は Trident (x86-pc98 だけ) の 1 か所。共通の sync_bind.c・sync_gap.c・sync_write.c は変えない。
- build/sources/ownership.mk に `OWN_CONTRACT += sys/hal/time/cpu_calibrate.h|common` を足す (`sys/hal/time/clock_source.h` の行の次)。共通の sync_bind.c から機種の L を呼ぶ線は、宣言が口のヘッダの一覧に無いと link_layers の R2 に掛かる (今までは pc98/time が「共通実装」の宣言なので掛からなかった)。`OWN_DIRECTORY += sys/platform/pc98/time|共通実装|-` は変えない (この置き場は PC/AT の計画 docs/pcat/16-os32-map.md が決める)。

段 2 の (e) 自己試験の `time_now` (票 §7 の 6c):
- kern/kdebug/selftest_run.inc: `kselftest/time_now.inc` の読み込みと `test_time_now();` を `#ifdef KST_HAS_CALIBRATION_AND_USER_MEMORY` の外へ出す (cpu_calibrate・lease・ring3_wm_guard は中のまま)。
- PowerMac の kdebug の import を 2 本足す (末尾の 42・43 番、`sys_time_now` と `cpu_delay_us`): powermac/diag_slots.h (メンバ 2 つ・位置の assert 2 行・大きさの assert を 176 に)、powermac/kdebug_imports.h (`KDEBUG_IMPORT_COUNT` を 44、初期化子 2 行、契約の表 2 行)、powermac/kdebug_imports.json (2 行)、powermac/platform_kdebug_kbd.h (`#define` 2 行)。契約の表の値は名前の FNV-1a (tools/gen_kdebug_imports.py の `fnv1a`) で、`sys_time_now` は `0x3de73f21U`、`cpu_delay_us` は `0xf63ff746U`。カーネルと kdebug.bin は同じビルドで配る。

段 3 の後の PC-98 の薄い 2 局面 (PowerMac の同じ 2 局面と、`#if` の 2 か所と ops の名前のほかは同じ文。段 4 でそのまま `kernel_start.c` へ移す):

```c
void platform_boot_services(void)
{
    legacy_init();
    kdebug_load();
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_run();
    else kselftest_skipped();
    platform_boot_root_ready();
    kernel_mount_children(vfs_devname("/"));
    unicode_file_load();
    fd_redirect_init();
    pipe_buffer_init();
    platform_boot_display();
    exec_init();
    platform_boot_peripherals();
    soft_opna_register();
}
void platform_boot_run(void)
{
    boot_root_check();
    boot_usr_mount();
    services_boot();
    platform_boot_finish();
    shlib_init();
    wall_time_rebase_rtc();
    idle_work_run();
    bootlog_save();
    kernel_shell_loop();
}
```

- 段 3 で `services_boot` の頭を §2 の形に替え、M と P の `services_stage` への代入を同じ段で消す (片方だけ先に替えると PC-98 でサービスが始まらない)。
- 段 3 で PC-98 の入口・口へ動かす時に消す物: 空の IME の表示、`IRQ_EN` の表示、B の `pc98_boot_clock` (中身の 3 行は共通 3 が呼ぶ。B の 11 点は 10 点になる)、`kernel_boot_clock` の `irq_topology_check` (共通 2 が呼ぶ)、K の `_enable`。

PC-98 の画面 (U158):
- 共通へ動く呼び出しの桁の表示 (HEAP・PIC・PIT と系統・MOUNT と root・EXEC・IME・IRQ_EN) は、その呼び出しと一緒に段 3・4 で消える。
- 段 5 で残りの 1〜4 行目の桁の表示 (GDT・IDT・PAGE・CPU・KBD・FDC・DEV・144・IDE・RTC・HDRV・SND) を消す。0 行目の表題とメモリ量、最下行の `FDC rc=...` は残す。PowerMac の G4 の CD の段の数字も残す。
- 値を持っていた表示は、同じ口の中の kprintf の 1 行にする (段 3: `[clock] PIT 1.9968M` か `2.4576M` を S に。段 5: `[cpu] %uK loops/tick` を校正の後に、`[host] hostdrv mounted`・`mount failed`・`absent` を `pc98_boot_auto_mount` に)。音・FDC・装置と FS の失敗は今も kprintf の行がある。
- `[services] ROOT_READY tick=%u` の行は段 3 で消す (読む検査は無い)。

消えるファイルと行数:

| 段 | 消えるファイル | 行 |
|---|---|---|
| 2 | powermac/boot_capture.c | 11 |
| 3 | pc98/kernel_boot_cpu.inc・pc98/kernel_boot_memory.inc | 77 + 110 |
| 4 | pc98/boot_platform.c・pc98/boot_platform.h・powermac/shell_loop_ops.h | 14 + 24 + 5 |
| 5 | pc98/kernel_shell_fdd.inc | 26 |

合わせて 7 ファイル・267 行。ファイルは残るが中身が減る物: K 503 → 約 330、P 610 → 約 520、R 65 → 約 50、X 61 → 約 55、boot_root.c 42 → 約 20、O 121 → 約 95、Q 35 (関数 2 本に割るだけ)。`kernel_start.c` は 12 → 約 85。「約」は組んでいない見込み。
残すファイル (中身が口に入るので消さない): pc98/boot.c・boot_irq.c・boot_capture.c・boot_serial.inc・kernel_gfx_config.inc・kernel_gui_shlib.inc、powermac/exec_boot.c (例外の受け口)・root_boot.c・loop_boot.c・ide_boot.c・hostfs_boot.c・console_text.c・pci_boot_memory.inc。

ほかの仕事との順:

| 仕事 | 重なる所 | 順 |
|---|---|---|
| PowerMac のタイマー | L の `platform_clock_init`、P の時計の実証と `ppc_dec_start` の呼び出し、usb_platform.c・ide_boot.c の待ち | **段 2 を先に入れる**。後の仕事は、clock.c に集まった DEC の開始と `cpu_delay_us` 1 本の上に作る |
| PowerMac の起動ログ (票 §8 の 8) | P のログの出口 | 段 2 の後は `pm_boot_entry` の中だけに掛かる |
| USB の殻 (票 §8 の 3) | `usbp_udelay`、`usb_idle` の末尾 | 段 2 の後は `usbp_udelay` が usb_load.c の 1 本 |
| 診断の部品 (票 §7 の 6) | 起動時の実証、監査 | 実証を消す時に触るのは PowerMac の割り込みの口だけ |
| 部品の組み方 (票 §7 の 14) | ヘッダの inline 2 本 | inline をそのまま使う |

## 8. 検査
足さない・比べない (U156)。新しい検査と変異は 0 本。直す前の起動の列・像・ログ・大きさとの比べもしない。確かめ方は 3 つだけ: (1) 両機種が組める (`make all` と `make ARCH=ppc PLATFORM=powermac all`、残る像の全部)、(2) 今ある検査のうち触った物、(3) 起動の受入。順の正しさは (2) の起動の検査と (3) で見る。

今ある検査の、段ごとの扱い:

| 検査 | 掛かっている所 | 段 2 | 段 3 | 段 4 | 段 5 |
|---|---|---|---|---|---|
| b04_boot_lifetime の変異 (P に 8 本) | `direct_lan_before_usb`・`poll_before_usb` (`pm_usb_boot` の行)、`usb_before_host`、`late_registration`、`late_lan`、`ignore_full`、`direct_before_media_root`、`direct_wait` | 字下げを 4 に (2 本)。`usb_before_host` と `direct_wait` は消す (/host と USB の間は共通の行になり、1 つの口の中で順を入れ替えられない。root の無い道が無い)。`direct_before_media_root` の目印は `    return start_media_root(info);`。`late_registration`・`late_lan`・`ignore_full` は文が同じ (`work_rc`・`lan_started` が static になるだけ。口の関数は P の中で呼ばれる順に並べる — 差し込む `#define` が後ろの口に効くため) | — | — | — |
| b04 の差し込み (b04_boot_lifetime.py の `instrument`) | P の 10 か所と、`log`・`missing` の場合分け | 定義は `int platform_boot_devices(void)` の前。埋め草の登録は `    boot_token_get(lan_boot.boot_id);` の後。`before` は `FB full_rc=` の行の前。`root` は `    apply_machine_config();` の前。`handoff` と `host` は `    (void)pm_hostfs_boot(` の行の 1 つの置き換えに。`ready`・`usb`・`initialized` は文が同じ (字下げ 4)。`waiting`・`media`・`residual` の段と `missing` の場合分けは消す。`registration` の期待 (0・2) は同じ | — | — | — |
| ppc_netcd の変異 2 本 | `double_start` (`pm_hostfs_boot` の行)、`atapi_first` (`pm_hostfs_boot` から `#if OS32_FEATURE_IDE` の塊) | `atapi_first` の目印と差し替えの文を、root_ready の口の 3 行 (`pm_hostfs_boot`・`if (pm_root_unit == -1) pm_ide_boot();`・`pm_cd_boot();`) に書き直す。`double_start` はそのまま | — | — | — |
| ppc_fixture.py の `diagnostic_media`・`hfs_cancel_media` (使うのは ppc_ata_guest・ppc_hfs_cancel) | `void platform_boot_run`、`    int heap_ok = heap`、`        if (!checking) pm_exec_boot();` (2 か所) | 報告の差し込みは `void platform_boot_finish(void)` の前。シェルを直に走らせる差し込みと HFS の差し込みは、P の finish の口の `    boot_splash_end();` の行に (ATA の方は差し込む文の頭で `shlib_init();` を呼ぶ。戻らないので 2 度にならない)。`heap_ok` はそのまま | — | — | — |
| ppc_dma_pool | P の 3 行と include、Q の 2 行、`FATAL kboot (\w+)`、fixtures/ppc_dma_pool.inc の `kboot_stop` 13 か所 | そのまま (Q は関数が 2 本になるが目印の文は同じ) | ヒープの目印を `kernel_start.c` の `kmalloc_init(P2V(heap_pfn * PAGE_SIZE), PLATFORM_KHEAP_ARENA_BYTES);` に | — | 正規表現を `FATAL: (\w+)`、`kboot_stop` を `boot_stop` に |
| gfx2_draw_abi `gfx2_boot_loader` | K の `    shlib_init();` | — | — | `gfx2_boot_loader` は消す | — |
| ppc_ram_sizes・ppc_fb_band `bind`・ppc_link_session (X の 2 本と O の 1 本)・gfx_powermac_shell (O の 2 本)・console_text.c の 4 本・usb_platform.c の 3 本・ext2_format_shell_more・ppc_cpu・ppc_g4_boot・ppc_usb_lan・input_policy_abi・input_work_context・xgip_host | 機種の中の行 | そのまま | そのまま | そのまま | console_text.c を取り込む fixture 2 本に空の代役 2 つ |
| pcm_boot_order | K を `void platform_boot_machine(void)` で切り、M を文字で継ぐ。終わりの目印は `tvram_print`。K の変異 2 本 | — | 切る所を `void platform_boot_peripherals(void)` に、M の継ぎを消す。変異 2 本は文が同じ | — | 終わりの目印を `kprintf` に (SND の桁の表示が消える) |
| gfx2_pegc_draw | K を `void platform_boot_services(void)`〜`void platform_boot_run(void)` と、`pc98_shell_loading`〜`pc98_shell_failure` で切る。fixtures/gfx2/pc98_boot_display.c が共通の呼び出し 7 本の空の代役を持つ。変異 `pegc_boot_prepare` | — | 前の切り出しを `void platform_boot_finish(void)` から次の関数までに。代役 7 本 (services_boot・boot_root_check・boot_usr_mount・shlib_init・wall_time_rebase_rtc・idle_work_run・bootlog_save) を消し、呼ぶのは `platform_boot_finish()`。変異は文が同じ | — | 表示の解放が共通へ動くので、後ろの切り出しに `shell_loop.c` の `shell_display_release` を足し、`pc98_shell_result` の呼び出しをそれに替える |
| input_exec_entry | fixtures/input_policy/loader.py が K か O を取り込み、`probe_machine`・`probe_fdd` を橋にする。loader.c が ops 7 本を作り直す。変異 `fdd_running` | — | — | 橋を両機種とも `shell_loop_run(&platform_shell_ops)` に | `probe_fdd` と `fdd_running` を消す。作り直す ops は 3 本 |
| shell_switch・gfx_powermac_shell の代役 | fixtures/shell_switch/gate.c の ops 7 本、tests/support/gfx_powermac_shell.c の `&pm_shell_loop_ops`、gfx_powermac_shell.py が `-DOS32_C_GUI` の有り無しで 2 回組む所 | — | — | 名前を `platform_shell_ops` に | ops を 3 本に。`prepare`・`loading` の引数に `notice`。`-DOS32_C_GUI` の回を消す |
| 固定の一覧 | registry.toml の sources、tools/source_roots.py、build/sources/ownership.mk、build/kdebug.mk、move_map.json | boot_capture.c (ownership.mk、move_map.json)、cpu_calibrate.h を口のヘッダに (ownership.mk) | kernel_boot_cpu.inc・kernel_boot_memory.inc (registry、source_roots、move_map) | boot_platform.c/h (build/kdebug.mk、build/platform/pc98.mk、registry、source_roots、move_map)、shell_loop_ops.h (registry、move_map、build/ppc.mk) | kernel_shell_fdd.inc (registry、source_roots、move_map) |

起動のソースに掛かる変異は 4 本減る (段 2 で 2、段 4 で 1、段 5 で 1)。足す物は 0。検査の文が読む行 (`Loading /sys/shell.bin`・`returned %d`・`KBOOT ROOT rc=0 registered=1 `・`KBOOT ROOT owner_before=`・`MACHCFG powermac`・`MACHCFG HID0`・`HDD root hd0 mount/path rc=`・`LAN OFF`) は文を変えない。段 2 で PowerMac の行の出る順が変わる (KBOOT ROOT が MACHCFG と kdebug の行より前)。

起動の受入: 今ある項目のまま足さない (tools/guest_acceptance.yaml、要否は `tools/ci/land_gate.py --needs-boot`)。両機種で同じ手順で、利用者の入口から電源投入 → シェルの入力待ち → `ver` → CUI と GUI の行き来。PC-98 は NP21/W の FD・HDD、PowerMac は QEMU の CD・HDD。各段の候補で、上の条件で要る時に行う。

## 9. 大きさの見込み
カーネルは PC-98 で −0.5〜+0.3 KB (桁の表示と 2 重の文が減り、`boot_stop` が増える)、PowerMac は段 5 で約 +1.9 KB (字形 665 B を含む)。前の値との比べはしない (§8)。起動 FD はカーネルの圧縮後で ±1 KB 以内の見込み。収まる事は、FD の像が組める事で見る。

## 10. 実機と、確かめていない事
PC-98 の並べ替えは、実機 PC-9821Ra266 をリモートの更新 (HDD 起動) で確かめる。FD からの起動は要らない (初期化の順は HDD 起動でも通る。FD だけの道は NP21/W で見る)。

確かめていない事 (実装の段で確かめ、違えば PM に返す。読んだだけで、組んでも動かしてもいない):
1. PowerMac の時計の読みが、PCI の列挙と tick の実証の前でも通る事 (`pm_via_prepare` は `platform_clock_init` の中で先に済む)。
2. PowerMac の自己試験を文字の画面より前で回した時に、画面に関わる項目 (`con_sink_render_gate` ほか) が通る事。通らなければ、その項目だけを「画面が無ければ飛ばす」にする (位置は動かさない)。
3. PC-98 で `vfs_devname("/")` が今の `boot.root_dev` と同じ名前を返す事。IDE の初期化が DMA の池を使わない事。
4. PowerMac の `cpu_delay_us` で ATAPI の待ちが今より短くなる (多めに待っていた分が無くなる) が、G4 の実物の CD で足りる事。QEMU では待ちの長さは効かない。
5. `usbp_udelay` を共通の `sys/dev/usb/usb_load.c` に置いて、層の検査 (include_layers・link_layers) が通る事 (`hal/time/cpu_calibrate.h` を読む)。`sync_bind.c` → `cpu_loops_per_tick` → L の線も同じ検査に掛かる (ownership.mk の 1 行で通る見込み)。
6. PowerMac で `exec_init` を USB の前、共有ライブラリをサービスの後にした時の頁の取り方 (今も fsck の道では exec が先)。
7. MPIC を時計の前にしても KBOOT の行が増えない事 (読んだ限り、成功の時に出るのは `VIA kind=` の 1 行だけ)。行の順を読む検査があるかは全部は見ていない。
8. 起動 FD の像が溢れない事、PC-98 の校正を今の位置 (割り込み許可の直後) から devices の口の頭へ動かしても値が同じ事 (間に入るのは `path_init`・`wall_time_start` だけ)。

## 11. 段 3・4 で決めた事
- `services_boot` の空の inline: `sqlite_engine.h` の頭で `sys/kern/exec/exec_hooks.h` を読み、`#if OS32_HOOK_KAPI_DB` なら宣言、でなければ `static inline void services_boot(void) {}`。`sqlite_engine.c` は SQLite のある像だけが組む (`sys/conf/features/sqlite.mk`) ので、定義と重ならない。旗は両機種とも全ファイルに渡る (PC-98 は build/select.mk、PowerMac は `KB_FLAGS`)。
- `kdebug_load` の宣言と空の inline: 共通が読める契約の `sys/include/kdebug_resident_contract.h` に置き (層の規則 R3)、`#if defined(PM_LOAD_KDEBUG) && !PM_LOAD_KDEBUG` の時だけ空 (旗を渡さない PC-98 は宣言のまま)。
- PC-98 の USB の行 (段 3): 口は足さない。`pc98_usb_flush_boot_log()` を PC-98 の `platform_boot_finish()` の末尾で呼ぶ (それまでに積んだ行と `[usb] tick ...` の 1 行)。その後に積まれた行は、`usb_idle` (pc98/usb_resident.c) の末尾を次の 2 行にして、共通の `idle_work_run()` (boot.log を閉じる直前) で全部出す。boot.log を閉じた後は今のまま 1 回の idle に 1 行。

```c
log_drain_one();
while (bootlog_is_active() && count) log_drain_one();
```
