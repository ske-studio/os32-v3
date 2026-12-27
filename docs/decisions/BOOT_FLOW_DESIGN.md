# カーネルの起動の流れを両機種で 1 本にする — 確定稿 (票 TASK_PPC_ALIGN_X86 §7 の 18)
> 状態: **確定 (2026-12-27)**。ユーザーの答え待ちは無い (§10)。
> ユーザーの決定 (2026-12-27): 起動の流れを両機種で 1 本にする件に「なるべく機種依存のない形で。」。検査は「検査も前との比較をせず、増やさない」。
基準は 373dd44a4。file:line はこの版。前提: kboot-core・kboot-sh・PLN1 はこの実装の前に無い。残る像は PC-98 (FD・HDD)、PowerMac の powermac (CD・HDD 用の再リンク) と link-sh。診断の像 link と neg1 は**消す前提** (票 17 の片付けで消す。os32powerpc と合意済み、2026-12-27)。 目的 (ユーザー 2026-12-27): 動作ではなくソースを 1 本にし、**手を入れる所を減らす**。形は「段を足す・順を変える・直す時に何か所触るか」で選んだ (§3-4)。 形: 起動の順は `sys/kern/init/kernel_start.c` だけが持つ。機種は (a) 入口 (b) 物理の理由がある口だけを書く。口は両機種とも必ず書く関数で、共通が直に呼ぶ。弱い既定・機種ごとの表・登録・空の実装は置かない。機能を外した像で無くなる `kdebug_load` と `services_boot` だけは、機能の旗でヘッダの空の inline にする。
## 1. 今の起動の順 (同じ役目を横に)
PC-98 は `sys/platform/pc98/` の kernel.c (K)・kernel_boot_cpu.inc (C)・kernel_boot_memory.inc (M)・boot.c (B)。PowerMac は `sys/platform/powermac/` の kernel_boot.c (E)・ppc_kernel.c (P)・root_boot.c (R)・exec_boot.c (X)。
| 役目 | PC-98 | PowerMac | 違いの種類 |
|---|---|---|---|
| 引継ぎの写しと CPU の表 | K:152-168 (kstack・bind・capture・detect)、C:28-38 GDT・TSS・IDT | E:469-574 (OF の木と別名)、E:386-409 PVR・ベクタ・セグメント・HPT・detect | 物理 (BIOS / OF、CPU) |
| ページング | M:36-45 (**root の後**) | E:410-411 (**共通の入口の前**) | 位置は PowerMac が物理 (MMIO は変換が要る)。PC-98 が遅いのは偶然 |
| ログの出口 | TVRAM は初めから。C:6-24 | P:344-353 ESCC・stream・LAN | 物理 |
| 台帳・SHM・KAPI の頁 | M:48-59 | pci_boot_memory.inc:18、P:377-392 | 同じ。順だけ偶然に違う |
| 決まった番地の DMA の頁 | M:63-72 dma_pool_init | pci_boot_memory.inc:4-34 (GMAC を止める・GEM・USB) | 中身は物理 (装置) |
| ヒープ | K:196 固定 192 KiB (台帳の前) | P:397-403 台帳から 1 枚、無ければ固定 | 大きさは字形が常駐のため (票 §7 の 9 まで) |
| 起動時の実証 | 無い (kdebug の自己試験 M:75) | P:404-439 ヒープ・SHM・トラップ | 偶然 (票 §7 の 6) |
| 割り込み制御器と時計 | C:44 PIC (ページングの前)、C:50-63 検出・DMA・PIT・線を開ける | P:443-447 bind・init・DEC・VIA、P:449-452 MPIC (時計の後) | 中身は物理、順は偶然 |
| 割り込み許可 | C:67 (校正の前)、kernel_start.c:8 で 2 度目 | kernel_start.c:8 | 偶然 |
| 待ちの基準 | C:68 cpu_calibrate | P:505-547 自己 IPI・tick・速さの実証 | 物理 (ループの校正 / タイムベース) |
| 装置と FS の登録 | K:173-192 (B の 11 点の表) | P:552-573、R:30-59 | 物理 (FD・IDE・BIOS / OF・APM) |
| root の mount | K:210-215 | R:51・R:60 (kern/init/boot_root.c:28) | 候補は物理、mount は同じ |
| 設定 (machcfg)・壁時計 | K:171・218-219、K:222 (root の後) | E:395、P:595-596・484-486、P:557 (root の前) | 同じ。壁時計の位置は偶然 |
| root の後の装置 | M:80-91・99-101 (netcd・LAN・CD・字形) | P:609-661 (LAN・/host・CD・loop) | 中身は物理 |
| kdebug・子の mount・Unicode | M:73-76・92-97 | R:73-75、P:659、console_text.c:86 | 同じ |
| 文字の画面・面の予約 | K:232-240 | P:666 (console_text.c:84-121) | 中身は物理。予約の位置は同じ (exec の前) |
| exec の用意 | K:227-251 (周辺の前) | X:54-61 (サービスの後。fsck の時だけ前) | 偶然 |
| 入力・音・NIC・USB | B:50-64 (早い)、K:256-279 | P:668-684 | 中身は物理 |
| fsck・/usr・サービス | K:298-300 | P:697-706 | 同じ。PowerMac の順は絵のため |
| 起動の絵 | K:311 サービスの後にまとめて | P:666 で出し P:700・709 で消す | 物理 (実ラスタは前景で回す) |
| 共有ライブラリ・boot.log | K:323、K:332-334 | X:59、P:710-711 | 同じ。共有ライブラリの位置は偶然 |
| シェル | K:483-495 → kern/init/shell_loop.c:10 | P:712 → 同じ | ループは共通。ops 7 本が 2 重 |
| 止まる時 | K:212、M:49・57、kernel_shell_fdd.inc:8-23 | P:116 kboot_stop、shell_loop_ops.c:109 | 偶然 (5 か所) |

