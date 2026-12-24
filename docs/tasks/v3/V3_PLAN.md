# V3_PLAN — v3 本案 (柱と残り・v3 後半の票)

> 索引: v3 の段の票を並べる親 (子の票は `> 上位:` でここを指す)

> 状態: **実装中 (2026-12-23)** — 基盤 (P0〜P2、メモリマップとモジュール) は受入完了。残りは §8。経緯と受入済みの段の記録は §7 の表から辿る。

置くのは**柱・残り・v3 後半の票**だけ。決定の本文は各正典 (目的・範囲・目標は [V3_GOALS](../../decisions/V3_GOALS.md)、メモリマップは [MEMMAP_V3](../../decisions/MEMMAP_V3.md) の D 番号、版は [VERSIONS](../../decisions/VERSIONS.md)) にあり、ここには写さない。

## 3. 柱 (P0〜P10)

| 柱 | 状態 | 今も効いている決定・正典 |
|---|---|---|
| **P0 規約と道具** (C11・検査・CI) | 受入完了 | [CONSTRAINTS](../../CONSTRAINTS.md) [C1] |
| **P1 メモリマップ** | 受入完了 (T7 は実機確認待ち) | [MEMMAP_V3](../../decisions/MEMMAP_V3.md)・[配置の契約](../../design/include/memmap.md)。票 [T4〜T5c](TASK_T4_T6_MODULES.md)・[T7](TASK_T7_AND_FOLLOWUPS.md) |
| **P2 ドライバの置き場** (部品) | 受入完了 | [モジュールの契約](../../design/kernel/module/module_runtime.md) |
| **P3 HAL** | 分離は完了 (2026-12-17) | [HAL_PLAN](HAL_PLAN.md)。残りは装置ごと |
| **P4 デバイス窓の資源** | 候補 ①② まで main | 順は 識別 → 予約 → 写像 → probe・enable → 面の公開。[pgalloc](../../design/mm/pgalloc.md)・[DEVICE_RESERVATION](../settings/DEVICE_RESERVATION.md) |
| **P5 実機ドライバ・ディスク** | 装置ごとに進行 | [実機の票](../realhw/PLAN.md)。画面はカメラで観測する。ディスクの速さは受入完了 |
| **P6 実行モデル** | 実装済み | 協調型。固まった前景は CTRL+STOP で取り戻す。自動の番犬・プリエンプションは作らない。長い KAPI は終わってから止める。GUI アプリからの `exec_run` は断る。STOP は WM を塞いでいる張本人、いなければ前景の連鎖の末尾 (ユーザー決定 2026-09-30・11-04)。[09_exec](../../09_exec.md) |
| **P7 KAPI / ABI** | 世代の識別と並べ替えは済み | 後方互換は考えない。**一度限りの整理は v3 の最後** (ユーザー 2026-11-05)。消す候補: v1 の `pcm_*` 5 本と `snd2_v1.c`、`fm_note_on/off`・`fm_set_tone_num`、`io_policy_set/get/reset`、引退済みの 10 欄、microUI の残り。newlib の共有ライブラリ化はやめた ([DECISIONS](../restructure/DECISIONS.md) U91、撤回した設計は LIBC_SHLIB_DESIGN (アーカイブ: `docs/archive/decisions/LIBC_SHLIB_DESIGN.md`)) |
| **P8 GUI 層** | 閉じた | microUI は廃止、GUI は os32gui |
| **P9 アプリ層** | §5・§8 | アプリは gfx2・SND2・INPUT_HAL につなぐ。[PORT_CANDIDATES](PORT_CANDIDATES.md) |
| **P10 データ・設定層** | 学習 DB の受入が残る | 辞書のメタ情報と学習の別ファイルは main。F3b (同じ DB の排他 open) が残る |

## 4. 順序

基盤 (P0 → P1 T1〜T7、P2) は済み。残りは装置ごと・票ごとに進め、順は §8 の ★ (前提が揃った物) から取る。策定時の「2 つの大きな変更を同時に動かさない」「アイデアを順序に割り込ませない」は維持する。

## 5. v3 後半の票 (基盤が整い次第)

票か索引が在る物の状態はその状態行、無い物の状態はこの表が持つ。§8 はここを指すだけ。

