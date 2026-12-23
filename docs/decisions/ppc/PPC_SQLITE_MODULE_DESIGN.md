# PowerMac の SQLite を `/boot/sqlite.mod` にする (確定設計)
出所: ppc-sqlite-mod/DESIGN.final.md、fable 起草、Opus・sol のレビュー、PM の採否 (2026-12-23 確定)

> 状態: **実装中 (2026-12-23)** — S2 まで実装済み。S3 の荷物の部分は済み。静的 FEP の枝の削除は残る。

設計時の測定対象は 6f0387c07 の build/out/ppc-powermac/。
決定: U104・U106、ユーザー「pc98にあわせないと」。前提: シングルタスク、起きない場面の手当て無し、両機種で命令・文言・振る舞いを揃える、測定は製品に入れない、PowerMac の SQLite はハードウェアの FPU。
数字の印: 【実測】= 今の像・map・.o を測った値、【見込み】= 実測からの足し引き (リンクしていない)。

## 1. 今の作りと PC-98 の作り
### 1.1 PowerMac (静的)
| 項目 | 実物 |
|---|---|
| 選択 | sys/conf/features/sqlite.mk の GAS_ARCH_EXEC (ppc は sqlite_stack_ppc.S と sqlite-static.mk)。sqlite-static.mk が常駐の一覧と hard の群 SQLITE_HARD_C を決める |
| リンクの群 | build/targets/ppc-powermac.mk の KB_HARD。hard の TU を `-mhard-float -Os` (KB_TU_FLAGS) で組み、`ld -r` (KB_GROUP)、.gnu.attributes の書き換え (KB_OBJCOPY)、`--undefined=sqlite_module_init` (KB_KEEP_SQLITE) で静的リンク (KB_LINK_COMMAND)、kboot_audit に群を渡す (KB_SQLITE_AUDIT) |
| 入口 | sys/kern/sqlite_static.c の sqlite_static_boot → `sqlite_engine_body_start(LEDGER_OWNER_KERNEL, …)` → SQLITE_ONLY・public=1 |
| 呼ぶ所 | sys/platform/powermac/ppc_kernel.c の platform_boot_run (`#if OS32_HOOK_KAPI_DB && !PPC_FD_PROFILE` の中、root と HDD の mount の後・exec の前)。FEP は `hdd_root_ready` の時だけ `fep_boot_static()` |
| pool・別 stack・保護ページ・FP | 共通の sys/kern/sqlite_engine.c の sqlite_engine_body_start (pool 512 KiB、stack 32 KiB + 1 ページ) と sqlite_engine_run (`arch_kernel_fp_begin/end` と別 stack)。境目は整数だけ (facade 39 本) |
| FEP・KAPI | fep.mod は既に部品 (ID 3)。`os32_sqlite_snprintf` は整数だけの常駐版 (sys/platform/powermac/fep_imports.c の os32_sqlite_snprintf)。KAPI db_* の門は `services_public` (sys/kapi/kapi_db.c の DB_MODULE_READY) |
### 1.2 PC-98 (部品)
- 選択 sys/conf/features/sqlite.mk の MODULE_MK_sqlite、本体 build/sqlite-proto.mk の SQLITE_PROTO_OBJS、VA 0 で `--emit-relocs` (sqlite.elf)、mkmod で ID 2 (pack_sqlite)。import 29 本 (tools/prototypes/sqlite_imports.def)、export 1 本。
- 起動 sys/platform/pc98/kernel.c の platform_boot_services → `services_boot()` (段は kernel_boot_memory.inc で SERVICES_UNICODE)。sqlite_engine.c の services_boot: 必須の 2 本 (sys/kern/module/module_schema.h の MODULE_REQUIRED_PATHS) の stat → 無ければ rollback → MINIMAL。在れば `os32_sqlite_start` → 自己試験 → `fep_boot_start(&sqlite_handle, …)`。
### 1.3 違いと後の形
| | PC-98 | PowerMac (今) | 後 |
|---|---|---|---|
| 本体 | /boot/sqlite.mod | カーネルに 442,720 B【実測】 | /boot/sqlite.mod |
| 起動の入口 | services_boot | sqlite_static_boot + fep_boot_static | services_boot |
| 浮動小数点 | soft-float を同梱 | FPU | FPU のまま (部品の中だけ) |
| 部品が無い時 | MINIMAL、db_* は NOSYS | 起きない | 同じ文言で MINIMAL |
| pool・stack の持ち主 | 部品 | KERNEL | 部品 |
| `ver` | stack high-water・services の 2 行 | 製品では 1 行も出ない (FD の時だけ、ver_backend.c の pm_ver_image) | FD 以外に同じ 2 行 |
### 1.4 統合の判断 (POLICY_DEV §1)
同じ役目は PC-98 に在る (sqlite.mod と services_boot)。起動は共通の 1 実装にでき、違いは組み方 (mk) と FP の種類だけ。計画 (B08 の任意の段・U104・U106) と合う。ID 2 の上限の行は変えないので S0 (枠 32) を待たない。元の B08 の行 (PPC_MODULE_ALIGN_X86_DESIGN.md「分担と着手順」) との違いは、`os32_sqlite_snprintf` の整数版を残す事、root の予算と HDD の荷物の話 (§4・§5)、試験の名前が旧い事 (§6.3) の 3 つ。

