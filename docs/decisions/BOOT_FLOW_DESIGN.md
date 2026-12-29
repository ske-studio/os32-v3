# カーネルの起動の流れを両機種で 1 本にする (票 TASK_PPC_ALIGN_X86 §7 の 18)
> 状態: **確定**。全 5 段の実装済み。2026-12-29 に今のコードに合わせて畳んだ (畳む前の版は `git show cfcf7e759:docs/decisions/BOOT_FLOW_DESIGN.md`)。関数の一覧は [BOOT_FLOW_STUBS](BOOT_FLOW_STUBS.md)。
> ユーザーの決定 (2026-12-27): 起動の流れを両機種で 1 本にする件に「なるべく機種依存のない形で。」。検査は「検査も前との比較をせず、増やさない」(U156)。目的は動作でなくソースを 1 本にし、手を入れる所を減らす事 (U155)。画面の段の行と止まる時の文は両機種で同じ (U158)。

要点
- 起動の順は `sys/kern/init/kernel_start.c` だけが持つ (8 段)。機種は入口と、物理の理由がある口を書く。
- 段を足す・順を変える時に守る事は §3-5 の表だけ。
- 失敗は `boot_stop` が `FATAL: <理由>` を出して止める。root の像が無い起動は無い。

| 何をする時 | 読む節 |
|---|---|
| 段を足す・順を変える | §2・§3-5 |
| 機種を足す・口の中身を直す | §3-1・§3-2・§3-3 |
| 像 (FD・HDD・CD) で違う所を見る | §4 |
| 止まる時の文・画面の表示 | §5 |
| 機種の間で残した違い | §6 |
| 段の番号を引く | §7 |
| 起動のソースを触った時に落ちる検査 | §8 |
| 確かめていない事 | §10 (§9 は欠番) |
| サービス・kdebug の空の inline、USB の行 | §11 |

## 1. 形と略号
形: 起動の順は `sys/kern/init/kernel_start.c` だけが持つ。機種は (a) 入口 (b) 物理の理由がある口だけを書く。口は両機種とも必ず書く関数で、共通が直に呼ぶ。弱い既定・機種ごとの表・登録・空の実装は置かない。機能を外した像で無くなる `kdebug_load` と `services_boot` だけは、機能の旗でヘッダの空の inline にする。形は「段を足す・順を変える・直す時に何か所触るか」で選んだ (§3-4)。

像で変わる旗: `PM_LOAD_KDEBUG`・`OS32_HOOK_KAPI_DB`・`OS32_HOOK_IME`・`PM_RH_BAND` (全ファイルに渡る) と、`PPC_FD_PROFILE` (ppc_kernel.o・shell_loop_ops.o・ver_backend.o)・`KBOOT_SHELL_LAYOUT_DIAG`・`PM_PRODUCT_BOOT` (ppc_kernel.o)。渡らないファイルへ移した `#if` は黙って 0 になる。

略号。PC-98 は `sys/platform/pc98/` の K = kernel.c、B = boot.c、S = clock_source.c。PowerMac は `sys/platform/powermac/` の E = kernel_boot.c、P = ppc_kernel.c、Q = pci_boot_memory.inc、R = root_boot.c、X = exec_boot.c、T = console_text.c、L = clock.c、O = shell_loop_ops.c。

## 2. 共通の起動の順 (`sys/kern/init/kernel_start.c` の `kernel_start`、8 段)
順そのものはコードを読む。段は 1 memory、2 clock、3 devices、4 root、5 display、6 peripherals、7 services、8 シェル。コードを読むだけでは分からない約束:

- 割り込みを許可するのは段 2 の `_enable()` の 1 か所。許可したかは `kernel_start.c` の旗 `interrupts_enabled` で持ち、`boot_stop` の止まり方が替わる。
- 自己試験の位置は両機種とも `kdebug_load` の直後で、文字の画面より前。`kdebug.state` は kdebug の無い像でも `KDEBUG_OFF` (0) のまま読める (`struct kdebug kdebug` は sys/kern/module/kdebug_call.c)。
- 両機種の kdebug が `selftest_post_exec`・`audit`・`selftest_post_probe` を持つ。`crt_diag_bootlog` は PC-98 の口の中にある。
- `boot_heap_init`: 持ち主は LEDGER_OWNER_BOOT、返さない、呼ぶのは 1 回。大きさは `PLATFORM_KHEAP_ARENA_BYTES` (PowerMac は `PM_CONSOLE_HEAP_BYTES` = 1 MiB、PC-98 は 0)。0 か、台帳から取れない時は固定の領域 (`KHEAP_BASE`・`KHEAP_SIZE`)。
- `platform_clock_init` の引数は `TICK_IRQ_HZ` (memmap.h)。PowerMac は `PM_DEC_HZ` と比べる。
- `services_boot` は `services_stage != SERVICES_ROOT_READY` なら何もせず、入ったら `SERVICES_UNICODE` にする (起動の 1 回だけ。失敗しても作り直さない)。`SERVICES_ROOT_READY` は列挙の先頭 = 初めの値。
- `boot_stage(name)` は `console_printf` で `[boot] <name>` を出す。名前は順に `memory`・`clock`・`devices`・`root`・`display`・`peripherals`・`services`。8 段目は行を出さない (シェルの口が `Loading ...` を出す)。

