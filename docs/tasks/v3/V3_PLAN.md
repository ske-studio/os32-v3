# V3_PLAN — v3 本案 (柱と残り・v3 後半の票)

> 索引: v3 の段の票を並べる親 (子の票は `> 上位:` でここを指す)

> 状態: **実装中 (2026-12-25)** — 基盤 (P0〜P2、メモリマップとモジュール) は受入完了。残りは §8。経緯と受入済みの段の記録は §7 の表から辿る。

置くのは**柱・残り・v3 後半の票**だけ。決定の本文は各正典 (目的・範囲・目標は [V3_GOALS](../../decisions/V3_GOALS.md)、メモリマップは [MEMMAP_V3](../../decisions/MEMMAP_V3.md) の D 番号、版は [VERSIONS](../../decisions/VERSIONS.md)) にあり、ここには写さない。

## 3. 柱 (P0〜P10)

| 柱 | 状態 | 今も効いている決定・正典 |
|---|---|---|
| **P0 規約と道具** (C11・検査・CI) | 受入完了 | [CONSTRAINTS](../../CONSTRAINTS.md) [C1] |
| **P1 メモリマップ** | 受入完了 (T7 は実機確認待ち) | [MEMMAP_V3](../../decisions/MEMMAP_V3.md)・[配置の契約](../../design/include/memmap.md)。残りは §8-2・§8-3 の台帳の行と §9 の X-1・X-11 |
| **P2 ドライバの置き場** (部品) | 受入完了 | [モジュールの契約](../../design/kernel/module/module_runtime.md) |
| **P3 HAL** | 分離は完了 (2026-12-17) | [HAL_PLAN](HAL_PLAN.md)。残りは装置ごと |
| **P4 デバイス窓の資源** | 候補 ①② まで main | 順は 識別 → 予約 → 写像 → probe・enable → 面の公開。[pgalloc](../../design/mm/pgalloc.md)・[DEVICE_RESERVATION](../settings/DEVICE_RESERVATION.md) |
| **P5 実機ドライバ・ディスク** | 装置ごとに進行 | [実機の票](../realhw/PLAN.md)。画面はカメラで観測する。ディスクの速さは受入完了 |
| **P6 実行モデル** | 実装済み | 協調型。固まった前景は CTRL+STOP で取り戻す。自動の番犬・プリエンプションは作らない。長い KAPI は終わってから止める。GUI アプリからの `exec_run` は断る。STOP は WM を塞いでいる張本人、いなければ前景の連鎖の末尾 (ユーザー決定 2026-09-30・11-04)。[09_exec](../../09_exec.md) |
| **P7 KAPI / ABI** | v127、ABI 世代 10、303 本 (枠 384) | [整理の設計](../../decisions/sdk/KAPI_TRIM_DESIGN.md) に沿って S6 の破断を実施。S7 は入力の検証と内部の整理、S8 は受入。snd2_v1.c は診断用に残す。os32-userland のコマンドの C ライブラリは共有にする ([DECISIONS](../restructure/DECISIONS.md) U171、[設計](../../decisions/sdk/LIBC_SHARED_DESIGN.md)) |
| **P8 GUI 層** | 閉じた | microUI は廃止、GUI は os32gui |
| **P9 アプリ層** | §5・§8 | アプリは gfx2・SND2・INPUT_HAL につなぐ。[PORT_CANDIDATES](PORT_CANDIDATES.md) |
| **P10 データ・設定層** | 学習 DB の受入が残る (台帳 FEPLEARN-2) | 辞書のメタ情報と学習の別ファイルは main。F3b (同じ DB の排他 open) が残る |

## 4. 順序

基盤 (P0 → P1 T1〜T7、P2) は済み。残りは装置ごと・票ごとに進め、順は §8-1 (すぐ着手できる物) から取る。策定時の「2 つの大きな変更を同時に動かさない」「アイデアを順序に割り込ませない」は維持する。

## 5. v3 後半の票 (基盤が整い次第)

票か索引が在る物の状態はその状態行、無い物の状態はこの表が持つ。§8 はここを指すだけ。

