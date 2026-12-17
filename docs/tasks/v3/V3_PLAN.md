# V3_PLAN — v3 本案 (柱と順序・v3 後半の票)

> 索引: v3 の段の票を並べる親 (子の票は `> 上位:` でここを指す)

> 状態: **実装中 (2026-12-18)** — v3 の本案。2026-12-18 に柱・段・後半の票の状態を main d952d336b と照合した (§3〜§6、残りは §8)。草案 `docs/archive/v3/V3_PLAN_DRAFT.md` を、ユーザー判断 U1〜U11 と Codex の突き合わせ X1〜X8 (草案 §7) が揃った 2026-09-30 に昇格した (最後の U3 (OS64) と U4 (目的と範囲) は同日ユーザーが決定)。**T0 (C11) は受入完了 (2026-09-30、main `f5bcb35`)、T1 (物理地図 + 所有権台帳) も受入完了 (2026-10-01)、T2・T3・T4・T5 は受入完了、T7 は受入完了・実機確認待ち (台帳 T7B-REALHW、2026-10-20)。詳細は T2 (`TASK_T2_APPBAND.md`)・T3 (アーカイブ: `docs/archive/v3/TASK_T3_LAYOUT.md`)・[T4〜T6b](TASK_T4_T6_MODULES.md)・[T7](TASK_T7_AND_FOLLOWUPS.md) の状態行を参照** (T2d〜h の経緯: `docs/archive/v3/TASK_T2D_T2H.md`)。
>
> 発行: コーダー `claude-opus-5-5` (worktree `wt/v3-plan`、基点 main `c9a8973`)、PM の指示による。

置くのは**柱と順序・v3 後半の票**だけ。決定の本文は各正典 (目的・範囲・目標の 2 段は [V3_GOALS.md](../../decisions/V3_GOALS.md)、メモリマップは [MEMMAP_V3.md](../../decisions/MEMMAP_V3.md) の D 番号、
版と fork は [VERSIONS.md](../../decisions/VERSIONS.md) §1・§2) にあり、ここには写さない。論点の経緯 (草案の一覧と振り分け、食い違い、v2.x 互換の論点、fork の段取り、
判断の往復) は草案に残した — §7 の表から辿る。数字 (カーネル予算など) の正典は [02_memory.md §2-1](../../02_memory.md) から案内する `build/out/MEMMAP.md` と [KAPI_SPEC.md](../../KAPI_SPEC.md)。

策定時 (2026-09-17) の計画 `docs/archive/v3/PLAN.md` は記録として残す (ドライバの動的読み込みの動機 §3、HAL の棚卸し §3-1、温めているアイデア §5 は各票の出典)。
その §1 の順序は、PCI・82557 が静的に先行した事実 (v2.1) を入れて本書 §4 が引き直した。

---

## 1. 目的

目的の一文と変更の受け入れ基準は [V3_GOALS.md](../../decisions/V3_GOALS.md) §1 (ユーザー承認 2026-09-30、U4)。

## 2. 範囲と目標

範囲 (v3 に入れる / 入れない / v3・v4 の外 / v3 で守る v4 の原則) は [V3_GOALS.md](../../decisions/V3_GOALS.md) §2、目標の 2 段 (最低条件・快適さの判定・目標、確かめる時期) は同 §3。

## 3. 柱 (P0〜P10)

各柱の出典・論点・Codex の補足の全文は草案 §3 の行。ここは中身の一言と正典だけ。