## 3. 機種の口
### 3-1. 入口の契約 (機種が `kernel_start(mem_kb)` を呼ぶ前に満たす)
C が走る。例外の入口が生きている。カーネルの写像でページングが有効。割り込み禁止。kprintf と console_printf の出口が開いている (PowerMac は起動時の画面へ描く `pm_rh_text_open` まで)。ファームウェアが残した DMA は止めてある (PC-98 の USB は root_ready の口の中で止める)。引継ぎは機種が写し終えている。
| 機種 | 入口の中の順 |
|---|---|
| PC-98 `kernel_main` (K) | `kstack_hw_init` → 起動の drive と root の装置・FS の名前を `boot` に → `pc98_d2_bind`・`pc98_boot_disk_bind`・`pc98_boot_names_bind` → `platform_boot_capture` → `memory_boot_detect` (戻り値を `mem_kb` と `sys_mem_kb` に) → 画面を消して表題 → `arch_boot_segments`・`arch_boot_exception_stack`・`arch_boot_vectors` → `paging_init` → `paging_reclaim_conventional` → `kcg_init` → `arch_boot_after_paging` → `kernel_start(mem_kb)` |
| PowerMac `ppc_kernel_real_start` (E) | 実モードの準備 (セグメント・HPT・SDR1・例外) の後で `memory_boot_detect` (戻り値は使わない) → `paging_init` → `arch_boot_after_paging` → `pm_boot_entry` → `kernel_start(PM_BOOT_MEM_KB)` |

- `pm_boot_entry` は P にある。順: 観測の帯と段の数字 → `info` が無ければ `arch_cpu_stop` → `pm_clock_bind(info)` (待ちの基準 `bound_hz` をここで決める) → `pm_rh_text_open` → `pm_escc_port_init` → `bootlog_mirror_start` → 救助 CD の報告 (`#if PPC_FD_PROFILE`) → `lan_boot = info->gmac` → `pm_lan_phy_observer` → `pci_boot_quiesce` (GMAC を止め、最初の root bridge を立てる)。E に置かない理由: `PPC_FD_PROFILE` は E に渡らない旗で、黙って 0 になる。検査 ppc_fb_band の変異 `bind` も P の文に掛かる。
- `sys_mem_kb` は機種が入れる。PC-98 は入口で detect の戻り値。PowerMac は `platform_boot_reserve` で OF の `/memory` の `reg` の最終区間の上端を KB に直して入れる。`kernel_start` に渡す量は `PM_BOOT_MEM_KB` 1 つ (powermac/platform_memory_desc.h)。

入口を 1 本にしない理由: 表を作る順とページングを始める時点は CPU とファームウェアで決まる。PowerMac の実モードの順は G4 の実機でしか確かめられず、共通から呼ぶ形にすると実機でしか分からない順の変更になる。段を足す時に触る所ではない。

### 3-2. 口の一覧 (共通が呼ぶ物)
宣言の正は `sys/include/platform_boot.h`。

| 口 | 呼ばれる時の条件・戻り値 |
|---|---|
| `platform_boot_irq_controller` | 割り込み禁止 (段 2 の先頭) |
| `platform_boot_reserve` | 禁止。`memory_boot_init` の直後。足りなければ中で止まる |
| `platform_boot_devices` | 有効。0 = `/` が載った。ほかは mount の失敗の番号 (共通が止める) |
| `platform_boot_root_ready` | `/` と設定が読める。子の mount の前 |
| `platform_boot_display` | Unicode の表は読み込み済み。`exec_init` の前 |
| `platform_boot_peripherals` | exec が使える。サービスの前 |
| `platform_boot_finish` | サービスの後。共有ライブラリの前 |

ほかに共通が呼ぶ口: `platform_machcfg_seed()`、`platform_clock_init(hz)` (0 でなければ共通が止める)、`cpu_delay_us(us)` (いつでも、禁止でも使える。上限 100 ms = `CPU_DELAY_US_MAX`)、`cpu_loops_per_tick()` (ループの校正が無い機種は 0。呼ぶのは表示の同期)、`platform_shell_ops`。どれも両機種が本体を書く。

決まり: 起動の口が呼ばれるのは起動の 1 回だけ、前景、戻る。確保した物は返さない (起動の間の持ち主は LEDGER_OWNER_BOOT か、その装置)。口は機種のファイルに普通の関数として書く (弱い記号・表・登録なし)。PowerMac の `platform_boot.h` の口は全部 P に置く (`PM_PRODUCT_BOOT`・`PPC_FD_PROFILE` が効くのは ppc_kernel.o。HDD 用に組み直すのは build/ppc-install-boot.mk の `HD_SPECIAL`)。PC-98 の口は、`platform_boot_irq_controller` (boot_irq.c) と `platform_clock_init` (S) のほかは K に置く。任意の装置の失敗では止まらず、落として続ける。

各口の中身 (呼ぶ順):