順を入れ替えると壊れ得る依存:
| 依存 | 根拠 | この設計での守り方 |
|---|---|---|
| PC-98 の低位メモリの読み | 利用者は写しを読む (`platform/pc98/clock.c:9`・`input/kbd.c:130`・`memory.c:48`) | capture (K:160) を入口の先頭のまま。再利用 (`kern/mm/paging_boot.inc:210`) は入口の中 |
| 16 MB 超の書き込みの探り | `platform/pc98/memory.c:40-75` は P2V_BOOT、ページングの前 | detect を入口のページングの前のまま |
| FDC の DMA の窓 | 静的な BSS (`dev/block/fdc.c:70-87`)、池を使わない (fdc.h:255) | ページングを先にしても番地は同じ |
| 8237 の初期化は FDC より前 | B:40-48 | PC-98 の装置の口の先頭へ |
| FDC・IDE は割り込みと tick が要る | B:70 | 装置の口は許可の後。校正は装置の口の先頭 |
| 面の予約は exec の大きな確保より前 | K:235-244 | 画面の口 → exec_init |
| 自己試験は DMA の区画を取る装置より前 | M:60-76 | kdebug_load の直後、root の後の口の先頭で自己試験 |
| PowerMac は DEC の受け口を許可より前、GMAC の DMA を台帳より前に止める | P:441-445、pci_boot_memory.inc:1-10 | 時計の口は許可の前。DMA は入口の契約に入れる (§3-1) |
| PowerMac の絵は fsck の文の前に消す | P:697-702 | PowerMac の周辺の口の末尾で消す |
| 絵の IF=0 の区間の後で壁時計を取り直す | K:325-326 | 仕上げの口 → wall_time_rebase_rtc |
| 導入先の区画は子の mount に載せない | partition_view.c:161-163、kernel_mount_children.h:48。載ると install が断る (install_target.c:168・install_backend.c:144) | `pm_media_disks` は子の mount の後、画面の口の先頭 |
## 2. 共通の起動の順 (`sys/kern/init/kernel_start.c` の全部、8 段)
```c
void kernel_start(u32 mem_kb)
{
    machcfg_begin(platform_machcfg_seed());
    /* 1 メモリ (割り込み禁止) */
    if (!memory_boot_init(mem_kb)) boot_stop("memory setup failed");
    platform_boot_reserve();
    shm_init(); exec_kapi_init();
    if (ring3_trampoline_init() || paging_boot_user_shared(exec_tramp_page_addr(), 2))
        boot_stop("shared user page failed");
    boot_heap_init();
    /* 2 割り込みと時計 */
    platform_boot_irq_controller(); irq_topology_check();
    if (platform_clock_init(TICK_IRQ_HZ)) boot_stop("clock failed");
    _enable();                           /* 割り込みを許可するのはここだけ */
    /* 3 装置と root → `/` が読める */
    path_init(); path_set_device_validator(dev_name_present);
    wall_time_start();
    if (platform_boot_devices()) boot_stop("root mount failed");
    machcfg_load_root();
    /* 4 root の後 */
    legacy_init(); kdebug_load();
    platform_boot_root_ready();
    kernel_mount_children(vfs_devname("/"));
    unicode_file_load();
    /* 5 画面と exec */
    fd_redirect_init(); pipe_buffer_init();
    platform_boot_display();
    exec_init();
    /* 6 周辺 */
    platform_boot_peripherals(); soft_opna_register();
    /* 7 サービス */
    boot_root_check(); boot_usr_mount(); services_boot();
    platform_boot_finish();
    shlib_init(); wall_time_rebase_rtc();
    idle_work_run(); bootlog_save();     /* TSC の校正は最初の idle から 2 秒。絵と読み込みの後に */
    /* 8 シェル (戻らない) */
    shell_loop_run(&platform_shell_ops);
}
```
- 同じファイルに置く新設は 2 本。`boot_stop(why)`: `FATAL: <why>` を 1 行出して止まる (§5)。`boot_heap_init()`: P:397-403 と K:196 を 1 本に。`PLATFORM_KHEAP_ARENA_BYTES` が 0 なら固定の KHEAP。
- `services_boot` は先頭を `if (services_stage != SERVICES_ROOT_READY) return; services_stage = SERVICES_UNICODE;` にし、M:94・95・97 と P:704-707 の `#if` と代入を消す (ROOT_READY は列挙の先頭 = 初めの値)。`sqlite_engine.h` は `#if OS32_HOOK_KAPI_DB` で宣言、無ければ空の inline。 `module.h` の `kdebug_load` も同じ形で、`#if defined(PM_LOAD_KDEBUG) && !PM_LOAD_KDEBUG` の時だけ空にする (今ある旗。渡さない PC-98 は宣言のまま)。
- 消す呼び出し: `ime_init()` (K:256。カーネル側の実体は空)、`boot_token_init()` (K:279・P:553。`boot_token_get` が初回に作る)、boot_irq.c:7 と P:451 の `irq_topology_check`、K:270 と P:677 の `soft_opna_register`、E:395 の `machcfg_begin`、B:70 の `_enable`。 boot_root.c の `boot_root_mount(image)`・`boot_root_start` は呼び手が無いので消す。`boot_root_start_registered` の出力引数 `registered` も消し、`pm_root_release` には 1 を渡す (mount の失敗は停止になり、解放に来るのは成功した時だけ)。
## 3. 機種の口
### 3-1. 入口の契約 (機種が `kernel_start(mem_kb)` を呼ぶ前に満たす)
C が走る。例外の入口が生きている。カーネルの写像でページングが有効。割り込み禁止。kprintf の出口が開いている。ファームウェアが残した DMA は止めてある。引継ぎは機種が写し終えている。
| 機種 | 入口の中の順 |
|---|---|
| PC-98 `kernel_main` (K:138) | kstack_hw_init → pc98_boot_bind → platform_boot_capture → memory_boot_detect (戻り値を `sys_mem_kb` と `mem_kb` に) → 画面を消して表題 → arch_boot_segments・exception_stack・vectors → paging_init → paging_reclaim_conventional → kcg_init → arch_boot_after_paging → kernel_start |
| PowerMac `ppc_kernel_real_start` (E:379) | 今のまま (E:386-411、E:395 を除く。E:409 の戻り値を `sys_mem_kb` に入れ、P:385 の式を消す) の後ろに P:341-363 (ログの出口・引継ぎの報告) と pci_boot_memory.inc:4-17 (GMAC を止める) を足して kernel_start(16384)。実モードの部分は 1 行も動かさない |

