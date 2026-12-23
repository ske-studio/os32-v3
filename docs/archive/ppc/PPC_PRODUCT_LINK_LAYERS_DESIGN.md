> 出所: ~/os32-tmp/run/ppc-layers-tidy/DESIGN.final.md (astra 起草、sol・fable reviewer の 3 回の往復で確定)
> 状態: **現行 (2026-11-28)、段は全部済み**。PowerMac 製品構成の include・link・弱シンボル違反は各 0 件。push・main で両検査の正常対照と製品変異を実行する。証拠は `~/os32-tmp/run/ppc-lk-reg/`。

# PowerMac 製品構成のリンク境界
基点 6f0202100。対象は IMAGE=powermac の製品 ELF と部品 ELF。件数の単位は最終 ELF・参照元・記号・提供元の組とする。

### r2→r3 の変更
- sol P1　V86 の計測と引数検査を維持し、既存 ABSENT の差を列挙。
- sol P2（変異）　読者限定の型置換と extern 置換を具体化し、複数 ELF の負例はホスト試験へ。
- sol P2（基点）　generated_input_cpu の修正を含む 6f0202100 を採用。
- sol §2 A1/A2　登録は1行、ktime 正規ヘッダの依存を ABI 入力から分離。
- sol §2 D　空表の出力を0バイトとし、PC-98 の生成物3種を比較。
- fable P2-1　E1 は製品 PowerMac に限定し、stub 登録形式と検査器を維持。
- fable P3-2　共通 TU と生成器の削除箇所2点、全採用構成の確認を指定。
- fable P3-3　fm_drain の上限エラーを保存。
- fable P3-4　初期ブートの実コンパイルを B1 の入口に追加。
- fable P3-5　display_dual の未解決弱参照を許す範囲を明記。

## 1. 実物の確認

r4-product-link.log の層違反は R1=8、R2=20、R3=131、R5=7、R7=3、計169。R4・R6 は0。weak の13件は別勘定。 間接入力の表示と GNU-stack の警告はこの集計に含めない。 以下の表は同じ ELF・規則・参照元・提供元の記号をまとめたもの。PM は sys/platform/powermac、PPC は sys/arch/ppc、OUT は build/out/ppc-powermac を表す。