| 口 | PC-98 | PowerMac |
|---|---|---|
| reserve | `memory_boot_dma_available` なら `dma_pool_init`、でなければ `[dma] RAM short` の行 | `sys_mem_kb` の式 → `pci_boot_reserve` (Q) → `pm_hwb_window_init` → `PM_LOAD_KDEBUG` の資源 → 配置の報告 (`KBOOT_SHELL_LAYOUT_DIAG`) |
| irq_controller | `pic_init` → カスケードの許可 | ヒープ・SHM の往復・トラップ・TLB の実証 (落ちたら行を出して続ける) → `pm_mpic_init` (失敗は `mpic_init` で止まる) → `pm_mpic_set_ipi_handler` |
| clock_init(hz) | S。クロック系統の検出・PIT・tick の線・`rtc_init`・`[clock] PIT` の行。戻り値は `clock_config_rc` (0 = tick の線が動く) | L。時計の換算を作り、`ppc_dec_start` (失敗は `OS32_ERR_INVAL`)・`ppc_dec_sample_enable(true)`・`pm_via_prepare`・(`PM_RH_BAND == 2` なら `pm_rh_stage(11)`)。`pm_clock_bind` は入口で済み |
| devices | `cpu_calibrate` と `[cpu]` の行 → `dma8237_init` → 鍵盤とマウス → FDC → 装置と FS の登録 → `palette_init` → PCI の列挙 → IDE → `bootinfo_report`・`bootinfo_report_image` → `return vfs_mount("/", boot.root_dev, boot.root_fs)` | 自己 IPI・tick・時計の実証 (`no tick`・`clock_read`・`dec_rate`・`clock_rate` で止まる) → 段の数字 12 → `pm_pci_enumerate` → `boot_token_get` → `work_rc = idle_work_register(pm_link_service_once)` と行 → `[fb]` の行 → HDD の root があれば `pm_ide_boot`・`pm_root_boot(0)` (失敗は `[boot] root hd%d mount/path rc=%d` を出して返す。成功は 0。配布用でない IME つきの像で対の像がある時は、先にその頁を返す)、無ければ `start_media_root`。`PM_PRODUCT_BOOT` で HDD の root が無ければ `HDD boot path` で止まる |
| root_ready | `machcfg_report` → `pc98_boot_auto_mount` (/host) → netcd・ISO・ATAPI・字形の部品・82557 と LGY-98 (netcd の時は 82557 を先、netcd でなければ最後) | `apply_machine_config` → LAN の設定・`pm_lan_start` か `[lan] off` の行 → 固定の 2 秒 → `pm_link_enable_lan` → `pm_hostfs_boot` → HDD の root でなければ `pm_ide_boot` → `pm_cd_boot` → `pm_loop_boot` |
| display | `BOOTSERIAL` なら直列を開いて boot.log の写し → `kernel_gfx_config` → `gfx_boot_reserve` | 段の数字 13 → `pm_console_text_start`、成功なら `boot_splash_begin` → ポインタの既定の範囲 |
| peripherals | 音 (FM・86・PCM。PCM は DMA が使える時) → LGY-98 (まだなら) → `pc98_usb_boot` | `pm_exec_boot` (`ppc_trap_set_resident_fault`) → `pm_usb_boot` → PCI の空の口の行 → `pm_snd_boot` → `boot_root_pending` なら `boot_splash_end` |
| finish | `double_fault_test` → 絵 (`TICK_PROBE` の印を含む) → `crt_diag_bootlog` → 表示の部品  → `usb_shell_flush_boot_log` | `boot_splash_end` |

- 固定の 2 秒は root_ready の口の中にある。起動の流れの段 2〜5 では動かさず、扱いは G4 の実機で起動した後に決める (票 §7 の 4)。
- PowerMac で口をまたぐ値は P の static: `lan_boot`・`work_rc`・`lan_started`。
- `start_media_root` は、像が無ければ (`!info->root_frame_bytes`) `OS32_ERR_INVAL` を返し、`pm_root_image` か `pm_root_boot` が失敗したら `[boot] root rc=%d` を出してその番号を返す。成功の時だけ `pm_root_release(&img, 1, ...)` (失敗は `root page release` で止まる) の後で `[boot] root rc=0 registered=1 bytes=%u staging_pages=%u` (検査が読む) と `[boot] root owner_before=...` の 2 行を出して 0 を返す。
- `pm_root_boot(image)` (R): 装置の名前の表 → `boot_root_fs_init`・`ext2_init` → `image` が 0 なら hdN を、あれば `boot_root_start` (RAM の装置 → `/` → ramfs → `/tmp`) で mount → `fatx_resident_init` → `path_set_drive`。失敗はその番号を返す (HDD の `path_set_drive` の失敗は行も出す)。
- 共通 6 の peripherals の直後、機種の初期化に入る前に kdebug が頁照合・監査・機種の試験を行う。finish の後で初回画面確認の旗を立てる。

シェルの ops は 3 本 (型は `sys/include/shell_loop.h` の `struct shell_loop_ops`、表の名前は `platform_shell_ops`)。`prepare` の戻り値は 0 = 用意できた、1 = 字形が無い、2 = GUI を出せない (`notice` に理由)。`loading` は読み込みの前、`result` は戻った後。3 本とも機種が書く (字形の出所、文を置く桁、ログの出口が物理で違う)。

共通 (`sys/kern/init/shell_loop.c`) が持つ物:
- 初めのシェル: `sysconfig_get_int(SYS_SYSTEM_CFG, "GUI", 0) == 1` なら gshell。`PPC_C_GUI=1` の像には `"GUI": 1` の assets/ppc-gui-system.cfg を足す (build/targets/ppc-powermac.mk)。切替の要求 (`gui_take_next_shell`) があればそれに替える。`/usr` が無ければ (`boot_usr_missing`) GUI は CUI にする。
- 案内の持ち回り: `struct gui_fallback notice` を `shell_loop_run` の中に 1 つ持ち、`loading` を呼んだ後で空にする。
- 読み込み: `exec_run_shell` を直に呼ぶ。`prepare` が 1 なら `--kcg-unavailable` を付けた CUI。
- 戻った後: `rshell_active = 0` → 表示の解放 (`shell_display_release`) → `result`。
- GUI が載らない時 (rc < 0 で例外でない): `console_text_gdc_start`・`tvram_clear` → `gui_fallback_exec` → CUI へ。例外が `GUI_FAULT_STREAK_MAX` (3) 回続いた時は `gui_fallback_exec` だけで CUI へ。
- CUI が載らない時 (rc < 0 で例外でない): 2 度目の読み込みはせず `boot_stop` で止まる (§5)。
- 載せ替えの間の待ち: `SHELL_RELOAD_DELAY` (config.h、10 tick = 100 ms) を `idle_wait_step` で待ってから `console_session_clear`。

機種に残る 3 本の中身:

| op | PC-98 (K) | PowerMac (O) |
|---|---|---|
| prepare | GUI でなければ 0。`kcg_module_ready()` が偽なら 1。`kernel_gui_shlib_ready` が偽 (中で `gui_fallback_shlib`、直列の行と画面の消去) なら 2 | GUI の時: 字形が無ければ 1、`gui_fallback_shlib` が断れば 2、CLUT が無いか表示を使えなければ案内 `GUI: display mode not supported -> CUI shell` を入れて 2。使えれば面を用意して `Loading gshell...`。GUI でないか断った時は `console_text_gdc_start` |
| loading | 前の案内の行を消す。GUI は面を用意して `Loading gshell...`、CUI は案内と `Loading shell...`、GeForce の熱の案内。末尾に直列の `[boot] exec` の行 (`boot_diag_exec`) | CUI だけ: 案内 → 救助 CD は PCI の空の口の行 → `Loading shell...` (検査が待つ行)。`BOOTSERIAL` が 1 でなければ直列の写しを止める |
| result | `boot_diag_exec` (rc・gui・streak) だけ | rc < 0 なら直列の写しを戻す |

### 3-3. 次の機種を足す時に、起動のために書く物
| 書く物 | 物理の理由 |
|---|---|
| 入口 (§3-1 の契約まで) | ファームウェアと CPU |
| `platform_boot_irq_controller` | 割り込み制御器 |
| `platform_clock_init`・`cpu_delay_us`・`cpu_loops_per_tick` | tick の源と時間の基準 |
| `platform_boot_devices` | 起動の媒体と、それを読む装置 |
| `platform_shell_ops` の `prepare`・`loading`・`result` | 文字の画面とログの出し方 |
| reserve・root_ready・display・peripherals・finish・`platform_machcfg_seed`: 必須。することが無ければ空の本体を書く | 決まった番地の DMA、root の後に読む装置、字形と面、入力と音、起動の絵、CPU ごとの既定 |

一覧に入れない物 (物理の理由が言えない): `cpu_calibrate` の口 (PC-98 の装置の口の先頭だけ)、`platform_boot_capture` (PC-98 の入口の中だけ)、PowerMac の起動時の実証 (口を持たせず、割り込みの口の頭で呼ぶ。票 §7 の 6 で診断の部品へ移せば消える)。

### 3-4. 手を入れる所の数 (形を選んだ基準)
| する事 | 手を入れる所 |
|---|---|
| 共通の初期化を足す・外す・順を変える | 1 (kernel_start.c) |
| 口を 1 つ足す | 宣言 1 + 機種の本体 |
| 止まる時の文を直す・足す | 1 (`boot_stop` の呼び手) |
| シェルが載らない時の次の手を直す | 1 |
| 機能を外した像 | ヘッダの inline 2 本 |
| root 無しの道 | 0 |
| 機種の装置の初期化を 1 つ足す | 1 (その機種の口) |
| 共通が呼ぶ口の数 | 14 (関数 11 と ops 3)、表 0 |

限界: (1) 共通の段 (子の mount・`exec_init`・サービス) をまたぐので、装置の口は 6 本より減らすと 1 本にできない。(2) 機種の側に残る行の多くは装置の立ち上げで、物理の差。(3) 試験がソースを関数の名前で切り出す所と、PowerMac の起動の文に差し込む試験は、機種の中の文に掛かる物がそのまま残る (§8)。(4) 偽の提供者で順を写す host の模型は作らない。段を足すたびに模型も直す事になるため。

### 3-5. 前後の決まり (破ると何が起きるか)
段を足す・順を変える時は、この表の行を破らない事だけを見る。「守る所」の「共通 N」は `kernel_start` の段 N。