| 票 | 中身 | 着手の条件 |
|---|---|---|
| [gui/TASK_I18N.md](../gui/TASK_I18N.md) (設計 [I18N_DESIGN](../../decisions/gui/I18N_DESIGN.md) ) | UI の文言の多言語対応。日本語・英語以外の文字体系は後 | 状態は票 |
| [FEP の索引](../fep/00_INDEX.md) | 日本語入力。段 A (Mozc の辞書 + 今の語、[設計](../../decisions/fep/FEP_A_DESIGN.md)) と連文節変換 ([設計](../../decisions/fep/FEP_RENBUNSETSU_DESIGN.md)、本体は Rust・つなぎは C) | 段 A (6d4f96856) と連文節 (f7167b1bd) は main、NP21/W と QEMU の PowerMac で合格 (req417・418)。B8a は両機種と Ra266 で受入済み。B8b は実装済み、受入待ち。ユーザー 2026-12-23「それであればrustで書き直したほうが良いように思いますが。」「FEPは段Aから設計に入って」「段A以降もOK」 |
| 大きい画面 ([設計](../../decisions/gui/BIGFB_DESIGN.md)) | 1920x1200 の文字と GUI | 段 1 は文字の矩形転送・dirty の頁確保。段 2 は親の控えを 1 頁に縮小し、gshell が復帰時の最初の present で窓を描き直す。段 3 は下地を廃止し、DRAW 結合中の走査面への raw 操作を BUSY にする。GeForce の復元後の配置は別段、段 4 で PC-98 の面に高位 RAM を使い、幅を 1920 までとし、一覧にない場合と設定失敗を区別する |
| GUI を別の解像度・色で動かす ([設計](../../decisions/gui/GUI_MODES_DESIGN.md)) | 利用者が選んだ解像度・色の深さ・周波数で GUI を動かす | 段 M1〜M4・G1〜G4 と [GFX_DIRECT_DESIGN](../../decisions/gui/GFX_DIRECT_DESIGN.md) は main (b97b327e0・3ab70fe67・e8a28030c・25b3bcc16・67bcbac67)。NP21/W の PEGC・98 標準・Cirrus は合格 (req413・419)、Ra266 は 6d4f968 で `gfxmode test` 16/32 と gxfull、e8a2803 で monitor・list が合格。残りは Ra266 で GUI を 16・32 ビット色と 640×480 より大きい解像度で動かす確かめ (合格の記録が見つからない) |
| NIC の部品を装置の名前ごとに分ける (e82557.mod・lgy98.mod、設計 [NIC_MODULES_DESIGN](../../decisions/network/NIC_MODULES_DESIGN.md)) | U104・U105。段 S0〜S5。PowerMac の GEM の部品は S2 の後 | S0〜S5 と GEM (6e5a8c801) は main。受入済み: Ra266 の e82557 (c7809e9ee・aedd1d7cc)、NP21/W の LGY-98 (aedd1d7cc・d8448464d、LAN の /host と hsync)、QEMU の gem.mod (dd0213fb0)。残りは G4 の実機 (台帳 PPC-LINK-G4) |
| 部品 (.mod) の組み方を両機種で 1 つの規則にする (設計 [MODULE_BUILD_DESIGN](../../decisions/build/MODULE_BUILD_DESIGN.md)) | U112。段 M1・M2a・M2b・M4。できる物はバイト不変。命令と配る物の一覧は PowerMac 側の N2 | 済み。全段 main (c7809e9ee)、req425 で受入、Ra266 も同じ版で部品の rc は全部 0 |
| USB と CD の部品を装置と機器の種類ごとに分ける (usb・ohci・usbkbd・usbmouse・xgip・atapi、設計 [USB_PARTS_DESIGN](../../decisions/usb/USB_PARTS_DESIGN.md)) | U110・U111。段 U1〜U4・C1、PowerMac は P1・P2。部品を足す段は、部品の組み方の共通の規則 (U112) の後 | 両機種とも main (PowerMac は P1 2369e5d63・P2 dd0213fb0)。受入済み: NP21/W (req425)、Ra266 の USB の操作と抜き挿し (276af3789)、QEMU の CD 起動と HID (dd0213fb0)。残りは Ra266 の CD の媒体の読み (台帳 RA266-CD-UNIFY-INSTALL) と G4 の実機 (台帳 PPC-USB-RH) |
| PowerMac の音の出口 (SND-SOFT-OPNA-PPC、設計 [PPC_SOUND_DESIGN](../../decisions/ppc/PPC_SOUND_DESIGN.md)、対象は PowerMac3,3 の Screamer だけ) と起動ロゴ | LAN の実装が終わったら音の出口、起動ロゴは音の後 (ユーザー 2026-12-23「PPCがLANの実装が終わったら音の出口に。」「起動ロゴは音の後」、DECISIONS U94) | 音は票 [TASK_AV_HAL](TASK_AV_HAL.md)、ロゴは票 [TASK_PPC_SPLASH](../ppc/TASK_PPC_SPLASH.md) |
| [PORT_CANDIDATES.md](PORT_CANDIDATES.md) | 既存ソフトウェアの移植 (P9、難度の低いものから、ZSNES を含む) | gfx2・SND2・INPUT_HAL。外部 apps/game は H-7 |
| [PCM の合成器](TASK_SYNTH_OPNA.md) | ソフト OPNA (fmgen の移植、ユーザー決定 2026-11-04。条件は出所と著作権の明記・改変の明示・`fmgen_readme.txt` の添付、fmgen 由来の部分は自分の条件を保つ) | 実装済み。残りは両機種の実音源での確認 (持越し台帳 SYNTH-*) |
| FM 音源の効果音 (GUI の操作音・起動音) | FM 音源で鳴らす。PCM だけの機械では fmgen で作った PCM を使い、その PCM はユーザーが任意で実行した時に作る (ユーザー決定 2026-11-04) | 目的は GUI の操作音と起動音、曲に重ねる物ではない (ユーザー 2026-12-24「操作音や起動音」、DECISIONS U114)。段 E1〜E3 は main (5b34996ac)、NP21/W の 86 と WSS の 2 構成で合格 (req437)。Ra266 の耳での確認も済み (ユーザー 2026-12-25「効果音は確かめました」)。M でソフト音源でもメニュー音を鳴らすと決定。[GUI_SE_DESIGN](../../decisions/sound/GUI_SE_DESIGN.md) (段 E1〜E4、U115)。PowerMac の受入は S6 の後 |
| ext2 の mount で、扱えない媒体を断る | 済み (main 9df8a52db)。NP21/W と QEMU の PowerMac で合格 (req436)、Ra266 は 276af3789 で HDD から起動して確認 | [確定設計](../../decisions/fs/EXT2_FEATURES_DESIGN.md) |
| 区画の表示・編集と区画の名前 ([FDISK_DESIGN](../../decisions/fs/FDISK_DESIGN.md)) | 両機種の fdisk、hdUpN、区画を残す入れ直し | 段 1〜4 は main (276af3789・138c58c9f・d8448464d)。段 1〜4 は req438・440・441 で合格。段 5 (FAT の初期化と番号付き mount) は実装、両機種の受入と DOS の確認待ち |
| ext2 の検査と修復 ([fsck](../../design/fs/ext2/fsck.md)) | 両機種の fsck | 段 S1・S2 は main (276af3789・138c58c9f)、req440 で合格。段 S3 (起動用の区画の修復) は実装済み、両機種の受入待ち |
| 大きいファイル ([BIG_FILE_DESIGN](../../decisions/fs/BIG_FILE_DESIGN.md)) | 1 ファイル 4 GiB 超と、後ろの区画の 4 KiB ブロック | 段 B1〜B4 は main (138c58c9f・d8448464d・93e9b23fd)、req440〜442 で合格。段 B5 (LAN で 4 GiB 超) は実装済み・両機種で受入待ち |
| 起動区画とデータ区画を分ける ([ROOT_SPLIT_DESIGN](../../decisions/fs/ROOT_SPLIT_DESIGN.md)) | 先頭の小さい区画で起動し、/usr などを後ろに置く | 段 R1 は main (d8448464d)、NP21/W で合格 (req441)。Ra266 は 2026-12-25 に入れ直し済みで、区画を分けて入れた記録は未照合。段 R2 (`cdinst -u DEV`、先頭を確定してから追加展開) は実装済み、両機種の受入待ち |