| 柱 | 中身 | 正典 (決定・票) | 状態 |
|---|---|---|---|
| **P0 規約と道具** | C11 (gnu11) への移行、型は固定長のまま、fork 先の検査・CI・文書 | `docs/archive/v3/TASK_C11_MIGRATION.md` (T0)。続きの道具の整理は [TASK_POLICY_LIGHT](TASK_POLICY_LIGHT.md) | **受入完了** (2026-09-30、`f5bcb35`) |
| **P1 メモリマップの再構築** | システムは恒等写像のまま、アプリだけ 0x80000000〜 の私有写像、物理地図 + 所有権台帳、固定帯はカーネル 3MB + シェル 1MB、SQLite・FEP 等をモジュールに、低位 640KB を V86 へ、OpenType | [現行決定](../../decisions/MEMMAP_V3.md)・[配置の契約](../../design/include/memmap.md) (元の票分割・受入条件は記録はアーカイブ) | **T1 受入完了** (2026-10-01、TASK_T1_LEDGER (アーカイブ: `docs/archive/v3/TASK_T1_LEDGER.md`))、T2 は受入完了 (詳細 (アーカイブ: `docs/archive/v3/TASK_T2D_T2H.md`))、T3・T4 は受入完了 (2026-10-18)、T5 は完了 (2026-10-19、[詳細](TASK_T4_T6_MODULES.md))、T7 は受入完了・実機確認待ち ([詳細](TASK_T7_AND_FOLLOWUPS.md)) |
| **P2 ドライバの置き場** | 専用のモジュールローダ (ロード時検証、信頼する配布物だけ、IRQ 登録と初期化状態の結び付け、停止を証明できない失敗は隔離) | [モジュールの契約](../../design/kernel/module/module_runtime.md)、票 T4〜T5c・T6b | P1 の中で受入完了 (T4・T5 は NP21/W、節目 def391c)。T6b-M は不要、T6b-1/2 は凍結 (523af62、圧縮像が 406.4KiB に近づいたら起票)。実機は台帳 T4T7-RH |
| **P3 HAL の結線** | HAL_WIRING の残 (W7)、NIC 境界 (L-C)、音源バックエンド、1kHz tick ([TASK_TICK_1KHZ](TASK_TICK_1KHZ.md)) | [TASK_HAL_WIRING.md](TASK_HAL_WIRING.md)、[realhw/TASK_LAN_82557.md](../realhw/TASK_LAN_82557.md)、I/O の Tier は [TASK_IO_TIER](TASK_IO_TIER.md)、性能の段は [PERF_PROFILE_PLAN](PERF_PROFILE_PLAN.md) | HAL の分離は完了 (2026-12-17、003a0dcbb、[HAL_PLAN](HAL_PLAN.md))。1kHz tick は基盤・T1〜T3・段 A・段 B の S1 が main で実機 Ra266 待ち。残りは W7 の実機と装置ごとの作業 (各票・持越し台帳) |
| **P4 デバイス窓の資源割当** | 予約の核は T1 の台帳の MMIO 登録、P4 には順序契約 (識別 → 予約 → 写像 → probe / enable → 面公開) と検証済み資源レコード (実測 BAR) | [資源予約の契約](../../design/mm/pgalloc.md)・[識別と enable の境界](../../design/include/gfx_hal.md)、[settings/DEVICE_RESERVATION.md](../settings/DEVICE_RESERVATION.md) (改訂は P4 着手時) | 実装中 (2026-12-18)。A1・A2〜A4 (395c89d74)・B1/B2 は main。次は既存部分の整理 (旧定数 DEVRES_E_CTX・DEVRES_E_CHANGED が残る) と B3 の上限計算。B3 の残りと C 以降は R1 後の再設計 (R1 は 003a0dcbb で main) |
| **P5 実機ドライバ** | 82557 L-B〜L-E (最初、静的で入る)、PCM E5・E6 → 合成器、Trident、FD144、KBD_NAV K3、実機の画面取得 (PLAN §5-4) | [TASK_LAN_82557.md](../realhw/TASK_LAN_82557.md)、[pcm_cs4231 の設計書](../../design/drivers/sound/cs4231/pcm_cs4231.md)、[TASK_TRIDENT_DRIVER.md](../realhw/TASK_TRIDENT_DRIVER.md)、[realhw/PLAN.md](../realhw/PLAN.md) | 装置ごとに進行 (2026-12-18)。82557 は LAN 版 hsync で常用、PCM は受入完了 (a3b1650f6)、合成器は実装中。残りは Trident の段 E・GE、FD144・KBD_NAV K3 の実機。画面取得はカメラで観測する運用 (58eb643cc) — 各票と持越し台帳 |
| **P5 (追加) ディスクの速さ** | IDE の DMA 転送と ext2 の読み書きの経路 (ブロックキャッシュ・先読み)。**実測 (2026-10-16、Ra266、86ba40c)**: 実機の中だけで 10 MiB を `cp /data → /data` が 53.6 秒 (0.20 MB/s)、LAN で読んでディスクへ書く `cp /host → /data` は 56.6 秒で、ほとんどがディスク側 (`~/os32-tmp/evidence/2026-10-16/lan_10m/split/`)。台帳 DISKPERF-1 | ユーザー決定 2026-09-30 (草案 §3 の行)。**起票の指示 (ユーザー 2026-10-16)**: v3 のドライバ関係で起票する。現状の使用には足りている | **受入完了** (2026-11-04、票 TASK_BLOCKDEV_PERF (アーカイブ: `docs/archive/v3/TASK_BLOCKDEV_PERF.md`)、実機 Ra266 で `cp` 約 5 倍・CD 約 4 倍) |
| **P6 実行モデル** | 協調型を基本に、前景が固まったら CTRL+STOP で取り戻す。スケジューリングとしてのプリエンプションは求めない | 意図はユーザー決定 2026-09-30。仕上げはユーザー決定 2026-11-04 (原文): 「１．要らない。キーが効くのであればユーザーが任意で落とすべき」(自動の番犬は作らない)・「３．これは普通にその時に対処。デバッグする」(KAPI の中で固まるのはカーネルの不具合として直す)・「４．終わってからでいい。それでハングして止めるならユーザーの責任」(長い KAPI は終わってから止める)・「５．直す。」(x87 の初期化と保存復元)・GUI アプリからの `exec_run` をカーネルで断る (契約 F1 の強制、承認)・GUI の STOP が効かない 2 つの場合 (STOP の張本人と前景の連鎖の末尾が違う・窓の無いアプリ) は「直す」— WM を塞いでいる張本人 (`stop_wm_req` の current) がいればそれを止め、いなければ前景の連鎖の末尾 (PM 決定) | 実装済み (2026-12-18)。CTRL+STOP・故障の回収・GUI の KAPI-loop の STOP (T7a ほか、`docs/09_exec.md`) と、p6-close の x87・F1 の強制・STOP の宛先 (90f538971・36d2c0321)。FPU の無い構成の確認は持越し台帳 (NOFPU-*) |
| **P7 KAPI / ABI** | 後方互換は基本考えない、fork 時に 1 回整理 (スロット順を変えてよい)、世代の識別と旧新混在の試験が必須 | MEMMAP_V3 D7・**D35** | 世代の識別は済み。スロットの分野ごとの並べ替えは gfx-lib2 R1-2 で済み (755c2fd38、KAPI v103・kapi_abi 5。今は v104・ABI 5)。newlib の共有ライブラリ化と旧新混在の確認が残る。元の決定: **一度限りのスロットの整理は v3 の最後** (ユーザー 2026-11-05「これはv3の最後で行うのが良いと思っています。」)。**newlib の共有ライブラリ化を P7 と組で行う** (ユーザー 2026-11-05 承認「aで」— 設計は確定 [LIBC_SHLIB_DESIGN](../../decisions/sdk/LIBC_SHLIB_DESIGN.md)。カーネルは libc を知らない・版の共存・ジャンプ表は末尾追記・救援と更新の道具は静的のまま・時刻の読み取り専用ページ) |
| **P8 GUI 層** | 8bpp のまま、音 (PCM リング) と入力の層、F3a〜c 等。**microUI は廃止** (ユーザー 2026-11-05「microUIは廃止です。すでにos32guiがあるので」) | [gui/TASK_P8_GUI_LAYER.md](../gui/TASK_P8_GUI_LAYER.md)、MEMMAP_V3 D19 | v3 後半 (§5)。設計中 (設計は確定) |
| **P9 アプリ層・互換層** | Video HAL の共通化 ([gui/TASK_VIDEO_HAL](../gui/TASK_VIDEO_HAL.md) — GeForce と Trident の後、上限は GeForce・下限は 640×400、ユーザー決定 2026-11-06)、VESA2 的互換層、SDL 1.2 の受け皿、移植アプリ (ZSNES を含む) | [lease の契約](../../design/exec/lease.md)、[PORT_CANDIDATES.md](PORT_CANDIDATES.md) | v3 後半 (§5)。共通の描画 (gfx-lib2、R1 は 003a0dcbb で main) と 16bit 面が先に進んだ。Video HAL の票・VESA2 的互換層・SDL 1.2 の受け皿・移植は未着手 |
| **P10 データ・設定層** | F2 / FEP_BOUNDARY / F3a・F3c は P1 の T2〜T5a に畳む。独立票は辞書メタ情報と F3b だけ | MEMMAP_V3 D29〜D31、`docs/archive/v3/U6_PENDING_REVIEW.md` | v3 後半 (§5)。辞書のメタ情報と学習データの別ファイルは main (36d2c0321)。F3b (同一 DB の排他 open) と学習 DB の受入が残る |