| # | 決まり | 破ると | 守る所 | 根拠 |
|---|---|---|---|---|
| 時計 1 | PowerMac の DEC の受け口 (0x900) は `_enable` より前に置く | ファームウェアが残した DEC の例外が、受け口の無いベクタへ入る | `platform_clock_init` の中で `ppc_dec_start` | powermac/clock.c の `ppc_dec_start` の前の注釈 |
| 時計 2 | PC-98 の `cpu_calibrate` は `_enable` の後 (tick を数える)、FDC・IDE・USB・直列の待ちより前 | `cpu_delay_us` が校正前のループ数で回り、待ちが足りない (5 µs が 0.5 µs) | PC-98 の devices の口の 1 行目 | kern/kdebug/kselftest/cpu_calibrate.inc |
| 時計 3 | `wall_time_start` は RTC の登録の後 (PC-98 は `pc98_d2_bind` と `rtc_init`、PowerMac は `pm_via_prepare`)、機種の idle の登録より前 | 壁時計が RTC を読めず既定の日付になる。idle の枠 (4 本) の順が変わり、b04 の `registration` (0・2) が落ちる | 共通 3 の先頭。機種の idle の登録は devices の口の中 | `wall_time_start`、b04_boot_lifetime.py の `instrument` |
| 時計 4 | `wall_time_rebase_rtc` は PC-98 の絵 (IF=0 の区間) の後 | 絵の間に落とした tick の分、壁時計が遅れる | 共通 7 (finish の口の後) | `wall_time_rebase_rtc` (sys/kern/time/wall_time.c) |
| 時計 5 | 最初の `idle_work_run` は絵と共有ライブラリの読み込みの後 | TSC の校正 (最初の idle から 2 秒で打ち切る) が読み込みと重なって打ち切られる | 共通 7 の末尾。口の中で `idle_work_run` を呼ばない (PowerMac の 2 秒の中の呼び出しはそのまま。TSC は PC-98 だけ) | pc98/tsc_clock.c の `TSC_BOOT_LIMIT_US` |
| 時計 6 | PowerMac の `cpu_delay_us` は `pm_clock_bind` の後でだけ待つ | `bound_hz` が 0 で、待たずに戻る (止まりはしない) | `pm_boot_entry` の頭で bind | L の `pm_clock_bind` |
| メモリ 1 | PowerMac の GMAC の DMA は台帳より前に止める | ファームウェアが動かしたままの受信が、台帳が配った頁へ書く | `pm_boot_entry` の末尾 | pci_boot_memory.inc の `pci_boot_quiesce` の前の注釈 |
| メモリ 2 | 決まった番地の頁 (PC-98 の DMA の池、PowerMac の GEM の池) は台帳の直後、ほかが頁を取る前 | 先に取られ、PowerMac は `gem_dma_reserve` で止まる。PC-98 は池が作れず PCI・PCM・USB が外れる | reserve の口 (SHM・KAPI・ヒープより前) | pci_boot_memory.inc の `pci_boot_reserve`、K の `platform_boot_reserve` |
| メモリ 3 | PC-98 の低位メモリの写し (`platform_boot_capture`) は最初。低位の再利用 (`paging_reclaim_conventional`・フォント・ヒープ) より前 | 起動の情報が上書きされる。利用者は写しだけを読む | PC-98 の入口の先頭 | K の `platform_boot_capture` の前の注釈 |
| メモリ 4 | PC-98 の 16 MB 超の探り (`memory_boot_detect`) は `paging_init` の前 | 写像の範囲と台帳の大きさが、検出の前の量で決まる | PC-98 の入口 | pc98/memory.c の `memory_boot_detect` |
| 装置 1 | PC-98 の 8237 の初期化は FDC より前 | 1 MB 超への DMA が禁止のままで、FDC の転送が通らない | PC-98 の devices の口の順 | `platform_boot_devices` の `dma8237_init` の注釈 |
| 装置 2 | PC-98 の FDC・IDE は割り込みと tick が要る | 待ちが終わらない | devices の口は `_enable` の後 | `fdc_init`・`ide_detect_devices` |
| 装置 3 | PowerMac を媒体から起動した時も、`pm_ide_boot` で hdN を登録してから子を mount する | HDD が子として載らない | root_ready の口 (子の mount の前) | P の `pm_ide_boot` の呼び出し |
| 自己試験 1 | `kdebug_load` は台帳と DMA の池の後、root の後 | 部品の頁が取れない・ファイルが読めない | 共通 4 | sys/include/kdebug_resident_contract.h の `kdebug_load` |
| 自己試験 2 | 自己試験は `kdebug_load` の直後、DMA の区画を取る装置 (PC-98 の 82557・PCM・USB) より前 | PC-98 の池の試験 (同居と回収後の空きの数) が、取られた区画で落ちる | 共通 4 (root_ready の口より前) | K の `platform_boot_reserve` の `dma_pool_init` の前の注釈 |
| 自己試験 3 | 自己試験は `bootlog_save` より前、シェルより前 | `bootlog still collecting`・鍵の差し込みの項目が落ちる | 共通 4 | kern/kdebug/kselftest/bootlog.inc、kern/kdebug/selftest_kbd_inject.c |
| 表示 1 | Unicode の表は子の mount の後、display の口の前 | PowerMac は `[fb] off step=unicode` で文字の画面なしになる | 共通 4 の末尾 | `pm_console_text_start` |
| 表示 2 | 面の予約 (`gfx_boot_reserve`) は `exec_init` より前 | 連続した頁が取れず GUI の面が出ない | display の口 → 共通 5 の `exec_init` | K の `gfx_boot_reserve` の前の注釈 |
| 表示 3 | PowerMac のポインタの既定の範囲は USB (マウスの初期化) より前 | カーソルが範囲の外から始まる | display の口の末尾 (USB は peripherals) | P の `pointer_set_default_bounds` の前の注釈 |
| 表示 4 | PowerMac の絵は fsck の文の前に消す | 絵の上に fsck の問いが出て読めない | peripherals の口の末尾 | P の `platform_boot_peripherals` の末尾 (`boot_root_pending`) |
| 表示 5 | PC-98 の絵と表示の部品はサービスの後、共有ライブラリの前。起動では `gfx_prepare_backend` を呼ばない | 検査 gfx2_pegc_draw の「boot display order」 | finish の口 | tests/support/fixtures/gfx2/pc98_boot_display.c |
| exec 1 | `fd_redirect_init`・`pipe_buffer_init` → display → `exec_init` → peripherals → `boot_root_check` | fsck が要る起動で exec が無い | 共通 5〜7 | kernel_start.c の `kernel_start` |
| exec 2 | PowerMac の常駐の例外の受け口 (`pm_exec_boot`) は `exec_init` の後 | アプリの例外がシェルへ戻らず止まる | peripherals の口の 1 行目 | X の `pm_exec_boot` |
| LAN 1 | PowerMac の `idle_work_register(pm_link_service_once)` は LAN と USB を始める前 | b04 の「missing early registration」。枠が埋まると LAN は始めない (`[lan] off code=`) | devices の口 | b04 の変異 late_registration・ignore_full |
| LAN 2 | PowerMac の LAN は root の後に始める (gem.mod と設定を root から読む)。root の mount の間は直に見回らない | b04 の「LAN before root completion」 | root_ready の口 | b04 の変異 direct_before_media_root |
| LAN 3 | 2 秒の直の見回りの後に `pm_link_enable_lan` で idle の口へ渡し、その後は直に見回らない | 直の見回りと idle の見回りが重なる (b04 の「late LAN ownership」「direct LAN poll」) | root_ready の口 | b04 の変異 late_lan |
| LAN 4 | `/host` と netcd の登録は ATAPI より前 | cd0 を実物の CD が先に取り、netcd が載らない | root_ready の口 (両機種) | `pm_cd_boot` の注釈、ppc_netcd の変異 atapi_first |
| LAN 5 | PC-98 の通知の置き場 (`host_mailbox_init`) は NIC より前、USB の静止 (`pc98_usb_early_quiesce`) は 82557 より前 | NIC の link の tick が置き場なしで走る | PC-98 の root_ready の口 | `kernel_boot_e82557`、`pc98_boot_resources` |
| USB 1 | PowerMac の USB は `/host` の後、USB の見回りの開始 (`usb_shell_start`) は部品の読み込み (`usb_load`) の後 | 初期化の途中で USB の見回りが走る (b04 の「USB poll before initialization complete」「host and USB initialization order」) | root_ready → peripherals の順は共通が持つ | powermac/usb_platform.c の `pm_usb_boot` |
| USB 2 | PC-98 の USB の行は、boot.log を閉じる前に全部吐く | 起動の時の USB の行が boot.log に入らない | §11 | `usb_shell_flush_boot_log`・`shell_idle` (sys/dev/usb/usb_shell.c) |
| 入力 | PC-98 の鍵盤は devices の口 (fsck の問いより前)。PowerMac の入力の橋 (`input_bridge_boot`) は USB の部品の読み込みより前 | fsck の問いに答えられない / 鍵盤の登録先が無い | devices / peripherals | `pc98_boot_input`、powermac/usb_platform.c の `pm_usb_boot` |
| サービス | `boot_root_check` → `boot_usr_mount` → `services_boot` → finish → `shlib_init` | /usr の無いまま SQLite と FEP を始める。共有ライブラリが読めない | 共通 7 | kernel_start.c の `kernel_start` (services の段) |
| シェル 1 | `bootlog_save` はシェルを載せる直前。以後の出力は boot.log に入らない | 起動の行が欠ける | 共通 7 の末尾 | `bootlog_save` |
| シェル 2 | 自動実行 (`/etc/autoexec.bat`) はシェルが自分で読む。カーネルの起動の列に置かない | 2 度走る | userland/shell | K の autoexec の注釈 |