PLAN §5 の残り (5-1 ホストを仮想メモリに、5-2 V86 の装置要求をホストへ、5-3 EMS をネットワークへ) は**柱に入れていない** — 草案 §1-6 の振り分け (5-1 は v3 では捨てる、5-2 は 5-5 で置き換え (実機に無いプリンタを DOS に見せる部分だけ v3 後半の候補)、5-3 は v4 か保留) によるもので、**ユーザーの明示の決定ではない**。取り上げるときはユーザーに判断を仰ぐ。

## 7. 決定と経緯の在りか

| 知りたいこと | 正典 |
|---|---|
| メモリマップ・モジュール・ABI・実行モデルの要件の決定 (D1〜D36) | [現行決定](../../decisions/MEMMAP_V3.md) (経緯・補足の記録はアーカイブ) |
| ユーザー判断 U1〜U11 と Codex の論点 X1〜X8 の往復 | `docs/archive/v3/V3_PLAN_DRAFT.md` §7 |
| 版数と fork の決定、os32 v2.x の扱い | [VERSIONS.md](../../decisions/VERSIONS.md) §1・§2、`docs/archive/v3/FORK_PLAN.md` |
| 2026-12-23 までの柱・順序の記録の全文 | `docs/archive/v3/V3_PLAN_2026-12-23.md` |
| Rust と C11 の分担、386 下限 | [MEMMAP_V3](../../decisions/MEMMAP_V3.md) D36 |
| 現在地と残件 (日々の進捗) | 最新の引き継ぎ ([INDEX.md](../../INDEX.md) 冒頭の正典表の「引き継ぎ」の行) と各票の状態行 |

## 8. v3 の残り (2026-12-25)