|ELF|規則|参照元|記号|提供元|件|
|---|---|---|---|---|---:|
|PPCKERN.ELF|R2|OUT/fep/fep_kexports.c|ktime_ticks, os32_sqlite_snprintf|PM/fep_imports.c|2|
|PPCKERN.ELF|R2|OUT/gen/sys/kapi/kapi_generated.c|pm_console_clear|PM/console_stream.c|1|
|PPCKERN.ELF|R1|OUT/gen/sys/kapi/kapi_generated.c|ppc_kapi_wait_once|PPC/exec_kapi.c|1|
|PPCKERN.ELF|R7|PPC/exec_enter.S|ppc_boot_load_root|PM/kernel_boot.c|1|
|PPCKERN.ELF|R7|PPC/exec_resume.S|ppc_boot_load_root|PM/kernel_boot.c|1|
|PPCKERN.ELF|R7|PPC/kernel_entry.S|pm_verify_entry_pair|PM/module_pair.c|1|
|PPCKERN.ELF|R5|sys/dev/ata/atapi.c|ppc_load8, ppc_store8, ppc_sync|PPC/entry.S|3|
|PPCKERN.ELF|R5|sys/dev/ata/atapi.c|ppc_read_tb|PPC/mmu.S|1|
|PPCKERN.ELF|R5|sys/dev/ata/ide.c|ppc_load8, ppc_store8, ppc_sync|PPC/entry.S|3|
|PPCKERN.ELF|R2|sys/kapi/kapi_osri.c|gfx_osri_view|PM/osri_view.c|1|
|PPCKERN.ELF|R1|sys/kern/exec/exec.c|arch_entry_enter|PPC/exec_enter.S|1|
|PPCKERN.ELF|R1|sys/kern/exec/exec.c|arch_fp_init, arch_fp_restore, arch_fp_save|PPC/fp_context.S|3|
|PPCKERN.ELF|R1|sys/kern/exec/exec.c|arch_user_resume|PPC/exec_resume.S|1|
|PPCKERN.ELF|R1|sys/kern/exec/exec.c|exec_longjmp, exec_setjmp|PPC/setjmp.S|2|
|PPCKERN.ELF|R2|sys/net/link.c|link_platform_lock, link_platform_now, link_platform_unlock|PM/link_platform.c|3|
|PPCKERN.ELF|R2|sys/net/nic.c|link_platform_lock, link_platform_now, link_platform_tick_register, link_platform_unlock|PM/link_platform.c|4|
|fep/fep.elf|R3|sys/kern/ime/ime.c|caller_access_get, check_caller_write_range, con_sink_is_enabled, copy_caller_cstr, copy_to_caller, fep_boot_config_get, fep_boot_user_path_get, fep_kbd_shift_state, fep_read_try, fep_read_wait, fep_services_boot_fault, fep_services_public, input_context_snapshot, input_ime_cancel_take, kbd_getkey_wait, kbd_policy_ime_state, kbd_trygetchar, kbd_trygetkey, kmemcpy, kmemset, kprintf, kstrcmp, kstrlen, res_owner_get, ring3_abort_check, ring3_call_from_user, ring3_fault_kill, sqlite_engine_available, tvram_set_scroll_reserve, utf8_decode, utf8_delete_last|OUT/fep/fep_import_stubs.S|31|
|fep/fep.elf|R3|sys/kern/ime/ime_conn.c|fep_services_boot_fault, fep_services_stage, os32_sqlite_close, os32_sqlite_finalize, os32_sqlite_outer_db_fd, os32_sqlite_outer_group_begin_close, os32_sqlite_outer_group_finish, sqlite_engine_available, vfs_fd_is_stale|OUT/fep/fep_import_stubs.S|9|
|fep/fep.elf|R3|sys/kern/ime/ime_dict.c|fep_meta_probe, kfree, kmemcpy, kmemset, kprintf, kstrcmp, kstrlen, kstrncat, kstrncpy, kzalloc, os32_sqlite_bind_int, os32_sqlite_bind_null, os32_sqlite_bind_text, os32_sqlite_close, os32_sqlite_column_int, os32_sqlite_column_text, os32_sqlite_errcode, os32_sqlite_errmsg, os32_sqlite_exec, os32_sqlite_extended_errcode, os32_sqlite_finalize, os32_sqlite_outer_db_fd, os32_sqlite_outer_group_acquire, os32_sqlite_outer_group_begin_close, os32_sqlite_outer_group_finish, os32_sqlite_outer_group_open, os32_sqlite_prepare_v2, os32_sqlite_reset, os32_sqlite_snprintf, os32_sqlite_step, serial_puts, sqlite_engine_available, utf8_strlen, vfs_close, vfs_fd_is_stale, vfs_open, vfs_stat, vfs_write_fd|OUT/fep/fep_import_stubs.S|38|
|fep/fep.elf|R3|sys/kern/ime/ime_dict_info.c|caller_access_get, check_caller_write_range, copy_to_caller, fep_services_public, kmemcpy, kstrcmp, kstrlen, os32_sqlite_bind_text, os32_sqlite_column_blob, os32_sqlite_column_bytes, os32_sqlite_column_type, os32_sqlite_errcode, os32_sqlite_finalize, os32_sqlite_prepare_v2, os32_sqlite_step, ring3_fault_kill|OUT/fep/fep_import_stubs.S|16|
|fep/fep.elf|R3|sys/kern/ime/ime_romkana.c|kstrcmp, kstrcpy, kstrlen|OUT/fep/fep_import_stubs.S|3|
|fep/fep.elf|R3|sys/kern/ime/ime_suspend.c|kprintf, kstrncpy|OUT/fep/fep_import_stubs.S|2|
|fep/fep.elf|R3|sys/kern/ime/ime_user_store.c|kprintf, kstrcmp, kstrlen, kstrncmp, os32_sqlite_bind_text, os32_sqlite_column_bytes, os32_sqlite_column_int, os32_sqlite_column_text, os32_sqlite_column_type, os32_sqlite_exec, os32_sqlite_finalize, os32_sqlite_outer_group_acquire, os32_sqlite_outer_group_open, os32_sqlite_prepare_v2, os32_sqlite_reset, os32_sqlite_snprintf, os32_sqlite_step, sqlite_engine_available, vfs_stat|OUT/fep/fep_import_stubs.S|19|
|user/cdinst.elf|R2|userland/system/cdinst.c|inst_hdd_describe, inst_hdd_incomplete, inst_hdd_release|PM/install_target.c|3|
|user/cdinst.elf|R2|userland/system/inst_hdd.c|inst_hdd_incomplete|PM/install_target.c|1|
|user/install.elf|R2|userland/system/inst_hdd.c|inst_hdd_incomplete|PM/install_target.c|1|
|user/install.elf|R2|userland/system/install.c|inst_hdd_describe, inst_hdd_incomplete, inst_hdd_release|PM/install_target.c|3|
|user/shell.elf|R2|userland/shell/cmd_hdprep.c|hdprep_plan|PM/install_target.c|1|
|user/shell.elf|R3|userland/shell/cmd_pci.c|pci_bar_base, pci_bar_kind, pci_class_name, pci_extract16, pci_vendor_name|sys/dev/pci/pci_decode.c|5|
|user/shell.elf|R3|userland/shell/pci_verbose.c|pci_bar_base, pci_bar_kind, pci_bar_prefetchable, pci_class_name, pci_extract16, pci_extract8, pci_header_layout, pci_vendor_name|sys/dev/pci/pci_decode.c|8|

|weak 提供元|記号と採用先|件|PC-98 側の比較点|
|---|---|---:|---|
|sys/kern/v86/a0_weak.c|v86s_begin, v86s_end, v86s_run, v86s_fm_drain（カーネル）|4|`build/sources/ownership.mk` の `OWN_STUB` は提供ファイルを指定した stub|
|PM/display_dual.c|display_dual_key, display_dual_outputs（カーネル）|2|`build/sources/ownership.mk` の `OWN_OPTIONAL` の optional と `sys/kern/console/console_dual.h` の `display_dual_outputs` の weak 宣言|
|sdk/crt/syscalls.c|_init（shell/install/cdinst）、open, close, read, write（shell）|7|同じ CRT を選択する `build/sources/ownership.mk` の `OWN_COMPILE`、弱い別名は `sdk/crt/syscalls.c` の `read` 以下|