## 4. 順序

| 段 | やること | 並行してよいもの |
|---|---|---|
| 1 | **P0** — 単独で (コンパイラの変更と配置の変更を別々に受け入れ、障害の原因を分けるため。Codex X1)。**済** | — |
| 2 | **P1 T1 → T2 → T3**、同時に **P7** の KAPI 整理。**P4** は T1 (台帳) の後・T2 の後。**主列は済** (P4・P7 は §3 の行) | **82557 L-B** (静的、P1 を待たない)、並行の実機確認 (HAL_WIRING W7、PCM E5・E6、FD144、KBD_NAV K3)、P5 ディスクの実測 |
| 3 | **P1 T4 → T5a → T5b → T5c** (= **P2**) → **T7a → T7b** (T6b-1/2 は凍結・T6b-M は不要)。**済** (NP21/W の受入まで。実機は持越し台帳) | — |
| 4 | **P3 → P5 の残り** (PCM の合成器、Trident 段 3〜5)、**P6** の実装。P3 の分離と P6 は済、P5 は継続 | — |
| 5 | **v3 後半** (§5): P8 → P9、P10 の残り、GUI アプリ群。辞書のメタ情報・Host Services・合成器が先行 | — |

T3以降の実装用詳細設計: T3 配置 (受入完了 2026-10-18、契約は 02_memory §2-1、経緯: `docs/archive/v3/TASK_T3_LAYOUT.md`)、[T4〜T6b モジュール・起動](TASK_T4_T6_MODULES.md)、[T7 低位・OpenType / P3〜P10 接続ゲート](TASK_T7_AND_FOLLOWUPS.md)。T3・T4 は受入完了 (2026-10-18)、T5 は完了 (2026-10-19)、T7 は受入完了・実機確認待ち。各票の状態行を参照し、方針決定と実装・受入を区別する。

