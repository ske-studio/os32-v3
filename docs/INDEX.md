# OS32 ドキュメント索引

PC-9821シリーズ向け 32ビット ベアメタルOS

> **OS32 はシングルタスク (前景 1 本・協調切替)**。設計 (`docs/design/`・`docs/decisions/`)・レビュー・実装・検査のすべてがこの前提に立ち、シングルタスクで要らない仕組みを入れない — [POLICY_DEV](POLICY_DEV.md) §10。
> **他の機種へ移す時も UX/UI を揃える**。利用者から見える物 (シェルのコマンド・表示とエラーの文言・GUI の操作) は全機種で同じにし、設計・実装・検査・レビューのどの段でも機種の間の違いを作らない — [POLICY_DEV](POLICY_DEV.md) §10「機種の間で UX/UI を揃える」。

---

> **アーカイブ (`docs/archive/`) は書き換えない過去の記録で、ユーザーの指示があるときだけ読む** (規則 [D4]、2026-10-22)。
> 現行の文書からはリンクしない。この索引の中のアーカイブのパスは所在を示す文字で、作業の根拠にしない。一覧は `docs/archive/README.md`。

## 情報単位ごとの正典 (更新先は 1 つ)

同じ事実を 2 か所で独立に更新する構造は必ず食い違う (2026-09-05 の診断で 6 件)。
**変わりやすい数値・手順・進捗は下表の正典だけを更新し、他の文書は要約と参照に留める。**