## 2. 起動
### 2.1 SQLite を使う物と時点
| 使う物 | 最初に使う時点 |
|---|---|
| 設定の読み (fep_boot.c `services_settings`) | services_boot の中、SQLite の開始の後 |
| FEP の辞書 (fep.mod) | fep_boot_start の中 |
| KAPI db_* (libos32db・cfg・os32_msg・install の recover-settings) | アプリから (最初は shell)。閉じていれば NOSYS、os32_msg は英語に戻る (userland/lib/msg/os32_msg.c の os32_msg_load) |
| machcfg・GFXMODE・起動ロゴ・LAN・USB・音 | SQLite を使わない |

カーネルが SQLite を呼ぶ最初は ppc_kernel.c の platform_boot_run だけ (Opus も確認)。部品を読む前に使う所は無い。
### 2.2 置き換え
- ppc_kernel.c の platform_boot_run の `#if` は残し、中を `services_stage = SERVICES_UNICODE; services_boot();` にする。代入をここに置くのは、`services_stage` の定義が sys/kern/sqlite_engine.c にしか無いで、SQLite の無い像 (救済 FD) も console_text.c を通るから。
- 順は PC-98 と同じ: 必須 2 本の stat → sqlite.mod → 自己試験 → 設定 → 辞書が無ければ SQLITE_ONLY、在れば fep.mod → READY。`hdd_root_ready` の条件は消える (辞書は HDD にしか無いので結果は同じ)。
- `lib/sqlite3/os32_sqlite_test.c` を PowerMac の選択に足す (ktime_ticks.c は sys/conf/features/fep.mk の C_FEATURES で既に入る)。
- FEATURE_SQLITE=1・FEATURE_FEP=0 の組: どの像にも無い (.mk・.py・.toml・.sh を引いて、在るのは両方 0 の救済だけ。既定は build/platform/powermac.mk の `FEATURE_FEP ?= FEATURE_SQLITE`)。services_boot は fep_boot.c を呼ぶので、build/select.mk の FEATURE_SQLITE の中に「FEATURE_SQLITE requires FEATURE_FEP」の $(error) を足して組めない組にする。分岐は作らない。
### 2.3 無い・読めない時 (PC-98 と同じ)
- ファイルが無い時は stat で戻るので `[sqlite] module rc=` は出ない (sqlite_engine.c の services_boot)。見る行は `[services] rollback stage=… rc=…` と `[services] MINIMAL public=0 …`。
- ファイルは在るが読めない・照合で落ちる時は `[sqlite] module rc=<0 以外> pair=…` の後に同じ 2 行。
- 振る舞い: db_* は NOSYS、`db_last_error` は "SQLite module unavailable"、表示は英語、IME は素通し、`ver` は MINIMAL。起動は止めない。PowerMac だけの `[sqlite] static rc=` は消える。