T3 着手前の文書再整備は済み (経緯: `docs/archive/v3/DOCS_REORG_T3.md`)。予算再計算の経緯: `docs/archive/v3/TASK_T2D_T2H.md` §6-1。

票の中の順序と受入の策定時の本文は記録としてアーカイブにある。策定時の「1 と 2 を同時に動かさない」「アイデアを順序に割り込ませない」(PLAN §1・§6) は維持する。

## 5. v3 後半の票 (基盤が整い次第)

| 票 | 中身 | 着手の条件 |
|---|---|---|
| [gui/TASK_CONTROL_PANEL.md](../gui/TASK_CONTROL_PANEL.md) | コントロールパネル (設定を GUI で変えるアプリ)。設計中 (設計は確定) | T4・T5a と P8 のウィジェットの後 |
| [gui/TASK_I18N.md](../gui/TASK_I18N.md) | UI メッセージの多言語対応 (SQLite のメッセージ表) | T4 とコントロールパネルの後 (他の文字体系は T7b の後) |
| [kernel/ime の設計](../../design/kernel/ime/README.md) | FEP 辞書のメタ情報と学習データの別ファイル化、その後に F3b (同一 DB の排他 open) | T4・T5a の後 (成立)。辞書の分は main (36d2c0321)、F3b は未着手 |
| [PORT_CANDIDATES.md](PORT_CANDIDATES.md) | 既存ソフトウェアの移植 (P9、難度の低いものから、ZSNES を含む) | P9 の Video HAL と P5 の 16bit 面。16bit 面は済 (GeForce の 565 は実機で合格)、Video HAL の票は未着手 |
| GUI アプリ群 (ROADMAP §2) | 設定アプリの拡張・画像ビューア・音楽プレーヤなど | 票は未起票。コントロールパネルと重なる分はそちら |
| [PCM の合成器](TASK_SYNTH_OPNA.md) (PLAN §5-5 の P2〜P4)。実装中 | ソフト OPNA 合成器 (Rust、IRQ 文脈はまず整数演算)、`snd` の口、V86 への提供。**fmgen を移植する** (cisc、NP21/W の `src/sound/fmgen/`、ユーザー決定 2026-11-04「fmgenは採用です」「fmgenは無理に手本でなく移植で大丈夫です」)。fmgen の条件 (出所と著作権の明記・フリーソフトとして配布・改変の明示・`fmgen_readme.txt` を改変せず添付、商用への組み込みは作者の合意) は OS32 (MIT のフリーソフト) で満たす。fmgen 由来の部分は自分の条件を保ち、添付文書で示す (NP21/W の `src/LICENSES/` と同じ形) | 実装中 (2026-12-18、状態は票の状態行)。両機種の実音源での確認などが残る (持越し台帳 SYNTH-*)。Rust の範囲は [RUST_VS_C11.md](RUST_VS_C11.md)・MEMMAP_V3 D36 |
| FM 音源の効果音 (GUI の操作音・OS の起動音など) | 効果音は FM 音源で鳴らす。FM 音源の無い PCM だけの機械では、fmgen で FM の音から作った PCM を鳴らす。その PCM は、ユーザーが任意で実行したときに作る (起動のたびに作らない)。ユーザー決定 2026-11-04 (原文):「v3の気が向いたタイミングですが、FM音源で効果音を出します。GUIの操作音やOSの起動音などです。PCMオンリーな場合はfmgenから生成されたPCMを使用する感じです。PCMはユーザーが任意で実行したタイミングで生成されるように。」 | v3 の中で時期は任意 (ユーザー「気が向いたタイミング」)。PCM だけの機械の分は PCM の合成器 (fmgen) の後。票は未起票 |
| [ネットワーク越しの Host Services](../network/TASK_NET_HOSTSVC.md) (PLAN §5-6・§5-7)。**受入完了** (2026-11-08、実機 Ra266) | 82557 の上で `cdinst` 無変更のインストール (os32.iso9660)、実機の `/host` の常時マウント、知らせのメールボックス、サービスの一覧と os32. の名前、os32.time などは別の設計へ | 82557 L-B〜L-E |