> **文書の正典はここ (このリポジトリ os32-v3、現行の開発 = v3)。** [os32](https://github.com/ske-studio/os32) (v2.x、タグ `v2.1`、`main`) は **v2.1 時点の記録・戻り先で、更新しない** — 新機能は入れず、手を入れるのは戻る必要が生じたときと致命的な不具合のときだけ (ユーザー決定 2026-09-29、正典は [decisions/VERSIONS.md §2](decisions/VERSIONS.md))。
> fork は 2026-09-30 (os32 v2.1 `6ccc4049` + feat/gui `dfa97f57` から、新しい履歴で。段取りと持ってこなかったものは `docs/archive/v3/FORK_PLAN.md` §1・§3)。経緯の要約は [HISTORY.md](HISTORY.md)、普遍的な教訓は [CASE_STUDIES.md](CASE_STUDIES.md)。

| 情報単位 | 正典 (ここだけ更新) | 参照側 (要約 + リンクのみ) |
|---|---|---|
| HAL の分離と残件 | [HAL 作業プラン](tasks/v3/HAL_PLAN.md) | [ROADMAP](ROADMAP.md) |
| 表示・記憶装置 HAL の分離契約 | [表示](decisions/gui/GFX_HAL_SEPARATION_DESIGN.md)、[記憶装置](decisions/fs/BLOCK_HAL_SEPARATION_DESIGN.md) | [HAL 作業プラン](tasks/v3/HAL_PLAN.md) |
| 表示 surface lease の束 | [SURFACE_LEASE_BUNDLE_DESIGN](decisions/display/SURFACE_LEASE_BUNDLE_DESIGN.md) | [KAPI_SPEC.md](KAPI_SPEC.md)、[ARCH_COMPAT_CONTRACT.md](decisions/ARCH_COMPAT_CONTRACT.md) |
| 制約規則 [C/HW/ABI/V/D] | [CONSTRAINTS.md](CONSTRAINTS.md) | CLAUDE.md (規則 ID を参照)。Hermes 用の SOUL.md は 2026-09-29 に `SOUL.md` (非公開・リポジトリ外、`.gitignore`) へ (効力なし) |
| 引き継ぎ (次の PM への申し送り)・現在地と残件 | [tasks/agents/HANDOVER_2026-10-25.md](tasks/agents/HANDOVER_2026-10-25.md) (入口の 1 枚、50 行以内・上書き。進捗の本文は持たない) | 前回は `docs/archive/agents/HANDOVER_2026-10-08.md` |
| 文書の書き方 (置くもの・置かないもの・正典の 1 か所) | [POLICY_DEV.md §9](POLICY_DEV.md) | CLAUDE.md (1 行) |
| エージェント運用体制 (役割・起動・規約・統合の枝と一括の受入) | [tasks/agents/ROLES.md](tasks/agents/ROLES.md) (§0 が現行の 1 表、統合の枝と一括の受入は §4-2。経緯は持たない) | CLAUDE.md (体制 1 段落 + リンク)。経緯は `docs/archive/agents/ROLES_HISTORY_2026-10-06.md`、見直しの根拠は `docs/archive/agents/REVIEW_2026-10-06.md` |
| PM の運用の要点 (圧縮の後と開始時にフックが出す 1 枚) | [tasks/agents/PM_BRIEF.md](tasks/agents/PM_BRIEF.md) (する事と指し先だけ、60 行以内) | `.claude/hooks/after_compact.sh` が出す。本文は ROLES・POLICY_DEV §10・各スキル |
| PM の環境と道具 (返答の言語・置き場・実機の道具・codex と CI の待ちの罠) | [tasks/agents/PM_ENV.md](tasks/agents/PM_ENV.md) | PM の memory から 2026-11-29 に移した |
| 機能ごとのブランチで並列に実装する (触るファイルの一覧・共有の登録ファイルの持ち主・上限の予算・結線は直列) | [tasks/agents/PARALLEL_BRANCHES.md](tasks/agents/PARALLEL_BRANCHES.md) | ROLES §0 (案内のみ) |
| 手本がある移植の進め方 (コンパイルを全部の実装の後に・設計の段の点検・依頼に必ず書くこと・踏んだこと) | [tasks/agents/PORT_FLOW.md](tasks/agents/PORT_FLOW.md) | ROLES §0 (1 行)、スキル `os32-delegate` (案内のみ) |
| 票・設計をアーカイブへ移す時の決まり (何をいつ移すか・移す前に要約する物・要約の書き方・移す順) | [POLICY_ARCHIVE.md](POLICY_ARCHIVE.md) | 規則は [CONSTRAINTS.md](CONSTRAINTS.md) の [D4]、籠の一覧は `docs/archive/README.md`、手順はスキル `.claude/skills/os32-archive` |
| 新しい検査を書く・登録する | [検査の書き方](design/tools/checks/tests_v2.md) | [登録の 13 項と結果](design/tools/checks/registry_v2.md) |
| CI を作る時・改修する時の決まり (関門・全部回す・表とログ・登録から引く・用意は 1 か所・同じ入口・改修の順) | [POLICY_CI.md](POLICY_CI.md) | 新 CI の結果と取り込みの設計は [ci_v2.md](design/tools/ci/ci_v2.md)、欠点の実測と手本の形は [design/tools/ci/gate.md](design/tools/ci/gate.md)、既存の check・build を直す票は [tasks/v3/TASK_CI_REWORK.md](tasks/v3/TASK_CI_REWORK.md)、08_build §8-6 (案内のみ) |
| PCI 装置の扱い (手本・不在・待ち・初期化・番地・PC-98・試験) | [POLICY_PCIDEV.md](POLICY_PCIDEV.md) | PORT_FLOW §4、WORK_GUIDE、POLICY_DEBUG §4、05_drivers (案内のみ) |
| 実行形式 (`os32x_format`) が変わる版の実機への入れ方 | [REALHW_FORMAT_UPDATE.md](REALHW_FORMAT_UPDATE.md) | スキル os32-realhw-update の世代の表 (案内のみ) |
| 延ばした試験・SKIP・ホストだけの合格・未結線 (持越し) | [tasks/DEFERRED_TESTS.md](tasks/DEFERRED_TESTS.md) (未完了だけを持つ。終わった行は消す) | 各票・引き継ぎは参照のみ。同じ延期を票や memory に写さない |
| 番地・帯域 | [sys/include/memmap.h](../sys/include/memmap.h) (定義)、[02_memory.md §2-1](02_memory.md) (説明)、`build/out/MEMMAP.md` (実ビルドの生成地図、`make docs-gen`) | CLAUDE.md は入口のみ |
| KAPI の一覧・オフセット・版 | [sdk/kapi.json](../sdk/kapi.json) → [KAPI_SPEC.md §4](KAPI_SPEC.md#4-kernelapi-構造体レイアウト) | README.md / このファイル / KAPI_SPEC.md の版番号 (CLAUDE.md は版数を持たない) |
| KAPI 追加手順 | [KAPI_SPEC.md §3-1](KAPI_SPEC.md) | スキル `.claude/skills/os32-kapi-add` と CLAUDE.md (どちらもポインタのみ) |
| KAPI 版番号・エラー番号の予約 (未実装の先取り調停) | [KAPI_SPEC.md §3-2](KAPI_SPEC.md) | 各計画 (GUI TASK_K1、network LINK_PLAN) は参照 |
| エラーコード | `os32_kapi_shared.h` の `OS32_ERR_*` | 各 FS は境界で翻訳 |
| GUI 共有プロトコル (op / イベント / 構造体 / SHM 配置) | `sdk/include/os32/os32_gui_shared.h` (C が正典) → [os32_gui_shared.md](design/sdk/include/os32/os32_gui_shared.md) (契約) | `sdk/rust/os32api/src/gui/proto.rs` は写し、[tasks/gui/PROTO_LAYOUT.md](tasks/gui/PROTO_LAYOUT.md) |
| ビルドターゲット・ツール・コンパイラフラグ | [08_build.md](08_build.md) (フラグの実体は `build/config.mk`) | CLAUDE.md「Build Commands」(日常分のみ) |
| 配備 3 経路の使い分け | [08_build.md §8-4](08_build.md#配備3経路) | [POLICY_DEV.md §4](POLICY_DEV.md)、CLAUDE.md、スキル `run-os32` |
| ディレクトリ木 | [08_build.md §8-3](08_build.md) | CLAUDE.md / INDEX は参照のみ |
| ソースの付け替え手順 (置き場だけを変える: 対応表・道具・バイト比較・踏んだこと) | [SRC_MOVE.md](SRC_MOVE.md) | TASK_SRC_LAYOUT (アーカイブ: `docs/archive/v3/TASK_SRC_LAYOUT.md`) §9、[POLICY_DEV](POLICY_DEV.md) §2 |
| CI の本体ビルド (GitHub Actions の成果物・キャッシュ・取り方) | [08_build.md §8-6](08_build.md) (`.github/workflows/restructure-build.yml`、`tools/ci/build_cross.sh`、`tools/ci_fetch.sh`) | [CI 設計 §10](design/tools/ci/ci_v2.md) |
| ファイル → 役割 → 仕様の対応 | [DEVELOPMENT.md §2](DEVELOPMENT.md) | — |
| 設計書 (1 機能 1 ファイル、ソースと同じディレクトリ構造) | `docs/design/<ソースと同じパス>.md` (決まりは [POLICY_DEV.md §9](POLICY_DEV.md) の 2a) | 現行決定は下の「決定」。[設計書の入口](design/README.md) |
| 第三者の部品とライセンス (版・改変の有無・原文の所在) | [../THIRD_PARTY.md](../THIRD_PARTY.md) (原文は各 vendor ディレクトリと `assets/*/README.OS32`) | README.md「ライセンス」(リンクのみ)、[../requirements.txt](../requirements.txt) (ホストの Python 依存) |
| 作業別の参照先 | [WORK_GUIDE.md](WORK_GUIDE.md) (2026-10-23 に DEVELOPMENT §1 から切り出した) | — |
| 実行モデル (ローダ、ネスト、リング3、資源回収、exec_run の分割壁) | [09_exec.md](09_exec.md) | [10 §10-9](10_notes.md)、`archive/kernel_v2/` (設計経緯) |
| 描画方式 (ページフリップ、200 ライン) | [05_drivers.md §5-5](05_drivers.md) | CLAUDE.md は参照のみ |
| 落とし穴 | 技術詳細は [各機能の設計書](design/README.md) の「落とし穴」、検証の制限は [POLICY_DEBUG.md §4](POLICY_DEBUG.md#4-よくある落とし穴と教訓集) | 領域別の早見は POLICY_DEBUG §4 冒頭。CLAUDE.md は入口の 1 行だけ |
| コーディング規約 (C11 (gnu11)、kstring、三層定数、asm、整数演算が第一選択) | [POLICY_DEV.md §2](POLICY_DEV.md) | CONSTRAINTS [C1]〜[C4] (規則行) |
| 進捗 | 各票の冒頭の状態行 (語彙は [POLICY_DEV.md §8](POLICY_DEV.md)、`python3 -B -m tests.infra.ci run --check docs_status`) と、最新の引き継ぎの残件表 (上の「引き継ぎ」の行)。領域の中の進捗は領域別索引 ([tasks/fep/00_INDEX.md](tasks/fep/00_INDEX.md)、archive/v21/v86v2/04 (アーカイブ: `docs/archive/v21/v86v2/04_implementation_status.md`)) | [ROADMAP.md](ROADMAP.md) (計画)、[CHANGELOG.md](../CHANGELOG.md) (履歴)。[tasks/gui/TASKS.md](tasks/gui/TASKS.md) のゲートは v1.1 の記録 |
| プログラムの一覧 | 各層の `deploy.yaml` (機械可読の正典)、コマンドは [07_shell.md §7-1](07_shell.md) | 09_exec / INDEX に表を持たない |
| LAN の設計・進捗 | ドライバ = [tasks/network/PLAN.md](tasks/network/PLAN.md)、リンク層と Host Services = [tasks/network/LINK_PLAN.md](tasks/network/LINK_PLAN.md) | 05_drivers / DEVELOPMENT は要約 + リンク |
| 設定の置き場 (system.cfg の残すキー、settings.db のスキーマ / API / リカバリ) | [tasks/settings/DESIGN.md](tasks/settings/DESIGN.md) (受入完了 2026-09-14、v1.3) | ROADMAP は 1 行 |
| アプリ帯の広さ・私有量 (v3) | [現行目標](decisions/MEMMAP_V3.md) D9 と [配置・容量の契約](design/include/memmap.md)・[池の運用](design/kernel/module/module_runtime.md)、実装の契約は [09_exec](09_exec.md)・[02_memory §2-1](02_memory.md)・[KAPI_SPEC](KAPI_SPEC.md) (T2 の票 TASK_T2_APPBAND と T2d〜h は受入完了でアーカイブ: `docs/archive/v3/TASK_T2_APPBAND.md`、`docs/archive/v3/TASK_T2D_T2H.md`) | 02_memory.md は地図の説明。旧 v2.1 の帯と未記録ゲスト受入は APP_BAND_PDE (アーカイブ: `docs/archive/v3/APP_BAND_PDE.md`) の履歴として区別 |
| 登録検査の一覧と実行方法 | [TESTS.md](TESTS.md)、[検査の登録](../tests/registry.toml) | [08_build.md](08_build.md) はビルド手順 |
| 移植性 (CPU / 機種の 2 軸、ARM 計測、順序 1〜4 の経過) | [tasks/portability/ARM_GAUGE.md](tasks/portability/ARM_GAUGE.md) (計測と経過)、[../arch/README.md](../arch/README.md) (足し方) | `docs/archive/portability/SURVEY_N1.md` (調査)、`archive/arch_port/` は**別リポジトリ `pw-sh4-research` の調査の快照** (正典はそちら。本リポジトリでは更新しない)、`docs/archive/portability/TASK_KSTRING_BENCH.md` (kstring の速度実測 **完了 2026-09-17** — x86 は asm 維持、C 版は他 32 ビットアーキ向け。数字は ARM_GAUGE §9、語長の前提は §10) |
| ext2 formatter の媒体解決と二入口の互換性 | [媒体解決の設計](decisions/fs/EXT2_MEDIUM_RESOLVE_DESIGN.md) |
| hdprep の対象ドライブの指定 (両機種で `hdprep [DRIVE] [MB]`、拡張 HDD の口) | [HDPREP-DRIVE の設計](decisions/fs/HDPREP_DRIVE_DESIGN.md) |
| PowerMac の root と部品の検証 | [root_pair.md](design/platform/powermac/root_pair.md) | CRC と rd0 の公開条件 |
| PowerPC と PowerMac のハードウェア・規約の事実 | [ppc/README.md](ppc/README.md) | 設計の採用判断は decisions/ppc/、作業の状態は tasks/ppc/ |
| PowerPC 移植の計画 (案 D、アーキテクチャ分離の 33 件の順と受入) | [tasks/ppc/TASK_PPC_SEP.md](tasks/ppc/TASK_PPC_SEP.md) | 足し方の正典は [../arch/README.md](../arch/README.md) |
| PowerPC 移植 (PowerMac G4 QuickSilver、先に QEMU mac99) の段の状態 | [tasks/ppc/TASK_PPC_ALIGN_X86.md](tasks/ppc/TASK_PPC_ALIGN_X86.md) (x86 に寄せる、空いた時に軽い順)、[tasks/ppc/TASK_PPC_BOOT.md](tasks/ppc/TASK_PPC_BOOT.md) (受入完了・実機確認待ち — 最初の段 ppc-boot)、[tasks/ppc/TASK_PPC_MMU.md](tasks/ppc/TASK_PPC_MMU.md) (受入完了・実機確認待ち)、[tasks/ppc/TASK_PPC_KBOOT.md](tasks/ppc/TASK_PPC_KBOOT.md) (受入完了・実機確認待ち — 本体を QEMU で初期化まで)、[tasks/ppc/TASK_PPC_LAN.md](tasks/ppc/TASK_PPC_LAN.md) (受入完了・実機確認待ち — 内蔵 Ethernet で起動ログをホストへ)、[tasks/ppc/TASK_PPC_SHELL.md](tasks/ppc/TASK_PPC_SHELL.md) (設計中 — シェルが動くまで、設計は確定)、[tasks/ppc/TASK_PPC_SPLASH.md](tasks/ppc/TASK_PPC_SPLASH.md) (計画 — ブートスプラッシュの題目)、[tasks/ppc/TASK_PPC_KAPI_FILL.md](tasks/ppc/TASK_PPC_KAPI_FILL.md) (実装中 — KAPI の提供者無しを埋める、段 6a は main、1d・4a・3a は取り込み待ち)、[tasks/ppc/TASK_PPC_FP_NEWLIB.md](tasks/ppc/TASK_PPC_FP_NEWLIB.md) (実装中 — ハードウェアの FPU とユーザーランドの newlib)、[tasks/ppc/TASK_PPC_REALHW.md](tasks/ppc/TASK_PPC_REALHW.md) (実装中 — G4 実機の初回起動と受入、設計は確定) | 足し方の正典は [../arch/README.md](../arch/README.md) |
| 版数 (カーネル 2.1 / GUI 1.4 で閉じた / 現行の開発 v3 / v4 草案) と v3 の fork の段取り | [decisions/VERSIONS.md](decisions/VERSIONS.md) §1・§2 (2026-10-22 に ROADMAP §0 から移した) | 各版の要約は [CHANGELOG.md](../CHANGELOG.md) (3〜5 行 + リリースノートへのリンク)、詳細は `RELEASE_vX.md` ([RELEASE_v2.1.md](RELEASE_v2.1.md))。`ver` の文字列、タグ |
| v3 の目的・範囲・目標の 2 段 | [decisions/V3_GOALS.md](decisions/V3_GOALS.md) (ユーザー決定、2026-10-22 に V3_PLAN §1・§2 から移した) | ROADMAP.md の v3 の行、README.md (目的の一文) |
| v3 の柱 (P0〜P10) と順序・v3 後半の票 | [tasks/v3/V3_PLAN.md](tasks/v3/V3_PLAN.md) (本案、2026-09-30 昇格) | メモリマップの決定の本文は MEMMAP_V3 (D 番号) |
| v3 T2d〜T2h の詳細な実装契約・分割・受入 | T2d〜T2h詳細 (アーカイブ: `docs/archive/v3/TASK_T2D_T2H.md`) (契約・分割・受入条件・未実施の手順だけ。実行記録は `docs/archive/v3/TASK_T2D_T2H_RECORDS.md`、変異対応・分類別集計は T2E_MUTANTS (アーカイブ: `docs/archive/v3/T2E_MUTANTS.md`)、延期は [DEFERRED_TESTS](tasks/DEFERRED_TESTS.md)。決定はMEMMAP_V3とTASK_T2_APPBAND、a〜cの実績は後者§5-1) | TASK_T2_APPBAND §5-1は段の要約とリンク |
| T2g の変異対応・分類別集計 | T2G_MUTANTS (アーカイブ: `docs/archive/v3/T2G_MUTANTS.md`) | T2d〜h詳細 §4-3、実行証拠は g5 の報告 |
| T2h の外部再開ゲート・配備期待集合の扱い | [T2H_EXTERNAL_GATE](tasks/v3/T2H_EXTERNAL_GATE.md) (H-7 の追随 8 項目、再開時の SDK に合わせた再構築、deploy-set と配備元照合) | 持越しは DEFERRED_TESTS H-7、契約は T2d〜h詳細 §5 |
| NHD ext2のerrors印の原因調査 | ext2調査票 (アーカイブ: `docs/archive/v3/TASK_EXT2_ERRORS_INVESTIGATION.md`) (受入完了 2026-10-01、再インストールで印を解消・原因の発生時点は未確定。T2h受入前ゲートの照合先) | T2d〜h詳細 §0・§5・§8は順序とリンク |
| v3 T3以降の実装契約・分割・受入と後半接続 | T3 配置の契約は [02_memory §2-1](02_memory.md) (Unicode の組表ファイルは [KAPI_SPEC §4-13](KAPI_SPEC.md)、T3 の票は受入完了でアーカイブ `docs/archive/v3/TASK_T3_LAYOUT.md`)、[T4〜T6bモジュール/起動](tasks/v3/TASK_T4_T6_MODULES.md)、[T7/後半接続](tasks/v3/TASK_T7_AND_FOLLOWUPS.md) (T3 は受入完了、T4〜T6b・T7 は受入完了・実機確認待ち。D決定の本文はMEMMAP_V3) | V3_PLAN / MEMMAP_V3 はリンクのみ |
| 実機 Ra266 の機体構成・基準構成 (2026-10-15 のスナップショット) と実機の方針 (82557・PCI・Trident・1.44MB・しないこと) | [decisions/realhw/RA266.md](decisions/realhw/RA266.md) (2026-10-22 に realhw/PLAN の本文を節の番号のまま移した) | 実機の票の一覧は [tasks/realhw/PLAN.md](tasks/realhw/PLAN.md) (索引) |
| 実機 Ra266 の画面ドライバ (内蔵 Trident 1023:9660) の設計・資料・段取り | [tasks/realhw/TASK_TRIDENT_DRIVER.md](tasks/realhw/TASK_TRIDENT_DRIVER.md) (設計中 — 設計票 v5 が Codex 5 回目で Approve、実装は未着手) | [decisions/realhw/RA266.md](decisions/realhw/RA266.md) §7、[ROADMAP.md](ROADMAP.md) (1 行) |
| PCI の IRQ を機器の種類で振り直す (共通の層と PC-98・PowerMac G4 の backend) | [tasks/realhw/TASK_PCI_IRQ_ROUTE.md](tasks/realhw/TASK_PCI_IRQ_ROUTE.md) (設計中 — 設計は確定、実装を待つ) | [decisions/realhw/RA266.md](decisions/realhw/RA266.md) §1-1 |
| アプリの終わりの約束 (main から戻った時・--help の早期終了で newlib の後始末をしてから終わる、x86 と PowerPC で同じ) | [decisions/sdk/CRT_EXIT_DESIGN.md](decisions/sdk/CRT_EXIT_DESIGN.md) (2026-11-19 確定・実装) | `sdk/README.md` のアプリの約束 |
| GeForce の PCI の位置を起動時の列挙で見つける (決め打ち 0:13.0 の撤去) | [design/kdebug/recover_gf_locate.md](design/kdebug/recover_gf_locate.md)・[design/drivers/pci/pci_locate.md](design/drivers/pci/pci_locate.md) (受入完了 2026-11-10) | |
| 実機 Ra266 の PCI の IDE カード HighPoint HPT370 (大きな HDD・UDMA・DVD マルチドライブ) | [tasks/realhw/TASK_HPT370.md](tasks/realhw/TASK_HPT370.md) (計画 — 調べの台本の段階) | [decisions/realhw/RA266.md](decisions/realhw/RA266.md) §1-1 |
| ハードウェア調査の道具 HW-BASIC (PCI・I/O・MMIO の読み書きとスクリプト、許可リストなし) | [tasks/realhw/TASK_HW_BASIC.md](tasks/realhw/TASK_HW_BASIC.md) (実装は main。PCI 装置の開発でまず使う決まりは [POLICY_PCIDEV](POLICY_PCIDEV.md) §1) |
| 実機 Ra266 の GeForce 6200 (PCI 0:13.0) の観測方針と手順の計画 | [tasks/realhw/TASK_GEFORCE6200.md](tasks/realhw/TASK_GEFORCE6200.md) (実装中 — 4a の S1〜S7 は main、次は S8 (実機の立会い)) | [tasks/realhw/GEFORCE6200_VBIOS.md](tasks/realhw/GEFORCE6200_VBIOS.md) (VBIOS について分かっていることのまとめ) |
| 実機試験を決まった状態 (安全な 98 の CUI) へ戻す処理 (realhw_recover: 状態機械・期限・98 画面復帰・`recover now`) | [tasks/realhw/TASK_REALHW_RECOVER.md](tasks/realhw/TASK_REALHW_RECOVER.md) (実装中 — T1〜T3 着地、T4a・T4b 合格、T5 の書込みなしは合格、残りは S8 と同じ立会いの回) | 確定設計は [recover.md](design/kdebug/recover.md) (段 4a の設計も同じ所)、[TASK_GEFORCE6200.md](tasks/realhw/TASK_GEFORCE6200.md) §5 |
| 実機の調査・試行・復帰の核と装置ごとの部品 (HWDEV、kdebug.bin の上限 92% への対処、IDE・USB・SATA など将来の装置の要件) | [tasks/realhw/TASK_HWDEV.md](tasks/realhw/TASK_HWDEV.md) (実装中 — M1〜M5・BARLEN・route-test は main、次は S8) | 構造・API・装置の要件は [hwdev_private.md](design/hwdev/hwdev_private.md)・[hwdev_imports.md](design/hwdev/hwdev_imports.md)・[DEVICE_STATES.md](decisions/realhw/DEVICE_STATES.md) (票の §5 から辿る)、[TASK_REALHW_RECOVER.md](tasks/realhw/TASK_REALHW_RECOVER.md)・[TASK_GEFORCE6200.md](tasks/realhw/TASK_GEFORCE6200.md) |
| 実機 Ra266 の PEGC 640x480 (実機 ROM の OUT 列に合わせたモード設定と受け入れ) | [05_drivers.md §5-5](05_drivers.md) (出入りの順序・ROM の記録との照合・`pegcchk`。票 TASK_PEGC480_REALHW は受入完了でアーカイブ: `docs/archive/realhw/TASK_PEGC480_REALHW.md`) | [RELEASE_v2.1.md](RELEASE_v2.1.md) §2-1、[POLICY_DEBUG §4-62](POLICY_DEBUG.md#4-62-pegc-の実機モード)、`archive/realhw_v21/TASK_PEGC_RA266_TIMING.md` (起票の完了記録) |
| 現行 / 未実装 / 過去 の区別 | 各文書の冒頭に「現行仕様」「計画」「YYYY-MM-DD 時点のスナップショット」を明記 | — |
| 票の状態行の語彙 | [POLICY_DEV.md §8](POLICY_DEV.md) の表 (登録検査 `docs_status` がそこから読む) | 下の「タスク」節の冒頭 (語の列挙のみ) |

起動自己試験の仕分けは [KSELFTEST_SPLIT_DESIGN](decisions/kdebug/KSELFTEST_SPLIT_DESIGN.md) (第 1 段 main、第 2〜5 段未着手)。

起動時に読むデバッグ部品 `/boot/kdebug.bin` (`KDEBUG=1`) の形式と口は [08_build §8-2](08_build.md#起動時に読む部品の形式-kmod-v1)、到達確認と対の配備は [POLICY_DEBUG §2](POLICY_DEBUG.md) (票 TASK_DBGREF は受入完了でアーカイブ: `docs/archive/v3/TASK_DBGREF.md`)。
標準フォントの描画を D15 に届かせる改善 (描き済みの字形の束・枠の詰め直し・先読み・領域の拡大・ラスタの整数化、KPEEK より先) は [TASK_FONTPERF](tasks/v3/TASK_FONTPERF.md)。
実機でシリアル経由にメモリを読む道具 (kdebug の peek) の使い方は [rshell_peek.py](../tools/rshell_peek.py) 冒頭(票 TASK_KPEEK は受入完了でアーカイブ: `docs/archive/v3/TASK_KPEEK.md`)。
検査の整理 (重い検査を軽く・重複を束ねる・古い試験を削る、2026-10-24 ユーザー決定) は TASK_TEST_TIDY (アーカイブ: `docs/archive/v3/TASK_TEST_TIDY.md`)。
低レベルのマジックナンバーに名前を付ける段 ([C4]、v3 で足された行が中心、2026-10-25 ユーザー指示) は TASK_MAGIC_NUM (アーカイブ: `docs/archive/v3/TASK_MAGIC_NUM.md`)。
fork 前からある行のマジックナンバー (OS 側、2026-10-25 ユーザー指示) は TASK_MAGIC_NUM2 (アーカイブ: `docs/archive/v3/TASK_MAGIC_NUM2.md`)。
ver と About の表示を実際の版と装置の状態から出す見直し (CUI・GUI、2026-10-26 ユーザー指示) は TASK_VER_INFO (アーカイブ: `docs/archive/v3/TASK_VER_INFO.md`)。
OS の肥大化したコードを削る段 (表を詰める・カーネル常駐の自己試験を外へ・死んだローダ・長い関数、2026-10-25 ユーザー指示、実装は astra) は TASK_SLIM (アーカイブ: `docs/archive/v3/TASK_SLIM.md`)。
ユーザーランドを除く冗長なコードの整理 (未使用の除去・kstring への統一・重複の抽出・大きいソースの分割、2026-10-29 ユーザー指示、GeForce の後) は TASK_REDUNDANCY (アーカイブ: `docs/archive/v3/TASK_REDUNDANCY.md`)。
開発方針を軽くする段 (決まりの棚卸し・試験の 4 段・1 検査 1 ファイルのランナー、2026-10-30 ユーザー指示) は [TASK_POLICY_LIGHT](tasks/v3/TASK_POLICY_LIGHT.md)。
設計書を 1 機能 1 ファイル・ソースと同じディレクトリ構造 (`docs/design/`) へ移す段 (2026-10-30 ユーザー指示「まとめて」) は TASK_DESIGN_LAYOUT (アーカイブ: `docs/archive/v3/TASK_DESIGN_LAYOUT.md`)。
ブロックデバイス (IDE・FD・CD・ext2/FAT) の遅い所を資料と突き合わせて直した記録 (受入完了 2026-11-04) は TASK_BLOCKDEV_PERF (アーカイブ: `docs/archive/v3/TASK_BLOCKDEV_PERF.md`)。
カーネルのソース配置の整理 (Linux を手本に、init/・mm/・drivers/<種類>/・fs/<各FS>/、2026-10-30 ユーザー指示、L0〜L4 実施済み。現行の木は [08_build §8-3](08_build.md#8-3-ディレクトリ構造)、仮の境界と include の方針は別の分離計画で扱う) の票は TASK_SRC_LAYOUT (アーカイブ: `docs/archive/v3/TASK_SRC_LAYOUT.md`)。
カーネルから具体ドライバへの依存を登録の口に寄せて外す段 (移植性、2026-10-26 ユーザー指示) は TASK_DEP_DIR (アーカイブ: `docs/archive/v3/TASK_DEP_DIR.md`)。

## 生成文書の見方

リポジトリのルートで `make all` → `make docs-gen` を実行する。
現在のビルド成果物を読み、MEMMAP.md を `build/out/` に書き出す。
`docs-gen` 自体はビルドしない。地図の入力が無い・古い場合は再ビルドを求めて停止する。
ツールチェーンの準備は [INSTALL.md](../INSTALL.md)。

| 出力 | 内容・説明の正典 |
|---|---|
| `build/out/MEMMAP.md` | 現在の `kernel.map` と `memmap.h` から求めた絶対番地・予算・余裕。説明は [02_memory.md §2-1](02_memory.md) |

生成物は既存の gitignore 対象ディレクトリに置き、コミットしない。
ブランチ間の競合と生成本文の鮮度による取り込み失敗を避け、必要な時点で再生成して読む。
生成前にも索引を読めるよう、出力パスはコード表記とする。
生成文書との一致はゲートに含めない。`kernel.map` 自体のビルド鮮度の確認は残す。
`make docs-win` は生成後、文書と生成物を同じ相対配置で Windows 側へ写す。

## カーネル技術仕様書 (§1-§10)

| ファイル | 内容 |
|---------|------|
| [01_system.md](01_system.md) | **§1** システム概要 — アーキテクチャ、ブートシーケンス、レイヤー構造 |
| [02_memory.md](02_memory.md) | **§2** メモリマップ — 物理メモリ配置、DMA制約、ガードページ |
| [03_disk.md](03_disk.md) | **§3** ディスクレイアウト — FDD/HDD仕様、セクタ配置、INT 1Bh |
| [04_interrupts.md](04_interrupts.md) | **§4** 割り込みシステム — IDT/PIC/PIT |
| [05_drivers.md](05_drivers.md) | **§5** デバイスドライバ — KBD/Serial/FM/FDD/GFX/RTC/KCG/NP2SysP/libos32gfx |
| [06_filesystem.md](06_filesystem.md) | **§6** ファイルシステム — VFS/ext2/IDE/FDリダイレクト/パイプ |
| [07_shell.md](07_shell.md) | **§7** シェル — コマンド一覧、入力機能、スクリプトエンジン |
| [08_build.md](08_build.md) | **§8** ビルドシステム — パイプライン、ディレクトリ構造、デプロイツール、GitHub Actions |
| [09_exec.md](09_exec.md) | **§9** 外部プログラム実行 — OS32X/exec、ネスト実行、ステータスコード |
| [10_notes.md](10_notes.md) | **§10** 既知の制約と注意事項 |

## API・ガイド・ポリシー

| ファイル | 内容 |
|---------|------|
| [CONSTRAINTS.md](CONSTRAINTS.md) | **プロジェクト制約の正典** — C/ABI・ハードウェア・KernelAPI・検証・破壊的操作。CLAUDE.md は ここの規則行を ID で参照する。登録検査の入口は [TESTS.md](TESTS.md) |
| [POLICY_DEV.md](POLICY_DEV.md) | **開発ポリシー** — コーディング規約、ビルド/デプロイ、Gitコミット、テスト、リリース |
| [POLICY_DEBUG.md](POLICY_DEBUG.md) | **デバッグポリシー** — バイナリ反映確認、検証の制限、領域別の早見、道具箱 |
| [POLICY_ARCHIVE.md](POLICY_ARCHIVE.md) | **アーカイブのポリシー** — 要約してから移す (移す物と時、要約する物、要約の書き方、移す順、検査) |
| [POLICY_CI.md](POLICY_CI.md) | **CI ポリシー** — CI を作る時の決まり (G1〜G13)、既存の CI を改修する時の決まり (R1〜R8)、入れる前の確かめ |
| [POLICY_PCIDEV.md](POLICY_PCIDEV.md) | **PCI デバイス開発の注意点** — 手本のある移植で守る装置の扱い |
| [REALHW_FORMAT_UPDATE.md](REALHW_FORMAT_UPDATE.md) | **実行形式が変わる版を実機に入れる** — 古い cp で /boot と /sys を写して再起動、新しい hsync を配備元から動かす |
| [KAPI_SPEC.md](KAPI_SPEC.md) | KernelAPI v101 仕様書 — 388 エントリの表 (ヘッダ 2 + 関数表の容量 384 (使用 366、うち予約 1) + データフィールド 2、データ欄は 0x608 に固定) + API追加手順 |
| [WORK_GUIDE.md](WORK_GUIDE.md) | **作業別の入口** (索引) — やりたいことから読む所 / 触る所 / 検証へ。2026-10-23 に DEVELOPMENT §1 から切り出した |
| [DEVELOPMENT.md](DEVELOPMENT.md) | **開発案内** — ファイル → 役割 → 仕様のファイル地図 (§2)。仕様本文は持たない |
| [ROADMAP.md](ROADMAP.md) | リリースロードマップ — §0 は版数の対応表と fork の決定 ([decisions/VERSIONS.md](decisions/VERSIONS.md) §1・§2) への案内、v1.x GUI の記録、v3 以降の長期項目 |
| [RELEASE_v2.1.md](RELEASE_v2.1.md) | **v2.1 のリリースノート** (2026-09-29、タグ `v2.1`、KAPI v68) — 実機 Ra266 で動くようになったもの、PEGC 640x480 の受け入れ条件、分かっている制限。版の対応は [decisions/VERSIONS.md §1](decisions/VERSIONS.md)、各版の要約は [CHANGELOG.md](../CHANGELOG.md) |
| [HISTORY.md](HISTORY.md) | **開発の経緯と推移 (完了記録、2026-09-30)** — 初期コミット (2026-04-07) から v1.0 / v1.1 / v2.0 / GUI 1.1〜1.4 / v2.1 / v3 の fork までの年表、版ごとの要約、体制の推移、主要なユーザー決定の年表、数字。os32-v3 へ持っていく写しの原本 |
| [CASE_STUDIES.md](CASE_STUDIES.md) | **ケーススタディ (現行、2026-09-30 の快照)** — 普遍的な教訓 10 件 (資料の食い違い、エミュレータと実機の差、PEGC 480、3 者討論、設計レビューの型、文書運用、変異試験、所有者タグ、配備の反映確認、ドラッグ枠の残像)。os32-v3 側で足していく |
| `docs/archive/README.md` | **アーカイブの運用** — 受入完了した票をどこへどう移すか (`tools/move_docs.py`)、移したあとも守ること。籠の一覧は「ログ」節 |
| [NHD_FORMAT.md](NHD_FORMAT.md) | NHD r0形式ファイル構造仕様 |
| [MGX_FORMAT.md](MGX_FORMAT.md) | MGX 漫画専用グレースケール画像形式 仕様 (48Bヘッダ + パレット表 + deflate、4bpp 16階調、ホスト側エンコード専用) |
| [BENCHMARK.md](BENCHMARK.md) | ベンチマークプログラム(bench.bin) の仕様とテスト内容 |

## プロジェクトルート

| ファイル | 内容 |
|---------|------|
| [LICENSE](../LICENSE) | MIT License (著作者: すけさん) |
| [README.md](../README.md) | プロジェクト概要・機能一覧・クイックスタート |
| [INSTALL.md](../INSTALL.md) | インストール・ビルド手順 |
| [CHANGELOG.md](../CHANGELOG.md) | リリース変更履歴 |

## ハードウェア技術資料 (外部リファレンス)

ハードウェアリファレンスはリポジトリ外の `C:\WATCOM\docs` (WSL: `/mnt/c/WATCOM/docs`) に配置されている:

| ドキュメント | 内容 |
|-------------|------|
| `C:\WATCOM\docs\undocumented\` | **非公開メモリ・I/Oポート資料集 (独自調査基盤、より正確)** |
| `C:\WATCOM\docs\PC9800Bible\` | PC-9800シリーズ テクニカルデータブック (公式資料ベース) |
| `docs/hw/` (git 管理外) | 上記と UNDOCUMENTED の Markdown をローカルにミラーしたもの。`tools/sync_hwdocs.sh` で更新。著作権物なので git に入れない |
| `C:\WATCOM\docs\D88_FORMAT_SPEC.md` | D88 フロッピーイメージ形式仕様 |
| `C:\WATCOM\docs\NP21W_DEBUG_PORT.md` | NP21/W デバッグポート資料 |

> **注意:** PC9800Bible と UNDOCUMENTED の記述が矛盾する場合は、UNDOCUMENTED の方を優先してください。

## ログ (歴史的記録)

| ドキュメント | 内容 |
|-------------|------|
| `docs/logs/PM_PIO_TEST.md` / `docs/logs/HDD_BIOS_DEBUG.md` (os32 リポジトリのみ) | 2026-04 の実証実験・デバッグ記録 (プロテクトモード IDE PIO、HDD ブートの INT 1Bh)。os32-v3 には持ってこなかった ([HISTORY.md](HISTORY.md) §1) |
| `docs/archive/REFACTORING_PLAN.md` / `docs/archive/ROADMAP_v1.0.md` | 初期のリファクタ計画 / v1.0 到達までのロードマップ |

### archive/ — 受入完了した票 (運用は `docs/archive/README.md`)

領域ごとの籠。中身は下の「タスク」の各小節からも同じ票を指している (**索引からは消さない**)。

| 籠 | 何の票か | 完了 |
|---|---|---|
| archive/gui_v11/ (アーカイブ: `docs/archive/gui_v11/TASK_H1_hal_backend.md`) | GUI シェル v1.1 の票 12 本 (H1〜H3 / K1〜K4 / W1 W2 / C1〜C3)。索引は [tasks/gui/TASKS.md](tasks/gui/TASKS.md) | 2026-09-06 |
| archive/gui_v12/ (アーカイブ: `docs/archive/gui_v12/TASK_K5_v12_proto.md`) | GUI シェル v1.2 の票 5 本 (K5 / W3 W4 / C4 C5)。索引は `docs/archive/gui_v12/TASKS.md` | 2026-09-07 (`d739494`) |
| archive/gui_v13_reviews/ (アーカイブ: `docs/archive/gui_v13_reviews/REVIEW_T0_T1.md`) | GUI シェル v1.3 のレビュー記録 5 本 + 限定クロスリンク (アーカイブ: `docs/archive/gui_v13_reviews/CROSS_LINK_T4.md`) + 途中保存 (アーカイブ: `docs/archive/gui_v13_reviews/VERIFICATION_PROGRESS.md`)。票そのものは `tasks/gui/v13/` に残る | 2026-09-14 |
| archive/settings/ (アーカイブ: `docs/archive/settings/TASK_S2.md`) | 設定レジストリの票 5 本 (S2 / S3 / S3I2 / S4 / S5)。S0 / S6 / S6P と設計文書は `tasks/settings/` に残る。撤回した MEMORY_RAM_INTEGRATION (2026-09-30) もここ | 2026-09-13〜14 |
| archive/network/ (アーカイブ: `docs/archive/network/TASK_N0.md`) | Host Services の票 5 本 (N0〜N4)。計画 3 本は `tasks/network/` に残る | 2026-09-14〜15 |
| archive/kernel_v2/ (アーカイブ: `docs/archive/kernel_v2/PLAN.md`) | カーネル 2.0 の完了記録 8 本 (計画・M1〜M3・凍結契約・コーダー票 3 本)。タグ `v2.0` | 2026-09-03 |
| `docs/archive/TEST_INVENTORY_2026-09-14.md` | 試験の棚卸しの快照。正典は [TESTS.md](TESTS.md) へ移行 | 2026-09-14 |
| archive/shell/ (アーカイブ: `docs/archive/shell/TASK_H1.md`) | hsync H1〜H4・B8 (FS_TYPE)・シェルの切り詰め・終了コードの票 7 本 | 2026-09-15〜16 |
| archive/test/ (アーカイブ: `docs/archive/test/TASK_TEST_RUNNER.md`) | ゲスト試験ランナー 3 段の票 (FSTAT_REDIR / TEST_RESULT / TEST_RUNNER) | 2026-09-17 |
| archive/tools/ (アーカイブ: `docs/archive/tools/TASK_KEY_INJECT.md`) | キー注入・変異試験の並列化の票 | 2026-09-18〜26 |
| archive/kernel_v21/ (アーカイブ: `docs/archive/kernel_v21/TASK_VFS_FD_PATH.md`) | v2.1 までに直したカーネル層の不具合の票 6 本 | 2026-09-17〜24 |
| archive/gui_v13/ (アーカイブ: `docs/archive/gui_v13/TASK_K5_multiapp.md`) | GUI シェル v1.3 の票 15 本 + 監査。計画は [tasks/gui/v13/PLAN.md](tasks/gui/v13/PLAN.md) に残る | 2026-09-09〜14 |
| archive/gui_v14/ (アーカイブ: `docs/archive/gui_v14/TASK_EDIT_GUI.md`) | GUI 1.4 のエディタ GUI 版 | 2026-09-18 |
| archive/realhw_v21/ (アーカイブ: `docs/archive/realhw_v21/TASK_FDC_REALHW.md`) | v2.1 で実機 Ra266 に届いた票 5 本、PEGC_RA266_TIMING (完了記録)。実機の回の手順 3 本 (CHECKLIST_2026-09-24〜26、09-26 が v2.1 の判定) は os32 リポジトリの `docs/archive/realhw_v21/` のみ | 2026-09-22〜29 |
| archive/portability/ (アーカイブ: `docs/archive/portability/TASK_KSTRING_BENCH.md`) | kstring の速度実測 | 2026-09-17 |
| archive/agents/ (アーカイブ: `docs/archive/agents/RETROSPECTIVE_2026-09-09.md`) | 過去の引き継ぎ・体制の快照・`SOUL.md` (非公開・リポジトリ外) (Hermes の最上位プロンプト、撤収済み・効力なし) | 〜2026-09-29 |
| `docs/archive/debug_kcg_load_font.md` | `kcg_load_font` クラッシュの仮説計画 (単発の障害記録) | — |

## 決定 (L3 — docs/decisions/)

現行の決定・方針・機体構成を置く。4 本はそのまま残し、10 本は現行決定だけを切り出した (2026-10-31)。機能別の設計は [docs/design/](design/README.md)、経緯・計画・受入の元文書はアーカイブの記録。段の状態・受入は各票が持つ。

| 文書 | 内容 |
|---|---|
| [decisions/MEMMAP_V3.md](decisions/MEMMAP_V3.md) | v3 の互換・構成・容量目標と運用方針、T4〜T6b の現行決定。実装の地図は [memmap](design/include/memmap.md)。 |
| [decisions/V3_GOALS.md](decisions/V3_GOALS.md) | v3 の目的・範囲・目標の 2 段。 |
| [decisions/VERSIONS.md](decisions/VERSIONS.md) | 版数、現行開発と旧版の扱い、fork と KAPI の容量の規則。 |
| [decisions/gui/API_CONTRACTS.md](decisions/gui/API_CONTRACTS.md) | GUI 契約の変更方針、色崩れの許容範囲、性能目標と測定方針。 |
| [decisions/gui/DESIGN.md](decisions/gui/DESIGN.md) | GUI の採用方針、性能目標、対象装置と検証環境の構成。 |
| [decisions/gui/GFX_MODES_DESIGN.md](decisions/gui/GFX_MODES_DESIGN.md) | 形式・モードの拡張範囲と配置変更の方針。 |
| [decisions/gui/CONTROL_PANEL_DESIGN.md](decisions/gui/CONTROL_PANEL_DESIGN.md) | コントロールパネル (2 ページ・5 項目、同期保存、RELOAD) の確定設計。 |
| [decisions/gui/P8_GUI_LAYER_DESIGN.md](decisions/gui/P8_GUI_LAYER_DESIGN.md) | P8 GUI 層 (PCM の公開 4 本・入力 event の所有と drop) の確定設計。 |
| [decisions/realhw/BARLEN_DESIGN.md](decisions/realhw/BARLEN_DESIGN.md) | 基準構成と BAR 上限方式の信頼範囲・許可方針。 |
| [decisions/realhw/DEVICE_STATES.md](decisions/realhw/DEVICE_STATES.md) | 装置ごとに要る状態と復帰の要件。 |
| [decisions/realhw/GF6200_4A_DESIGN.md](decisions/realhw/GF6200_4A_DESIGN.md) | GeForce 4a の範囲・書込み承認・立会いと復帰の方針。 |
| [decisions/realhw/GF6200_4C_DESIGN.md](decisions/realhw/GF6200_4C_DESIGN.md) | GeForce 4c の範囲、配線と容量の方針。 |
| [decisions/realhw/GF_STAGES_DESIGN.md](decisions/realhw/GF_STAGES_DESIGN.md) | GeForce の責務分割の決定。 |
| [decisions/realhw/HWDEV_DESIGN.md](decisions/realhw/HWDEV_DESIGN.md) | HWDEV の採用方式・境界と安全条件の維持。 |
| [decisions/realhw/RA266.md](decisions/realhw/RA266.md) | Ra266 の機体構成・基準構成と実機の方針。 |
| [decisions/realhw/REALHW_RECOVER_DESIGN.md](decisions/realhw/REALHW_RECOVER_DESIGN.md) | 復帰の保証範囲、配線・電源操作・書込み承認の方針。 |
| [decisions/sound/SNDL_LOAD_DESIGN.md](decisions/sound/SNDL_LOAD_DESIGN.md) | アプリの音要求、共有像の初回読み込みと世代互換。 |
| [decisions/sound/SYNTH_OPNA_DESIGN.md](decisions/sound/SYNTH_OPNA_DESIGN.md) | PCM の合成器 (ソフト OPNA、fmgen の移植) の確定設計。 |
| [decisions/sound/MUCOM88_PORT_DESIGN.md](decisions/sound/MUCOM88_PORT_DESIGN.md) | MUCOM88 (MML のコンパイラとドライバ) の Rust への移植の確定設計 (CC BY-NC-SA、fmgen と同じ扱い)。 |
| [インストール CD の配置とファイル名を両機種で揃える](decisions/INSTALL_CD_LAYOUT_DESIGN.md) | 1 枚の CD に PC98/・PPC/、PowerMac は CD の LOADER.ELF から起動して同じ CD から cdinst、旧い配置は断る (U49 の追記)。 |
| [PowerMac の HW_OP 後端](decisions/ppc/PPC_HWOP_BACKEND_DESIGN.md) | PCI 構成取引、物理窓、実行中止と段別の受入。 |
| [PowerMac 製品構成のリンク境界](decisions/ppc/PPC_PRODUCT_LINK_LAYERS_DESIGN.md) | include・最終リンク・弱シンボルの契約と製品変異。 |
| [decisions/ppc/ARCH_BRINGUP_ORDER.md](decisions/ppc/ARCH_BRINGUP_ORDER.md) | 新アーキテクチャの起動から USER sh までの順と開発用 CLI の扱い。 |
| [decisions/time/TICK_1KHZ_DESIGN.md](decisions/time/TICK_1KHZ_DESIGN.md) | 1kHz IRQ0 tick (物理 1kHz・論理 100Hz の二周期) の実測計画と切り替えの確定設計。 |
| [decisions/time/TICK_ARCH_DESIGN.md](decisions/time/TICK_ARCH_DESIGN.md) | 1kHz tick の arch に依らない tick_clock の口 (x86 の PIT・PowerPC の DEC)、PowerPC の B29 の戻し、段の順の確定設計。 |

## タスク

領域ごとに、**計画 → 票 → 記録**の順。票の冒頭の `状態:` 行が正典 (語彙: 計画 / 設計中 / 実装中 / 受入待ち / 受入完了・実機確認待ち / 受入完了 / 撤回 / 完了記録 / 草案 / 現行。**語彙の正典と意味は [POLICY_DEV.md §8](POLICY_DEV.md)**、`python3 -B -m tests.infra.ci run --check docs_status` が機械で見る)。
受入完了して参照頻度が下がった票は `docs/archive/<領域>/` へ落とすが、**索引の行は残す** (リンク先が archive になるだけ)。
移し方と運用は `docs/archive/README.md`。**v2.1 の時点の現在地と残件の一覧は最新の引き継ぎ** (正典表の「引き継ぎ」) にある。

### エージェント運用・引き継ぎ

| ドキュメント | 内容 |
|-------------|------|
| [tasks/agents/PM_ENV.md](tasks/agents/PM_ENV.md) | **PM の環境と道具の決まり (現行)** — 返答は日本語、置き場、実機の道具、codex の出し方と CI の待ちの罠 |
| [tasks/agents/HANDOVER_2026-10-25.md](tasks/agents/HANDOVER_2026-10-25.md) | **引き継ぎ 2026-10-25 (現行)** — 現在地は §1、次の一手は §2、段をまたぐ道具と罠は §4。入口だけ (50 行以内) |
| `docs/archive/agents/REVIEW_2026-10-14.md` | **T3 前の反省会 2026-10-14 — 完了記録** — 判断 7 点の決定、議題 10 件の結論、残りの作業 |
| `docs/archive/agents/REVIEW_2026-10-06.md` | **開発体制の見直し 2026-10-06 — 完了記録** — 遅さの原因 (根拠つき)、決めたこと、残りの作業 a〜e |
| [tasks/DEFERRED_TESTS.md](tasks/DEFERRED_TESTS.md) | **持越し台帳** — 延ばした試験・SKIP・ホストだけの合格・未結線を 1 か所に |
| `docs/archive/agents/HANDOVER_2026-09-30.md` | 引き継ぎ 2026-09-30 (os32-v3 の初日、履歴) |
| `docs/archive/agents/HANDOVER_2026-10-06.md` | 引き継ぎ 2026-10-06 (T2e の途中、体制の畳み直し直後、履歴) |
| `docs/archive/agents/ROLES_HISTORY_2026-10-06.md` | 体制の経緯 (2026-09-09〜10-06 の日付つき指示と、3 役へ畳む前の ROLES 本文) |
| `docs/archive/agents/HANDOVER_2026-09-29.md` | **fork 時点の申し送り (2026-09-29、完了記録)** — v2.1 のタグの時点の現在地、v3 の fork の段取り (決定済み、2026-09-30 に実施)、残件表、道具、罠。表だけ。次の引き継ぎは os32-v3 で新しく起こす |
| [tasks/agents/ROLES.md](tasks/agents/ROLES.md) | **体制の正典** (現行) — §0 の 1 表が現行の体制 (3 役)、§1〜§5 が細則・起動・規約・合否・レビュー依頼 |
| [tasks/agents/PM_BRIEF.md](tasks/agents/PM_BRIEF.md) | PM の運用の要点 (現行) — 圧縮の後と開始時にフックが出す。する事と指し先だけ |
| `docs/archive/agents/HANDOVER_2026-09-22.md` | 引き継ぎ 2026-09-22〜25 (完了記録) — 実機初日 (FD 起動・シリアル 115200・PCI 列挙・LAN の橋) から HDD 起動まで、日ごとの追記 |
| `docs/archive/agents/HANDOVER_2026-09-18.md` / `docs/archive/agents/HANDOVER_2026-09-16.md` | それ以前の引き継ぎ (完了記録) — 09-16 は残件 (H2 / H4 / arch 移設 / kstring 判断 / ゲスト試験ランナー / ARM / LAN 実機 / 小物) の推奨順・決裁点 |
| `docs/archive/agents/HANDOVER_v14.md` | v1.4 の引き継ぎ — **撤回 (2026-09-14)**。アプリ層を別エージェントへ渡す案は取りやめ |
| `docs/archive/agents/RETROSPECTIVE_2026-09-09.md` / `SOUL.md` (非公開・リポジトリ外) | 体制の快照 (2026-09-09) / Hermes の最上位プロンプト (撤収済み・効力なし) |

### 実機 PC-9821Ra266 (v2.1 で FD 起動・HDD インストール・HDD 起動まで到達)

| ドキュメント | 内容 |
|-------------|------|
| [tasks/realhw/PLAN.md](tasks/realhw/PLAN.md) | 実機の票の索引 (機体構成と方針は [decisions/realhw/RA266.md](decisions/realhw/RA266.md))。v2.1 の到達点は [RELEASE_v2.1.md](RELEASE_v2.1.md) §1。現在地・残件は [現行引き継ぎ §1](tasks/agents/HANDOVER_2026-10-25.md) |
| `docs/archive/realhw/TASK_PEGC480_REALHW.md` | Ra266 の PEGC 640x480 — **受入完了 (2026-09-30、実機目視合格)**。実機 ROM (INT 18h AH=30h) の OUT 列 (`v86 -g`) に値と順序を合わせた。今の仕様は [05_drivers.md §5-5](05_drivers.md)、480 ラインの OSD の未採取は TASK_TRIDENT_DRIVER の段 0 |
| [tasks/realhw/TASK_USB.md](tasks/realhw/TASK_USB.md) | PCI の USB カード (NEC uPD720101) の土台 **設計中** — 確定設計 (2026-11-09)、実装は設計に専念する期間の後 |
| [tasks/realhw/TASK_TRIDENT_DRIVER.md](tasks/realhw/TASK_TRIDENT_DRIVER.md) | 内蔵 Trident (1023:9660) ドライバ **設計中** — 設計票 v5 が Codex 5 回目で Approve (2026-09-29)、実装は未着手。ユーザー決定「Cirrus はエミュレータ用、実機は Trident」 |
| `docs/archive/realhw_v3/TASK_FDRECOV.md` | FD で起動して LAN で HDD 一式を復旧する経路と、hsync の配置の世代の門 **受入完了** (2026-10-17、NP21/W の受入 7 項に合格) |
| [tasks/realhw/TASK_LAN_82557.md](tasks/realhw/TASK_LAN_82557.md) | 内蔵 LAN (Intel 82557) で Host Services — **実装中 (2026-11-04)**。LAN 経由の hsync は達成し日常使い。残りは LB-4。現在地・残件は同票の冒頭と [現行引き継ぎ §1](tasks/agents/HANDOVER_2026-10-25.md) |
| [tasks/realhw/TASK_GEFORCE6200.md](tasks/realhw/TASK_GEFORCE6200.md) / [GEFORCE6200_VBIOS.md](tasks/realhw/GEFORCE6200_VBIOS.md) | 増設の GeForce 6200 (NV44A、PCI 0:13.0) の観測と初期化 **実装中** — 段 0〜3 は観測済み (読み取りだけ)、段 4a は S1〜S7 が main、次は S8 (実機の立会い) / VBIOS について分かっていること (表・init script・命令・メモリと PLL・出力) **現行** |
| [tasks/realhw/TASK_REALHW_RECOVER.md](tasks/realhw/TASK_REALHW_RECOVER.md) | 実機試験を決まった状態へ戻す処理 (realhw_recover) **実装中** — T1・T1b・T2・T3 は main、T4a・T4b は NP21/W で合格、T5 は書込みなしの部分が合格 (残りは S8 と同じ立会いの回)、T6・T7 (実機) は未。確定設計は [recover](design/kdebug/recover.md) と [GF 初期化](design/kdebug/gfinit.md) (票の §6 から辿る) |
| [tasks/realhw/TASK_HWDEV.md](tasks/realhw/TASK_HWDEV.md) | 実機の調査・試行・復帰の核と装置ごとの部品 (`/boot/hwdev.mod`) **実装中** — M1〜M5・BARLEN・T4b・T5 の無書込み・route-test は main、次は S8 (2026-10-24)。GeForce 4a の S7 以降と戻す処理の T4b 以降の順序の正 |
| [tasks/realhw/TASK_FD144.md](tasks/realhw/TASK_FD144.md) | 1.44MB FD からの起動 — **受入完了・実機確認待ち** (エミュレータで F1〜F13 合格) |
| `docs/archive/realhw_v21/TASK_FDC_REALHW.md` / `docs/archive/realhw_v21/TASK_SERIAL_VFAST.md` | 実機の FD 起動 (2026-09-22) / シリアル 115200 (2026-09-22〜23) — 受入完了 |
| `docs/archive/realhw_v21/TASK_HDD_INSTALL.md` / `docs/archive/realhw_v21/TASK_SERIAL_HOSTFS.md` / `docs/archive/realhw_v21/TASK_ATAPI_TIMEOUT.md` | CD から HDD へのインストールと HDD 起動 (2026-09-25) / SerialFS と `hsync --root` による実機の更新 (2026-09-29) / ATAPI の待ち上限を秒単位に (2026-09-26) — 受入完了 |
| `docs/archive/realhw_v21/CHECKLIST_2026-09-2{4,5,6}.md` (os32 リポジトリのみ) | 実機の回の手順と結果 (完了記録、日次の記録なので os32-v3 には持ってこなかった)。**09-26 の末尾が v2.1 の判定の記録** |
| `docs/archive/realhw_v21/TASK_PEGC_RA266_TIMING.md` | v2.1 の PEGC 実機課題の起票 (完了記録)。正典は上の TASK_PEGC480_REALHW |

### カーネル層 (memory・VFS・KAPI・SQLite)

カーネル層に分かっている不具合があるあいだは新機能より先 ([POLICY_DEV.md §1](POLICY_DEV.md))。v2.1 までに直したものは archive/kernel_v21/ (アーカイブ: `docs/archive/kernel_v21/TASK_VFS_FD_PATH.md`) へ。

| ドキュメント | 内容 |
|-------------|------|
| APP_BAND_PDE (アーカイブ: `docs/archive/v3/APP_BAND_PDE.md`) | 完了記録 — 0x400000 帯の機構は T2c/f12 で撤去、置換済みのため旧機構の受入は不要 |
| `docs/archive/kernel_v21/TASK_KSTACK_USER.md` | SHM 帯がカーネルスタックに食い込んでいた (スタックは設計の 16KB ではなく 4KB だった) — 受入完了 (2026-09-17) |
| `docs/archive/kernel_v21/TASK_DB_ERRSTR.md` | `db_last_error()` がカーネル番地を返していた (CPL=3 のアプリが #PF) — 受入完了 (2026-09-17) |
| `docs/archive/kernel_v21/TASK_EXT2_EMPTY_NAME.md` / `docs/archive/kernel_v21/TASK_VFS_FD_PATH.md` | NHD のルートの名前の無いディレクトリ項目 / FD のパスの引き直しと長いパスの切り詰め (VFS の既存欠陥) — 受入完了 (2026-09-24) |
| `docs/archive/kernel_v21/TASK_KAPI_DATA_FIELDS.md` / `docs/archive/kernel_v21/TASK_KAPI_OUTPUT_GUARD.md` | KAPI のデータ欄の固定 (v63) / 出力ポインタを受ける KAPI 43 本が RO ページに書けた件 — 受入完了 (2026-09-23〜24) |

### v3 (現行の開発 — 本案は [tasks/v3/V3_PLAN.md](tasks/v3/V3_PLAN.md))

版の線と fork の段取りは [decisions/VERSIONS.md](decisions/VERSIONS.md) §1・§2。下の票のうち HAL_WIRING・PCM・KHEAP の切り直し・デバイス窓の帯は v2.1 に先行して着地した (残件があるので v3/ に残す)。

| ドキュメント | 内容 |
|-------------|------|
| [tasks/v3/PERF_PROFILE_PLAN.md](tasks/v3/PERF_PROFILE_PLAN.md) | **性能の段のリファクタリング計画 (2026-11-16、未着手)** — 遅い装置に合わせた定数を互換モードに、Ra266 (PCI の DMA の NIC・Celeron 266) を基準にするモードを足す |
| [tasks/v3/TASK_MACHCFG.md](tasks/v3/TASK_MACHCFG.md) | **機種の固有の設定ファイル /etc/machine.cfg (2026-11-18、設計確定・未着手)** — 機種の既定の表 + root のファイルで上書き。最初の利用者は PowerPC 7450 の NAP と性能の段の要求値 |
| `docs/archive/v3/V3_PLAN_DRAFT.md` | **v3 本案の草案 — 草案群のまとめ (2026-09-30、完了記録: 本案 V3_PLAN.md に昇格)** — 草案の一覧と振り分け (§1)、目的と範囲・**目標の 2 段** (§2、§2-1)、柱と順序の案 (§3)、**メモリマップの柱は決定済み** (§3-1 は要点と決着先、正典は MEMMAP_V3)、食い違いの一覧 (§4)、v2.x との互換 (§5)、fork の段取り (§6)、ユーザー判断と Codex の論点 (§7)。**§7-2 X1〜X8 は 2026-09-30 に Codex が回答しユーザーが承認 (結論と反映先は表)**。本案への昇格はユーザー判断と Codex の突き合わせの後 |
| `docs/archive/v3/FORK_PLAN.md` | **os32-v3 への fork の段取り — 完了記録 (2026-10-16、票の状態行)** — 持っていくものの一覧 (`git ls-files` 1,551 ファイルをディレクトリ単位で 持つ / 持たない / 要判断、§1)、経緯の要約とケーススタディの候補 (HISTORY / CASE_STUDIES / THIRD_PARTY、§1-4)、**公開前の監査 (秘密・著作権物・第三者ライセンス・実パス・ホスト名、コマンドと合格条件、2026-09-30 の結果、§2)**、手順 a〜g と [D2] の地点 (§3)、判断が要る点 J1〜J8 (§4)。版と fork の扱いは [decisions/VERSIONS.md §2](decisions/VERSIONS.md) |
| `docs/archive/v3/PLAN.md` | **v3 の計画 (2026-09-17)** — 機能を足す前に入れ物を作り直す (C11 → メモリマップ再配置 → ドライバの動的読み込み → PCI → 82557)。カーネル本体の大きさと残りは `build/out/MEMMAP.md` ([生成手順](#生成文書の見方))。アプリへの払い出し §4、アイデア §5。**完了記録 (2026-09-30): 策定時の計画。本案は V3_PLAN.md** |
| [現行決定](decisions/MEMMAP_V3.md) / [配置の設計](design/include/memmap.md) / [モジュールの契約](design/kernel/module/module_runtime.md) | **v3 のメモリマップ** — 現行方針と機能別の契約。計画・順序は [V3_PLAN](tasks/v3/V3_PLAN.md)、実装と受入は各段の票。元の決定・計画・経緯の全文はアーカイブの記録。 |
| `docs/archive/v3/U6_PENDING_REVIEW.md` | **U6 の仕分け表 — 決裁済み (2026-09-30、ユーザーが 6 点すべて推奨どおりに決定 → MEMMAP_V3 D29〜D34)**: 保留 5 件 (F3a〜c / F2c / FEP_BOUNDARY / MEMORY_RAM_INTEGRATION / DEVICE_RESERVATION) の現状 (コードで確認)、MEMMAP_V3 の決定で置き換わった部分と残る部分、拾う先 (T2 / T4 / T5a の要件、P4、撤回)、判断点 6 つとその決定 |
| `docs/archive/v3/TASK_T1_LEDGER.md` | **T1: 物理地図と所有権台帳 — 受入完了 (2026-10-01、T1a〜T1f 着地、残件は状態行)** — MEMMAP_V3 §6 T1 の範囲と T2 以降との境界 (§1)、物理メモリの確保・予約・写像の現状一覧と P2V / V2P の監査見積り 161 件 (§2)、台帳の 4 層 (地図・割当可否・owner・区間の表)、owner の種別 (AS / 永続 / モジュール / device)、検証済み資源レコード (X4、span ごとの資源と `res_mask`)、SURFACE の型 (Cirrus の CLIENT / DISPLAY を含む)、API、起動順 (8MB 型の backing と exec 上端、PCI 採取値の取り込み)、P2V / V2P / `P2V_CONST` と `check_p2v.py`、R1 の計数 (観測用の深さと broker の判定を分ける、jmpbuf の 3 保存先)、`dma_alloc`、gfx の識別 → 予約 → 写像 (候補群 1 owner) (§3)、段 T1a (モデル経路) 〜 T1f と受入・8MB / 17MB / 64MB の確かめ方・段の境目の owner 表 (§4)、リスクと未確認 (§5)、Codex の論点 X9〜X16 と 1 回目 B1〜B7 / 2 回目 B8〜B11 の対応表 (§6) |
| `docs/archive/v3/TASK_T2D_RESULTS.md` | **T2d (B1 checked copy) d0a〜d6 の実装結果と受入 — 完了記録 (2026-10-02)** — TASK_T2D_T2H (アーカイブ: `docs/archive/v3/TASK_T2D_T2H.md`) の §10-2〜§10-16 をそのまま移したもの (節番号は元のまま)。各段のコーダーの実装結果・レビュー対応・PM のゲスト受入、d6 の変異の仕分けと size 確定 |
| `docs/archive/v3/TASK_T2D_T2H_RECORDS.md` | **T2e〜T2h の実行記録 — 完了記録 (2026-10-06)** — TASK_T2D_T2H (アーカイブ: `docs/archive/v3/TASK_T2D_T2H.md`) から切り離した e1〜e10a・kapinull・f1a〜f4・h2・h3・STOP 修正・検査の整理 (ci-stab / ci-select) の実装結果と受入。見出しは元の行番号。未実施は [DEFERRED_TESTS](tasks/DEFERRED_TESTS.md) が正 |
| `docs/archive/v3/TASK_T2ABC_RESULTS.md` | 完了記録 — T2 親票 §5-1 の T2a〜T2c 実装・受入結果 (未実施・残件を含む)。設計・受入条件は TASK_T2_APPBAND に残す |
| `docs/archive/v3/TASK_T2_APPBAND.md` | **T2: アプリ帯 + lease 窓 — 受入完了 (2026-10-16)** (今の契約は [MEMMAP_V3.md](decisions/MEMMAP_V3.md)・[09_exec](09_exec.md)・[KAPI_SPEC](KAPI_SPEC.md)、残件は [DEFERRED_TESTS](tasks/DEFERRED_TESTS.md))。SURFACE lease 契約、現状調査、高位 AS・可変スタック・R1/R2/R3-e・B1・D35、T2a〜T2h の受入、サイズ予算と独立レビュー論点 |
| `docs/archive/v3/TASK_CLANG_CHECKS.md` | C ソースの静的検査 5 本 (check-p2v・check-c-dialect・check-le-access・check-arch-asm・audit_cast_align) を clang の構文木で作り直した。旧版 (`tools/legacy_checks/`) は撤去 (ユーザー決定 2026-10-01、リポジトリ外にバックアップ) **着地 (2026-10-01、`8612b06`)** |
| [tasks/v3/PORT_CANDIDATES.md](tasks/v3/PORT_CANDIDATES.md) | **既存ソフトウェアの移植候補 — 計画 (2026-09-30、v3 後半・P9)** — 移植の前提となる基盤 (libc の穴・C++ 無し・x87・Video HAL・PCM・協調型・ライセンスの置き場)、候補 23 本の表 (ライブラリ / テキスト系 / 8bpp ゲーム / メディア / ワープロ・表計算)、**ZSNES の難度と障害**、推奨の挑戦順 (zlib → Lua → … → doomgeneric → Wolf4SDL → ZSNES)、未確認事項 |
| [tasks/v3/RUST_VS_C11.md](tasks/v3/RUST_VS_C11.md) | **Rust にする部品と C11 に揃える部品 — 設計中・方針確定 (2026-09-30、U5 の調査票、決定は MEMMAP_V3 D36)** — C11 化 (T0) の範囲とコスト (小)、Rust の今の使われ方と道具 (nightly + build-std、`i686-os32-none.json` の既定 CPU は `generic`、os32api、`os32_lz4` のカーネルリンク実績、ビルド時間)、IRQ 文脈の制約、候補 24 件の比較表 (新規 / 既存 / 既に Rust)、推奨 (合成器と OpenType は Rust、カーネル核・FS・FEP・SDK・デコーダは C11)、混在の約束 (FFI・所有権・panic・x87・target JSON)、相対コスト、ユーザー決定 7 点 + (a)、**386 下限の守り方 (§7: `cpu=i386` でも LLVM は `bswap` / `cmpxchg` / `xadd` を出す — 回避実装 + 最終成果物の検査を必須に)**、Codex 事実確認の対応表 (§8) |
| `docs/archive/v3/TASK_C11_MIGRATION.md` | **T0: C89 (gnu89) → C11 (gnu11) への移行 — 受入完了 (2026-09-30、main `f5bcb35`)** — 範囲は「言語モードと検査の移行」に限定 (本体・ブート・userland・SDK 実装は gnu11、公開 SDK ヘッダは C89 互換、SQLite 系は gnu89 の専用規則、全面書き換えなし)、前提文書の訂正 (§2: `kernel.mk:175` は SQLite 本体でない、`CFLAGS_SQLITE` の継承、`shm.c` は修正済み、`check_constraints.py` は言語検査をしていない)、作業の分類表 (§3)、C11 機能の採用範囲 (§4)、gnu89 → gnu11 の意味の差 (§5)、実施順序 1〜7 と検査 (§6)、受入 (§7)、ユーザー判断 3 点 (§8) は推奨どおり承認・[C1] は §9 の文面で改訂済み、`make check-c-dialect` を新設、A8 は Codex Approve・A9 は NP21/W で合格 |
| [tasks/v3/TASK_HAL_WIRING.md](tasks/v3/TASK_HAL_WIRING.md) | 結線の土台 (割り込みの動的登録 / 8237 / DMA プール / PCI の結線表 / µs 時計) **受入完了・実機確認待ち** (残: W7) |
| [design/drivers/sound/cs4231/pcm_cs4231.md](design/drivers/sound/cs4231/pcm_cs4231.md) | CS4231 (MATE-X PCM) の PCM 再生ドライバ **受入完了 (2026-11-08)**。まだ確かめていない項目は設計書の「未確認」。ini の SNDboard は [D2] |
| [tasks/v3/TASK_AV_HAL.md](tasks/v3/TASK_AV_HAL.md) | サウンド・入力の HAL (DirectSound・XInput 相当の土台、FM/PSG の口) **設計中 (2026-11-09)** — 設計は確定・承認済み、実装を待つ |
| [tasks/v3/TASK_SYNTH_OPNA.md](tasks/v3/TASK_SYNTH_OPNA.md) | PCM の合成器 (ソフト OPNA、fmgen の移植) **設計中 (2026-11-05)** — 設計は確定、実装は未着手 |
| [tasks/v3/TASK_TICK_1KHZ.md](tasks/v3/TASK_TICK_1KHZ.md) | P3 の 1kHz IRQ0 tick (実測 → 二周期への切り替え) **設計中 (2026-11-05)** — 設計は確定、実装は未着手 |
| [tasks/v3/TASK_IO_TIER.md](tasks/v3/TASK_IO_TIER.md) | I/O の Tier 制御 (協調点の Tier・予算・設定表・pump) **設計中 (2026-11-14)** — 設計は確定、実装は未着手 |
| [tasks/v3/TASK_INPUT_HAL.md](tasks/v3/TASK_INPUT_HAL.md) | 入力の HAL と USB HID の共通化 **設計中 (2026-11-15)** — 設計は確定、実装は未着手 |
| [tasks/portability/TASK_ARCH_CTX.md](tasks/portability/TASK_ARCH_CTX.md) | 実行文脈ごとの約束 (ARCH_COMPAT W4、AC-CTX): syscall は全 arch で割り込みを許して走る **設計中 (2026-11-14)** — 設計は確定、実装は未着手 |
| [tasks/settings/DEVICE_RESERVATION.md](tasks/settings/DEVICE_RESERVATION.md) / [FEP_BOUNDARY.md](tasks/settings/FEP_BOUNDARY.md) / [F2_OWNERSHIP.md](tasks/settings/F2_OWNERSHIP.md) | v3 の入力になる設計提案 (計画 / 設計中 / 設計中)。**U6 決定 (2026-09-30) を状態行に注記**: DEVICE_RESERVATION は改訂して P4 (核は T1 の台帳)、FEP_BOUNDARY と F2 の残りは P1 の T2 / T4 / T5a の要件。MEMORY_RAM_INTEGRATION は撤回して archive/settings/ (アーカイブ: `docs/archive/settings/MEMORY_RAM_INTEGRATION.md`) へ |
| [DESIGN_APP_FIRST.md](DESIGN_APP_FIRST.md) | **アプリケーション優先設計の草案** — 前景 1 アプリへ資源を集中する設計思想。640×480×16bit を高機能グラフィックスの境界とし、Video HAL / VESA2 的互換層 / SDL 等の判断基準を整理。ロードマップではない |
| [AUXILIARY_CORE_SERVICE.md](tasks/vision/AUXILIARY_CORE_SERVICE.md) / [LEGACY_LIVING_PRESERVATION.md](tasks/vision/LEGACY_LIVING_PRESERVATION.md) | 草案 (2026-09-28) — 余剰コアを固定機能アクセラレータに / レガシー実機の動態保存と OS32・OS64・Host Service の役割分離。ACS は v3 の範囲外。**OS64 は OS32 とは別の 64 ビット OS の構想** (v3 / v4 の範囲外、版数表に載せない。定義は LEGACY の冒頭、2026-09-30) |
| [tasks/v3/V3_PLAN.md](tasks/v3/V3_PLAN.md) | **v3 本案 — 実装中 (2026-11-04)** — 目的・範囲・目標の 2 段は [V3_GOALS](decisions/V3_GOALS.md) へ移した (§1・§2 は案内だけ)、柱 P0〜P10 と正典 (§3)、順序 (§4)、v3 後半の票 (§5)、持ち越した宿題 (§6)、決定と経緯の在りか (§7)。進捗は同票の状態行と [現行引き継ぎ](tasks/agents/HANDOVER_2026-10-25.md) を参照 |

### シェル・配備 (hsync)

| ドキュメント | 内容 |
|-------------|------|
| `docs/archive/shell/HSYNC_IMPROVEMENT_PLAN.md` | hsync 改善案 (ユーザー起草、2026-09-14) — **H1〜H4 すべて受入完了 (2026-09-16)** |
| `docs/archive/shell/TASK_H1.md` | H1 **受入完了 (2026-09-15)** — 同サイズ内容比較、ストリーム CRC + 読戻し検証、dry-run、理由表示、HostDrv stat の是正。Codex 往復 5 の記録 |
| `docs/archive/shell/TASK_H3.md` | H3 **受入完了 (2026-09-15)** — HostDrv の FILETIME→mtime、`sys_set_mtime` (KAPI v52)、日時を前置フィルタに (決裁)。`hsync sys` 25.8 s → 0.26 s |
| `docs/archive/shell/TASK_H2.md` | H2 **受入完了 (2026-09-16)** — hsync の置換安全化。`O_EXCL` (KAPI v53)、ext2 のファイル置き換えを宛先エントリの inode 書き換えに、一時ファイル `.hs~` → 検証 → rename。決裁 D1〜D3 |
| `docs/archive/shell/TASK_H4.md` | H4 **受入完了 (2026-09-16)** — 配備マニフェストと世代の確認。古い配備元で新しい成果物を上書きする事故を検出する。`--expect-build` と行指向の名札 |
| `docs/archive/shell/TASK_FS_TYPE.md` | B8 **受入完了 (2026-09-15、6 往復)** — 読み取り失敗を不存在・未割当・別の型と読み替えていた ext2/VFS/HostDrv の経路。remount-ro 相当、e2fsck を正解に。残る制限は §2-6 / §2-7 |
| `docs/archive/shell/TASK_SH_TRUNCATION.md` | シェルの入力切り詰め **受入完了 (2026-09-16)** — 切り詰めたまま実行を続ける 26 経路。`if` の比較が 255 文字で切れて条件が逆転し破壊的なコマンドが走る欠陥を含む |
| `docs/archive/shell/TASK_EXIT_STATUS.md` | 終了コードの配線と `$?` **受入完了 (2026-09-16)** — ゲスト試験ランナーの 1 段目 (KAPI v55、`exec_last_result`)。決裁 E1 / E2 |
| [tasks/shell/INHERITED_BUGS.md](tasks/shell/INHERITED_BUGS.md) | 継承バグ台帳 (T9 で起こした、常駐シェルと sh.bin の共通) |
| `docs/archive/hotdeploy/DESIGN.md` | ホットデプロイ (再起動なしの配備) の設計 |

### ソースの置き場と検査の体制の作り直し (2026-11-25、計画・未着手)

| ドキュメント | 内容 |
|---|---|
| [tasks/restructure/TASK_RESTRUCTURE.md](tasks/restructure/TASK_RESTRUCTURE.md) | **入口 — 計画 (2026-11-25)**。`sys/` と `tests/` への移行・検査の棚卸し・CI の作り直し。段ごとのファイル (`P0.md`〜`P8.md`)・決まり (`RULES.md`)・ユーザーの決定 (`DECISIONS.md`)・今の実物 (`NOW.md`) の索引 |
| `docs/archive/restructure/` | P0 の調査記録と移行台帳 6 本の保存先。現在の所有とビルド指定は `build/sources/ownership.mk`、移動の再現入力は `tools/ci/replay/` |
| [tasks/restructure/SRC_QA_RESTRUCTURE_SPEC.md](tasks/restructure/SRC_QA_RESTRUCTURE_SPEC.md) | ユーザーの仕様の原文 (草案・未承認、§1〜§19) |

### 試験と道具

| ドキュメント | 内容 |
|-------------|------|
| `docs/archive/test/TASK_FSTAT_REDIR.md` | `fstat` がリダイレクトを見ない **受入完了 (2026-09-17)** — fd 0/1/2 を無条件でキャラクタデバイスと答えるので `isatty` と食い違う |
| `docs/archive/test/TASK_TEST_RESULT.md` | 合否を機械が読める形にする **受入完了 (2026-09-17)** — ランナー 2 段目。終了コード 0/1/2 と集計行 `<名前>: PASS n/m`、結果チャネルは HostDrv (決裁 R1)。追補 §11 |
| `docs/archive/test/TASK_TEST_RUNNER.md` | ゲストで一括実行してホストで集計する **受入完了 (2026-09-17)** — ランナー 3 段目。当時の記録では `make check-guest` として `make check` とは別 (R2〜R4 未実施は本文に記載) |
| `docs/archive/tools/TASK_KEY_INJECT.md` | キー注入で任意のバイトを送る **受入完了 (2026-09-18)** — `/api/key` の `text=ABC` が `abc` になっていた (検証の側の穴) |
| `docs/archive/tools/TASK_CHECK_MUT_PARALLEL.md` | 当時の記録。`make check` の変異試験を写しの木で並列に **受入完了 (2026-09-26)** — check-mut の段と `-j1` を廃止。検査の 3 段は [08_build.md §8-4](08_build.md) |

### 設定レジストリ (settings、v1.3 で完了)

完了した票 (S0 / S2 / S3 / S3I2 / S4 / S5 / S6 / S6P) と S0 の計画・基盤設計は archive/settings/ (アーカイブ: `docs/archive/settings/TASK_S2.md`) へ。v3 の入力になる設計提案 3 本は上の「v3」節 (MEMORY_RAM_INTEGRATION は 2026-09-30 に撤回して下の表へ)。

| ドキュメント | 内容 |
|-------------|------|
| [tasks/settings/DESIGN.md](tasks/settings/DESIGN.md) | **設定レジストリ**の設計 — `system.cfg` (起動キー) + `/etc/settings.db` (SQLite)。置き場の正典 |
| `docs/archive/settings/S0_PLAN_2026-09-13.md` | 着手計画 (PM 縮約案、2026-09-13 決裁) |
| `docs/archive/settings/S0_FOUNDATION.md` | S0 の基盤設計 (配備の保護、所有権) |
| `docs/archive/settings/MEMORY_RAM_INTEGRATION.md` | RAM 統合 Phase 2 — **撤回 (2026-09-30、U6 決定)**。A / B は K6 で着地済み、残りは MEMMAP_V3 D3 で撤去側。残る 2 点は T1 の受入へ (D32) |
| `docs/archive/settings/TASK_S0.md` / `docs/archive/settings/TASK_S2.md` / `docs/archive/settings/TASK_S3.md` / `docs/archive/settings/TASK_S3I2.md` / `docs/archive/settings/TASK_S4.md` / `docs/archive/settings/TASK_S5.md` / `docs/archive/settings/TASK_S6.md` / `docs/archive/settings/TASK_S6P.md` | 票 S0〜S6P (いずれも受入完了、2026-09-13〜14) — KAPI v50 db_*、libos32cfg と `cfg`、install の回復、gshell の消費者、実測、tar |

### ネットワーク・Host Services (v1.4)

完了した票 (N0〜N4) は archive/network/ (アーカイブ: `docs/archive/network/TASK_N0.md`) へ。計画 3 本はここに残る。

| ドキュメント | 内容 |
|-------------|------|
| [tasks/network/PLAN.md](tasks/network/PLAN.md) | LGY-98 / NE2000 **ドライバ**計画 — M1〜M3 エミュレータ合格、既定で有効 (2026-09-14 決裁) |
| [tasks/network/LINK_PLAN.md](tasks/network/LINK_PLAN.md) | リンクプロトコル (ワイヤ v2) / Host Services 計画 |
| [tasks/network/HOST_SERVICES_PLAN.md](tasks/network/HOST_SERVICES_PLAN.md) | Host Services 詳細計画 — N1〜N4 受入完了。N5 (実機 LAN) は実機の内蔵 82557 の票 ([TASK_LAN_82557](tasks/realhw/TASK_LAN_82557.md) の L-B) に吸収。LGY-98 はエミュレータで回帰を取る経路として残る |
| [tasks/network/TASK_NET_HOSTSVC.md](tasks/network/TASK_NET_HOSTSVC.md) | ネットワーク越しの Host Services — 実機の /host・ネットワーク越しの CD (os32.iso9660)・知らせのメールボックス・サービスの一覧と os32. の名前 (受入完了 2026-11-08。今の仕様は [design/net/README.md](design/net/README.md)。os32.time・os32.conv.image は未実装) |
| [tasks/network/TASK_LAN_OPERATOR.md](tasks/network/TASK_LAN_OPERATOR.md) | 操作口 (rshell・gshell) を LAN が既定・serial が退避先に、PowerPC の PLN1 を link に統合 (設計確定 2026-11-14) |
| [tasks/network/TASK_LAN_BULK.md](tasks/network/TASK_LAN_BULK.md) | LAN の一括転送 (link の新しい op、/host の LAN 経路を link へ一本化) **設計中 (2026-11-14)** — 設計は確定、実装は未着手 |
| [tasks/network/TASK_HSYNC_MANIFEST.md](tasks/network/TASK_HSYNC_MANIFEST.md) | hsync の往復を減らす (ホストの木の一覧と CRC で比べる) **実装中 (2026-11-16)** |
| `docs/archive/network/TASK_N0.md` / `docs/archive/network/TASK_N1.md` / `docs/archive/network/TASK_N2.md` / `docs/archive/network/TASK_N3.md` / `docs/archive/network/TASK_N4.md` | 票 N0〜N4 (受入完了、2026-09-14〜15) — 設計 v5、KAPI v51 + libos32host、PRINT/CLIP、wget/lpr、ファイラ印刷と端末の貼り付け |

### 移植性

| ドキュメント | 内容 |
|-------------|------|
| [tasks/portability/ARM_GAUGE.md](tasks/portability/ARM_GAUGE.md) | **ARM コンパイル計測の基準値と経過** — `make check-arm-compile` (計測、合否ではない)。順序 1〜4 の前後表 (§9)。PowerPC 対応後の下地と再計測の状況 (§11、現基点の通過本数は未計測) |
| `docs/archive/portability/SURVEY_N1.md` | 移植性調査 (N1 起点) — 直列化とアライメント、`cli`/`sti`/`hlt` の一覧、順序 2 / 4-a の実施記録 |
| `docs/archive/portability/TASK_KSTRING_BENCH.md` | kstring の速度実測 **受入完了 (2026-09-17)** — x86 は asm 維持、C 版は他 32 ビットアーキ向け |
| [../arch/README.md](../arch/README.md) | **`arch/` と `platform/` の正典** — 移植の 2 軸 (CPU / 機種)、`ARCH` `PLATFORM` の選び方、新アーキテクチャの足し方 |
| `docs/archive/arch_port/00_INDEX.md` | 他アーキテクチャ移植調査の索引 — **別リポジトリ `pw-sh4-research` で進む調査の快照 (2026-09-08〜09、本リポジトリでは更新しない)**。M0 監査 (`tools/audit_cast_align.sh`)、SHARP Brain (i.MX28) のハード調査 |

### GUI シェル (v1.1〜v1.4、GUI の版は 1.4 で閉じた)

完了した票は archive/gui_v11/ (アーカイブ: `docs/archive/gui_v11/TASK_H1_hal_backend.md`) (v1.1 の 12 本) /
archive/gui_v12/ (アーカイブ: `docs/archive/gui_v12/TASK_K5_v12_proto.md`) (v1.2 の 5 本) /
archive/gui_v13/ (アーカイブ: `docs/archive/gui_v13/TASK_K5_multiapp.md`) (v1.3 の 15 本と監査) /
archive/gui_v13_reviews/ (アーカイブ: `docs/archive/gui_v13_reviews/REVIEW_T0_T1.md`) (v1.3 のレビュー記録) /
archive/gui_v14/ (アーカイブ: `docs/archive/gui_v14/TASK_EDIT_GUI.md`) (v1.4 のエディタ) へ。
機能別の設計・契約は [docs/design/](design/README.md)、現行方針は `docs/decisions/gui/`、票の索引は `TASKS.md`・`PROTO_LAYOUT.md` と v1.3 の `PLAN.md` に残る。

| ドキュメント | 内容 |
|-------------|------|
| [TASK_GFX_LIB2](tasks/gui/TASK_GFX_LIB2.md) | 第2世代描画ライブラリの確定設計、実装順、起動像の実測 |
| [gfx_hal.md](design/include/gfx_hal.md) | **GUI の HAL 設計** — 再描画モデル、HAL/バックエンド表 |
| [os32_gui_shared.md](design/sdk/include/os32/os32_gui_shared.md) | libos32gui 凍結インターフェース契約 (2026-09-04 凍結) |
| [tasks/gui/TASKS.md](tasks/gui/TASKS.md) | v1.1 作業分担票とゲート表 — v1.1 の票 (`archive/gui_v11/TASK_*.md` 12 本) の索引 |
| `archive/gui_v12/` | v1.2 の票 5 本 (受入完了 2026-09-07 `d739494`)。索引は `docs/archive/gui_v12/TASKS.md` |
| [tasks/gui/v13/PLAN.md](tasks/gui/v13/PLAN.md) | **v1.3 計画と票の索引** (受入完了 2026-09-14) — K5b / K6 / K7 / T7〜T9、監査 (`AUDIT_2026-09-10.md`)、レビュー記録 (`archive/gui_v13_reviews/REVIEW_*.md`、完了記録) |
| `docs/archive/gui_v13/TASK_K6C_A_terminal.md` / `docs/archive/gui_v13/TASK_T7_terminal_cmd.md` / `docs/archive/gui_v13_reviews/REVIEW_T5A_APP.md` | v1.3 の票のうち `PLAN.md` から直接辿れない 3 本 (端末アプリ、端末からの CUI 起動、T5a アプリのレビュー記録) |
| [tasks/gui/TASK_KBD_NAV.md](tasks/gui/TASK_KBD_NAV.md) | マウスなしで GUI を操作する (WM のショートカット + マウスキー、Windows 98 の割り当て) **受入完了・実機確認待ち** (K1・K2 合格、残: K3 実機) |
| [tasks/gui/TASK_CONTROL_PANEL.md](tasks/gui/TASK_CONTROL_PANEL.md) | コントロールパネル (設定を GUI で変えるアプリ、基準は Windows 98) **設計中 (2026-11-05)** — 設計は確定、実装は未着手 |
| [tasks/gui/TASK_I18N.md](tasks/gui/TASK_I18N.md) | UI メッセージの多言語対応 (SQLite のメッセージ表、既定は英語、区分 + 短い名前をビルドで番号に畳む、PO 形式と POSIX `%n$` に乗る) **計画 (2026-09-30)** — 設計票は v3 後半 (T4・コントロールパネルの後)、他の文字体系は T7b の後 |
| [tasks/gui/TASK_P8_GUI_LAYER.md](tasks/gui/TASK_P8_GUI_LAYER.md) | P8 GUI 層 (音のリングと入力) **設計中 (2026-11-05)** — 設計は確定、実装は未着手 |
| TASK_GFX_MODES (アーカイブ: `docs/archive/gui/TASK_GFX_MODES.md`)・[TASK_GFX_ACCEL_HAL](tasks/gui/TASK_GFX_ACCEL_HAL.md)・[TASK_HAL_V2](tasks/gui/TASK_HAL_V2.md)・[TASK_CONSOLE_DUAL](tasks/gui/TASK_CONSOLE_DUAL.md) | 表示の色数と解像度を「形式」と「ドライバの能力の表」で持つ (装置 × 色数 × 解像度で名前が増えない形、2026-10-26 ユーザー指示) **実装中** — G0 は小さい直し、G1 以降は設計の往復から |
| [design/platform/pc98/boot_splash.c.md](design/platform/pc98/boot_splash.c.md) | ラスタパレット画像スプラッシュ — PC-98 標準 16 色 + 走査線ごとのパレット、24/31kHz の吸収、`.osri` とホストの変換 (受入完了 2026-11-04。現行の設計書の入口) |
| [tasks/gui/TASK_OSRI_VIEWER.md](tasks/gui/TASK_OSRI_VIEWER.md) | .osri ビューアー (ユーザーアプリ) — カーネルに再生を任せる KAPI・既存の画面の門・表示時間 — **設計確定・実装は GeForce の後 (2026-11-04)** |
| [tasks/gui/TASK_VIDEO_HAL.md](tasks/gui/TASK_VIDEO_HAL.md) | 表示の HAL の設計 — 計画 (2026-11-06)。GeForce と Trident のドライバの後に設計、上限は GeForce・下限は 640×400、最初に HAL の機能の一覧 |
| `docs/archive/gui_v14/TASK_EDIT_GUI.md` | テキストエディタの GUI 版 **受入完了 (2026-09-18)** — v1.4 の最後の受入試験。API の退行検出を兼ねる (複数行の編集部品) |
| GUI レビュー第1回 (旧版の Git blob `e9bc2dcbfa68`) / gui_review3_20260910_tdd.md (旧版の Git blob `f488025b0463`) | v1.3 レビュー往復 (2026-09-10) の試験記録 (完了記録) |

### カーネル 2.0 (完了記録)・ブート刷新・v4 草案

2.0 の 8 本はすべて archive/kernel_v2/ (アーカイブ: `docs/archive/kernel_v2/PLAN.md`) へ (完了記録)。

| ドキュメント | 内容 |
|-------------|------|
| `docs/archive/kernel_v2/PLAN.md` | **カーネル 2.0 の計画 (完了記録)** — リング 3 / Rust の適用範囲 / KAPI 呼び出し実測。M1〜M3 は 2026-09-03 完了、タグ `v2.0`。版数の対応は [decisions/VERSIONS.md §1](decisions/VERSIONS.md) |
| `docs/archive/kernel_v2/M1_RING3.md` / `docs/archive/kernel_v2/M2_KAPI_TRAMPOLINE.md` / `docs/archive/kernel_v2/M3_VERIFY.md` / `docs/archive/kernel_v2/CONTRACTS.md` | 2.0 の設計 (リング 3 土台、KAPI トランポリン、検証、凍結契約)。完了記録 |
| `docs/archive/kernel_v2/TASK_coder1_M0b_privileged.md` / `docs/archive/kernel_v2/TASK_coder1_M1_ring3.md` / `docs/archive/kernel_v2/TASK_coder2_libos32gui.md` | 2.0 のコーダー票。完了記録 |
| `docs/archive/v4/V4_GAME_PLATFORM_DRAFT.md` / [tasks/v4/README.md](tasks/v4/README.md) | ゲーム基盤 v4 の草案 (2026-09-07)。v3 の後 |
| `docs/archive/v21/boot_reform/00_OVERVIEW.md` | ブート刷新 (vmkernel.lz4 / ext2 ローダー) — 設計 (全 8 部) |

### FEP・V86・SQLite・ライブラリ

V86・SQLite・タイルマップ・ライブラリ設計書 (と上の boot_reform、下の単発 2 本) は fork 時 (2026-09-30) に完了記録として
archive/v21/ (アーカイブ: `docs/archive/README.md`) へ落とした (FORK_PLAN §4 J4)。

| ドキュメント | 内容 |
|-------------|------|
| [tasks/fep/00_INDEX.md](tasks/fep/00_INDEX.md) | FEP (日本語入力) 拡張 — 詳細設計 P1〜P7 の索引 (実装状況付き) |
| [tasks/fep/FEP_STATUS.md](tasks/fep/FEP_STATUS.md) / [FEP_FUTURE.md](tasks/fep/FEP_FUTURE.md) | FEP のアーキテクチャ説明 (2026-04-27 の快照) / 今後の拡張 |
| [design/kernel/ime/README.md](design/kernel/ime/README.md) | FEP 辞書のメタ情報 (形式の版・dict_id・license/attribution・`mem_reserve_kb` 等) と学習データの別ファイル化 — 受入完了 (2026-11-07)。辞書の形式は [design/tools/fep_to_sqlite.md](design/tools/fep_to_sqlite.md) |
| `docs/archive/v21/v86v2/README.md` | **V86 サブシステム (再挑戦)** — 16bit ゲスト実行 (完了記録)。到達点は `04_implementation_status.md` |
| `docs/archive/v21/wintree_port/PORT_PLAN.md` | feat/vdm 系作業ツリーの移植計画と実施結果 |
| `docs/archive/v21/sqlite/00_INDEX.md` | SQLite カーネル統合 — 設計・実装 (全 7 部) |
| `docs/archive/v21/tilemap/00_INDEX.md` | タイルマップ / ブリット最適化 — 設計・最適化・TODO の索引 (全 8 部) |
| `docs/archive/v21/libmath/LIBMATH_DESIGN.md` / `docs/archive/v21/libinput/LIBINPUT_DESIGN.md` / `docs/archive/v21/libasset/LIBASSET_DESIGN.md` / `docs/archive/v21/libecs/LIBECS_DESIGN.md` / `docs/archive/v21/libtext/LIBTEXT_DESIGN.md` | ライブラリ設計書 (math / input / asset / ecs / text) |
| `tasks/libai/` `libbattle/` `libboard/` `libecon/` `libevent/` `libinv/` `tilemap/` | 各ゲームライブラリの設計書群 (別リポジトリ `os32-game` に移った分は `os32-game:docs/...`) |
| `os32-game:docs/game/GAME_PORT_PLAN.md` / `os32-game:docs/game/ENGINE_EXTENSION_PLAN.md` / `os32-game:docs/libchem/LIBCHEM_DESIGN.md` | 対戦スゴロク RPG の移植・エンジン拡張・化学エンジン (別リポジトリ ske-studio/os32-game) |

### 単発の記録

| ドキュメント | 内容 |
|-------------|------|
| [TESTS.md](TESTS.md) | **試験の一覧の入口** (読み方・判断の正典) — 登録検査とゲスト受入の実行方法 |
| `docs/archive/TEST_INVENTORY_2026-09-14.md` | 試験の棚卸し (2026-09-14 の快照)。正典は `TESTS.md` へ移行 |
| `docs/archive/debug_kcg_load_font.md` | `kcg_load_font` クラッシュの仮説計画 (単発の障害記録) |
| `docs/archive/v21/cross_compiler_rebuild.md` / `docs/archive/v21/ext2_dind_debug.md` | クロスコンパイラ再構築 / ext2 二重間接の障害記録 |

## man ページ

`docs/manpages/*.1` — ゲスト内 `man` コマンド用マニュアル (約60ページ)。
`userland/deploy.yaml` の登録 (タグ `docs`) で `/usr/man/` に配備され、CD では `NORMAL.PKG` に入る ([08_build.md](08_build.md) の `tools/mkpkg.py` の節)。

## ソースツリー概要

[08_build.md §8-3](08_build.md) を参照 (複製しない)。

- TASK_MEMMAP_V3_RESULTS (アーカイブ: `docs/archive/v3/TASK_MEMMAP_V3_RESULTS.md`) — MEMMAP_V3 から切り出した完了段の記録 (未確認事項は元票に保持)。

- TASK_HAL_WIRING_RESULTS (アーカイブ: `docs/archive/v3/TASK_HAL_WIRING_RESULTS.md`) — TASK_HAL_WIRING から切り出した完了段の記録 (未確認事項は元票に保持)。

- TASK_PCM_CS4231_RESULTS (アーカイブ: `docs/archive/v3/TASK_PCM_CS4231_RESULTS.md`) — TASK_PCM_CS4231 から切り出した完了段の記録 (未確認事項は元票に保持)。

- DEFERRED_CLOSED (アーカイブ: `docs/archive/v3/DEFERRED_CLOSED.md`) — e11 統合受入で閉じた持越し台帳の行と証拠。