## 3. 境目
### 3.1 import / export
- import は PC-98 と同じ def の 29 本 (`sqlite_imports.powermac.def` は作らない)。PowerMac のカーネルに今 無いのは `vfs_fd_set_sqlite_db` だけ【実測、nm】で、sys/fs/vfs_fd.c の vfs_fd_set_sqlite_db に在り、生成の sqlite_kexports.o をリンクすれば入る。
- stub は既存の PowerPC の形 (gen_sqlite_imports.py `--target ppc-powermac`)。VFS は部品用の生成 (tick_count → `ktime_ticks()`)。`--static-vfs` は消す。
- export は `sqlite_module_ops` 1 本。lib/sqlite3/os32_sqlite_module.c は変えない。
- hard-float の側から kprintf を呼ぶ時は整数とポインタだけ (今の契約のまま)。
### 3.2 FP・別 stack・保護ページ
- 仕組みは共通の sqlite_engine.c のまま。部品の命令が走るのは `sqlite_engine_run` の中だけ (初期化も sqlite_engine_body_start)。持ち主が KERNEL → 部品 (sqlite_start) に変わり、回収は部品の持ち主の回収に乗る。
- `os32_sqlite_snprintf` の整数版は残す (hard/soft の境目に va_list を渡さない)。目印 `OS32_SQLITE_STATIC` (sqlite_outer.c の OS32_SQLITE_STATIC・gen_sqlite_imports.py の OS32_SQLITE_STATIC・ppc-powermac.mk の OS32_SQLITE_STATIC) は改名しない。名前は「静的」だが、意味は「整数だけの整形を常駐が持つ」。
### 3.3 上限 (ID 2 の行 = tools/module_schema.py の COMPONENTS、変えない)
| 項目 | 上限 | 見込み | 根拠 |
|---|---|---|---|
| image | 524,288 | 約 488,000 (93%、余り 約 36 KB) | 本体 約 447,000 (map の寄与 442,720【実測】+ kstring・divdi3・shift_di・softfloat の状態・stub 約 4 KB) + 前置き 約 40 KB (再配置・import・名前の表をページに丸める、mkmod.py の build) |
| mem | 524,288 | 約 451,000 | bss 2,549【実測】 |
| 再配置の記録 | 4,096 | 約 3,000 (73%) | 群の ADDR16_HA 1,148 + ADDR16_LO 1,199 + ADDR32 587 = 2,934【実測、Opus・sol も再現】+ stub 29 × 2。REL24・REL32 は照合だけ (tools/ppc/module_rela.py の ppc_relocations)。small data・GOT は無い |
| load_span | 544,768 | 約 491,000 | 前置き + mem (mkmod.py の build) |

image の余りが 7% なので、S1 で実物を組んで照らす。越えた時だけ行の変更を S0 の後に回す。
### 3.4 部品の中に入れる物 (`-mhard-float -Os` を基本とする、属性の書き換えは要らなくなる)
sqlite3.c (`-std=gnu89`、今の sqlite3.o と同じ)・生成 VFS・os32_sqlite_module.c・lib/kmath.c・lib/softfloat_abi.c・SOFTFLOAT_CONV 9 本・softfloat の状態 4 本・lib/divdi3.c・lib/shift_di.c・sys/kern/kstring.c と kstring_c.c・sys/arch/ppc/sqlite_restore.S・slot・stub。
共通のソースから CPU 固有のレジスタ復元を呼ばないように、生成 VFS・os32_sqlite_module・softfloat_abi・divdi3・f64_to_i64・f64_to_ui64・s_roundPackToF64・s_normRoundPackToF64 は `-O2`。常駐の kexports は PC-98 と同じ生成元を使う。
softfloat はビッグエンディアンのヘッダ (ppc-powermac.mk の KB_SF_HEADERS の生成と `-I- -iquote`) で組む。この行は常駐 (softfloat_bits と状態 4 本、kapi_db.c が使う) の為に残し、新しい mk の softfloat にも同じ指定を付ける。SQLITE_GENERATED (生成物への依存と include) も残す。
### 3.5 共通・消える物・PC-98 のバイト
- 共通のまま: sqlite_engine.c・sqlite_outer.c・os32_sqlite_module.c・sqlite_imports.def・mkmod.py・module_schema.py の行。mk は別 (build/ppc-sqlite-module.mk、ppc-fep-module.mk の形、ld script は build/ppc-module.ld)。sqlite-proto.mk は i386 と soft-float と vmkernel の pair に結び付いているので触らない。
- 消える (S2): sys/kern/sqlite_static.c、sys/conf/features/sqlite-static.mk、ppc-powermac.mk の群 (KB_GROUP・KB_HARD の内 §3.4 で残す行以外)、tools/ppc/sqlite_attributes.py、kboot_audit の `--sqlite-group`、sqlite_engine.h の `sqlite_static_boot`。
- 消える (S3): 静的の枝 2 本 = sys/kern/fep_boot.c (`fep_boot_static` と `sqlite ? … :` の枝) と sys/kern/ime/fep_module.c (`static_sql_ready` と `!sqlite` の枝)。
- PC-98 のバイト: S1・S2 は 1 つも変えない (共通の fep_*.c を触らない)。変わるのは S3 の 2 本だけ。