### PC-98 の経路

|機能|比較する入口と提供側|
|---|---|
|IME の import|同じ本体集合 `build/fep-common.mk` の `FEP_BODY_NAMES` を組み、`build/fep-module.mk` の `$(FEP_OUT)/fep_import_stubs.o` のスタブと JSON を `build/sources/ownership.mk` の `OWN_IMPORT_PROVIDER` で結ぶ。|
|FEP の常駐 export|`build/fep-module.mk` の `C_KERNEL_OBJ` がカーネルに表をリンクする。書式化は `sys/kern/sqlite_outer.c` の `os32_sqlite_snprintf`。|
|ATA の I/O と待ち|`sys/platform/pc98/platform_atapi_bus.h` の `atapi_pio_send_cdb` は outpw を使う。PM のレジスタ間隔と TB 待ちは `sys/platform/powermac/platform_ide_bus.h` の `ide_bus_in`、`sys/platform/powermac/platform_atapi_bus.h` の `atapi_bus_delay` に閉じている。|
|exec、FP、退避|`sys/include/exec_arch.h` の `arch_entry_enter` と `arch_fp_save`、`sys/arch/x86/kernel/exec_entry.c` の `arch_entry_enter`。setjmp の ASM 契約は `build/sources/ownership.mk` の `OWN_ASM_CONTRACT`。|
|ネットワーク|`sys/platform/pc98/platform_link_inline.h` の `pc98_link_platform_now` 以下で時計と排他、`pc98_link_platform_tick_register` で tick 登録をインライン化する。|
|OSRI|`sys/kapi/kapi_osri.c` の `kapi_osri_show` から `sys/kern/gfx/osri/gfx_osri_view.c` の `gfx_osri_view` の共通実装へ。|
|KAPI の待ちと消去|`sys/kapi/kapi_generated.c` の `wrap_sys_halt` は sys_halt、消去の提供は `sys/kern/console/console.c` の `tvram_clear`。|
|root の切替と起動入口|`sys/arch/x86/arch_cpu.h` の `arch_mmu_load_root` が root をロードする。PC-98 の入口契約は `build/sources/ownership.mk` の `OWN_HEADER`。PM の pair 検査は `PM/module_pair.c` の `pm_verify_entry_pair`。|
|PCI コマンド|同じ userland/shell/cmd_pci.c と pci_verbose.c が共通の PCI デコーダを使用する（上表）。|
|インストール|`userland/system/install.c` の `inst_hdd_describe` と `userland/system/cdinst.c` の `inst_hdd_describe` の共通呼出。`sys/platform/pc98/install_target.c` の `inst_hdd_describe` が表示、`sys/platform/pc98/install_plan.c` の `hdprep_plan` が計画を提供する。|

PC-98 の link_layers は tests/support/product.py の既定目標 kernel のリンクだけを採り、独立した install・cdinst・shell のリンクを含まないため、この R2 は現れない。

### PM の分類から修正する判断（3点）

1. FEP 118件は逆向き。部品内の IME 7本が生成スタブを参照する。カーネル側の生成表から機種への2件は別の境界。
2. userland 22件の内訳は PCI R3 が13、機種のインストール機能 R2 が9。本線の include 違反10辺とは集計単位も修正箇所も異なる。
3. 生成 KAPI に R1 がもう1件ある。exec 由来7件と合わせて R1 は8件。生成 R2 の3件という見積もりは合う。

### 統合の判断（[POLICY_DEV §1](../../POLICY_DEV.md)）

- 同じ役目は上表の PC-98 実装にある。共通の exec、IME、PCI、シェル、インストーラを両機種で使い続ける。
- I/O 命令、root 切替、媒体固有の計画、画面消去だけを既存の CPU・機種の口に残す。メニュー、引数、エラー、公開 KAPI は共通に保つ。
- [AC-TIME-3](../../decisions/ARCH_COMPAT_CONTRACT.md) の論理ジフィ、[AC-SYNC-1](../../decisions/ARCH_COMPAT_CONTRACT.md) の入れ子排他、[AC-CTX-6](../../decisions/ARCH_COMPAT_CONTRACT.md) の割込み復元に従う。両機種で待ちからの復帰、親子 exec、ネット tick、シェル入出力を確認する。協調切替に新しいスケジューラは不要。

## 2. 群ごとの直し方

機種が持つ機種非依存の定義は共通へ移して辺を消す。共通が機種名・CPU 名の記号を呼ぶ場合は中立名の口を通す。既存宣言の登録だけで済むのは、中立名の共通契約が既にある群（exec・net）。D1 は固定名入口契約を使う群に限る。差し替える関数だけを sys/include/<名>_contract.h に出し、私有ヘッダを丸ごと登録しない。

### A. FEP 部品内の118件と常駐表の2件