| 票 | 中身 | 着手の条件 |
|---|---|---|
| [gui/TASK_I18N.md](../gui/TASK_I18N.md) (設計 [I18N_DESIGN](../../decisions/gui/I18N_DESIGN.md) ) | UI の文言の多言語対応。日本語・英語以外の文字体系は後 | 状態は票 |
| [FEP の索引](../fep/00_INDEX.md) | 日本語入力。段 A (Mozc の辞書 + 今の語、`/db/fep_m.db`、[設計](../../decisions/fep/FEP_A_DESIGN.md)) と連文節変換 ([設計](../../decisions/fep/FEP_RENBUNSETSU_DESIGN.md)、本体は Rust・つなぎは C) | 段 A (6d4f96856) と連文節 (f7167b1bd) は main、残りは受入。ユーザー 2026-12-23「それであればrustで書き直したほうが良いように思いますが。」「FEPは段Aから設計に入って」「段A以降もOK」 |
| GUI を別の解像度・色で動かす ([設計](../../decisions/gui/GUI_MODES_DESIGN.md)) | 利用者が選んだ解像度・色の深さ・周波数で GUI を動かす | 段 M1〜M4・G1〜G4 と [GFX_DIRECT_DESIGN](../../decisions/gui/GFX_DIRECT_DESIGN.md) は main (b97b327e0・3ab70fe67・e8a28030c・25b3bcc16・67bcbac67)、残りは受入 |
| NIC の部品を装置の名前ごとに分ける (e82557.mod・lgy98.mod、設計 [NIC_MODULES_DESIGN](../../decisions/network/NIC_MODULES_DESIGN.md)) | U104・U105。段 S0〜S5。PowerMac の GEM の部品は S2 の後 | S0〜S5 と GEM (6e5a8c801) は main、残りは受入 |
| 部品 (.mod) の組み方を両機種で 1 つの規則にする (設計 [MODULE_BUILD_DESIGN](../../decisions/build/MODULE_BUILD_DESIGN.md)) | U112。段 M1・M2a・M2b・M4。できる物はバイト不変。命令と配る物の一覧は PowerMac 側の N2 | 全段 main (c7809e9ee)、残りは受入 |
| USB と CD の部品を装置と機器の種類ごとに分ける (usb・ohci・usbkbd・usbmouse・xgip・atapi、設計 [USB_PARTS_DESIGN](../../decisions/usb/USB_PARTS_DESIGN.md)) | U110・U111。段 U1〜U4・C1、PowerMac は P1・P2。部品を足す段は、部品の組み方の共通の規則 (U112) の後 | 両機種とも main (PowerMac は P1 2369e5d63・P2 dd0213fb0)、残りは受入 |
| PowerMac の音の出口 (SND-SOFT-OPNA-PPC、設計 [PPC_SOUND_DESIGN](../../decisions/ppc/PPC_SOUND_DESIGN.md)、対象は PowerMac3,3 の Screamer だけ) と起動ロゴ | LAN の実装が終わったら音の出口、起動ロゴは音の後 (ユーザー 2026-12-23「PPCがLANの実装が終わったら音の出口に。」「起動ロゴは音の後」、DECISIONS U94) | 音は票 [TASK_AV_HAL](TASK_AV_HAL.md)、ロゴは票 [TASK_PPC_SPLASH](../ppc/TASK_PPC_SPLASH.md) |
| [PORT_CANDIDATES.md](PORT_CANDIDATES.md) | 既存ソフトウェアの移植 (P9、難度の低いものから、ZSNES を含む) | gfx2・SND2・INPUT_HAL。外部 apps/game は H-7 |
| [PCM の合成器](TASK_SYNTH_OPNA.md) | ソフト OPNA (fmgen の移植、ユーザー決定 2026-11-04。条件は出所と著作権の明記・改変の明示・`fmgen_readme.txt` の添付、fmgen 由来の部分は自分の条件を保つ) | 実装済み。残りは両機種の実音源での確認 (持越し台帳 SYNTH-*) |
| FM 音源の効果音 (GUI の操作音・起動音) | FM 音源で鳴らす。PCM だけの機械では fmgen で作った PCM を使い、その PCM はユーザーが任意で実行した時に作る (ユーザー決定 2026-11-04) | 目的は GUI の操作音と起動音、曲に重ねる物ではない (ユーザー 2026-12-24「操作音や起動音」、DECISIONS U114)。段 E1〜E3 は実装済み、受入待ち。M でソフト音源でもメニュー音を鳴らすと決定。[GUI_SE_DESIGN](../../decisions/sound/GUI_SE_DESIGN.md) (段 E1〜E4、U115)。PowerMac の受入は S6 の後 |
| ext2 の mount で、扱えない媒体を断る | 実装済み、受入待ち | [確定設計と両機種の受入](../../decisions/fs/EXT2_FEATURES_DESIGN.md)。Ra266 は更新前に HDD の印を確認する |
| 区画の表示・編集と区画の名前 ([FDISK_DESIGN](../../decisions/fs/FDISK_DESIGN.md)) | 両機種の fdisk、hdUpN、区画を残す入れ直し | 段 1〜4 は main (276af3789・138c58c9f・d8448464d)。段 5 (FAT の初期化) は未着手 |
| ext2 の検査と修復 ([fsck](../../design/fs/ext2/fsck.md)) | 両機種の fsck | 段 S1・S2 は main (276af3789・138c58c9f)。段 S3 (起動用の区画の修復) は未着手 |
| 大きいファイル ([BIG_FILE_DESIGN](../../decisions/fs/BIG_FILE_DESIGN.md)) | 1 ファイル 4 GiB 超と、後ろの区画の 4 KiB ブロック | 段 B1〜B4 は main (138c58c9f・d8448464d・93e9b23fd)。段 B5 (LAN で 4 GiB 超) は未着手 |
| 起動区画とデータ区画を分ける ([ROOT_SPLIT_DESIGN](../../decisions/fs/ROOT_SPLIT_DESIGN.md)) | 先頭の小さい区画で起動し、/usr などを後ろに置く | 段 R1 は main (d8448464d)。段 R2 (`cdinst -u`、PowerMac の導入) は未着手 |

