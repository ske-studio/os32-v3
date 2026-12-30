# TASK_PPC_ALIGN_X86 — PowerPC の作りを x86 に寄せる (2 重の実装を取り除く)

> 状態: **実装中 (2026-12-26)** — main 279607c2c のコードと照合した。残りは §7 の表だけを見る。§2・§3・§6 は行ごとの結果。前提は [POLICY_DEV §10](../../POLICY_DEV.md)「x86 に揃える」と U107「基本全部そろえる」。
> 完了の基準: (U155) 同じ役目のソースが 2 本ある所が 0 で、1 つ直す・足す時に手を入れる所が 1 か所になっている。機種の側に残すのは物理の理由の物だけで、[ARCH_COMPAT_CONTRACT §9](../../decisions/ARCH_COMPAT_CONTRACT.md#9-機種の作りの違いの一覧-x86-に揃える前提の例外) に「残す」と書く。動作が同じでもソースが 2 本なら、済んでいない。残りは §7 (動作の違い) と §8 (ソースの 2 本)。

## 0. ユーザー決定 (2026-11-20)
- 「x86 に揃えるは大前提です。動作実績は x86 しか無いためです」。
- 「とりあえず x86 前提でまず KAPI の機能を揃えましょう。そのうえで 2 重実装を取り除きます」。
- 「もし実装が間に合わなくて PPC が暇になったら、先般の x86 の実装に寄せる作業を重さの軽いものから処理していくことを文書化して進捗を管理してください」。

- 2026-11-20 夕: 「最初の PowerPC での動作確認に作った実装です。破棄して x86 に寄せてください。まだ前提が渡っていないようです」— 5d (シェルの切り替え) の前提として、**B03・B09・B15 (と要る分の B01) を KAPI の埋めの後でなく今** 進める (シェルを x86 のシェルに寄せてから 5d を公開する)。仮の作りに合わせた分岐を足す案 (5d の受入の (a)) は取り消し。

- 2026-11-20 夕: 「今から実装するものはよせて」— 新しく実装する段は x86 の形で作る (新しい 2 重を作らない)。段 7a の S1 (FEP を x86 は module・PowerPC は静的に分けるビルド) は止めた — PowerPC でも x86 と同じ module の読み込みで FEP を使う形（SQLite は静的を維持し、module 化は任意） (B08・C04) に設計し直す。

- U107 第 1 段（済み）— PowerMac の HDD に [命令 24 本と文書・設定 5 件](../../design/platform/powermac/README.md) を追加。

## 1. 進め方
- **取り方**: §7 の順に、状態が「未着手」の行を取る。取ったら状態を「設計中 (担当・日付)」に書き換えてから始める (同じ行を 2 人が取らない)。
- 1 行 = 1 段の目安 (重い行は設計で分ける)。設計は astra 起草・sol レビュー、実装は astra・sol レビュー (ROLES §0)。x86 の振る舞いは変えない — x86 の形に PowerPC を寄せる。共通を PowerPC に合わせて曲げない。
- 寄せた後に残る違いは ARCH_COMPAT_CONTRACT §9 の行を「残す (理由)」に直すか、行を消す。
- 揃った機能の追加・変更・直しは、両機種を同じ候補で入れる (U146)。

- [B04 の LAN と前景での poll](../../decisions/ppc/PPC_ALIGN_B04_DESIGN.md)
- [B07 の製品・受入の起動媒体](../../decisions/ppc/PPC_ALIGN_B07_DESIGN.md)
- [B10 のログ経路と起動診断](../../decisions/ppc/PPC_ALIGN_B10_DESIGN.md)
- [B08・C04 の部品読み込み](../../decisions/ppc/PPC_MODULE_ALIGN_X86_DESIGN.md)
- [RAM root の LZ4 展開](../../decisions/ppc/PPC_ROOT_LZ4_DESIGN.md)
- [B05 の HDD root と /host の mount](../../decisions/ppc/PPC_ROOT_MOUNT_ALIGN_X86_DESIGN.md)

## 2. B — 揃えられる 2 重 (重さの軽い順)
| 順 | ID | 役目 | 重さ (調べの見込み) | 状態 |
|---|---|---|---|---|
| 1 | B15 | sys_switch_shell の提供の判定 (段 5d の門のマクロ) | 40–140 行、3–6 ファイル | 完了。EXEC 像の公開表に結線済みで、5d 専用旗の追加は不要 |
| 2 | B14 | KCG の提供者の接続 | 45–150 行、4–7 ファイル | 済み (2026-11-20、main 50691f607 — ANK・JIS の読み出しを sys/dev/video/kcg/kcg_read_provider.inc で x86 と PowerMac が共有、x86 の vmkernel.lz4・kcg.mod は一致、ARCH_COMPAT_CONTRACT §9 に行) |
| 3 | B13 | exec の回収とカーネルの親の形 | 85–220 行、5–9 ファイル | ほぼ済み。exec・appslot・回収は共通。残りは、カーネルの中の例外からシェルへ戻れる範囲 (§7 の 5) |
| 4 | B12 | SFS の scope の実行の包み | 90–240 行、4–8 ファイル | 済み。rshell と `sfs run` は `userland/shell/rshell.c` の 1 本で、機種の分岐は無い |
| 5 | B11 | ver/sysinfo とメモリの内訳 | 110–270 行、5–9 ファイル | 済み (2026-11-20、main fe906b179 — 共通の ver_info・ver_format・ver_backend_contract、x86 の関数差は許容の 4 つ、QEMU 3 本・NP21/W の mem_stat と互換の受入 PASS) |
| 6 | B10 | ログの経路と起動の診断の出力 | 160–360 行、6–11 ファイル | 診断の出力は済み ([設計](../../decisions/ppc/PPC_ALIGN_B10_DESIGN.md))。boot.log も済み |
| 7 | B09 | シェルの libc の接着・登録のコマンドと既定値 | 170–420 行、7–13 ファイル | 済み。両機種とも同じシェルのソースと命令の組。機種専用の設定は無い |
| 8 | B08 | SQLite の初期化とリンク (module か静的か) | 210–450 行、6–11 ファイル | 済み。sqlite.mod・fep.mod とも部品 (U106)。組み方の規則は 2 本 (§7 の 14) |
| 9 | B07 | ビルド・配布・試験の像の作り方 | 240–520 行、8–15 ファイル | 済み。CD で起動し、[HDD に入れて HDD から起動する](../../decisions/ppc/PPC_HDD_INSTALL_DESIGN.md)。網の第 2 段 (段 C) は未実装で、`of_loader.c` は断る。要ると決まるまで作らない |
| 10 | B06 | 端末・入力の接続の方針 | 250–560 行、7–12 ファイル | 済み。入力は共通の `input_register`・`input_legacy_register` に各機種の後端が登録する。端末の装置の違いは残す (物理) |
| 11 | B05 | root と /host・装置の名前と mount の手続き | 260–600 行、7–13 ファイル | 済み (HDD の ext2 root と共通の mount) |
| 12 | B04 | LAN の運用・link の poll・rshell | 320–680 行、8–14 ファイル | 製品は済み。製品の像は共通の link と rshell。旧い PLN1 は link を使わない像だけに残る (§7 の 17) |
| 13 | B03 | シェルの枠・再起動 (PowerPC の常駐シェルを ID 1 に) | 350–700 行、6–12 ファイル | 済み。`sys/kern/init/shell_loop.c` を両機種が使う |
| 14 | B02 | 表示の選択・予約・描画の持ち主 | 400–850 行、8–15 ファイル | 済み。表示の門のマクロは無く、共通の `gfx_provider` に of_fb を登録する。モードとパレットは §7 の 8 |
| 15 | B01 | 起動の段取りと exec の初期化 | 450–950 行、9–18 ファイル | 残り (§7 の 4 と 18) |

## 3. C — 片方にしか無い (決めが先)

各行で「x86 に足す / PowerPC に足す / 片方のままでよい」をユーザーに確かめてから B と同じ形で表に足す。洗い出しは 2026-11-20 の物なので、取る前に今の main と照らす。

C01 GUI シェルと共有ライブラリ、C02 製品の記憶装置と ext2/FAT、C03 IME/FEP と字形、C04 部品の loader と kdebug/hwdev、C05 自己試験、C06 KAPI の未接続、C07 system.cfg、C08 汎用 IRQ の登録と統計、C09 常駐カーネル CLI (開発用は最後に外す)、C10 boot.log の保存、C11 音と buzzer、C12 シェルの特権と子の実行、C13 緊急回復と描画の復帰、C14 OF・実機の観測と診断像、C15 USER の診断バイナリ。

照合 (2026-12-26、main 279607c2c):

| ID | 結果 |
|---|---|
| C01・C02・C07・C12・C15 | 済み。GUI、ext2/FAT、system.cfg、子の実行、試験の荷物 (DEBUG) は同じ一覧から。x86 だけの試験は `userland/diag/x86`・`pc98` に置く (U138) |
| C03 | FEP・日本語入力は済み (N6)。字形の部品は片方のままでよい (§7 の 9) |
| C04 | loader と kdebug の窓口は済み。中の命令は残り (§7 の 6)。hwdev は PC-98 の装置の診断なので片方のまま |
| C05・C13 | 残り (§7 の 6) |
| C06 | 済み。残る不在は物理の理由 (ARCH_COMPAT_CONTRACT §9) |
| C08 | 共通の `irq.c` と USB の割り込みは済み。GEM と音は残り (§7 の 10・11) |
| C09 | 残り、最後 (§7 の 17) |
| C10 | 済み |
| C11 | PCM・ソフト FM・mucom は済み。ブザーも済み (§7 の 7)、G4 での音は台帳 PPC-OPNA-S6 |
| C14 | 片方のままでよい。OF と、直列の端子が無い G4 の観測の道 |

## 4. 進み
| 日付 | 行 | 担当 | 結果 |
|---|---|---|---|
| 2026-11-20 | B14 | os32powerpc | 設計中 (astra 起草・sol レビュー、PowerPC の機械の ~/os32-tmp/run/ppc-align-b14/) |
| 2026-11-20 | B14 | os32powerpc | 実装済み、sol のレビュー中 |
| 2026-11-20 | B11 | os32powerpc | 設計中 (B13・B12 はシェルの寄せの後に回した) |

## 5. ユーザー決定 (2026-11-20、設計書の見直し)

- 表示の門のマクロ (段 5c) は入れたまま、B02 で後に取り除く。
- 辞書と学習のパスは x86 と同じ。書ける媒体が整うまで学習は公開しない。ramfs の `/db`・`/dbu` は使わない。
- 開発用の常駐 CLI と旧い kboot の像は、x86 に寄せる作業の最後に外す。

## 6. 揃える段 (U107、2026-12-23 の棚卸し)

G2 で GUI.PKG を両機種の Normal 以上に揃えた。G3 の [製品受入](../../design/tools/ppc_gui_accept.md) は HDD 起動で行う。G4 の実機は別段。


残してよい違いは [ARCH_COMPAT_CONTRACT §9](../../decisions/ARCH_COMPAT_CONTRACT.md#9-機種の作りの違いの一覧-x86-に揃える前提の例外) の「残す」の行だけ。大きさは見込み (小 = 半日、中 = 1〜3 日、大 = それ以上)。

| 順 | 段 | 揃える物 | 大きさ | 先に要る物 |
|---|---|---|---|---|
| 済み | U104・U106・音 | 装置の部品 (gem・atapi・awacs・opna・USB 7 本と、コントローラを見つけた時に読む ehci.mod)、sqlite.mod、PCM と mucom。G4 での音は台帳 PPC-OPNA-S6 | — | — |
| 1 | N1 | 済み (bdf4c0375、QEMU で合格 req423)。/bin の命令 24 本、許諾の文書、settings・filetypes の初期値 | 中 | — |
| 1b | N1b | 済み。/bin/sh.bin の内蔵命令と環境変数の既定値を PC-98 と共通化 | 小 | N1 |
| 2 | N3 | 済み。シェルの載せ替えの画面消去、失敗の表示、boot.log、`sfs lan off`・`peer` | — | — |
| 3 | N5 | 済み (bdf4c0375、QEMU で合格 req423)。起動ロゴを最長 8 秒見せ、キーで飛ばす (ユーザー 2026-12-23「PC-98 と同じ」) | 小 | — |
| 4 | [N2](../../decisions/APP_AND_PACKAGE_UNIFY_DESIGN.md) | 済み。C3 = 導入の CD の root は packages.yaml の fdroot から、C2 = 導入命令の heap | — | — |
| 5 | G0〜G3・G5 | 済み。GUI の起動 (`GUI=1`)、gshell・filer・edit_gui・about・端末・フォント。libos32gui は shlib (ユーザー 2026-12-23「PC-98 と同じ共有」)。大きい画面 (1920x1200) は N9 で済み | 大 | — |
| 6 | N4 | 済み。hsync での更新 (`hsync boot` → 再起動 → `hsync`) | 中〜大 | — |
| 7 | N6 | 実装済み。USB の鍵盤での日本語入力 (ローマ字の FEP、PC-98 と同じ操作)。[設計](../../decisions/ppc/PPC_USB_IME_DESIGN.md) | 中 | G4 は PPC-IME-RH |
| 8 | N7 | 閉じた。字形の部品 kcg.mod は揃えない (物理、§7 の 9)。パッドは H7 と xgip.mod で済み | — | — |
| 9 | N8 | 診断の部品は済み。残りは §7 の 6b だけ | 中〜大 | — |
| 10 | B06・B12・B13・B02 | 照合した (§2)。残りは §7 の 5・8 | 小〜中 | — |
| 11 | N9 | 16 MB を超えるメモリと、1920x1200 の GUI の面 | 大 | 済み ([RAM](../../decisions/ppc/PPC_HIGH_RAM_DESIGN.md)、[面](../../decisions/ppc/GFX_HIGH_SURFACE_DESIGN.md))。G4 の確かめ待ち |
| 12 | N12 | G4 の実パレットと画面モード | 中〜大 | G4 の HDD 起動 |
| 13 | N10 | 済み。[loop 用 FAT](../../decisions/fs/FAT_MODULE_DESIGN.md) は fatx.mod、USB メモリは usbstor.mod | — | — |
| 13 | N11 | [装置の割り込みの配送](../../decisions/ppc/PPC_IRQ_DESIGN.md) は段 1〜3 済み。残りは GEM (保留) と音の DBDMA (§7 の 10・11) | 中 | どちらも G4 の後 |
| 最後 | 片付け | 旧い kboot-* の像、起動の骨格の共通化 (2026-11-24「実装はしないでね」なので始める前にユーザーに確かめる) | 中〜大 | 全部 |

## 7. 「揃った」と言うまでの残り (2026-12-26、main 279607c2c と照合)

利用者から見える差を先に並べた。大きさは見込み (小 = 半日、中 = 1〜3 日、大 = それ以上)。状態を書いていない行は「未着手」。

| 順 | 残り | 今の違い (根拠) | 大きさ | 先に要る物 |
|---|---|---|---|---|
| 1 | boot.log | 済み。HDD の root に、PC-98 と同じ `/var/log/boot.log` (前回は `.1`) を残す | — | — |
| 2 | `sfs lan off`・`peer` | 済み。設定の読み方は共通の `sfs_lan_config`。PowerMac は無設定なら有効。off で消えるのは /host と netcd だけで、起動ログと rshell の LAN は残す (G4 は直列の端子が無い) | — | — |
| 3 | `kbdstat` | 差ではない。PC-98 の製品も、計測の像 (KDEBUG_MEASURE) でなければ NOSYS (`kbd.c` の kbd_diag・kbd_diag_log) | — | — |
| 4 | 起動の固定 2 秒 | PowerMac は LAN を始めた後に必ず 2 秒、直に見回る (段 2 の後は `platform_boot_root_ready` の中)。netcd の mount と検査 b04 の `ready` がこの間の見回りに頼る。PC-98 に無い。起動の流れの段 2〜5 では動かさず、G4 の実機で起動した後に決める | 小 | G4 の起動の後 |
| 5 | カーネル内の例外からの復帰 | 済み。[確定設計](../../decisions/ppc/PPC_KERNEL_FAULT_DESIGN.md) に従い、syscall 中の例外はアプリだけを終了し、停止時は理由を表示する | — | — |
| 6 | 診断の部品 (N8) | 済み。peek・自己試験・共通 op と import 表・[監査](../../design/kdebug/README.md) を共通化。[段 6](../../decisions/BOOT_FLOW_DESIGN.md) で頁照合と監査を行う。pool_model・appmem・Unicode も両機種で試す。slack・PCM・KCG は PC-98 固有 | 中〜大 | — |
| 6b | `peek -m` の範囲 | PC-98 は任意の物理番地、PowerMac は `hw` が許すレジスタの 1 語だけ。起動の写像の再設計の後に見直す | 小 | 起動の写像 |
| 6c | 自己試験の `time_now` | 起動の流れの段 2 で済み。待ちの口 `cpu_delay_us` を PowerMac の clock.c に置き (タイムベース)、PowerMac の kdebug の import に `sys_time_now`・`cpu_delay_us` を足して、`time_now` の項目を両機種で回す。`cpu_calibrate`・lease・ring3 の項目は PC-98 だけのまま | 小 | 18 の段 2 |
| 7 | ブザー | 済み。PCM の出口で矩形波を鳴らす。G4 で耳で確かめるのは未 | — | — |
| 8 | G4 のパレットと画面モード (N12) | `of_fb_v2.c` は OF の画面 1 つ・256 色に固定 | 中〜大 | G4 の HDD 起動 |
| 9 | 字形の部品 (N7) | 片方のままでよい。kcg.mod は CG ROM を読む装置のドライバで、PowerMac にその ROM は無い (U146 の例外) | — | — |
| 10 | GEM の割り込み (N11-4) | 保留 (2026-12-27)。PC-98 の LAN は `nic_host_irq_register`、GEM は見回りだけ。今も受信の後 5 ms は眠らず、待つ時も 1 ms 以内に拾うので、体感の速さは変わらない見込み (測っていない)。**再開の条件**: G4 で LAN が動いた事。**その時に実機で見る事**: STATUS の読みで要因が消えて線が下がるか、線の番号。**設計**: 起草だけでレビュー前 (PowerPC の機械の ~/os32-tmp/run/ppc-gem-irq/DESIGN.r1.md) — 確定した設計として扱わない | 中 | G4 の LAN |
| 11 | 音の DBDMA の割り込み | AWACS は tick の見回り | 中 | G4 の音 |
| 12 | 導入命令の heap (N2 の C2) | 済み。install 262144・cdinst 2097152 (`build/app.conf`) | — | — |
| 13 | フォントの守り | 済み。[確定設計](../../decisions/ppc/PPC_KERNEL_FAULT_DESIGN.md) に従い、フォント処理の二重呼び出しを断り、例外時は理由を表示して停止する | — | — |
| 14 | 組み方の 2 重 | sqlite・fep・アプリ・共有ライブラリ・SDK は済み。残りは kdebug の部品の規則だけ。担当は本線 | 中 | 6 |
| 15 | USB の読み込み表と割り込みの殻 | 要求表と IRQ 登録・解除を共通化。DMA 等は機種側に残す | 中 | 済み |
| 16 | 試験の 2 重 | `userland/ppc` の未使用・重複分 23 本を削除 | 中 | 済み。hello・fault はリンク試験、sndl_fault・fp_probe は CPU 固有の確認、guiprob は両機種の GUI 受入に残す |
| 17 | 旧い道の片付け | 像を powermac と link-sh に絞り、PLN1 と PDIAG の命令を廃止。手動の受入道具が残る | 中〜大 | — |
| 18 | 起動の骨格の共通化 (B01) | `ppc_kernel.c` と PC-98 の `kernel.c` が別の段取り。ユーザー (2026-12-27)「なるべく機種依存のない形で。」(2026-11-24 の「実装はしないでね」に替わる)。段取りは共通の 1 本に置き、機種の側は違う所の関数だけにする。全 5 段は実装済み (設計の状態行)。段と関数の対応は [BOOT_FLOW_DESIGN](../../decisions/BOOT_FLOW_DESIGN.md) §7 と [BOOT_FLOW_STUBS](../../decisions/BOOT_FLOW_STUBS.md)、前後の決まりは同設計の §3-5。段 2 は PowerMac の像を 2 種類にした版の上に作り、PowerMac のタイマーの仕事より先に入れる | 大 | — |
| 19 | エラーの文の色 | PowerMac の文字画面でも PC-98 と同じくエラーを赤で表示する | 小 | 済み |

逆向き (PowerMac に在って PC-98 に無い物):

| 物 | 決め |
|---|---|
| 起動のログを LAN でホストへ送る (`link_log.c`) | 片方のままでよい。G4 は直列の端子が無い。PC-98 は boot.log と直列で足りる |
| 起動の媒体の RAM root | V3_PLAN §9 の PC98-FD-RAMROOT で決める (PC-98 を寄せる候補) |

片方だけの部品 15 個: kdebug・fep は両機種にあり、規則だけが別 (14)。kcg は 9 (PC-98 の装置)。fm・pcm86・pcm・v86・e82557・lgy98・cirrus・trident・hwdev は PC-98 の装置か CPU、geforce は §9、awacs・gem は PowerMac の装置なので片方のまま。

## 8. ソースが 2 本ある所 (2026-12-27、main 435b441b6 を読んだ見込み)

`sys/platform/powermac` の 173 ファイル・13,127 行のうち、物理の理由で残す物 6,202、同じ役目の 2 本目 643、混ざり 4,815 (共通へ約 1,500、消す約 500)、使われていない物 1,467。手を入れる所は、束の合計で 201 → 約 112 の見込み。組んで確かめた数ではない。

| 段 | 中身 | 手を入れる所 今→後 | 担当・状態 |
|---|---|---|---|
| 0 | ソースの一覧 (ownership・order・機種の .mk) を、共通のソースは 1 か所に書けば済む形にする。「無い」と答えるだけの関数は共通の既定で済ませる | ふつう 4 → 1 | 済み |
| 1 | 小物 (ver・記憶の統計・空の関数・同じ文の arch の関数) | 15 → 7 | 1a・1b 実装済み (2026-12-27、PowerMac 7450 で製品・FD の ver と mem を確認、実機未確認) |
| 2 | 変換候補の表示 | 5 → 2 | 済み |
| 3 | USB の殻 (割り込み・DMA の池・引き取り) | 12 → 7 | 3a (入力・HC 上限)・3b (DMA の池)・3c (引き取り・開始)・3d (tick・ログ) 実装済み。実機確認待ち |
| 4・5 | インストールの媒体・区画の引き方、案内の文 | 22 → 12 | 済み。PC-98 の作りに寄せた (U157) |
| 6 | 打鍵の橋 | 15 → 8 | 6a・6b 実装済み。両機種の読み取りと配列登録を input_bridge.c に集約 |
| 7 | 表示の候補の引き方 | 17 → 12 | 種別番号・部品の読み込み・機種の表から候補を引く処理を共通化済み |
| 8 | ログの出口と輪 | 15 → 9 | 済み (診断・端末・直列の出口と起動ログを共通化し、行末・色・見出しを PC-98 と同じ形にした)。実機確認待ち |
| 9 | LAN の始め方と `/host` | 10 → 5 | 起動の流れの段 2 で、LAN の始め方と `/host` は `platform_boot_root_ready` の中に集まる。残りはその後 |
| 10 | シェルの回し方 | 13 → 7 | 起動の流れの段 5 で ops を 7 → 3 本にする |
| 11 | root の名前の表、例外の文 | 21 → 16 | root の名前の表 (root_boot.c の `pm_root_boot`) は起動の流れの段 2〜5 では触らない。その後 |
| 12 | 部品の読み込みの定型 (部品 19 本に同じ形) | 30 → 7 | 段 A〜D 実装済み。単独 10 本・SQLite・FEP・e82557・lgy98・USB の 7 本の読み込みを共通化 |
| 13 | 時計の換算・日付・ローダの ext2、PowerMac の中の重複 | 18 → 15 | A (BE32・TB 読み)・B (暦) 実装済み。USB の期限の基準とローダの ext2 は機種別に残す。時計の換算は本線で扱う |

診断の呼び口は §7 の 6、組み方の規則は §7 の 14、起動の流れは §7 の 18 で行う。検査は増やさず、直す前との比べもしない (U156)。

## 9. 拡張の装置 (PCI のカード)

PCI などの拡張の装置は両機種で用意する (Trident と 82557 は対象外、U180)。設計は [GEFORCE_PPC_DESIGN](../../decisions/ppc/GEFORCE_PPC_DESIGN.md)。

| 段 | 中身 | 担当 | 状態 |
|---|---|---|---|
| gf-build | GeForce の部品と常駐の側が PowerMac で組める。配らず、読み込まない | PowerPC | 実装済み。**ビルドだけ、動作は未確認** |
| gf-words | 語の並びと番地の扱いを両機種で同じ書き方にする (印 17) | 本線 | 実装済み。PC-98 は Ra266 の実機で起動・8/16/32 bit の画素・GUI の 4 解像度を確かめた (2026-12-30、777e79d)。DOS の往復と長い再生は未確認。PowerMac は未確認 |
| gf-attach | PowerMac の繋ぎの STUB 10 を埋め、画面の表に行を足す。部品は配らない | PowerPC | 実装済み。接続後の PC-98 は 952b27a3b で起動・画素・GUI 2 往復・SimpleMPEG を Ra266 で確認。DOS の往復・長い再生・GUI の端末の字は未確認。**PowerMac のカードは未確認** |
| gf-g4 | G4 の実機で受入 | PowerPC | 止めた。手元の G4 の PCI の窓に、このカードの BAR が入らない (設計 §9)。適合する機械が見つかれば受入を再開し、PowerMac のシェルに戻った時にも熱で止めた知らせ (`geforce_heat_notice`) を出すように繋ぐ |

逆向きの Rage 128。設計は [RAGE128_PC98_DESIGN](../../decisions/ppc/RAGE128_PC98_DESIGN.md)。

| 段 | 中身 | 状態 |
|---|---|---|
| rage-build | 部品と常駐の側が PC-98 で組める。配らず、読み込まない | 実装済み。**ビルドだけ、動作は未確認** |
| rage-obs | 電源を入れたままのカードのレジスタを読む (書かない) | カードが決まってから |
| rage-cold | ファームウェアの画面を引き継ぐ前提を外す (印 4) | 立ち上げ方が未決 |
| rage-attach | PC-98 の繋ぎの STUB 4 を埋める | 未着手 |
| rage-98 | PC-98 の実機で受入 | カードが決まってから |