部品内は生成契約の対応が欠けている。`tests/infra/link_layers.py` の `verify` が mkmod の実引数から ELF と JSON を得て、`OWN_IMPORT_PROVIDER` を使ってスタブの提供宣言と記号の実在を照合する。
`build/ppc-fep-module.mk` の `KB_GENERATED_OWNERS` の所有者は既に device/fep。`$(FEP_OUT)/fep.elf` の ELF と `$(KB_ROOT_FEP)` の metadata を維持し、PC-98・link-sh と同じ粒度で製品の組を追加する。

```make
OWN_IMPORT_PROVIDER += build/out/ppc-powermac/fep/fep_import_stubs.S|build/out/ppc-powermac/fep/fep_imports.json
```

A1 の編集は ownership.mk のみ。追加は上の1行。製品スタブには OWN_COMPILE と KB_GENERATED_OWNERS が既にある。既存照合は採用スタブ・最終 ELF の mkmod metadata パス・記号名まで。生成経路と slot 型は生成検査が担う。
A2 は新設する共通 TU sys/kern/time/ktime_ticks.c に `u32 ktime_ticks(void) { return tick_count; }` を一度だけ置く。PM/fep_imports.c と `tools/gen_sqlite_imports.py` の `generate`（型検証 TU）・`generate_facade`（常駐表）の両方の定義生成を消し、kernel_tick.h を利用する。sys/include/ktime_contract.h を定義側・常駐生成表・e82557.c・pcm_cs4231.c の手書き extern の位置で読む。
fep_imports.def の ktime_ticks は declaration の文字列・キーを保存する。生成器で正規ヘッダを resident に include し、型検証 TU では .def の宣言と正規宣言を同時にコンパイルする。slot 宣言・metadata・module_import マクロは従来の部品側経路を維持する。
書式化の既存可変引数宣言だけを sys/include/sqlite_format_contract.h に移す。outer ヘッダ・両提供側・生成 fep_providers.h が読む。snprintf の .def の source のみ新パスへ変更（abi_hash 対象外）。ownership.mk に狭い契約と新ヘッダの所有を登録する。
ktime_contract.h は .def の contracts に追加せず、Make の生成前提と生成器の depfile に明示する。PC-98 製品・link-sh・PowerMac・SQLite 試作部品・ホスト検査で、現行の定義をリンクする目標ごとにリンク入力を採り、共通 TU を各1回組み、map/nm の唯一の定義元と tick_count の解決を確認する。コンパイル専用プローブは正規宣言で照合する。PC-98・PowerMac それぞれ基点と候補で ABI 世代、全 slot の番号・名前・型、常駐 export 表の順序・解決先を比較し、再配置後のアドレス差は map で説明する。

### B. ATA と exec（本線との分担確定済み）

ATA 7件は機種の inline が装置 TU に展開された結果。ide.c / atapi.c の転送ループを分岐させず、PPC/arch_io.h に必要な CPU プリミティブの宣言を集約する。

```c
unsigned int ppc_load8(unsigned int va);
void ppc_store8(unsigned int va, unsigned int value);
void ppc_sync(void);
u32 ppc_read_tb(void);
```

B1 の最初に、従来 ppc_boot.h だけで足りた初期ブート TU を実際の初期ブート用フラグで arch_io.h を直接 include してコンパイルし、ppc_frame.h と inline の u32・ppc_disable が宣言順を含めて解決することを確かめる。
cell は unsigned int（`PPC/ppc_boot.h` の `cell`）。PPC の u32 で番地引数を書き直さない。
ppc_boot.h の先頭3宣言と ppc_oea.h の TB 宣言を削除。両ヘッダから arch_io.h を逆 include しない。使う初期ブート TU と両 ATA TU の bus ヘッダが直接 #include "arch_io.h" し、arch_io.h → ppc_frame.h → ppc_oea.h → ppc_boot.h の一方向で全入口をコンパイルする。
PM の bus ヘッダから契約が実際に見えるようにする。entry.S に OWN_ASM_CONTRACT を付与、mmu.S の既存 arch_io.h 登録を使う。
PC-98 の固定名 arch_io.h と port I/O 命令列は現状のまま。製品の ppc_sync は entry.S の強定義（製品ログ R5）。dma_cache.c の弱定義は他の構成の選択を維持する。MMIO の sync と TB 差分による待ちを保存する。

exec 7件は既にある宣言と ASM 提供元を結ぶ。sys/kern/exec/exec.c の呼出側に新しい抽象化は要らない。

```c
void arch_entry_enter(struct arch_entry_context *, u32 address_space);
void arch_user_resume(const struct arch_user_context *, u32 address_space);
void arch_fp_init(void);
void arch_fp_save(struct arch_fp_context *);
void arch_fp_restore(const struct arch_fp_context *);
int exec_setjmp(k_jmpbuf buf);
void exec_longjmp(k_jmpbuf buf);
```

exec_enter.S、exec_resume.S、fp_context.S → sys/include/exec_arch.h、setjmp.S → sys/include/ksetjmp.h を OWN_ASM_CONTRACT に登録。 既存宣言の属性・const と PPC レジスタ配置を維持する。PC-98 の entry・FP・ジャンプバッファに変更はない。