入口を 1 本にしない理由: 表を作る順とページングを始める時点は CPU とファームウェアで決まる。PowerMac の実モードの順は G4 の実機で調べている最中で、共通から呼ぶ形にすると実機でしか分からない順の変更になる。両機種とも 10 行ほどで、段を足す時に触る所ではない。
### 3-2. 口の一覧 (共通が呼ぶ物)
「必須」= 両機種とも本体を書く。することが無ければ空の本体 (今の 2 機種はどの口にも中身がある)。
| 口 | 新旧 | 呼ばれる時 (割り込み・メモリ・画面とログ) | 戻り値・失敗 | PC-98 の中身 | PowerMac の中身 |
|---|---|---|---|---|---|
| `platform_machcfg_seed()` | 既存 (include/machcfg_contract.h:12)・必須 | 禁止・台帳なし・ログ可 | seed | platform/pc98/machcfg.c:5 | platform/powermac/machcfg.c:25 |
| `platform_boot_reserve()` | 新設・必須 | 禁止・台帳が立った直後、ほかが頁を取る前 | なし。足りなければ中で `boot_stop` | M:63-72 | pci_boot_memory.inc:19-34、P:370-373 |
| `platform_boot_irq_controller()` | 既存 (include/platform_boot.h:5)・必須 | 禁止・ヒープあり | なし | boot_irq.c:7 の pic_init (カスケードを開けるのもここ) | P:404-439 の実証 → P:449-452 (mpic.c:105 は中へ) |
| `platform_clock_init(hz)` | 既存 (hal/time/clock_source.h:5)・必須 | 禁止 | 0 / 負で `boot_stop` | clock_source.c:57 に検出 (boot_irq.c:8) と tick の線 (boot_irq.c:11) を入れる。末尾に `rtc_init()` (B:207) | clock.c:60 に P:443-447 を入れる |
| `cpu_delay_us(us)` | 既存 (hal/time/cpu_calibrate.h:40)・必須。PowerMac は新しい実装 | いつでも (禁止でも) | なし。上限 100 ms | time/cpu_calibrate.c:134 | clock.c:38 の read_tb と bound_hz で数える |
| `platform_boot_devices()` | 新設・必須 | 有効・ヒープと台帳あり・VFS は空 | 0 = 成功 (`/` が載った)、ほかは root の mount の失敗。装置や root の像が無い時は中で `boot_stop` | 先頭で `cpu_calibrate` と C:69-81。B:40-184 (path の 2 行と B:70 を除く。表をやめ直に呼ぶ)、K:180・189-192・206-215、B:257-266 | 先頭で P:505-547。P:552-606 (時計・boot_token・machcfg の呼び出しを除く) と `pm_root_boot` (R:28-77 から path_init・検証の登録・kdebug_load を除く。書込みの許可 R:52、fatx R:63-66、`path_set_drive` R:69 は残す)。staging の返却と KBOOT ROOT の行もこの中 (行は `pm_root_release` の直後) |
| `platform_boot_root_ready()` | 新設・必須 | `/` と設定が読める。子の mount の前 | なし。任意の装置は落として続ける | 先頭に自己試験の 2 行 (M:75-76)、続けて K:219、B:186-200、M:19-30・80-91・99-101 | **1 行目が `apply_machine_config()`** (P:458-467)、続けて P:608-658。`pm_media_disks` は入れない |
| `platform_boot_display()` | 新設・必須 | Unicode 読み込み済み・exec の前 | なし。出せなければ文字の画面なしで続ける | boot_serial.inc:5、kernel_gfx_config.inc:3、K:239 の gfx_boot_reserve、末尾に `kaudit_boot_pages()` | **先頭で `pm_media_disks()`**、console_text.c:84 (:86 は共通へ)、P:666-672 |
| `platform_boot_peripherals()` | 新設・必須 | exec が使える・サービスの前 | なし | 先頭に `kaudit_post_exec()` → `selftest_post_exec` → `selftest_post_unicode` (K:247-251 の順のまま)、続けて K:263-278 | X:60、P:673-684 (P:677 を除く)、末尾に「fsck が要る時は絵を消す」(P:697-700) |
| `platform_boot_finish()` | 新設・必須 | サービスの後・共有ライブラリの前 | なし | K:301-320 | P:709 |
| `platform_shell_ops` | 既存の型 (include/shell_loop.h:4) を 7 → 3 本に | シェルを載せる度 | — | K:362-442 | shell_loop_ops.c:32-85 |