FDC の DMA の窓は静的な BSS で、池を使わない。ページングを先にしても番地は変わらない。

## 4. 像ごとの違い
共通のファイルは像を知らない。違いの出所は 2 つだけ: 組む時の機能の旗 (繋がらない機能はヘッダの空の inline) と、機種の口の中の `#if`。
| 像 | 扱い |
|---|---|
| PC-98 の起動 FD・導入の媒体・HDD・計測 | 同じカーネル。候補が fd0/fat か hd0/ext2 か (K の `kernel_main`) だけ。計測 (`TICK_PROBE`・`KDEBUG_MEASURE`) は仕上げの口と画面の口の中に残る |
| PowerMac の CD と救助 CD (`PPC_FD_PROFILE`、`PM_RH_BAND`=2) | 候補は RAM の像。段の数字は口の中の同じ位置。SQLite・FEP・kdebug を外した像はヘッダの空の inline |
| PowerMac の HDD 用の再リンク (`PM_PRODUCT_BOOT`、build/ppc-install-boot.mk) | 候補は APM の区画。HDD が無ければ装置の口の中で `HDD boot path` で止まる |
| link-sh | CD と同じ (root の像を持つ) |

root の像を持たない起動は無い。像が無ければ止まる (§5)。

## 5. 失敗の時の道と画面の文 (両機種で同じ)
`boot_stop(why)` は `console_printf(TATTR_RED, "FATAL: %s\n", why)` で表示する (`kprintf` は同じ関数の別名)。割り込みを許可した後は `for (;;) idle_wait_step();` (LAN を始めた後なら、そのログも出る)、前は `for (;;) _stop();`。PowerMac で端末が開く前の文は起動時の画面へ 5x7 の字で出る。

| 場面 | 画面の文 |
|---|---|
| 台帳 | `FATAL: memory setup failed` |
| KAPI の共有の頁 | `FATAL: shared user page failed` |
| 時計 (`platform_clock_init` が 0 でない) | `FATAL: clock failed` |
| root | `root: rc=<番号>` の次に `FATAL: root mount failed` |
| CUI のシェルが載らない: `exec_layout_rejected() & EXEC_REJECT_MIN_API` | `FATAL: shell.bin requires a newer kernel` |
| 同、ほかの拒否 | `FATAL: shell.bin: ABI or layout mismatch; rebuild required` と 2 行目 `  rebuild /sys (make clean && make all) and deploy it` |
| 同、拒否なし | `FATAL: shell.bin load failed` |
| GUI が載らない | `sys/kern/init/gui_fallback.c` の文を出して CUI へ |
| PowerMac の中だけの停止 | `FATAL: <名>`: `gmac_quiesce`・`hpt_in_ram`・`usb_dma_unavailable`・`usb_dma_mapping`・`gem_dma_reserve` (Q)、`mpic_init`・`no tick`・`clock_read`・`dec_rate`・`clock_rate`・`root page release`・`HDD pair page release`・`HDD boot path`・`OPNA`、配置の診断の `mapped_hole`・`high_alloc`・`high_read`・`high_free` (P) |

PC-98 の画面 (U158): 0 行目の表題とメモリ量、最下行の `FDC rc=...` の行 (FDC の失敗が実機で読めるように残す) はある。値を持つ表示は kprintf の行で、`[clock] PIT 1.9968M` か `2.4576M`、`[cpu] %uK loops/tick`、`[host] hostdrv mounted`・`mount failed`・`absent`。PowerMac の G4 の CD の段の数字 (`pm_rh_stage`) も残る。