### C. ネットと OSRI（本線との分担確定済み）

link.c と nic.c は platform_link_inline.h を読み、nic.c は ../hal/net/link_platform.h も直接読む。`sys/platform/powermac/platform_link_inline.h` の `#include "sys/hal/net/link_platform.h"` の先にある HAL 宣言自体を OWN_CONTRACT に登録する。

```c
/* sys/hal/net/link_platform.h → PM/link_platform.c */
u32 link_platform_now(void);
u32 link_platform_lock(void);
void link_platform_unlock(u32 saved);
int link_platform_tick_register(void (*fn)(void));
```

PC-98 の inline 置換と PM の1回の tick 登録を保存する。排他区間・callback の時点を変えない。
> 注 (2026-12-20): この節の osri の記述 (世代照合・osri_view.c・osri_view_contract.h の契約登録) は、OSRI の表示の案 K で両機種の共通の入口 sys/kern/gfx/osri/gfx_osri_view.c に寄せた時に消えた。現行は OSRI_VIEWER_DESIGN §6。

PM は OF framebuffer の世代照合と planar4 から packed8 表示への受渡しが必要。次の宣言だけを sys/include/osri_view_contract.h に移し、私有ヘッダ・kapi・両提供者が読む。
```c
int gfx_osri_view(const char *path, u32 duration_ms, int caller);
```
PC-98 は従来の描画、PM は osri_view.c の能力と戻り値を維持。表示用バッファを追加しない。

### D. ASM から機種への3件と生成 KAPI の2件

`sys/platform/powermac/platform_kernel_entry.h` の `BOOT_FUNCTION` の二重展開を利用し、C 定義の型と ASM の extern を同じ行から得る。
```c
BOOT_FUNCTION(int, pm_verify_entry_pair, (void), )
BOOT_FUNCTION(void, ppc_boot_load_root, (u32 root), )
```
C 側だけで u32 の定義を読む。kernel_entry.S、exec_enter.S、exec_resume.S が固定名ヘッダを読む。
arch_cpu.h・kernel_boot.h の root の重複宣言を削除し、C 側で platform_kernel_entry.h を読む。提供者 module_pair.c、kernel_boot.c も同じ宣言を読む。既存の bl、引数 r3、pair 不一致時の停止経路を保つ。 PC-98 の同名ヘッダは既存の入口だけを供給する。PM 専用の検査を PC-98 起動に加えない。

sdk/gen_kapi.py の2分岐を、対象構成が持つ口の対応表を引く単一の生成処理にする。sys_halt → arch_exec_kapi.h の i32 arch_kapi_wait_once(void)、tvram_clear → platform_console.h の void platform_console_clear(void)。選んだ固定名ヘッダだけを生成側で include し、対応なしは従来の wrapper を生成する。
PPC/exec_kapi.c と PM/console_stream.c はそれぞれ同じヘッダを読み中立名を定義する。待ちは1回、sys_yield の退避・idle_work は従来どおり。PC-98 の能力表は空とし、選択ヘッダが空なら改行も出力しない。基点と候補の生成 C・slot ヘッダ・初期化表は PC-98 でそれぞれバイト一致、両機種の KAPI slot 番号は一致を確認する。

### E. 本線取り込み後の userland と weak

PCI 13件は wt/layers の契約が main に入ってから同じ製品 ELF で再集計。残る記号だけ宣言の出所と decoder の型を突合する。
機種 R2 は次の4宣言だけを sys/include/inst_hdd_contract.h と hdprep_plan_contract.h に分け、既存2ヘッダが読み込む。宣言に必要な共用型を切り出して循環を避ける。
```c
void inst_hdd_describe(KernelAPI *api, const InstTarget *t);
int inst_hdd_release(KernelAPI *api, InstTarget *t);
void inst_hdd_incomplete(KernelAPI *api, const char *what, int rc);
int hdprep_plan(const HdprepGeom *g, unsigned long mb, HdprepPlan *out);
```
残った R2 の宣言元を OWN_CONTRACT とし、両機種の対象実装で読む。PC-98 側の区画計算・解放順序は変えない。
weak は役割ごとに登録を分ける。OWN_OPTIONAL は未定義参照も許す（`tests/infra/link_layers.py` の `verify`）。必須 fallback の脱落まで許可しない。
- V86 の4 slot を PPC の ABSENT に加え、製品の a0_weak.c を外す。生成器では optional_loop・optional_db の条件分岐を保ち、ABSENT 専用の終端だけを KAPI_HIT(slot)・argument_guard_c(api) の直後、body の前に置く。正常時は従来の absent_result（取得ポインタは NULL、能力照会は所定の0、void は値なし）、V86 は NOSYS。PC-98 の ABSENT は空。番号・シグネチャと x86 の検査順を保存する。
- PPC の既存 ABSENT は全てプロファイル時に1 hit 増える。以下は追加で引数により結果が変わる全 slot（IDE は未提供構成のみ）。長さ違反は OS32_ERR_INVAL、不正な非空の user 範囲は ring3_fault_kill。順は長さ、出力、入力で両機種の UX を揃える。
  - 長さ検査もあるもの：snd2_caps・snd2_chip_caps（出力）、snd2_dsp_insert・snd2_dsp_process・snd2_chip_write（入力）。
  - 出力のみ：snd2_dev_info、snd2_dsp_unit、snd2_dsp_param、snd2_stream_pos、snd2_chip_open、np2_get_version、np2_get_cpu、np2_get_clock、np2_check_hostdrv、hdd_geom_info、ide_identify、ide_read_sector、ide_get_info、v86_gdc_capture、pcm_status。入出力両方：snd2_stream_open。他の既存 ABSENT は計測のみ変化する。