## 4. 像ごと
| 像 | 今 | 後 |
|---|---|---|
| core・link・neg1 (root 無し) | SQLite 無し | 変えない |
| sh・link-sh (試験の RAM root) | 静的 | root に sqlite.mod (fep.mod は既に在る)。LZ4 は 452 + 297 = 約 749 KiB。辞書が無いので SQLITE_ONLY |
| 製品の RAM root (CD で起動) | 静的 (FEP は動かない) | 載せない → MINIMAL。PC-98 の FD (2026-11-11 から sqlite.mod 無し、docs/08_build.md「起動 FD と MINIMAL」) と同じ |
| C-GUI の受入の root | 静的 | 載せない → MINIMAL。今 950 KiB で、+297 は上限を越えてビルドが止まる (root_pair.py の MAX_FRAME・build)。日本語の GUI の受入は HDD の製品の像で見る (段 G)。読まれない fep.mod も載せない |
| 救済 FD・実 CD (ppc-powermac.mk の PPC_RESCUE_FLAGS) | SQLite 無し | 変えない |
| HDD | 静的 (PRODUCT.ELF の中) | `/boot/sqlite.mod` を MINIMAL.PKG に直に入れる (上限 128 項目の内) |

- CD で起動した時: 導入 (install・cdinst) は動き、recover-settings は PC-98 の FD と同じ NOSYS の案内、表示は英語。
- 荷物へ直に入れる部品は root の像を通らず pair が付かないので、tools/ppc/install_packages.py で `bind_module(file, pair)` (root_pair.py の bind_module) を 1 回呼んでから入れる (Opus・sol とも妥当と確認)。
- S3 の荷物の部分は済み。製品・診断 CD の fep.mod と messages.db を HDD の荷物へ直入れする。ime.bin の移動は取り下げた。CD で命令を外すと `ime on` が `ime: could not enable Hiragana mode` から command not found に変わるため、root に残して HDD に写す。

## 5. 大きさ
### 5.1 読む量と、動いている時の RAM
| | 今【実測】 | 後【見込み】 |
|---|---|---|
| CD の起動で読む量 | PPCKERN.ELF 2,266 KiB (カーネル 1,279 + root の枠 732) | 約 1,834 KiB (−432)。S3 の後は さらに削減 |
| CD の起動の RAM (SQLite の分) | 約 983 KiB (本体 435 + pool 512 + stack 36) | 0 (読まない) |
| HDD の起動で読む量 | PRODUCT.ELF 1,534 KiB | 約 1,579 KiB (PRODUCT 約 1,102 + sqlite.mod 約 477)。+約 45 は前置き |
| HDD の起動の RAM (SQLite の分) | 約 983 KiB | 約 1,028 KiB。前置きの約 40 KiB は開始の後も部品の持ち物として残る (module_runtime.c の module_load) |
| 常駐 (カーネルの帯) | resident の終わり 0x318000 | 約 0x2AC000 (−約 432 KiB) |
### 5.2 root の LZ4 後 (上限 1,024 KiB、枠は LZ4 をページに丸めて +1 ページ、root_pair.py の MAX_FRAME・build)
測り方: root.iso を python の lz4 (HC 12、root_pair.py の compress と同じ) で 742,514 B = 725 KiB【実測】。SQLite の本体のバイト列 442,720 B + 再配置の記録の模擬を root.iso に足して圧縮し直すと +297 KiB【見込み】。fep.mod 56・ime.bin 22 KiB【実測、単体】。