## 6. 残す違い (ARCH_COMPAT_CONTRACT §9 に足す行)
| 項目 | PC-98 | PowerMac | 状態・理由 |
|---|---|---|---|
| kernel_start の前の入口 | BIOS の写し、GDT・IDT、ページング | OF の木と別名、HPT、実モードからの切替 | 残す (物理) |
| µs の待ちの基準 | ループを tick で校正 | タイムベース | 残す (物理)。口は `cpu_delay_us` と `cpu_loops_per_tick` (hal/time/cpu_calibrate.h)。PowerMac はループの校正が無いので `cpu_loops_per_tick` は 0 (表示の同期の GAP は空けない)。`cpu_calibrate`・`cpu_calibrate_used_fallback`・`cpu_calib_rounds`・`cpu_calib_ticks` と pc98/time/cpu_calibrate.c は PC-98 だけ |
| 画面に文と絵が出る時点 | 文は電源投入から。絵はサービスの後にまとめて | 文は `pm_boot_entry` から (5x7 の ASCII だけ)。字形を root から読んで端末が開いた後は東雲 16。`pm_boot_entry` より前は、G4 の救助 CD だけ段の数字。絵は端末が開いてから装置の初期化と重ね、その間の段の行は画面に出ない | 残す (物理)。「端末と入力」「起動の絵の色」の行に足す |
| 起動時の実証 | 無い | 割り込みの口の頭 | 未揃え (票 §7 の 6) |
| LAN の固定 2 秒 | 無い | root_ready の口の中 | 未揃え (票 §7 の 4)。段 2〜5 では動かさず、G4 の起動の後に決める |
| 相対パスの既定のドライブ・`dev_init` | 既定のまま、`dev_init` を呼ぶ | `path_set_drive` を呼ぶ、`dev_init` は呼ばない | 未揃え (偶然)。この設計では変えない |
| 監査と自己試験の続き | 共通 6 と機種の試験 | 共通 6 | 監査と初回画面確認は共通。自己試験の本体は両機種とも共通 4 |
| `sys_mem_kb` の出所 | 探りの上端そのまま | OF の `/memory` の `reg` の最終区間の上端 | 揃え済み。検査 ppc_ram_sizes が `mem` の Physical を reg の上端、RAM を登録量と照合する |
| 起動の時の USB の行 | 常駐の service の中の行は列に積み、idle で出す。finish の口で `usb_shell_flush_boot_log` も呼ぶ | 同じ列 (`sys/dev/usb/usb_shell.c`)。finish の口では呼ばない | 列は共通。service は割り込みの中でも走り、そこでは文字を出せない |
| 文字の画面の案内の消し方 | 前に出した案内の行を次の読み込みの前に消す (K の `clear_shell_warning`) | 流れる画面なので消さない | 残す (画面の作り) |

## 7. ファイルと段
段の番号は BOOT_FLOW_STUBS と票が引く。5 段とも実装済み。

| 段 | した事 |
|---|---|
| 1 PC-98 の並べ替え | 今のファイルの中で §2 の順に近づけ、ページングと台帳を装置の前へ |
| 2 PowerMac の並べ替え | 口 6 本と `pm_boot_entry` を置き、root の無い道を消し、待ちを `cpu_delay_us` に、自己試験を `kdebug_load` の直後へ |
| 3 前半を共通へ | `kernel_start` にメモリ・時計・装置の段を置き、`boot_stop`・`boot_heap_init` を足し、PC-98 にも口を書いた |
| 4 後半を共通へ | 残りの段を `kernel_start` へ移し、PC-98 の起動の表と両機種の局面の関数を消した |
| 5 シェル・文・文書 | ops を 3 本に、止まる文を `boot_stop` に、`[boot] <段>` の行、GUI の指定を cfg に |

## 8. 検査
足さない・比べない (U156)。起動の流れのために新しい検査と変異は足さない。直す前の起動の列・像・ログ・大きさとの比べもしない。確かめ方は 3 つだけ: (1) 両機種が組める (`make all` と `make ARCH=ppc PLATFORM=powermac all`、残る像の全部)、(2) 今ある検査のうち触った物、(3) 起動の受入。順の正しさは (2) の起動の検査と (3) で見る。変異の一覧の正は `tests/registry.toml`。

| 検査 | 起動のソースのどこに掛かっているか |
|---|---|
| b04_boot_lifetime の変異 (P に 5 本) | `direct_lan_before_usb` (`pm_usb_boot` の行)、`late_registration`、`late_lan`、`ignore_full`、`direct_before_media_root` (`    return start_media_root(info);`)。`late_registration`・`late_lan` は後の口に効く `#define` を差し込むので、口の関数は P の中で呼ばれる順に並べる |
| b04 の差し込み (tests/system/b04_boot_lifetime.py の `instrument`) | P の `int platform_boot_devices(void)` の前、`boot_token_get` の行の後、`[fb] full_rc=` の行の前、2 秒の輪の末尾、`apply_machine_config();` の前、`pm_hostfs_boot`・`pm_usb_boot`・`pm_snd_boot` の行。ほかに link_platform.c など |
| b04_boot_peer の変異 `no_hostfs` | P の `pm_hostfs_boot` の行 |
| ppc_netcd の変異 2 本 | `double_start` (`pm_hostfs_boot` の行)、`atapi_first` (root_ready の口の `pm_hostfs_boot`・`pm_ide_boot`・`pm_cd_boot` の 3 行) |
| tests/support/ppc_fixture.py の `diagnostic_media`・`hfs_cancel_media` (ppc_ata_guest・ppc_hfs_cancel) | P の `void platform_boot_finish` の前、`    int heap_ok = heap`、finish の口の `    boot_splash_end();` |
| ppc_dma_pool | P の `lan_started = pm_lan_start(&lan_boot) == LAN_OK;`・`pm_usb_boot(info->tb_hz);`・include、Q の 2 行、`kernel_start.c` の `kmalloc_init(P2V(heap_pfn * PAGE_SIZE), PLATFORM_KHEAP_ARENA_BYTES);`、`FATAL: (\w+)`、fixtures/ppc_dma_pool.inc の `boot_stop` |
| gfx2_draw_abi | `kernel_start.o` の組み方の引数を読む |
| pcm_boot_order | K を `void platform_boot_peripherals(void)` で切る。`kernel_start.c` の `platform_boot_peripherals();` の後の `soft_opna_register`。K の変異 2 本 |
| gfx2_pegc_draw | K の `void platform_boot_finish(void)` から kernel_gfx_config.inc の include の手前まで、`pc98_shell_loading`〜`pc98_shell_result`、`shell_loop.c` の `shell_display_release`。fixtures/gfx2/pc98_boot_display.c が `platform_boot_finish` を呼ぶ。変異 `pegc_boot_prepare` |
| input_exec_entry | fixtures/input_policy/loader.py が K か O を取り込み、橋は `shell_loop_run(&platform_shell_ops)`。loader.c が ops 3 本を作り直し、`boot_stop` の代役を持つ |
| shell_switch_gate・gfx_powermac_shell の代役 | fixtures/shell_switch/gate.c の `platform_shell_ops` と `boot_stop`、tests/support/gfx_powermac_shell.c の `&platform_shell_ops`。gfx_powermac_shell の変異 2 本は O |
| ppc_ram_sizes・ppc_fb_band・ppc_link_session | P の `sys_mem_kb = ...` の式、P の `pm_rh_bind` の行 (`bind`)、X の 2 本と O の `fault_restart` |
| console_text.c・usb_platform.c・ほかの機種のファイル | gfx2_of_session・gfx2_of_dac・ppc_fb_band (T)、ppc_fb_band・input_work_context (usb_platform.c)、ext2_format_shell_more (loop_boot.c)、ppc_bulk_vfs (hostfs_boot.c)、ppc_cpu・ppc_g4_boot (E) |
| ppc_usb_lan・input_policy_abi・xgip_host | 機種の中の行 |
| 固定の一覧 | registry.toml の sources、tools/source_roots.py、build/sources/ownership.mk、build/kdebug.mk、tools/ci/replay/move_map.json (起動のソースを足す・消す時) |