- V86 の受入は begin/run/fm_drain/end の正常引数で NOSYS、fm_drain の max=512 は正常範囲なら NOSYS、513 は INVAL、不正な非空範囲は begin/run の入出力と fm_drain の出力で呼出元を終了。既存 ABSENT も上記の各ガードと正常時の戻り値を生成比較する。
- CRT は OWN_STUB += sdk/crt/syscalls.c|powermac|_init|open|close|read|write の1行に「CRT の上書き可能な既定実装」と注記する。1提供元1構成の既存書式で、tools/ownership.py・link_layers.py の製品検査ロジックの変更は0。正規の弱定義と契約を満たす強い上書きは合格。
- display_dual の2記号は OWN_OPTIONAL に powermac を追加。未提供なら console_dual.c の既定経路に入り、未解決の弱参照も通るのは PC-98 と同じ扱いであり、現行検査の限りとして受け入れる。
- PC-98 の link_layers は現行の kernel の範囲を維持し、user ELF の追加は件数を数えてから別の段で扱う。

## 3. 部品の大きさ

|像|kdebug なし|kdebug あり|設計差分の予算|
|---|---|---|---|
|PowerMac|既存 FEP 54,240 B、診断部品0 B|FEP 同量、既存 kdebug.bin 6,884 B|常駐コード・表・BSS、部品の追加は各0 B 見込み|
|PC-98|既存 FEP 38,332 B、診断部品0 B|FEP 同量、既存 kdebug.bin 146,756 B|同じく各0 B 見込み|

既存ファイル長を基準にした見積もり。PowerMac PPCKERN.ELF は1,883,620 B、PC-98 vmkernel.lz4 は423,475 B。形式が違うため機種間の倍率には使わない。 PC-98 の map と圧縮像は preflight で基点より古い。4構成の清浄ビルド値は実装時に採り直す。圧縮媒体差は各部品長の単純和と一致する必要はない。 各段で同一設定の前後の section size、両機種の FEP ABI 世代・slot 順・常駐表（§2 A）、命令列、媒体内ファイル長を比較し、変動があれば map の個別記号に帰属させる。

## 4. ファイルごとの変更一覧

|担当単位|編集ファイルと責務|
|---|---|
|A1 import|build/sources/ownership.mk の製品 FEP 対応行。build/ppc-fep-module.mk は現在の mkmod 対応を検証。|
|A2 export|tools/gen_sqlite_imports.py の resident include、tools/prototypes/fep_imports.def の出所、build/fep-common.mk の入力、sys/include/ktime_contract.h の宣言、共通 TU への移設、PM と生成 SQLite の重複削除、sqlite_format_contract.h と outer・定義側の include、所有・depfile 登録。|
|B1 ATA|PPC/arch_io.h に宣言、ppc_boot.h・ppc_oea.h は宣言の入口を統一。PM/platform_{ide,atapi}_bus.h で使用。|
|B2 exec|ownership.mk の PPC ASM 4本の契約行。exec.c と PC-98 実装は呼出と生成物を比較する対象。|
|C1 net / C2 OSRI|既存 HAL と新 osri_view_contract.h の契約行。PM/link_platform.c と osri_view.c に必要な宣言 include。|
|D1 起動|PM/platform_kernel_entry.h の入口行と ASM 3本の include。kernel_boot.c、module_pair.c の定義を照合。|
|D2 KAPI|sdk/gen_kapi.py の能力別生成と固定名2ヘッダ、PPC/exec_kapi.c と PM/console_stream.c の提供宣言。生成物は再生成。|
|E1 userland|残差に対応する 両機種共用の狭い2契約の登録と対象 ELF の網羅。PCI の正規宣言元は本線版に合わせる。|
|E2 weak|V86 absent 設定・製品入力、ownership.mk の構成別契約、検査器のホスト試験、tests/registry.toml の変異。|
|統合|各担当が所有者表の追加行を提出し統合担当がまとめる。新規 .c は A2 の ktime_ticks.c だけ。所有・採用構成を登録する。新しいヘッダは役割・所有者を明示。|

## 5. 段と検査

表の残数は上から統合した場合の「層 / weak」。並列の枝はそれぞれ同じ基点上で担当群の減少を測る。