| 積み上げ (KiB) | 製品の RAM root |
|---|---|
| 今 | 725 |
| sqlite.mod | 0 (載せない) |
| 音の枝・ドライバの部品 (与えられた見込み) | +190・+50 |
| S3 (fep.mod・messages.db を荷物へ) | 再計測 |
| 計 | 約 887 (余り 約 133) |
### 5.3 起動の時間
HDD は ext2 から約 477 KiB を 1 回読み、再配置 約 3,000 件。fep.mod と辞書の読みより小さい【見込み。測るなら kdebug の側】。CD は読む量が減る。

## 6. 変更・段・検査
### 6.1 ファイルごと
| 区分 | ファイル | 変更 | 段 |
|---|---|---|---|
| PowerMac | build/ppc-sqlite-module.mk (新設) | hard-float の本体・softfloat (BE)・stub・sqlite.elf・sqlite.mod・sqlite_kexports.o・生成物の持ち主の行 | S1 |
| 共通 | sys/conf/features/sqlite.mk、build/select.mk の FEATURE_SQLITE | ppc の分岐を消し os32_sqlite_test.c を共通へ (stack の asm は機種ごと)、SQLITE に FEP を要る組に | S2 |
| 共通 | tools/gen_sqlite_imports.py | `--static-vfs` を消す | S2 |
| 共通 | sys/kern/sqlite_static.c・sys/conf/features/sqlite-static.mk・sqlite_engine.h | 削除 (常駐の一覧は sqlite.mk へ) | S2 |
| PowerMac | build/targets/ppc-powermac.mk、build/ppc-install-boot.mk の PRODUCT.ELF | 群・KEEP・audit の引数を消す (§3.4 の行は残す)、sh・link-sh の root に sqlite.mod | S2 |
| PowerMac | tools/ppc/install_packages.py の installer_packages・required | sqlite.mod に pair を付けて MINIMAL.PKG へ、required に足す | S2 |
| PowerMac | sys/platform/powermac/ppc_kernel.c の platform_boot_run | §2.2 | S2 |
| PowerMac | sys/platform/powermac/ver_backend.c | FD 以外で `services_ver_state` を集め、PC-98 の sys/platform/pc98/ver_backend.c の pc98_ver_image と同じ 2 行を出す。FD の枝 (pm_ver_image) は残す | S2 |
| PowerMac | tools/ppc/sqlite_attributes.py・tools/ppc/kboot_audit.py の sqlite の引数 | 削除 | S2 |
| 共通 | sys/kern/fep_boot.c・sys/kern/ime/fep_module.c | 静的の枝を消す (§3.5) | S3 |
| PowerMac | ROOT_MANIFEST の生成・install_packages.py | fep.mod・messages.db を荷物へ直入れ | S3 |
### 6.2 追従させる表 (S2 の完了条件)
| 所 | 直し |
|---|---|
| tests/infra/ppc_install_media.py の verify | MINIMAL.PKG は完全一致の照合。`/boot/sqlite.mod` の期待を「組んだ sqlite.mod に pair を付けたバイト」で足す (S3 で fep.mod も同じ形に) |
| tests/support/ppc_fixture.py の diagnostic_media・link_media・hfs_cancel_media・palette_media | `KB_BODY_OUT` (群の置き場) を消すか部品の置き場へ。sites.py で確かめる |
| tests/infra/ppc_fd_media.py の verify | `sqlite_module_init` が無い事の判定は常に真になる → `services_boot` が無い事に替える |
| tests/support/ppc_hdd_install.py の product_shell | `[sqlite] static rc=0` → `[sqlite] module rc=0` |
| tests/system/ppc_fd_boot.py の foreground・exercise | 変えない (FD の `services: MINIMAL public=0` を残す事の確かめ) |
| tests/registry.toml (`sqlite_vfs_wrong_cpu`)・build/sources/ownership.mk・tests/registry.config_sources.toml・tools/build_compare.py・tools/ci/replay/move_map.json | 群の道 (sqlite-cache) を指す行を部品の道へ |
| 文書 | PPC_MODULE_ALIGN_X86_DESIGN.md (B08 を済みに)・docs/design/kernel/sqlite_engine.md・docs/08_build.md |
### 6.3 段 (各 1 日以下、6 構成を全部組んでから返す)
| 段 | 中身 | 読む節 | 完了条件・触る検査 | 変異 (2 本まで) |
|---|---|---|---|---|
| S1 | sqlite.mod を組むだけ (root にも荷物にも入れない)。製品は静的のまま | §3.1・§3.3・§3.4 | リンク後の未解決参照が 0 (import 29 本は stub で解決)、image・mem・記録の数・load_span の実測を §3.3 に照らして報告、FP の命令が部品の中だけに在る事 (objdump)、PC-98 のバイト不変。ppc_media_build・include_layers・link_layers | 生成物の持ち主の取り違え 1 本 |
| S2 | 実装済み。切替 (§6.1 の S2 の行と §6.2 の表) | §2・§3.2・§3.5・§4・§6.1・§6.2 | ppc_media_build・ppc_boot・ppc_install_media・ppc_fd_media・ppc_fd_boot・HDD の導入。id は os32-touched-checks で引く。PC-98 のバイト不変 (build_compare で関数ごと) | (1) import の名前を 1 つ変える → 契約の照合で拒まれ `[sqlite] module rc≠0` → MINIMAL (2) `arch_kernel_fp_end` を抜く → 次の engine_run が断られ、自己試験か設定の読みで rc≠0 → public=0 でシェルまで上がる。後始末も断られて回収を確かめられないので、表示は MINIMAL_QUARANTINED (PC-98 と共通の道) |
| S3 | 静的の枝 2 本を消す、fep.mod・messages.db を荷物へ、文書 | §3.5・§4・§5.2 | ppc_install_media・sites.py、PC-98 は fep-core-boot と NP21/W の受入 1 回 (本線に頼む) | 無し |
### 6.4 受入 (S2)
- QEMU、7455 と 7400、-icount 無しを先に。(1) HDD に導入して HDD で起動: `[sqlite] module rc=0`、`ver` に stack high-water と `services: SERVICES_READY public=1`、`ime` で変換、日本語の表示。(2) 製品の CD で起動: `[services] rollback …`・`MINIMAL public=0`、導入が通る、英語の表示、`cfg`・`ime`・recover-settings の文言を PC-98 の FD の時と見比べる。(3) HDD の /boot/sqlite.mod を消して起動: (2) と同じ 2 行、shell まで上がる。(4) sh の root に dbprob と fp_probe を入れて手で回す (実数 1 件を書いて読み戻す往復を含む)。登録検査は無い (dbq は PC-98 専用、元は userland/ppc/dbprob.c・fp_probe_main.c)。
- 実機 G4: QEMU の (1)〜(3) が通った像で HDD の起動と `ver`・`ime` を実機ノートに頼む。完了条件には入れず、台帳に 1 行。
### 6.5 順
- S1 は段 N1 (同じ mk と install_packages.py を触る、実装中) の後。ドライバの段とは同じ 2 ファイルを触るので 1 枠で順に (L0 の後・GEM の前に S1 → S2 を挟むと、帯が約 432 KiB 空く)。
- 音の枝 (PR #38) とは独立。後から入る方が ROOT_MANIFEST と required を 1 回 rebase。
- 本線の B8b (sqlite_engine.c・fep_boot.c の IME_DICT_PATH) より S2 が先。S3 の fep_boot.c は B8b と前後を本線と決める。gen_sqlite_imports.py は #44 の後に rebase。nic-split は触らない。

## 7. 未決
無し (r1 の 3 件は PM の採否で決着)。