監査と自己試験は票 6 で PowerMac にも入れる時に共通へ移す。PowerMac の口は ppc_kernel.c に置く (HDD 用に組み直すのは ppc-install-boot.mk:4-5 の 6 本だけで、`PM_PRODUCT_BOOT` はそこでしか効かない)。
シェルの ops: `prepare(gui, &notice)`・`loading(path, gui, &notice)`・`result` の 3 本を残す。3 本とも必須 (字形の出所、文を置く桁、ログの出口が物理で違う)。`gui_default`・`run`・`failure`・`delay_clear` は shell_loop.c へ移す (K:357-360・452-481 と shell_loop_ops.c:23-30・87-111 が同じ役目)。案内の持ち回り (K:351-352 と shell_loop_ops.c:21) も shell_loop.c の 1 つにする。`result` の中の表示の解放 (K:447-448、shell_loop_ops.c:95-96) は shell_loop.c へ移し、機種には診断の出力だけを残す。CUI のシェルの 2 度目の読み込み (kernel_shell_fdd.inc:4) と `SYS_SHELL_BIN_FDD` は消す (config.h:21-22 は同じパス)。
時計の口: `cpu_delay_us` は両機種に置ける。PowerMac には同じ待ちが 2 つある (`usbp_udelay` usb_platform.c:242、`pm_atapi_delay` ide_boot.c:18)。これを `cpu_delay_us` 1 本にし、`usbp_udelay` (PC-98 は usb_config.c:22) は共通の 1 行、`atapi_bus_delay` (platform_atapi_bus.h:7) は両機種とも `cpu_delay_us` を指す。自己試験の time_now (kern/kdebug/kselftest/time_now.inc:42) はそのまま PowerMac で組める。`cpu_loops_per_tick` と `cpu_calibrate_used_fallback` は PC-98 だけに残す (ループを校正する機種にしか意味が無い)。 定数: `TICK_IRQ_HZ` (include/memmap.h:375 の PIT_IRQ_HZ を改名。PM_DEC_HZ は arch/ppc/ppc_trap.h:25 で同じ 1000)、`PLATFORM_KHEAP_ARENA_BYTES` (新設、各機種の platform_memory_desc.h。PC-98 は 0)。
### 3-3. 次の機種を足す時に、起動のために書く物
| 書く物 | 物理の理由 |
|---|---|
| 入口 (§3-1 の契約まで) | ファームウェアと CPU |
| `platform_boot_irq_controller` | 割り込み制御器 |
| `platform_clock_init`・`cpu_delay_us` | tick の源と時間の基準 |
| `platform_boot_devices` | 起動の媒体と、それを読む装置 |
| `platform_shell_ops` の `prepare`・`loading`・`result` | 文字の画面とログの出し方 |
| reserve・root_ready・display・peripherals・finish・`platform_machcfg_seed`: 必須。することが無ければ空の本体を書く | 決まった番地の DMA、root の後に読む装置、字形と面、入力と音、起動の絵、CPU ごとの既定 |