|段（各1名）|工数|並列条件・製品構成の予測|変異で検出するもの|
|---|---|---|---|
|A1|半日|独立、−118 → 51/13|別部品の JSON を対応させると FEP 辺が再発|
|A2|半日〜1日|A1 と並列、−2 → 49/13|常駐表の宣言元を外す、可変引数型を変える|
|B1|半日|本線との分担確定済み後、−7 → 42/13|entry.S の供給契約を外す|
|B2|半日|B1 と並列、−7 → 35/13|setjmp.S を異なる契約に結ぶ|
|C1 / C2|各半日|別担当可、−7 → 28/13、−1 → 27/13|HAL または OSRI の正規宣言を外す|
|D1|半日〜1日|ASM 本体は D1 専任、B2 は所有者表のみ、−3 → 24/13|ASM extern 欠落、検査用 root 宣言の型違い|
|D2|半日|D1 と並列、−2 → 22/13|生成 wrapper の読んだ宣言元を外す|
|E2|半日〜1日|独立、−0/13 → 22/0|stub 提供元違い、構成違い（未解決はホスト試験）|
|E1|半日〜1日|本線合流で消えた辺を x とし 22−x/0。残差を修正 → 0/0|PCI decoder の型違い、および機種提供宣言欠落|
|登録|半日|0/0 を再現して登録変更。全構成で再実行|製品構成の負例が push/main でも実行される|

変異は tests/registry.toml の link_layers に登録する。以下は各変異の構成と期待診断。型変異は製品 TU・提供定義を固定し、検査時の読者側の宣言抽出結果（ASM は契約プローブ）の型だけを変え、コンパイル・リンク成功後に辺の診断を照合する。
- A1 powermac：製品 OWN_IMPORT_PROVIDER の JSON パスだけを別部品のものに替え、IME → スタブの R3。別 ELF は登録変異から外し、検査器のホスト試験で同じ reader・stub・記号を持つ2出力のリンク入力を渡す。各 mkmod の ELF→metadata を分け、登録 JSON の ELF だけ通り、他方に R3 が残ることを照合する。
- A2/B/C：書式化契約の登録欠落で snprintf に R2。entry.S 契約欠落で ppc_load8 に R5、setjmp.S の契約違いで exec_setjmp に R1。HAL／表示契約登録を個別に外し link_platform_now／gfx_osri_view に R2。
- A2・D1・E1 の型変異は全て powermac の after_build。以下の T(file,bad,good) は new 欄に展開する C 式を表す。各行でヘッダ1個を置換し、製品 ELF と .o は保持する。GCC の aux と前処理後の Clang AST はともに読者の主入力名だけで型を切り替える。
  `T(f,b,g) = __typeof__(__builtin_choose_expr(sizeof(__BASE_FILE__) >= sizeof(f) && __builtin_strcmp(&__BASE_FILE__[sizeof(__BASE_FILE__) >= sizeof(f) ? sizeof(__BASE_FILE__) - sizeof(f) : 0], f) == 0, b, g))`
  - A2 replace=sys/include/sqlite_format_contract.h、old=`os32_sqlite_snprintf(int size`、new=`os32_sqlite_snprintf(T("fep_kexports.c",0L,0) size`。常駐表でのみ可変引数関数の先頭型が long となり R2。
  - D1 replace=PM/platform_kernel_entry.h、old=`ppc_boot_load_root, (u32 root)`、new=`ppc_boot_load_root, (T("/contract.c",(int)0,(u32)0) root)`。検査用 C プローブだけ signed int、ASM の .extern 展開と kernel_boot.c の型は維持して R7。別変異で root の .extern の出所欠落も照合。
  - E1 replace=本線合流後の pci_bar_base 正規宣言ヘッダ、old=`pci_bar_base(u32 raw)`、new=`pci_bar_base(T("cmd_pci.c",(int)0,(u32)0) raw)`。shell の cmd_pci.c だけ signed int で R3。各製品 user ELF の機種契約登録欠落は R2。
- D2 は製品の生成 kapi_generated.c を after_build で1か所ずつ replace。old は各固定名ヘッダの include 行、new はそれぞれ `extern i32 arch_kapi_wait_once(void);`、`extern void platform_console_clear(void);`。構文と型を保ち TU 自身に出所が移り R1／R2。
- E2 powermac：CRT 提供元違い／登録構成違いは weak provider。必須参照の未解決は登録変異から外す。ホスト試験で同じ CRT 参照につき正規 fallback・強定義・提供なしのリンク記録を検査器へ渡し、最後だけ unresolved を要求する。pc98 の generated_input_cpu → incompatible link input 等は維持。
各段で IMAGE=powermac の実コンパイル・実リンク入力から include_layers、link_layers を前景で実行し基点との差集合を保存する。 中間段は件数だけで合格にしない。担当群が消え、新しい辺が0であることを両方確認する。 共通・生成器に触れる段は make all、PowerMac 製品像、src_owner、build_sources、ppc_common_compile。変更した登録検査は --mutate を付ける。 統合では両機種で起動、シェル、子 exec と親復帰、FEP 辞書、媒体読出、PCI 表示、インストール計画表示を確認。両機種でネット tick、KAPI の待ち復帰と画面消去、同じ OSRI 入力・終了操作の表示と戻り値も比較する。kdebug 有無で媒体と起動を照合する。
`tests/registry.toml` の `include_layers`・`link_layers` の製品 DEFERRED は、本線合流後に include・link 双方の通常検査と変異が通り、対象像の最終入力を網羅してから同時に外す。 既存 core・PC-98 の負例も必要。検査登録の lint と push/main の計画で製品構成の選択を確認する。