PLAN §5 の残り (5-1 ホストを仮想メモリに、5-2 V86 の装置要求をホストへ、5-3 EMS をネットワークへ) は**柱に入れていない** — 草案 §1-6 の振り分け (5-1 は v3 では捨てる、5-2 は 5-5 で置き換え (実機に無いプリンタを DOS に見せる部分だけ v3 後半の候補)、5-3 は v4 か保留) によるもので、**ユーザーの明示の決定ではない**。取り上げるときはユーザーに判断を仰ぐ。

## 6. 本案に持ち越した宿題 (草案 §4 の解消案のうち未実施のもの)

| 草案 §4 | 宿題 | 行き先 |
|---|---|---|
| D7 | 「v3」の多義 (カーネル版 / OS32X ヘッダ v3 / 設計票の改訂 v3) — 文書の改訂は「改訂 N」「往復 N」と書く規約 | POLICY_DEV に足す (未実施) |
| D12 | 動的 vs 静的 — 外に出す順を 1 表に (合成器・Trident・82557・USB、ブートに要るものは静的) | P2 (T5c) の設計票 |
| D14 | ACS / Host Service / Fabric の用語表 | v4 側。v3 では Host Service だけを使う |
| D16 | 1kHz tick の票 | 起票済み ([TASK_TICK_1KHZ](TASK_TICK_1KHZ.md))。段 A は実機と NP21/W、段 B の S1 は実機で合格。残る測りは票と持越し台帳 |
| D21 | PLAN §3-1 と HAL_WIRING §0 などの重複 | 票側を正典に (PLAN は記録として残した) |