一覧から消した物 (物理の理由が言えない): 3 局面 (kern/init/kernel_start.h:15-20)、`platform_boot_clock_detect`・`platform_boot_irq_start` (時計の口の中へ)、`platform_boot_capture` (PC-98 の入口の中だけ。PowerMac の boot_capture.c は呼び手が無い)、`cpu_calibrate` の口 (PC-98 の装置の口の先頭だけ)、PC-98 の 11 点の表 (boot_platform.c/h)、ops 4 本、`pm_exec_boot`・`pm_loop_boot` の呼び順、PowerMac の起動時の実証 (口を持たせず、割り込みの口の頭で呼ぶ。票 §7 の 6 で診断の部品へ移せば消える)。
### 3-4. 手を入れる所の数 (形を選んだ基準)
| する事 | 今 | この設計 |
|---|---|---|
| 共通の初期化を足す・外す・順を変える | 2〜4 (K か M、P か X) | 1 (kernel_start.c) |
| 口を 1 つ足す | 2〜3 | 宣言 1 + 機種の本体 (弱い記号・own の行は 0) |
| 止まる時の文を直す・足す | 5 | 1 (`boot_stop` の呼び手) |
| シェルが載らない時の次の手を直す | 3 (shell_loop.c・K・shell_loop_ops.c) | 1 |
| 機能を外した像 | P の `#if` (47 か所、うち像の旗 30) と absent の差し替え | ヘッダの inline 2 本 |
| root 無しの道 | P に 4 か所 (475・651・696・716) | 0 |
| 機種の装置の初期化を 1 つ足す | 1 (その機種) | 1 (その機種の口) |
| 共通が呼ぶ口の数 | 22 (3 局面・platform_boot.h 4・boot_cpu.h 4・時計 3・seed・ops 7) と PC-98 の表 11 点 | 13 (上の表の関数 10 と ops 3)、表 0 |
| 起動のソースの行 (見込み) | 共通 115・PC-98 1,135・PowerMac 1,042 (入口 E の 574 は別) | 共通 約 280・PC-98 約 750・PowerMac 約 820 |