PLAN §5 の残り (5-1 ホストを仮想メモリに、5-2 V86 の装置要求をホストへ、5-3 EMS をネットワークへ) は**柱に入れていない** — 草案 §1-6 の振り分け (5-1 は v3 では捨てる、5-2 は 5-5 で置き換え (実機に無いプリンタを DOS に見せる部分だけ v3 後半の候補)、5-3 は v4 か保留) によるもので、**ユーザーの明示の決定ではない**。取り上げるときはユーザーに判断を仰ぐ。

## 7. 決定と経緯の在りか

| 知りたいこと | 正典 |
|---|---|
| メモリマップ・モジュール・ABI・実行モデルの要件の決定 (D1〜D36) | [現行決定](../../decisions/MEMMAP_V3.md) (経緯・補足の記録はアーカイブ) |
| ユーザー判断 U1〜U11 と Codex の論点 X1〜X8 の往復 | `docs/archive/v3/V3_PLAN_DRAFT.md` §7 |
| 版数と fork の決定、os32 v2.x の扱い | [VERSIONS.md](../../decisions/VERSIONS.md) §1・§2、`docs/archive/v3/FORK_PLAN.md` |
| 2026-12-23 までの柱・順序の記録の全文 | `docs/archive/v3/V3_PLAN_2026-12-23.md` |
| Rust と C11 の分担、386 下限 | [RUST_VS_C11.md](RUST_VS_C11.md)、MEMMAP_V3 D36 |
| 現在地と残件 (日々の進捗) | 最新の引き継ぎ ([INDEX.md](../../INDEX.md) 冒頭の正典表の「引き継ぎ」の行) と各票の状態行 |

## 8. v3 の残り (2026-12-23)