## 7. 決定と経緯の在りか

| 知りたいこと | 正典 |
|---|---|
| メモリマップ・モジュール・ABI・実行モデルの要件の決定 (D1〜D36) | [現行決定](../../decisions/MEMMAP_V3.md) (経緯・補足の記録はアーカイブ) |
| ユーザー判断 U1〜U11 と Codex の論点 X1〜X8 の往復 | `docs/archive/v3/V3_PLAN_DRAFT.md` §7 |
| 草案の一覧と振り分け、食い違い D1〜D21、v2.x 互換の論点 C1〜C8 | 同 §1、§4、§5 (C1 は D35 で決着、C7 は二段移行) |
| 版数と fork の決定、os32 v2.x の扱い | [VERSIONS.md](../../decisions/VERSIONS.md) §1・§2、`docs/archive/v3/FORK_PLAN.md` |
| 保留 5 件の拾い方 | `docs/archive/v3/U6_PENDING_REVIEW.md`、MEMMAP_V3 D29〜D34 |
| Rust と C11 の分担、386 下限 | [RUST_VS_C11.md](RUST_VS_C11.md)、MEMMAP_V3 D36 |
| 現在地と残件 (日々の進捗) | 最新の引き継ぎ ([INDEX.md](../../INDEX.md) 冒頭の正典表の「引き継ぎ」の行) と各票の状態行 |

## 8. v3 の残り (2026-12-18、main d952d336b)

柱・票ごとの残りを 1 行で並べる。中身と状態の正典は各票の状態行と [持越し台帳](../DEFERRED_TESTS.md)。★ は前提が揃い、次に着手できる物。実機・ゲストの受入は PM が回す。