検査の文が読む行 (`Loading shell...`・`[boot] root rc=0 registered=1 `・`[boot] root owner_before=`・`[boot] root hd0 mount/path rc=`・`MACHCFG powermac`・`MACHCFG HID0`・`[lan] off`・`[lan] state=1 link=0`) は文を変えない。

起動の受入: 起動の流れのための項目は足さない (tools/guest_acceptance.yaml、要否は `tools/ci/land_gate.py --needs-boot`)。両機種で同じ手順で、利用者の入口から電源投入 → シェルの入力待ち → `ver` → CUI と GUI の行き来。PC-98 は NP21/W の FD・HDD、PowerMac は QEMU の CD・HDD。各段の候補で、上の条件で要る時に行う。

## 10. 実機と、確かめていない事
PC-98 の並べ替えは、実機 PC-9821Ra266 をリモートの更新 (HDD 起動) で確かめる。FD からの起動は要らない (初期化の順は HDD 起動でも通る。FD だけの道は NP21/W で見る)。**照合待ち**。

確かめていない事 (実装の段で確かめ、違えば PM に返す。この文書と票に確かめた記録が無いので、8 項目とも照合待ち):
1. PowerMac の時計の読みが、PCI の列挙と tick の実証の前でも通る事 (`pm_via_prepare` は `platform_clock_init` の中で先に済む)。照合待ち。
2. PowerMac の自己試験を文字の画面より前で回した時に、画面に関わる項目 (`con_sink_render_gate` ほか) が通る事。通らなければ、その項目だけを「画面が無ければ飛ばす」にする (位置は動かさない)。照合待ち。
3. PC-98 で `vfs_devname("/")` が `boot.root_dev` と同じ名前を返す事。IDE の初期化が DMA の池を使わない事。照合待ち。
4. PowerMac の `cpu_delay_us` で ATAPI の待ちが段 2 の前より短くなる (多めに待っていた分が無くなる) が、G4 の実物の CD で足りる事。QEMU では待ちの長さは効かない。照合待ち。
5. `usbp_udelay` を共通の `sys/dev/usb/usb_load.c` に置いて、層の検査 (include_layers・link_layers) が通る事 (`hal/time/cpu_calibrate.h` を読む)。`sync_bind.c` → `cpu_loops_per_tick` → L の線も同じ検査に掛かる (ownership.mk の 1 行で通る見込み)。照合待ち。
6. PowerMac で `exec_init` を USB の前、共有ライブラリをサービスの後にした時の頁の取り方。照合待ち。
7. MPIC を時計の前にしても起動のログの行が増えない事 (読んだ限り、成功の時に出るのは `VIA kind=` の 1 行だけ)。行の順を読む検査があるかは全部は見ていない。照合待ち。
8. 起動 FD の像が溢れない事、PC-98 の校正を割り込み許可の直後から devices の口の頭へ動かしても値が同じ事 (間に入るのは `path_init`・`wall_time_start` だけ)。照合待ち。

## 11. 段 3・4 で決めた事
- `services_boot` の空の inline: `sys/kern/sqlite_engine.h` が頭で `sys/kern/exec/exec_hooks.h` を読み、`#if OS32_HOOK_KAPI_DB` なら宣言、でなければ `static inline void services_boot(void) {}`。`sqlite_engine.c` は SQLite のある像だけが組む (`sys/conf/features/sqlite.mk`) ので、定義と重ならない。旗は両機種とも build/select.mk が build/sources/hooks.mk を読んで決め、全ファイルに渡る。
- `kdebug_load` の宣言と空の inline: 共通が読める契約の `sys/include/kdebug_resident_contract.h` に置き (層の規則 R3)、`#if defined(PM_LOAD_KDEBUG) && !PM_LOAD_KDEBUG` の時だけ空 (旗を渡さない PC-98 は宣言のまま)。
- 起動の時の USB の行: 口は足さない。PC-98 の `platform_boot_finish` の末尾で `usb_shell_flush_boot_log` を呼ぶ (それまでに積んだ行と `[usb] tick ...` の 1 行)。その後に積まれた行は、`shell_idle` (sys/dev/usb/usb_shell.c) が末尾で 1 行吐き、boot.log が開いている間は残りも全部吐くので、共通の `idle_work_run()` (boot.log を閉じる直前) で出る。閉じた後は 1 回の idle に 1 行。