正直に書く点: (1) 口は 6 本新設する。どれも両機種に中身があり、口を減らすと共通の段 (子の mount・exec_init・サービス) をまたぐので 1 本にできない。(2) 機種の側の行は 3 割ほどしか減らない。残りは装置の立ち上げで、物理の差。(3) 試験がソースを関数の名前で切り出す 5 か所 (§8) は数が減らない。範囲が口 1 つに狭まり、共通の呼び出しの代役が要らなくなるだけ。PowerMac の起動の文に差し込む試験 (約 20 か所) も、機種の中の文に掛かる物はそのまま残る。(4) 偽の提供者で順を写す host の模型は作らない。段を足すたびに模型も直す事になるため。
## 4. 像ごとの違い
共通のファイルは像を知らない。違いの出所は 2 つだけ: 組む時の機能の旗 (繋がらない機能はヘッダの空の inline) と、機種の口の中の `#if`。
| 像 | 扱い |
|---|---|
| PC-98 の起動 FD・導入の媒体・HDD・計測 | 同じカーネル。候補が fd0/fat か hd0/ext2 か (B:257-266) だけ。計測 (TICK_PROBE K:307-314、KDEBUG_MEASURE kernel_gfx_config.inc:26) は仕上げの口と画面の口の中に残る |
| PowerMac の CD (powermac、PPC_FD_PROFILE、PM_RH_BAND=2) | 候補は RAM の像。段の数字 (P:342-347・454・549・664) は口の中の同じ位置。SQLite・FEP・kdebug を外した像はヘッダの空の inline |
| PowerMac の HDD 用の再リンク (PM_PRODUCT_BOOT、build/ppc-install-boot.mk) | 候補は APM の区画。HDD が無ければ装置の口の中で `boot_stop("HDD boot path")` (P:602) |
| link-sh | CD と同じ (root の像を持つ) |
| link・neg1 | 無い (消す前提、票 17 で消す)。失う物は、root の無い LAN だけの起動と、わざと例外で止める試験 (P:423-429) |
## 5. 失敗の時の道と画面の文 (両機種で同じ)
`boot_stop(why)`: kprintf と、文字の画面が別の機種は console_printf にも (`kern/init/boot_fsck.c:13-16` と同じ書き方で) `FATAL: <why>` を出す。割り込みを許可した後は `idle_wait_step` で居続け (LAN を始めた後なら、そのログも出る)、前は `_stop`。
| 場面 | 今 | 後 (両機種) |
|---|---|---|
| 台帳・KAPI の頁 | `[MEM] bootstrap/stage failed; boot halted`・`[MEM] shared USER boot failed; boot halted` / `FATAL kboot memory_boot_init`・`KAPI trampoline` | `FATAL: memory setup failed`・`FATAL: shared user page failed` |
| 時計 | 無い / `FATAL kboot clock_init` | `FATAL: clock failed` |
| root | 桁 (23,3) に `root panic` / `FATAL kboot HDD root`、RAM の像は黙って LAN の待ち | `FATAL: root mount failed` |
| CUI のシェルが載らない | `FATAL: shell.bin load failed` ほか 2 種 (kernel_shell_fdd.inc:8-23) / `Cannot load /sys/shell.bin` | PC-98 の 3 種。案内は 2 行目まで (NHD・FD を名指す 3 行目は消す) |
| GUI が載らない | 両機種とも kern/init/gui_fallback.c | 変えない |
| 機種の中だけの停止 (MPIC・DEC・GMAC・HDD の区画) | `FATAL kboot <名>` | `FATAL: <名>` (`kboot_stop` P:116 を消す) |
## 6. 残す違い (ARCH_COMPAT_CONTRACT §9 に足す行)
| 項目 | PC-98 | PowerMac | 状態・理由 |
|---|---|---|---|
| kernel_start の前の入口 | BIOS の写し、GDT・IDT、ページング | OF の木と別名、HPT、実モードからの切替 | 残す (物理) |
| µs の待ちの基準 | ループを tick で校正 | タイムベース | 残す (物理)。口は同じ |
| 画面に文と絵が出る時点 | 文は電源投入から。絵はサービスの後にまとめて | 文は字形を root から読んだ後 (G4 の CD は段の数字)。絵はそこから装置の初期化と重ねる | 残す (物理)。「端末と入力」「起動の絵の色」の行に足す |
| 起動時の実証と LAN の 2 秒 | 無い | 割り込みの口の頭と root の後の口の中 | 未揃え (票 §7 の 4・6) |
| 相対パスの既定のドライブ・`dev_init` | 既定のまま、B:133 | R:69、呼ばない | 未揃え (偶然。PC-98 で `path_set_drive`、PowerMac で `dev_init` を呼んでよいかは確かめていない。この設計では変えない) |
| 監査と自己試験 | PC-98 の口の中 | 無い | 未揃え (票 6) |
## 7. ファイルと段
5 段。1 段は半日〜1 日。各段の後に両機種が起動する。振る舞いが変わるのは 1・2・5、3・4 は移動。ファイルを消すのと一覧の更新は、最後の呼び手を消す段で行う (片付けだけの段は置かない)。検査の直しは §8 のうち、その段で触る物。
| 段 | する事 | 触るファイル | 待つ物 | この段が読む節 |
|---|---|---|---|---|
| 1 PC-98 の並べ替え | 今のファイルの中で §2 の順に。ページングと台帳を装置の前へ、ヒープを台帳の後へ | K・C・M・B・clock_source.c・boot_irq.c | 無し。後で実機 (§10 の 2) | §1、§2、§3-1、§3-2 の PC-98 の列、§10 の未確認 3・4 |
| 2 PowerMac の並べ替え | exec_init を周辺の前、共有ライブラリを後、MPIC を時計の前。待ち 2 本を `cpu_delay_us` に。`sys_mem_kb`。呼び手の無い boot_capture.c を消す | P・X・R・E・console_text.c・clock.c・usb_platform.c・ide_boot.c・platform_atapi_bus.h・usb_config.c | 票 17 の像の片付け。1 と並行可 | §1、§2、§3-1、§3-2 の PowerMac の列と「時計の口」、§4、§8 の b04 の行、§10 の未確認 1・2・5 |
| 3 前半を共通へ | §2 の 1〜3。`platform_boot_machine` だけ消し、残りは両機種の `platform_boot_services` の頭へ。`_enable` を 1 回に。`boot_stop`・`boot_heap_init`、定数 2 つ、boot_root.c の 2 本を消す | kernel_start.c/.h・boot_root.c/.h・K・B・C (消す)・P・E・R・memmap.h・各機種の platform_memory_desc.h | 1・2 | §2、§3-1、§3-2 の seed〜devices の行と「定数」、§5 |
| 4 後半を共通へ | §2 の 4〜7。services・run の 2 局面、PC-98 の 11 点の表を消す。ヘッダの inline 2 本 | kernel_start.c・sqlite_engine.c/.h・module.h・K・B・M (消す)・boot_platform.c/h (消す)・P・X・loop_boot.c | 3 | §2 と下の箇条書き、§3-2 の root_ready〜finish の行、§4、§8 の「段 4」 |
| 5 シェル・文・文書 | ops を 3 本に、止まる文、画面の行、GUI の媒体の旗を cfg へ、文書 (kernel_start.md・ARCH_COMPAT §9・PORT_FLOW §2-1 に §3-3 の一覧) | shell_loop.c/.h・gui_fallback.c・K・kernel_shell_fdd.inc (消す)・shell_loop_ops.c・config.h・ppc-powermac.mk・ppc_gui_media.py・文書 | 4、§10 の 1 | §3-2 の「シェルの ops」、§3-3、§5、§6、§8 の「段 5」、§10 |