| 柱 | 票 | 残り |
|---|---|---|
| P0 | ★ [POLICY_LIGHT](TASK_POLICY_LIGHT.md) | P1 の所要の判定 (ランナーへの切替の後の取り込みで測り直す)。P3(b) は触る時に直す、P4 は見送り |
| P0 | [CI_REWORK](TASK_CI_REWORK.md) | S0〜S2 は完了。S3〜S7 は `restructure/P6.md` に移した (この票では進めない) |
| P1 | [FONTPERF](TASK_FONTPERF.md) | 画面確認の項目 (台帳 T7B-REALHW、Ra266) |
| P1・P2 | [T4〜T6b](TASK_T4_T6_MODULES.md)・[T7](TASK_T7_AND_FOLLOWUPS.md) | 実機の回 (T4T7-RH・KSTK-DF・T7B-REALHW)、ゲストの未照合 (T4C1-GUEST・T4B-EXT2・T5A2-GUEST・T5B5-GUEST)、構成別の H-4。T6b-1/2 は圧縮像が 406.4KiB に近づいた時だけ |
| P3 | [HAL_WIRING](TASK_HAL_WIRING.md) | W7 (キャッシュ整合) の実機 |
| P3 | [TICK_1KHZ](TASK_TICK_1KHZ.md) | 実機 Ra266 での残りの測り (票 §2・§3 と持越し台帳) |
| P3 | [PERF_PROFILE_PLAN](PERF_PROFILE_PLAN.md) | P1 は main (151911107)。P2〜P5 と計画 §5 の決めていただく事が残る。P0 の計測の記録は無い |
| P3 | [IO_TIER](TASK_IO_TIER.md) | LAN 一括転送に依る受入 (台帳 IO-TIER-LOAD)。[TASK_LAN_BULK](../network/TASK_LAN_BULK.md) の着手待ち |
| P3 | ★ [INPUT_HAL](TASK_INPUT_HAL.md) | G/R の受入の照合、S4 取消・G4 の実機、dead key の仕様 (INPUT-KM-DEAD)。パッドは P3 以降 |
| P3 | [AV_HAL](TASK_AV_HAL.md) | PowerMac の PCM の出口 (段 5、別票)、内蔵 PCM の Ra266 の受入 |
| P4 | ★ [DEVICE_RESERVATION](../settings/DEVICE_RESERVATION.md) | 既存部分の整理と B3 の上限計算。B3 の残りと C 以降は R1 後の再設計 |
| P5 | [LAN_82557](../realhw/TASK_LAN_82557.md) | LB-4 (import の死荷重) の要否。lpr・wget は後回し |
| P5 | [TRIDENT_DRIVER](../realhw/TASK_TRIDENT_DRIVER.md) | 専用後端の段 E・GE、実機での mode の切替の確認 |
| P5 | [GEFORCE6200](../realhw/TASK_GEFORCE6200.md) | GF-DATA-RA266・GF-BOX-RESIDUE などの個別の持越し |
| P5 | [FD144](../realhw/TASK_FD144.md)・[KBD_NAV](../gui/TASK_KBD_NAV.md) | 実機の確認 (1.44MB 媒体・K3) |
| P5 | [SYNTH_OPNA](TASK_SYNTH_OPNA.md) | 両機種の実音源 (SYNTH-L4)、IL の DOS 統合 (SYNTH-IL)。L7 は作らない |
| P5 | FM 音源の効果音 (§5) | 票は未起票 (時期は任意) |
| P5 | [NET_HOSTSVC](../network/TASK_NET_HOSTSVC.md) | 受入後の P3 3 件、os32.time・conv.image |
| P6 | — | FPU の無い構成 (NOFPU-*) |
| P7 | — | newlib の共有ライブラリ化 (v3 の最後)、旧新混在の確認 |
| P8 | [P8_GUI_LAYER](../gui/TASK_P8_GUI_LAYER.md) | 段 A〜D は未着手 (2026-12-18 に pcm_stream_status・input_queue.rs が無い事を確かめた) |
| P8 | ★ [GFX_LIB2](../gui/TASK_GFX_LIB2.md) | R1 まで main。ゲスト・実機の受入 (持越し台帳の GFX2-*・HALV2-*) |
| P8 | [CONTROL_PANEL](../gui/TASK_CONTROL_PANEL.md)・[I18N](../gui/TASK_I18N.md) | 段は全部未着手。I18N は設定パネルの後 |
| P8・P9 | [OSRI_VIEWER](../gui/TASK_OSRI_VIEWER.md)・GUI アプリ群 | アプリは未着手 |
| P9 | [VIDEO_HAL](../gui/TASK_VIDEO_HAL.md)・[PORT_CANDIDATES](PORT_CANDIDATES.md) | Video HAL の設計、VESA2 的互換層、SDL 1.2 の受け皿、移植。外部 apps/game は H-7 |
| P10 | ★ [kernel/ime の設計](../../design/kernel/ime/README.md) | F3b (同一 DB の排他 open)、学習 DB の受入 |
| P9 | ★ [T2H_EXTERNAL_GATE](T2H_EXTERNAL_GATE.md) | 外部 apps 10 本・game 16 本 (S1〜S5) の配備と通し受入、8 項目の未確認の分 (台帳 H-7) |
| 横断 | [MACHCFG](TASK_MACHCFG.md) | PowerPC の実機の全条件の受入 (os32powerpc の担当) |
| 宿題 | §6 | D7 の表記の規約、D12 の外出しの横断表 |