柱・票ごとの残りを 1 行で並べる。中身と状態の正典は各票の状態行、確かめ待ちの試験は [持越し台帳](../DEFERRED_TESTS.md)、試験でない小さな残りは [§9](#9-台帳から移した残り-試験でない物)。★ は前提が揃い、次に着手できる物。実機・ゲストの受入は PM が回す。

| 柱 | 票 | 残り |
|---|---|---|
| P1 | [FONTPERF](TASK_FONTPERF.md) | 画面確認の項目 (台帳 T7B-REALHW、Ra266) |
| P1・P2 | [T4〜T5c](TASK_T4_T6_MODULES.md)・[T7](TASK_T7_AND_FOLLOWUPS.md) | 実機の回 (T4T7-RH・KSTK-DF・T7B-REALHW)、ゲストの未照合 (T4C1-GUEST・T4B-EXT2・T5A2-GUEST)、構成別の H-4 |
| P3 | [HAL_WIRING](TASK_HAL_WIRING.md) | W7 (キャッシュ整合) の実機 |
| P3 | [TICK_1KHZ](TASK_TICK_1KHZ.md) | 実機 Ra266 での残りの測り (票 §2・§3 と持越し台帳) |
| P3 | [LAN_BULK](../network/TASK_LAN_BULK.md) | 実機で版を戻す順と PowerMac の確かめ |
| P3 | [IO_TIER](TASK_IO_TIER.md) | LAN 一括転送の負荷で受入 (台帳 IO-TIER-LOAD) |
| P3 | ★ [INPUT_HAL](TASK_INPUT_HAL.md) | G/R の受入の照合、S4 取消・G4 の実機、端末の Ctrl+C (票 §3)。パッドは P3 以降 |
| P3 | [AV_HAL](TASK_AV_HAL.md) | PowerMac の PCM の出口 (段 5)、内蔵 PCM の Ra266 の受入 |
| P4 | ★ [DEVICE_RESERVATION](../settings/DEVICE_RESERVATION.md) | 候補 ①② は main。設計 §8 のゲスト・実機受入 |
| P5 | [LAN_82557](../realhw/TASK_LAN_82557.md) | lpr・wget は main。82557 実機で L-E の受入。hsync・rshell・計算の後の再開は Ra266 1a950e2 で合格 |
| P5 | [TRIDENT_DRIVER](../realhw/TASK_TRIDENT_DRIVER.md) | 端末の文字・スクロール・Backspace と mode 切替の画面確認。GE は 8 bpp の既定で入、16 ビット色と色鍵は既定で切 |
| P5 | [GEFORCE6200](../realhw/TASK_GEFORCE6200.md) | GF-DATA-RA266 の受入 |
| P5 | [FD144](../realhw/TASK_FD144.md)・[KBD_NAV](../gui/TASK_KBD_NAV.md) | 実機の確認 (1.44MB 媒体・K3) |
| P5 | [SYNTH_OPNA](TASK_SYNTH_OPNA.md) | 両機種の実音源 (SYNTH-L4)、IL の DOS 統合 (SYNTH-IL) |
| P5 | FM 音源の効果音 | §5 |
| P5 | [NET_HOSTSVC](../network/TASK_NET_HOSTSVC.md) | os32.time の PowerMac 実機の P6 |
| P6 | — | FPU の無い構成 (NOFPU-*) |
| P7 | — | 旧新の混在を世代で拒否する事の確認。KAPI の整理 (§3 の P7 の決定) |
| P9 | ★ [GFX_LIB2](../gui/TASK_GFX_LIB2.md) | R1 まで main。ゲスト・実機の受入 (持越し台帳の GFX2-*) |
| P9 | [I18N](../gui/TASK_I18N.md) | 票の状態行 |
| P9 | GUI を別の解像度・色で | §5 |
| P10 | [FEP の索引](../fep/00_INDEX.md) | §5 |
| P5 | PowerMac の音の出口・起動ロゴ | §5 |
| P5 | fdisk・fsck・大きいファイル・区画分け | §5 |
| P9 | [PORT_CANDIDATES](PORT_CANDIDATES.md) | gfx2・SND2・INPUT_HAL を使う移植。外部 apps/game は H-7 |
| P10 | ★ [kernel/ime の設計](../../design/kernel/ime/README.md) | 学習 DB の受入 |
| P9 | ★ [T2H_EXTERNAL_GATE](T2H_EXTERNAL_GATE.md) | 外部 apps 10 本・game 16 本 (S1〜S5) の配備と通し受入、8 項目の未確認の分 (台帳 H-7) |
| 横断 | [MACHCFG](TASK_MACHCFG.md) | PowerPC の実機の全条件の受入 (os32powerpc の担当) |

## 9. 台帳から移した残り (試験でない物)

2026-12-23 に [持越し台帳](../DEFERRED_TESTS.md) から移した、実装・設計・決定待ちの小さな残り (DECISIONS U98)。ここが正典で、台帳には置かない。入力の 2 件 (INPUT-KM-DEAD・GUI-TERM-CTRL) は [TASK_INPUT_HAL](TASK_INPUT_HAL.md) §3、X-1・X-11 は [TASK_T4_T6_MODULES](TASK_T4_T6_MODULES.md) §1-2、ES1370 は [TASK_AV_HAL](TASK_AV_HAL.md) §0、PowerMac の音の出口は §5 が持つ。

| ID | 残り | いつ・条件 |
|---|---|---|
| 86 PCM の保留 3 件 (SND86-FAIL-REASON・SND86-MATEX-PCM・SND86-14-FM-RC10) | (1) mucom の再生の失敗が「mucom: playback failed」だけで理由が出ない (userland/cmds/mucom/play.c) (2) Mate-X 単体の PCM の構成で CS4231 の PCM を断って登録しない (sys/dev/sound/cs4231/pcm_module.c の pcm_boot_refusal) (3) PC-9801-14 の構成で起動時の `[fm] module rc=` が rc=10 と出る。依頼 389 の表 (2026-12-20、main f68fe8f) で見つけた。[86 PCM の設計](../../decisions/sound/SND_86PCM_DESIGN.md) §15 で範囲の外、合否の期待はまだ無い | 保留。ユーザー 2026-12-20「86とwssで動けば後はいい」、2026-12-21「86の件はとりあえず置いておいて」。再開の指示で設計から起こす (U82) |
| ARCH-BOOT-SKEL | 起動の骨格を共通の層へ ([ARCH_BOOT_SKELETON_DESIGN](../../decisions/ARCH_BOOT_SKELETON_DESIGN.md)) の実装 | 設計まで (ユーザー 2026-11-24「実装はしないでね」)。指示で着手 |
| PCAT-1 | x86 の PC/AT への対応 (見積り 2026-11-24: CUI 5 段 1,370〜2,540 行、GUI 6 段 1,570〜2,940 行) | ユーザーの指示で着手 |
| NP21W-KEYEDGE-MERGE | NP21/W のフォークの枝 aidebug-key-edge (b49b96a83、/api/key の scan と down) をフォークの main に取り込むか。今は非公開の pre-release の exe を pc98emu が使う | ユーザーの判断 |
| RSHELL-EXIT-STATUS | tools/rshell.py の終了コードがゲストのコマンドの成否を伝えない (両機種。応答は本文 + EOT だけで、終了値の欄が無い: userland/shell/rshell.c、tools/rshell.py の body_without_echo) | 道具は実装済み (段 R1)、両機種の受入待ち: [SAFE_REPLACE_DESIGN](../../decisions/fs/SAFE_REPLACE_DESIGN.md) §2 (応答の形は変えず、`rshell.py --status` が `echo $?` を別に送る)。今の試験は出力の照合で失敗を拾えている |
| RASTER-KAPI-APPS | `gfx_present_raster` は撤去済み。`pc98_raster` では再生の間に最低 1 画面の単色が挟まる | 本体の連続再生の段が要るかの決定 |
| SYS16M-1 | 16MB システム空間 (`F00000h`〜`FFFFFFh`) を「切り離す」設定 (`043Bh` bit2=1、PCI 機は `pci_cbus.md` の 44h bit5 と 40h bit1 も) の時だけ、1 MB を RAM として池に足す (MEMMAP_V3 D6 の改め)。今は設定に関わらず配らず、Ra266 (`sys16m=1`) で 1 MB を捨てている。DMA には使わない (C バスの DMA がこの帯に届くかは未確認)、配置は 2 通りにしない | ユーザー承認 2026-10-16。小さな依頼 (起動時に設定を読み、RAM の時だけ台帳へ登録) → Ra266 で確かめる |
| PPC-USB-KANA | PowerMac の USB のカナ・IME 入力。初版は ASCII/JIS 記号と行編集まで (PM 決定) | PowerMac のカナ・IME 対応の段。受入で文字化・UTF-8 のキュー・IME の接続・製品 sh の入力を確かめる |
| PPC-FB-NEXT | FB 文字端末の後続: PC-98 で FB の端末を選ぶ (段 I)・複数の TEXT/console_route・PLANAR4・LZ4 の KCG1。今は PowerMac の INDEX8 を 1 面だけ ([今の作り](../../design/platform/powermac/README.md#画面入力)) | 各機能の段の取り込みの前に、その機種の画素の受入と x86 の CUI の回帰 |
| FS-SAFE-REPLACE | 転送 (mv・cp・recv・push) の既存の宛先の安全な置き換え (ext2 の dirent の型と rename、SerialFS のリンク、FAT・RAMFS の置き換えの口)。ユーザー決定 2026-11-29 | 実装済み (段 F1〜F3、main 6e5a8c801)、受入待ち: [SAFE_REPLACE_DESIGN](../../decisions/fs/SAFE_REPLACE_DESIGN.md) §1 |
| HOSTSVC-1 | LAN 常駐の /host で、ホストの SFS_T_ERR を理由を問わず STALE として扱う (sys/fs/serialfs/sfs_client.c)。実害は観測されていない | 次に sfs_client.c を触る段 (遅くとも LAN_BULK の /host の link 化)。拒否の種類を status で分け、知らない sid だけ STALE になる事をホスト試験で確かめる |
| KDBG-P3 | `probe list` が 0 件の時に名前の無い行を出す、ADD・DRAIN の後の STATUS の kdebug_call の失敗で終端の行を出さずに返る (hwb_probe.c の hwb_probe_execute) | HW-BASIC の probe を次に触る段 |
| GFX-P3 | (a) GeForce の受入の残り P3 (カーソルの hide の PUT が key=-1 で 160 画素を戻す、ウィジェットの枠の外の 2 行、HC の熱の pause 中の lost の繰り返しなど。2026-11-09 の REVIEW.wave3・wave4) (b) 実機の道具の gserial leave が cui done の前に時間切れで rc=1 になることがある | GeForce の描画・表示を次に触る段 |
| ARCH-INC-NAMES | ビルドの規則に残る、機種・CPU の名前付きの -I 18 行 (うち 10 行は PowerMac の規則が pc98・x86 を名指す。build/ppc-user.mk・build/ppc.mk・build/targets/ppc-powermac.mk ほか) を `$(INC_MACHINE)`・`$(INC_CPU)` か専用のファイルだけの規則へ (DECISIONS U126) | クリーンインストールの後。両機種の生成物が同じバイトである事を確かめる |
| F-9 | USER の割当器の既知の限界: 主 arena の EXACT 伸長が割当ごとに 1 回失敗する (O(N))、大塊一覧の O(N) 走査、虫食いの free で extent 表 (32 本) が満杯だと unmap が EFULL (exit で回収)、大塊 realloc の旧 unmap だけ失敗すると成功を返しつつ errno=ENOMEM と旧ブロックが残る。64KiB の確保が ENOSPC で丸め量へ再試行する経路と、生きたブロックを持ったままの trim はホストの試験だけ。主な性能の問題は T3c4 で解消 (副 arena の最小 64KiB、小割当 256 個が 1.57 秒 → 0.10 秒、`~/os32-tmp/evidence/2026-10-18/t3b3_t3c4_np21w/RESULT.md`) | 実アプリの実測で問題が出た時、または P6 の割当器の見直し。採取の手順は tools/ops/t3c3.md |
| KPEEK-LGY98 | `peek -l` の LAN の出口は e82557.mod (82557) だけ。LGY-98 には生フレームを送る口 (sys/net/link.h) が無く、NP21/W では常にシリアルへ戻る (設計どおり) | LGY-98 で LAN の出口が要る時に、送り口の設計から |
| EXT2DIR-FAT | FAT で非ディレクトリ経由の操作を断った時の表示が `No such file or directory` (ext2 は `Not a directory`)、リダイレクトは `cannot open` だけ。拒否の動作は両方とも正しい | 値は実装済み (段 T1、main 6e5a8c801)、受入待ち: [SAFE_REPLACE_DESIGN](../../decisions/fs/SAFE_REPLACE_DESIGN.md) §3。リダイレクトの文は作らない (§8) |
| INSTALL-FILE-64M | インストーラの大きさの見積もり (userland/system の inst_disk.h・ext2_need.h) だけ、1 ファイル 67,383,296 バイトで断る。ext2 は約 16 GiB まで書ける。今の配布物には影響なし | 64 MB を越えるファイルを CD から入れる時。見積もりに三重間接の表を足す |