GUI の媒体の旗: ppc-powermac.mk:32・335-340 の `OS32_C_GUI` と依存を消し、GUI の媒体の `PPC_SYSTEM_CFG` に `"GUI":1` の cfg を渡す (:127・500 と同じ使い方)。並行の仕事との重なり:
| 仕事 | 重なる所 | 順 |
|---|---|---|
| 票 17 (像と PLN1 の片付け) | 像の片付けは**先に要る** (全部の像が共通の順をリンクできる事が条件。P の像の旗 30 か所もそこで減る)。PLN1 の 4 ファイルは要らないが P の LAN の行 (P:609-649) が重なる | 17 の像 → この設計。PLN1 も先が楽 |
| USB の 1 本化 (票 15) | `usbp_udelay`、K:278、P:673 | 段 2 の待ちは USB の側と 1 回で合わせる。先に入った方に後が合わせる |
| 診断の部品 (票 6) | kdebug_load・自己試験・P:404-439 の実証 | 6 が後なら、実証を消す時に触るのは PowerMac の割り込みの口だけ |
| 票 14 (部品の組み方) | sys/conf/features/*.mk とヘッダの inline 2 本 | 14 が後なら、inline をそのまま使う |
| 常駐シェルの上限・票 16 | 起動の順には触らない (exec と shell_extent.c、userland) | 重ならない (段 5 の shell_loop.c だけ注意) |
## 8. 検査
足さない・比べない (ユーザー 2026-12-27「検査も前との比較をせず、増やさない」)。新しい検査と変異は 0 本。直す前の起動の列・像・ログ・大きさとの比べもしない。確かめ方は 3 つだけ: (1) 両機種が組める (`make all` と `make ARCH=ppc PLATFORM=powermac all`、残る像の全部)、(2) 今ある検査のうち触った物、(3) 起動の受入。順の正しさは (2) の起動の検査と (3) で見る。
今ある検査が、2 本の起動の列・起動の模型・ソースの文に固定している所と、減らす案:
| 検査 | 今、固定している所 | 案 |
|---|---|---|
| gfx2_draw_abi・ppc_gui_product | `shlib_init();` を消す変異が K と X に 1 本ずつ (同じ事を 2 機種で) | 1 本に。ppc_gui_product の目印を kernel_start.c へ向け、gfx2_draw_abi の 1 本は消す (段 4) |
| gfx2_pegc_draw の前半 | tests/gfx/gfx2_pegc_draw.py が services〜run を切り出し、tests/support/fixtures/gfx2/pc98_boot_display.c が共通の呼び出し約 10 本 (services_boot・boot_usr_mount・shlib_init・bootlog_save ほか) の空の代役を持つ (起動の模型) | 切り出しを `platform_boot_peripherals` とシェルの口に狭め、共通の呼び出しの代役を消す (段 4)。共通の順を直しても、この模型は直さなくて済む |
| pcm_boot_order の前半 | tests/sound/pcm_boot_order.py が platform_boot_machine に M を文字で継ぎ、呼ぶ順を正規表現で読む | 継ぎと正規表現を消し、後半 (切り出して実行) を `platform_boot_peripherals` の 1 関数に (段 4)。K の変異 2 本はそのまま。後半だけで足りるかは未確認 5 |
| input_exec_entry | tests/support/fixtures/input_policy/loader.py が機種ごとの起動のソース (K か shell_loop_ops.c) を丸ごと取り込み、PC-98 だけ `probe_fdd` を持つ。loader.c:383 が ops 7 本の表を作り直す。kernel_shell_fdd.inc の変異 1 本 | 取り込むのは両機種とも shell_loop.c。`probe_fdd` と機種の分かれを消す。変異 `fdd_running` は 2 度目の読み込みごと消す (段 5) |
| shell_switch・gfx_powermac_shell | fixtures/shell_switch/gate.c:47 の ops 7 本の代役。shell_loop_ops.c の変異 3 本 (tools/ppc/link_sh_run.py の 1 本も) | 代役は 3 本に (4 本消える)。変異 3 本と link_sh_run の 1 本は、機種に残る prepare・loading・result の行 (shell_loop_ops.c:58-59・99) なのでそのまま (段 5) |
| b04_boot_lifetime (変異 8)・ppc_netcd (2)・ppc_dma_pool・ppc_fixture.py:113-127・440 | P の文を目印にした差し込みが約 20 か所 (b04_boot_lifetime.py:55-85 が 10、ppc_fixture 4、ppc_dma_pool.py:27-45 が 5)。うち共通の順へ動く文 (`pm_exec_boot` の後・platform_boot_services と platform_boot_run の定義の前) に掛かる物が約 6 | 共通へ動く文に掛かる物は、機種の口 (devices・root_ready・peripherals) の頭か末尾に寄せるか外す。機種の中の文 (pm_usb_boot・pm_hostfs_boot・pm_lan_start) に掛かる物は P のまま (段 2・4)。b04 は `missing` (root を無い事にする) の場合分けと `waiting`・`media`・`residual` の段を消す。EXEC の像は root が無ければ GEM の部品も読めず、見ている LAN は元から立たない |
| ppc_boot_clock・ppc_dma_pool・registry.toml:790 | `FATAL kboot <名>` の文と、`kboot_stop` (fixtures/ppc_dma_pool.inc に 13 か所) | 文は `FATAL: <名>`、呼ぶのは `boot_stop` (段 5)。数は同じ |
| ppc_ram_sizes・ppc_fb_band・ppc_link_session・ext2_format_shell_more・ppc_cpu・ppc_g4_boot・ppc_boot_750 | P・X・E・loop_boot.c の、機種の中の行 | そのまま (行は機種の口と入口に残る) |
| 固定の一覧 | tests/config_sources.toml、`tools/source_roots.py`、gfx2_layer_park の sources | 消すファイルを、消す段で外す |

前後の数: 起動のソースに掛かる登録の変異は 28 → 25 以下 (足す物 0。b04 で消す場合分けの分だけ減る)。起動の模型の代役は約 10 → 0、ops の代役は 7 → 3、ソースを関数の名前で切り出す所は 5 のまま (範囲が口 1 つに狭まる)。検査ごと消せる物は、この設計の範囲では見つからなかった。像が減る分 (kboot-core・kboot-sh を組む検査) は票 17 の側で減る。KBOOT の行を読む検査 (ppc_fd_boot・ppc_boot・ppc_ram_sizes・tests/support/media.py ほか) は、§10 の 1 で段の行が共通になれば、PowerMac だけの行の名前を持つ所を共通の行に合わせる (未確認 5)。 起動の受入: 今ある項目のまま足さない (tools/guest_acceptance.yaml、要否は `tools/ci/land_gate.py --needs-boot`)。両機種で同じ手順で、利用者の入口から電源投入 → シェルの入力待ち → `ver` → CUI と GUI の行き来。PC-98 は NP21/W の FD・HDD、PowerMac は QEMU の CD・HDD。振る舞いが変わる段 (1・2・5) と移し終わり (4) の後。実機は §10 の 2。
## 9. 大きさの見込み
カーネルは PC-98 で −0.5〜+0.3 KB (桁の表示と 2 重の文が減り、`boot_stop` が増える)、PowerMac で −0.8〜+0.3 KB (待ち 2 本・`kboot_stop`・ops が減る。FD の像も同じ)。前の値との比べはしない (§8)。 起動 FD はカーネルの圧縮後で ±1 KB 以内の見込み。収まる事は、FD の像が組める事で見る (像の組み立てが溢れで止まるかは未確認 4)。
## 10. ユーザーの答えと、確かめていない事
1. PC-98 の起動の画面の 1〜4 行目の桁の表示を、両機種共通の `[boot] <段>` の行 (kprintf、boot.log にも残る) に替える。止まる時の文 (§5) も両機種で同じにする。**承認済み** (U158、2026-12-27)。最下行の `FDC rc=...` と G4 の CD の段の数字は残す。行を出す場所は §2 の段の注釈 1〜7 の頭に 1 行ずつ。段 5 で行う。
2. 段 1 の後に、実機 PC-9821Ra266 を**リモートの更新 (HDD 起動)** で確かめる (ユーザー 2026-12-27「3.はリモートで更新出来ないのか？」)。FD からの起動は要らない (初期化の順は HDD 起動でも通る。FD だけの道は NP21/W で見る)。

確かめていない事 (実装の段で確かめ、違えば PM に返す):
1. PowerMac の時計の読みが、PCI の列挙の前でも通る事 (今は P:552 の後の P:557。via_prepare は P:447 で先)。
2. PowerMac の入口が渡す 16384 は、今の `paging_init` (E:410) と `memory_boot_init` (pci_boot_memory.inc:18) の値と同じ (別々の定数 E:43・P:104 を 1 つにする時に崩さない)。
3. PC-98 で `vfs_devname("/")` が今の `boot.root_dev` (K:210、M:92) と同じ名前を返すか。IDE の初期化が DMA の池を使わないか。
4. 起動 FD の像の組み立てが、溢れた時に止まるか。校正を PG=1 で回した時に待ちの長さが合うか (今ある time_now の自己試験と実機の起動で見る)。
5. PowerMac で exec_init を USB の前、共有ライブラリをサービスの後にした時の頁の取り方 (QEMU では fsck の道で exec が先に動いている、P:697-702)。MPIC を時計の前にした時に、KBOOT の行の順を読む検査 (ppc_boot ほか) が落ちないか。 検査の側: pcm_boot_order の前半を消して後半の実行だけで同じ事が見えるか、b04_boot_lifetime の段の名前 (before・handoff・operating) のどれが要るか、KBOOT の行を読む検査が持つ行の名前の一覧。
## 11. 段 4 の前に決める事
- `services_boot` の空の inline は、そのままでは当たる所が 2 つある。(a) `sqlite_engine.h` は `exec_hooks.h` を読まないので、旗を渡さない組み方で `#if` が 0 になる。(b) SQLite の無い PowerMac の像も `sqlite_engine.c` を組む (`build/sources/common.mk`:22) ので、inline と定義が重なる。段 1〜3 には関わらない。
- PC-98 の `pc98_usb_flush_boot_log` は、`idle_work_run` の後・`bootlog_save` の前に要る (USB の行は idle で出る)。段 1〜3 では `kernel.c` に残す。段 4 で共通へ移す時に、置き場を決める。