1 行に 1 つの残り。中身と状態の正典は各票の状態行、確かめ待ちの試験は [持越し台帳](../DEFERRED_TESTS.md)、試験でない小さな残りは [§9](#9-台帳から移した残り-試験でない物)。並びは優先順ではない。

### 8-1. すぐ着手できる (進行中を含む)

| 柱 | 票 | 残り |
|---|---|---|
| P3・P9 | [PPC_ALIGN_X86](../ppc/TASK_PPC_ALIGN_X86.md) | PowerMac を PC-98 に揃える残りの段: 票の §7 の表 (2026-12-26 に照合、os32powerpc) |
| P5 | PowerMac の音の出口 ([PPC_SOUND_DESIGN](../../decisions/ppc/PPC_SOUND_DESIGN.md)) | 実装と起動の記録は [TASK_AV_HAL](TASK_AV_HAL.md) の U53 段 4・5。S4・S6 の実機の再生は未確認 |
| P10 | [FEP の索引](../fep/00_INDEX.md) | 段 B8b の受入、P4 の残り、P5 (GFX モード)、P6 の kprintf の調査 |
| P7 | — | 旧新の混在を世代で拒否する事の確認 |
| P9 | [PORT_CANDIDATES](PORT_CANDIDATES.md) | gfx2・SND2・INPUT_HAL を使う移植 |

### 8-2. 実機待ち

| 機械 | 票 | 残り |
|---|---|---|
| Ra266 | HDD の入れ直し (2026-12-25、版 6a895d32d で済み、[08_build](../../08_build.md)) | 起動・FAT・データの 3 区画で入った記録の照合 |
| Ra266 | フォント・T7 | 画面の確認 (台帳 T7B-REALHW) |
| Ra266 | 部品化 (T4〜T5c) | 台帳 T4T7-RH・KSTK-DF |
| Ra266 | [HAL_WIRING](TASK_HAL_WIRING.md) | W7 (キャッシュの整合) |
| Ra266 | [TICK_1KHZ](TASK_TICK_1KHZ.md) | 残りの測り (票 §2・§3) |
| Ra266 | [LAN_BULK](../network/TASK_LAN_BULK.md) | 版を戻す順 |
| Ra266 | [LAN_82557](../realhw/TASK_LAN_82557.md) | L-E のうち `lpr` と `wget` (hsync・rshell・時刻・クリップボードは合格) |
| Ra266 | [INPUT_HAL](TASK_INPUT_HAL.md) | S4 の取消 (台帳 INPUT-S4-CANCEL)、GUI のホイールと端末の Ctrl+C |
| Ra266 | [AV_HAL](TASK_AV_HAL.md) | 内蔵 PCM (台帳 SND-IRQ10-RA266・SND-IRQ0-RA266・SND-HAL-RA266-IF0、診断像で 1 回) |
| Ra266 | [USB](../realhw/TASK_USB.md) の H6 | F310 の D 形の A・B・X の割り当て。先に F310 をノートに挿して採る |
| Ra266 | Xbox 360 形のパッド (XUSB) | 受けは main に在る。F310 の X 側で 1 回確かめる ([手順](../realhw/TASK_USB.md#xusb-の実機の確かめ)、台帳 XUSB-RA266) |
| Ra266 | GUI の別の解像度・色 (§5) | 16・32 ビット色と大きい解像度の GUI |
| Ra266 | [TRIDENT_DRIVER](../realhw/TASK_TRIDENT_DRIVER.md) | 端末の文字・スクロール・Backspace と mode の切替の画面の確認 |
| Ra266 | [GEFORCE6200](../realhw/TASK_GEFORCE6200.md) | TV の経路だけ (台帳 GF-DATA-RA266) |
| Ra266 | [GF_STAGES](../realhw/TASK_GF_STAGES.md) | T2 以降 |
| Ra266 | [GFX_ACCEL_HAL](../gui/TASK_GFX_ACCEL_HAL.md) | G4m (不透明 MONO) |
| Ra266 | [HAL_V2](../gui/TASK_HAL_V2.md) | 実機の照合 |
| Ra266 | [DEVICE_RESERVATION](../settings/DEVICE_RESERVATION.md) | 設計 §8 の実機の分 (台帳 DEVRES-P1) |
| Ra266 | [HWDEV](../realhw/TASK_HWDEV.md)・[REALHW_RECOVER](../realhw/TASK_REALHW_RECOVER.md) | 立会いの回 (0FACh の初めての書込み・A1 の snapshot・profile の実測) |
| Ra266 | [HPT370](../realhw/TASK_HPT370.md) | 読むだけの台本を 1 回流す (結果を見てから設計) |
| Ra266 | [FD144](../realhw/TASK_FD144.md) | 1.44 MB の媒体 |
| Ra266 | [KBD_NAV](../gui/TASK_KBD_NAV.md) | K3 (マウスなし) とカナ |
| G4 | 台帳の (iii) の組 | HDD への導入と時刻は済み (2026-12-29)。残りは USB・LAN・ロゴ・音など (U121)。[INPUT_HAL](TASK_INPUT_HAL.md)・[LAN_BULK](../network/TASK_LAN_BULK.md)・[LAN_OPERATOR](../network/TASK_LAN_OPERATOR.md)・[NET_HOSTSVC](../network/TASK_NET_HOSTSVC.md) の G4 の分を含む |
| G4 | [MACHCFG](TASK_MACHCFG.md) | PowerPC の実機の全条件の受入 (os32powerpc の担当) |
| 両方 | [SYNTH_OPNA](TASK_SYNTH_OPNA.md) | 両機種の実音源 (台帳 SYNTH-L4) |

### 8-3. 受入の確かめだけ (NP21/W・QEMU・記録の照合)

| 柱 | 票 | 残り |
|---|---|---|
| P1・P2 | 部品化 (T4〜T5c) | 台帳 T4C1-GUEST・T4B-EXT2 |
| P3 | [IO_TIER](TASK_IO_TIER.md) | LAN の一括転送の負荷 (台帳 IO-TIER-LOAD) |
| P3 | [INPUT_HAL](TASK_INPUT_HAL.md) | G/R の記録の照合 |
| P3 | [ARCH_CTX](../portability/TASK_ARCH_CTX.md) | 旧試験の期待の移し替えの照合 |
| P5 | [SYNTH_OPNA](TASK_SYNTH_OPNA.md) | IL の DOS 統合 (台帳 SYNTH-IL) |
| P6 | FPU の無い構成 | 今の main での NP21/W の取り直し (台帳 NOFPU-1、要る診断は §9 の NOFPU-EMU-REST) |
| P9 | [GFX_LIB2](../gui/TASK_GFX_LIB2.md) | ゲストの受入 (台帳 GFX2-*) |
| P4 | [DEVICE_RESERVATION](../settings/DEVICE_RESERVATION.md) | 設計 §8 のゲストの受入 |
| P5 | [GF_FEATURES](../realhw/TASK_GF_FEATURES.md) | 層 1〜3 の実機受入の記録の照合 |
| P9 | [CONSOLE_DUAL](../gui/TASK_CONSOLE_DUAL.md) | 設計の受入の記録の照合 (コードは main) |
| P9 | [T2H_EXTERNAL_GATE](T2H_EXTERNAL_GATE.md) | 外部 apps 10 本・game 16 本の配備と通し受入 (台帳 H-7) |
| P9 | GUI の端末に掛かる古い行 | 台帳 (iv-a) の E9-1・T3C2-GUI |
| P9 | ファイルの置き換え | 残りの 3 項目 (台帳 SAFE-REPLACE-REST) |
| 横断 | [PPC_FP_NEWLIB](../ppc/TASK_PPC_FP_NEWLIB.md) | T (今の main の像で F・N・S・B をまとめて回し直す) |

### 8-4. 前提待ち・保留

| 柱 | 票 | 残り | 待つ物 |
|---|---|---|---|
| P5 | fdisk・fsck・大きいファイル・区画分け (§5) | fdisk の段 5・fsck の段 S3・大きいファイルの段 B5・区画分けの段 R2 は実装済み。残りは両機種の受入 | 受入で不具合が出た時 |
| P5 | [USB_CLASSES](../realhw/TASK_USB_CLASSES.md) の大容量 | B1・S1〜S5 実装済み (S2〜S5 は両機種の受入待ち) (USB メモリ・MO・CD/DVD) | S2〜S5 を両機種で受け入れる (HDD まわりと Ra266 の入れ直しは済み) |
| P5 | 同 EHCI | E0〜E5 (未着手) | E0 の前提 (B1) は済み。E1 は票 §9 の残る条件 2 つ |
| P5 | 同 MIDI | M1〜M3 (未着手) | 前提の段は無い。実装の順は票 §3。実機の受入は SC-8820 |
| P5 | 同 音 | A1〜A4 (未着手) | 使う B1 は済み。A1 と E0 は同時に進めない (票 §3) |
| P5 | 同 R1 | 外した種類の機器の調べ | 段 E5 の後 |
| P9 | [I18N](../gui/TASK_I18N.md) | PowerMac の GUI の画面 (台帳 I18N-PPC-SCREEN) | PowerMac の GUI (PPC_ALIGN_X86 の G2) |
| P9 | ホイール・端末の Ctrl+C・操作音 | PowerMac の GUI での受入 | 同上。操作音は音の出口も |
| P5 | [PPC_SPLASH](../ppc/TASK_PPC_SPLASH.md) | 演出 (段 2 以降) | 音の出口と G4 の確認 |
| P5 | [GF_ACCEL](../realhw/TASK_GF_ACCEL.md) | 典型操作の計測と「足りる」の基準 | ユーザーの判断 |
| P1 | 搭載メモリ量と構成ごと | 台帳 H-4・GFX-MODES-C480 | v3 の最終段 (ユーザー 2026-10-14) |
| P10 | [kernel/ime の設計](../../design/kernel/ime/README.md) | 学習 DB の受入 (台帳 FEPLEARN-2) | 読み取り専用の mount の指定 |
| P7 | KAPI の整理 | §3 の P7 の決定 | 実装中 (U141、2026-12-25 に前倒し) |
| 横断 | [§9](#9-台帳から移した残り-試験でない物) | 小さな残り | 各行の条件 |

## 9. 台帳から移した残り (試験でない物)

2026-12-23・12-29・12-30 に [持越し台帳](../DEFERRED_TESTS.md) から移した、実装・設計・決定待ちの小さな残り (DECISIONS U98)。ここが正典で、台帳には置かない。入力の 2 件 (INPUT-KM-DEAD・GUI-TERM-CTRL) は [TASK_INPUT_HAL](TASK_INPUT_HAL.md) §3、ES1370 は [TASK_AV_HAL](TASK_AV_HAL.md) §0、PowerMac の音の出口は §5 が持つ。

| ID | 残り | いつ・条件 |
|---|---|---|
| X-1 | 公開の NUL 終端の入力と可変引数を、全部の口で写しの検査に通した事の照合。表は [KAPI_SPEC](../../KAPI_SPEC.md#公開-nul-入力可変引数の担当表-x-1) | 表の全部の口を今のソースと照らしたら消す |
| X-11 | 共有サービスの 12 口 (IME の 9 口・`exec_last_result`・`gui_call`・`con_sink_read`) の契約の表 (KAPI_SPEC) と、親子の起動・park/resume での実際の動きの照合 | 二重の消費・別の owner への副作用・寿命の不具合が出た口だけ直す ([MEMMAP_V3](../../decisions/MEMMAP_V3.md) §12) |
| U21 | 字形のキャッシュを gshell とアプリで共有する | 私有のキャッシュの実際の使用量を測り、節約の価値が出た時だけ |
| 86 PCM の保留 2 件 (SND86-MATEX-PCM・SND86-14-FM-RC10) | (2) Mate-X 単体の PCM の構成で CS4231 の PCM を断って登録しない (sys/dev/sound/cs4231/pcm_module.c の pcm_boot_refusal) (3) PC-9801-14 の構成で起動時の `[fm] module rc=` が rc=10 と出る。依頼 389 の表 (2026-12-20、main f68fe8f) で見つけた。[86 PCM の設計](../../decisions/sound/SND_86PCM_DESIGN.md) §15 で範囲の外、合否の期待はまだ無い | 保留。ユーザー 2026-12-20「86とwssで動けば後はいい」、2026-12-21「86の件はとりあえず置いておいて」。再開の指示で設計から起こす (U82) |
| ARCH-BOOT-SKEL | 起動の骨格を共通の層へ ([ARCH_BOOT_SKELETON_DESIGN](../../decisions/ARCH_BOOT_SKELETON_DESIGN.md)) の実装 | 設計まで (ユーザー 2026-11-24「実装はしないでね」)。指示で着手 |
| PCAT-1 | x86 の PC/AT への対応 (資料集は [docs/pcat](../../pcat/README.md)。見積り 2026-11-24: CUI 5 段 1,370〜2,540 行、GUI 6 段 1,570〜2,940 行) | ユーザーの指示で着手 |
| NP21W-KEYEDGE-MERGE | NP21/W のフォークの枝 aidebug-key-edge (b49b96a83、/api/key の scan と down) をフォークの main に取り込むか。今は非公開の pre-release の exe を pc98emu が使う | ユーザーの判断 |
| RASTER-KAPI-APPS | `gfx_present_raster` は撤去済み。`pc98_raster` では再生の間に最低 1 画面の単色が挟まる | 本体の連続再生の段が要るかの決定 |
| SYS16M-1 | 16MB システム空間 (`F00000h`〜`FFFFFFh`) を「切り離す」設定 (`043Bh` bit2=1、PCI 機は `pci_cbus.md` の 44h bit5 と 40h bit1 も) の時だけ、1 MB を RAM として池に足す (MEMMAP_V3 D6 の改め)。今は設定に関わらず配らず、Ra266 (`sys16m=1`) で 1 MB を捨てている。DMA には使わない (C バスの DMA がこの帯に届くかは未確認)、配置は 2 通りにしない | ユーザー承認 2026-10-16。小さな依頼 (起動時に設定を読み、RAM の時だけ台帳へ登録) → Ra266 で確かめる |
| PPC-USB-KANA | PowerMac の USB のカナ・IME 入力。初版は ASCII/JIS 記号と行編集まで (PM 決定) | PowerMac のカナ・IME 対応の段。受入で文字化・UTF-8 のキュー・IME の接続・製品 sh の入力を確かめる |
| PPC-FB-NEXT | FB 文字端末の後続: PC-98 で FB の端末を選ぶ (段 I)・複数の TEXT/console_route・PLANAR4・LZ4 の KCG1。今は PowerMac の INDEX8 を 1 面だけ ([今の作り](../../design/platform/powermac/README.md#画面入力)) | 各機能の段の取り込みの前に、その機種の画素の受入と x86 の CUI の回帰 |
| FDISK-C2-PLACE | fdisk の裏側 3 ファイル (`sys/fs/pc98pt_edit.c`・両機種の `fdisk_backend.c`) が、`sys/` の下で `<string.h>`・`<stdio.h>` の関数を使う (形の上の [C2])。fdisk.bin に入るので動きは正しい | 急がない。次に fdisk を触る段で、置き場を直すか kstring に替える |
| PPC-CD-UNIFY-BOOT | 統一盤 (両機種 1 枚の CD) から PowerMac を起動して導入まで通す検査 ([INSTALL_CD_LAYOUT_DESIGN](../../decisions/INSTALL_CD_LAYOUT_DESIGN.md) の段 C) | os32powerpc の次の PR の `ppc_gui_product` (7450・7400) が見る。main に入ったらこの行を消し、段 C を済みに |
| PPC-RAM-16M | PowerMac のカーネルが管理する RAM は 1〜15 MiB だけで、アプリに回るのは約 4 MiB。搭載が 512 MiB でも同じ | PPC_ALIGN_X86 の N9 (16 MiB を超える RAM と 1920x1200)。os32powerpc が CD の PR の次に出す |
| MUCOM-SLOT・SND86-FAIL-REASON | 両機種で mucom に再生を統合。GUI 端末・sh・mucom で3枠。再生失敗時に段名と負の番号を表示する | 実装済み。両機種の枠数・中断後の再生・失敗表示は受入待ち |
| EXT2-META-LATE | ext2 の管理情報をまとめて書く案 (M1)。設計 r1 とレビューまで、保留。先に入れたコピーの直しで Ra266 の HDD から HDD は 81 秒 → 64 秒 | 2026-12-25 の Ra266 で 64 MiB の HDD から HDD が 50.9 秒、LAN から HDD が 34.35 秒。急がない。要るかは遅いと感じた時に決める。やる時は「開いたままのファイルの末尾が電源断で残らない」をユーザーに確かめる |
| TERM-YIELD-2 | GUI の端末で cmp・cksum・md5sum・sha256sum・tar・hsync の間も、窓の移動と Ctrl+C が効くようにする (TERM_CANCEL の段 2)。ファイラの書き込みは最大 128 KiB | 実装済み、受入待ち。HDD 間の写しの所要時間を前後で比べる |
| ONE-TASK | 前面の窓のプログラムと、そこから起動した物だけを進める。別の窓へ移ると前の物は止まり、戻ると続きから。音の装置かホストの要求を持つ物の途中は移れない (U136) | 実装済み、受入待ち (両機種 13 項目) |
| ONE-LIST | ライブラリとプログラムの組み立ての一覧を両機種で 1 つにし、PowerPC の 2 重実装を無くす (U137)。調査で、共通に寄せられる 2 重 25 件・仮の作り 13 件 | 段 L1 (一覧、機種専用は置き場所で決める)・L2 (PowerMac への配布と、共通のライブラリの動作) は実装済み → 共有ライブラリ・導入・部品の組み方 → `sfs lan`・boot.log・USB などの C の写し |
| SH-SOURCE-REDIR | 両機種で `source x.sh > FILE` の各行が外側の向き先に戻るよう変更。`2>&1` と `2>>` も実装 ([シェル §7-3](../../07_shell.md#7-3-パイプリダイレクト)) | 両機種のゲスト受入待ち |
| KDBG-P3 | `probe list` が 0 件の時に名前の無い行を出す、ADD・DRAIN の後の STATUS の kdebug_call の失敗で終端の行を出さずに返る (hwb_probe.c の hwb_probe_execute) | HW-BASIC の probe を次に触る段 |
| GFX-P3 | (a) GeForce の受入の残り P3 (カーソルの hide の PUT が key=-1 で 160 画素を戻す、ウィジェットの枠の外の 2 行、HC の熱の pause 中の lost の繰り返しなど。2026-11-09 の REVIEW.wave3・wave4) (b) 実機の道具の gserial leave が cui done の前に時間切れで rc=1 になることがある | GeForce の描画・表示を次に触る段 |
| ARCH-INC-NAMES | ビルドの規則に残る、機種・CPU の名前付きの -I 17 行 (うち 9 行は PowerMac の規則が pc98・x86 を名指す。build/ppc-user.mk・build/targets/ppc-powermac.mk ほか) を `$(INC_MACHINE)`・`$(INC_CPU)` か専用のファイルだけの規則へ (DECISIONS U126) | クリーンインストールの後。両機種の生成物が同じバイトである事を確かめる |
| F-9 | USER の割当器の既知の限界: 主 arena の EXACT 伸長が割当ごとに 1 回失敗する (O(N))、大塊一覧の O(N) 走査、虫食いの free で extent 表 (32 本) が満杯だと unmap が EFULL (exit で回収)、大塊 realloc の旧 unmap だけ失敗すると成功を返しつつ errno=ENOMEM と旧ブロックが残る。64KiB の確保が ENOSPC で丸め量へ再試行する経路と、生きたブロックを持ったままの trim はホストの試験だけ。主な性能の問題は T3c4 で解消 (副 arena の最小 64KiB、小割当 256 個が 1.57 秒 → 0.10 秒、`~/os32-tmp/evidence/2026-10-18/t3b3_t3c4_np21w/RESULT.md`) | 実アプリの実測で問題が出た時、または P6 の割当器の見直し。採取手順の記録は tools/ops/t3c3.md (旧版 8e4b3936c) |
| KPEEK-LGY98 | `peek -l` の LAN の出口は e82557.mod (82557) だけ。LGY-98 には生フレームを送る口 (sys/net/link.h) が無く、NP21/W では常にシリアルへ戻る (設計どおり) | LGY-98 で LAN の出口が要る時に、送り口の設計から |
| RUST-CPU386 | D36 は `cpu=i386` の明示を前提にするが、`sdk/rust/i686-os32-none.json` に `cpu` が無い。`-Ctarget-cpu=i386` を渡すのは `build/mucom.mk` だけ。最終の ELF の命令の検査は別に在る | ターゲットに書くか、書かずに命令の検査だけに頼るかを確かめて決める。次に Rust のターゲットか nightly を触る段 |
| INSTALL-FILE-64M | インストーラの大きさの見積もり (userland/system の inst_disk.h・ext2_need.h) だけ、1 ファイル 67,383,296 バイトで断る。ext2 は約 16 GiB まで書ける。今の配布物には影響なし | 64 MB を越えるファイルを CD から入れる時。見積もりに三重間接の表を足す |
| SNDL-PUMP-REALHW | L3 pump の補充の最大間隔 (AV HAL 設計 §13-4)。sndl_test には短い音の再生しか無く、最大間隔を出す口が無い | 再生の観測に最大間隔・cap を出す口を足す → Ra266 で period 256・lead 3 の 60 秒連続再生をし、最大間隔が cap − period 以内なら消す |
| USB-IDLE-LATENCY-1 | CPU を使い切る処理が協調点に戻らない間、tick の予算の拒否が続くと、HID の配送と IRQ の無い HC の見回りが待たされ、遅れの上限が無い (sol のレビュー 2026-11-23)。拒否の回数 (usb_shell.c の tick_deny) は数えるが、遅れの長さは測れない | 遅れの長さを測る口を足し、Ra266 で測ってから、予算付きの実行点を設けるか、許容する遅れと条件を設計で決める |
| USB-PPC-MASK | PowerMac の USB の処理全体で割り込みを止める時間。診断像で測った usb_service() だけの最大は、QEMU の 7450 で 2,111 µs、7455 で 1,811 µs (起動を含む、5e8af30c8)。機器の走査とログを含む全体と、実機の内訳は未測定。合格の線は設計に無い | USB-IDLE-LATENCY-1 と同じ段。測った値を出す口を足し、走査・転送の完了・探索のどこで使うかを G4 で見る |
| PPC-G4-ATA-SETTLE | G4 の ATA で、選択・コマンド・DRQ の後の待ち (Alt Status 4 回 = `IDE_SEL_SETTLE`) が 400 ns (`IDE_WAIT_NS`) に足りるかと、止まったディスクの起動時の BSY・DRQ の経過。測る口が PowerMac に無い (`platform_hwb_iotime` は NOSYS)。HDD の導入と HDD 起動では誤りは出ていない | PowerMac の `iotime` を実装し、G4 の HDD を更新できるようになった回で測る。足りなければ対象・区間・実測値を添えて PM へ |
| IMGVIEW-REMOTE-CLOSE | CUI でシリアル・LAN の rshell から開いた imgview を、遠隔の Esc で閉じられない (Ra266 6d4f968、NP21/W 01b42c6 でも同じ)。imgview は本体の鍵だけを待ち、LAN で実行中のアプリへ鍵を渡す口が無い | 遠隔の入力の設計から。直す時は両機種・シリアルと LAN で同じ動きにする |
| STDIN-FEP | CUI で FEP が ON の時も、アプリの `read(0)` は FEP を通らない (`vfs_fd_stdin.inc` が `input_getchar_kapi` を直に呼ぶ)。前からの作り | stdin を FEP に通すかはユーザーの判断 |
| TRI-P3 | Trident の退避の構成 (既定) で、起動時の作り直しが割り込み停止の中で約 1.2 MB の kmemset をする (resources.c の configure)。P100 で数十 ms と推定、未計測 | 計測と軽い直し。Trident の次の段か、起動時間の計測の回 |
| TRI-320x240-RA266 | Ra266 の内蔵 Trident (TGUI9682) で 320×240 (画素クロック半分 + 走査線の倍化、水平 31.5 kHz) が出るかの試験のモード。資料では可否が分からなかった。ドライバに TRI_MODE_DOUBLESCAN は在るが、tri_modes は 640×480/400/350 だけ (ユーザー 2026-12-04 に記録の指示) | 試験のモードを作るかはユーザーの判断。作ったら、モニタに崩れずに映り 640×480 へ戻る事を Ra266 のカメラで見る |
| NOFPU-EMU-REST | FPU の無い構成の確かめに要るゲストの診断 2 件: fp_stop の divzero (非マスク例外でアプリだけ終わる)、db_test の REAL・日時 ([NOFPU_DESIGN](../../decisions/NOFPU_DESIGN.md) §4・5・8) | 診断を足したら消す。確かめは台帳 NOFPU-1 がまとめて持つ |
| SND-WSS-TICK-PROBE-SIZE | WSS 診断の TICK_PROBE 像が、リンク後の容量検査の上限 520,192 B を超えた (比較基点 edeee6077c で +3,128 B)。その後に上限を 638 KiB (653,312 B) に上げ、2026-12-30 に組んだ像は 531,434 B (USB の診断と併せて 531,566 B) で収まる。停止失敗後の IRQ・DMA 回収はホストで検査 | 診断像を次に使う時。起動して、WSS の成功・失敗の窓を確かめる |
| GFX2-K0B-STOP-KILL | GUI の中の CTRL+STOP で全画面の子を止めた時、WM の exec_kill で畳まれたのか、キーが kbd_getchar に届いて rc=0 で終わったのかを、記録から区別できる印。gxexit の探針が受け取ったキーをシリアルに出すか、kill の数えを kdebug に足す。WM の戻り・シェル・appslot の回収は合格 (req214 の c、2026-12-05) | 次に gxexit を触る段 |
| SURFACE-BUNDLE-GUEST | KAPI gfx_surface_lease の束 (PC-98 の DISPLAY 4 面) を直接呼ぶゲストの試験が無い。host の試験と、廃止した gfx2_i3 の PEGC の回帰だけで受けた (2026-11-19)。今の lease_test は色表の貸出だけ | 足す時に見る物: PC-98 のプレーンの表示で、4 token を query の順に取得・全解放、順の入れ替えと 3 件で INVAL、世代の更新後の旧 ref で STALE |
| LZSS-1 | 修正した圧縮器の PKG (種 250 の 2 ファイル) を cdinst で入れて照合する道。cdinst は MINIMAL・GUI・NORMAL・DEBUG の名前だけを展開し、試験の PKG を媒体に載せる道具が無い。host の test_lzss_pkg.py は合格。R0 の Full install (225 files、`hsync -n --verify` で内容一致) は代替の観測で、合格に数えない | 次に ISO・PKG の道具を触る段 |
| H-5 | CG 窓の WB と、表示の後始末 (GRCG/EGC・68h) を実機で読む道具。公開の物理 read は作らない (設計票 §8 (m))。kernel stack の high-water と、UC 化で present が遅くならない事は閉じた | V86・表示の段 (T7) で読む口を作り、Ra266 で確かめる |
| GFX2-FLIP-PUBLIC | 公開 `gfx2_flip` の成功・走査面の解放・Trident v1 の modeset を GX から通す試験が無い (呼び手は診断だけ)。公開の gfx2_flip はレガシーとして残す (ユーザー決定 2026-12-16) | 診断以外の呼び手ができる段で足す |
| PC98-FD-RAMROOT | PC-98 の FD 起動を、PowerMac と共通の読み取り専用の RAM root に替える段 (W6)。未着手。決まっている事 (2026-11-12) は [platform/powermac の「残り」](../../design/platform/powermac/README.md#残り) | やるかはユーザーに聞く。やらないと決まれば行を消す |
| LAN-BULK-OLD-FD | host_agent を起こし直した時、開いたままの FD が、ALIVE の通知より先に新しいホストを 1 回だけ読み書きし得る。公開する root を替えて起こし直した瞬間に開いていた FD だけが当たる。一括転送は SFS の sid を送らないので、古い sid で断られない (段 8b のレビュー 2026-12-22) | 一括転送の開始の時に、link の確立で得たホストの世代と FD の世代を照合する設計から。/host のファイルを開いたまま root を替えて起こし直し、次の読みが STALE になる事を見る |
| UTILS-UUDECODE | 取り込みを後回しにした sbase の uudecode。lstat・chmod・umask が無く、ソースの書き換え (10〜20 行) が要る (ユーザー決定 2026-12-23「ソース本体の書き換えが必要ならそれは後回し」) | ユーザーが書き換えを認めた時 |
| SH-PIPE-64K | シェルのパイプは 64 KiB まで (PIPE_BUF_SIZE、fd_redirect_write)。超えた分は次のコマンドへ渡らず、`cat 大きいファイル \| wc` などが先頭 64 KiB だけの答えになる。前からの作りで、man に書いた (big-file B4 のレビュー 2026-12-24) | パイプの設計の段。足りない分を一時ファイルへ渡すか、理由を出して止める。200 KB を `cat \| wc -c` して同じ数が出る事を見る |
| GF-PLL-TOL | GeForce の 800×600@60 (40,000 kHz)・1280×800@75・1440×900@60 の行が、PLL の許容差 ±0.5% で落ちて出ない (display/pll_program.c)。得られるのは約 39.5〜39.75 MHz (実機ログ 2026-11-13、段 M4 のレビュー 2026-12-23) | 許容差を手本 (nv・nouveau の選び方) と照らして見直す。同じ段で、93 行の枠を端末ごとに分けるか (DVI-I の行が VGA に押されて減る) も決める |

## 10. 後で見つかった不具合の 3 段目 (特定の条件でだけ起きる物)

DECISIONS U151 の 3 段目の控え。大きい仕事の区切りごとにユーザーへ一覧を見せて、直す物と直さない物を選ぶ。直したら行を消す。

| 見えること | 起きる条件 | 分かっている所 |
|---|---|---|
| アプリが長く動いている間の入力を取りこぼす | GUI が入力を取り込む途中の例外でシェルへ戻った後 (読んだだけ、未再現) | `g_gui_pump_busy` が 1 のまま残る。`ring3_context_clear` で戻す |
| 台本が何も言わずに終わる | CTRL+C の直後 (`$?` = 130)、先頭の行が中身の無い変数だけ | 空の行が前の `$?` を返す (`execute_single`) |
| `time` の経過の行が画面に出る | `> f 2>&1` を付けた時 | `cmd_time` が `kprintf` で直に書く |
| `DEMO.BIN` と打っても見つからない | 大文字の拡張子を直に打った時 (ファイラからは動く) | `sh_exec.inc` の探し方は小文字の `.bin` だけ |
| 字の設定が変わったと誤って読み直す | アプリが設定の世代を読む途中で DB の読みが失敗した時 | `userland/rust/libos32gui/src/cfgro.rs` |