製品構成の正常対照と変異の実測から、ppc_seconds を include_layers 72 秒、link_layers 733 秒とした。

## 6. 合流順
ownership.mk を共有するため本線 wt/layers を先に取り込み、PPC の段はその main の上に載せる。PCI 宣言とシェル include R3 の10辺は本線、それ以外（userland R2・HAL 登録を含む）はこの段。PM が製品ログを再集計する。未決0件。

反論0件。

## 確定 (2026-11-28、fable reviewer 第 3 回「確定してよい」・sol 第 3 回「2 点を反映すれば可」、PM が反映)

- fable P2-1 (§2 E・§3): ABSENT の終わりを KAPI_HIT・argument_guard_c の後ろへ動かすのは、PowerPC の既存の ABSENT の全 slot に当てる (挙動を PC-98 と揃える、[POLICY_DEV §10](../../POLICY_DEV.md) の UX の決まり)。§3 の「PowerMac の常駐の増加 0 B」はこの分だけ成り立たない。見込みは「ガードを持つ slot (§2 E の列挙の 20 余り) × wrapper 1 本のガードの命令」で数 KB 以下、PowerMac の kdebug 無しの常駐の予算の残りは 73,728 B (ext2 の段 9・10 の後)。E2 の段で kdebug 無し・有りの両方の増分を実測し、4 KB を超えたら V86 の 4 slot だけを後ろへ動かし、既存の ABSENT は今のままに切り替える。
- fable P3-4: V86 の正常時だけ NOSYS で、ほかの ABSENT は従来の absent_result、の分かれ目は absent_result の中 (slot の名前で引く 1 か所) に置く。生成器に V86 用の 3 つ目の分岐を足さない。
- sol A2: fep_providers.h は正規ヘッダの後に同じプロトタイプを再掲するので、T で long にすると int の再宣言と衝突し R2 に届かない。常駐表の os32_sqlite_snprintf の宣言は正規ヘッダ (sqlite_format_contract.h) の 1 本にし、型の照合用の TU にだけ再宣言を残す。
- sol D1・fable P3-2: Clang の AST の抽出は関数型に typeof の式を残し、__builtin_choose_expr の条件が定数として畳まれない場合がある。型の変異は T(f,b,g) の式をやめ、検査器が読む側のプローブ (contract.c) を作る時だけ立つマクロ (例 -DOS32_LAYER_PROBE_<名>) で具体の型を切り替える形を基本にする。正常の型で合格・異常の型で R7 (D1)・R2 (A2) を確かめる。E1 は GCC の aux で読む側の int と提供側の u32 を確かめられるので T のままでよいが、変異を書く段の最初に 1 本で GCC・Clang の両方の結果を確かめ、畳まれなければ同じマクロの形にする。
- fable P3-3: 検査器のホストの試験 (A1 の 2 出力、E2 の CRT の未解決) は既存の登録 ID link_layers の中の host の場面として置き、gates は ["push", "main"]。登録の外には置かない。
- 合流順: 本線 wt/layers (共通のシェルの R3 10 辺、PCI の宣言) を先に main へ。この設計の段はその main の上で、基点を取り直して始める。段 A1・A2・B1・B2・C1・C2・D1・D2・E2 は本線の合流を待たずに着手できる物から並べる (ownership.mk の衝突は統合の時に PM が解く)。E1 と「登録」は本線の合流の後。

## 段 A1・A2 の実装で設計者が決めたこと

- 共通の時計 TU は旧定義を持つ構成に合わせ、x86 では SQLite、PowerPC では FEP のソース集合が選ぶ。SQLite 試作部品のスタブとコンパイル専用の型検証 TU は常駐定義を組み込まない。
- 書式化の型変異には常駐表が先に読む fep_resident.h のガードを使い、常駐表の宣言だけを long に切り替える。製品のコンパイル引数と検査器の型抽出は共通のままにする。

### 段 D1・D2 の実装で設計者が決めたこと

- 型変異用に contract.c の前処理だけで OS32_LAYER_PROBE_CONTRACT を定義する。
- 入口のフレーム寸法は kernel_entry.h に残し、入口の契約は各読者が直接 include する。

## 段 B1・B2 の実装で設計者が決めたこと

- 独立ブートの include 検索から x86 のディレクトリを外し、初期ブートの依存ヘッダに PPC の arch_io.h・ppc_frame.h・ppc_oea.h を加える。

## 段 E1 の実装で設計者が決めたこと

- InstTarget を inst_target.h に置き、機種ごとに形の異なる HdprepGeom・HdprepPlan は両契約から既存の platform_install_layout.h を通じて使う。

## 段 E2 の実装で設計者が決めたこと

- V86 セッションの 4 slot は整数を返すため、absent_result の既存の NOSYS を使う。
- PC-98 が使う V86 の弱実装は C_COMMON_PC98_PENDING で選び、既存の order.mk によるリンク順を保つ。
- 生成結果を比較した ABSENT 76 slot の内訳は、既存の 72 slot と新規の V86 セッションの 4 slot。
