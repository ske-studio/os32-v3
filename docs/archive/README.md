# docs/archive/ — 受入完了した票の置き場

**現行仕様 (運用の正典)。** 2026-09-16 開設。

受入が済んだ票と、役目を終えた設計・記録の置き場。`docs/tasks/` と `docs/decisions/` を
「いま動いている作業と、いま有効な決定」だけの棚にするために、完了した物をここへ移す。

**ここの文書は過去の記録で、現行の約束ではない** (規則 [D4]、`docs/CONSTRAINTS.md`):

* ユーザーの指示があるときだけ読む・引く。作業・設計・レビューの根拠にしない。
* 現行の文書からはリンクしない。所在は文字で書く (`(アーカイブ: \`docs/archive/<籠>/<名>.md\`)`)。
* 試験・検査・受入の一覧からも指さない。検査の宣言の basis は `python3 tools/checks/run.py --lint` が止める。
  `tools/tests/*_tdd.md` とソースの註に残っている古い票のパスは来歴の記録で、根拠には使わず、新しく足さない
  (`make check-archive-refs` が件数の増加を止める。設計 `docs/design/tools/check_archive_refs.md`)。
* 今の仕様として引かれている中身は、**移す前に** 現行の文書 (`docs/design/<ソースと同じパス>.md` か
  §1〜§10 の仕様) へ要約する。移した後に「仕様はアーカイブの票を読め」という状態を作らない。

この README だけは現行の文書 (籠の一覧と移し方)。アーカイブへ移す作業のときに読む。
何を・いつ移すか、移す前に何を要約するか、要約の書き方は `docs/POLICY_ARCHIVE.md` (手順はスキル `.claude/skills/os32-archive`)。

## 籠の切り方

領域 + 版で 1 つ。いま在るもの:

| 籠 | 中身 |
|---|---|
| `restructure/` | ソース配置と CI の作り直し。P0 の調査記録と、所有・配置・層違反の移行台帳 6 本。2026-12-23: 作り直しの段の記録 P0〜P5・P7・NOW・P1_LAYOUT、ユーザーの仕様の原文、入口と決まりの完了時の版。2026-12-28: P6 (CI の段。今の設計は `docs/design/tools/ci/ci_v2.md`) |
| `gui_v11/` | GUI シェル v1.1 の票 12 本 |
| `gui_v12/` | GUI シェル v1.2 の票 5 本と完了版の作業分担票 TASKSと CONTRACTS (2026-12-24) |
| `gui_v13_reviews/` | GUI シェル v1.3 のレビュー記録・クロスリンク・途中保存 |
| `settings/` | 設定レジストリの受入完了票 (S2 / S3 / S3I2 / S4 / S5、2026-09-29 に S0 / S6 / S6P と S0 の計画・基盤設計を追加)。2026-12-24: DESIGN (受入完了)・F2_OWNERSHIP・FEP_BOUNDARY (契約は T4・T5a へ) |
| `network/` | Host Services の票 (N0〜N4)。2026-11-18: NET_HOSTSVC_DESIGN (実装済みの Host Services の設計。今の仕様は `docs/design/net/README.md` から辿る設計書。票 TASK_NET_HOSTSVC と未実装の OS32_TIME_DESIGN・CONV_IMAGE_DESIGN は現行の棚)。2026-12-24: PLAN (LGY-98 のドライバ)・LINK_PLAN・HOST_SERVICES_PLAN (受入完了)。2026-12-28: HSYNC_MANIFEST_DESIGN と TASK_HSYNC_MANIFEST (今の仕様は `docs/design/userland/system/hsync_manifest.md`) |
| `kernel_v2/` | カーネル 2.0 の完了記録 8 本 |
| `shell/` | hsync H1〜H4・B8 (FS_TYPE)・シェルの切り詰め・終了コードの票 7 本 (2026-09-29 に移動)、親の計画 HSYNC_IMPROVEMENT_PLAN (2026-10-25) |
| `test/` | ゲスト試験ランナー 3 段 (FSTAT_REDIR / TEST_RESULT / TEST_RUNNER) |
| `tools/` | キー注入 (KEY_INJECT)・変異試験の並列化 (CHECK_MUT_PARALLEL)。2026-12-28: COLLECTION_CONTRACT_SPEED (照合を軽くした段の設計と実測。今の作りは `tests/infra/collection_contract.py`)、gate (旧 CI の欠点と計測)・time_inventory・CI_BUNDLE_PLACEMENT_DESIGN (今の設計は `docs/design/tools/ci/ci_v2.md`、決まりは `docs/POLICY_CI.md`) |
| `kernel_v21/` | v2.1 までに直したカーネル層の不具合の票 6 本 (KSTACK_USER / EXT2_EMPTY_NAME / KAPI_DATA_FIELDS / VFS_FD_PATH / KAPI_OUTPUT_GUARD / DB_ERRSTR) |
| `gui_v13/` | GUI シェル v1.3 の票 15 本と監査 (AUDIT_2026-09-10)。ホスト測定の完了記録 MEMORY_BUDGETと PLAN (2026-12-24) |
| `gui_v14/` | GUI 1.4 のエディタ GUI 版 (TASK_EDIT_GUI) |
| `realhw_v21/` | v2.1 で実機 Ra266 に届いた票 (FDC / SERIAL_VFAST / HDD_INSTALL / SERIAL_HOSTFS / ATAPI_TIMEOUT)、PEGC_RA266_TIMING (完了記録、後継の票は `realhw/TASK_PEGC480_REALHW.md`、今の仕様は `docs/05_drivers.md` §5-5)。実機の回の手順 3 本 (CHECKLIST_2026-09-24〜26、09-26 は v2.1 の判定の記録) は**実機作業の日次記録として os32 側に残した** (fork で持ってこなかった。[FORK_PLAN §1-2](v3/FORK_PLAN.md)) |
| `v21/` | fork 時 (2026-09-30、[FORK_PLAN §4 J4](v3/FORK_PLAN.md) = (a)) に `docs/tasks/` から落とした v2.1 までの受入完了の設計記録 48 本。元のディレクトリ名のまま: `sqlite/` (9)、`tilemap/` (8)、`v86v2/` (15 — md 12 + `data/` の json 3)、`boot_reform/` (8)、`wintree_port/` (1)、`libasset/` `libecs/` `libinput/` `libmath/` `libtext/` (各 1)、直下に `cross_compiler_rebuild.md` `ext2_dind_debug.md`。状態行の無かった 39 本には「完了記録 (os32 での最終コミット日)」を足した (D19、移動でいじった本文はこの 1 行だけ) |
| `portability/` | kstring の速度実測 (TASK_KSTRING_BENCH)、N1 の移植性調査 (SURVEY_N1)。32 ビット限定方針の正典 ARM_GAUGE は `tasks/portability/` に残る。2026-12-28: kstring の速度の生の計測 3 回分 (`data/kstr_bench_2026-09-17_run1〜3.txt`、数字のまとめは ARM_GAUGE §9) |
| `arch_port/` | 別リポジトリ `pw-sh4-research` の調査の快照 (索引・Brain i.MX28・M0 監査)。未対処所見も原文のまま保持 |
| `v4/` | V4_GAME_PLATFORM_DRAFT (v3 対象外の草案)。ROADMAP・V3_PLAN からの参照を維持 |
| `v3/` | v3 で受入完了・完了記録になった票 (2026-10-02): T0 の TASK_C11_MIGRATION、TASK_CLANG_CHECKS、TASK_EXT2_ERRORS_INVESTIGATION、T1 の TASK_T1_LEDGER、策定時の PLAN・U6_PENDING_REVIEW・V3_PLAN_DRAFT、TASK_T2D_T2H から切り出した T2d の結果 (TASK_T2D_RESULTS)、TASK_T2_APPBAND §5-1 から切り出した T2a〜T2c の結果 (TASK_T2ABC_RESULTS)。MEMMAP の §11 の経緯 (TASK_MEMMAP_V3_RESULTS)、HAL の §3-1 の受入記録 (TASK_HAL_WIRING_RESULTS)、PCM の実装記録 (TASK_PCM_CS4231_RESULTS)。2026-10-22 に T3ab の段の票 8 本 (`t3ab/`、A〜G と索引の README、受入完了 2026-10-17、残件は台帳 T3AB-R1)。2026-10-22 に TASK_T2D_T2H (T2d〜T2h の詳細設計、受入完了 2026-10-16。約束の節は 09_exec・KAPI_SPEC §4-10・decisions/MEMMAP_V3 §7 へ移し、ゲストの受入の contract は現行の正典を指す)。2026-10-25 に T3 の票 TASK_T3_LAYOUT (受入完了 2026-10-18、契約は 02_memory §2-1) と補遺 T3D1_UNICODE_FILE (契約は KAPI_SPEC §4-13)、T3 前の文書整理の計画 DOCS_REORG_T3、完了記録 APP_BAND_PDE (元 `tasks/memory/`)。2026-10-28 に TASK_DBGREF (受入完了 2026-10-16、部品の形式と口は 08_build §8-2、到達確認は POLICY_DEBUG §2)・TASK_KPEEK (受入完了 2026-10-21、使い方は POLICY_DEBUG §5)・TASK_T2_APPBAND (受入完了 2026-10-16、契約は MEMMAP_V3・09_exec・KAPI_SPEC)。進行中・受入待ちの v3 票 (V3_PLAN・T4 以降・HAL_WIRING・PCM_CS4231 など) は `tasks/v3/` に残る。2026-11-18 に受入完了の票 9 本 (TASK_BLOCKDEV_PERF・TASK_DEP_DIR・TASK_DESIGN_LAYOUT・TASK_MAGIC_NUM・TASK_MAGIC_NUM2・TASK_SLIM・TASK_SRC_LAYOUT・TASK_TEST_TIDY・TASK_VER_INFO)、TASK_PCM_CS4231 (今の仕様は `docs/design/drivers/sound/cs4231/pcm_cs4231.md`)、TASK_DICT_META (今の仕様は `docs/design/kernel/ime/`)。2026-12-13: TASK_REDUNDANCY (ユーザーランド外の冗長コードの整理、全群 main) 2026-12-23: TICK_1KHZ・TICK_1KHZ_NEXT・TICK_T123 の確定設計 (今の約束は `docs/design/kernel/time/README.md`)、V3_PLAN のその日までの全文 (V3_PLAN_2026-12-23)、票の冒頭の経緯の控え (STATUS_RECORDS_2026-12-23)。2026-12-24: TASK_CI_REWORK。2026-12-28: CRT_EXIT_DESIGN (アプリの正常終了。今の仕様は `sdk/README.md` と `docs/design/sdk/crt/syscalls.md`)、TASK_T4_T6_MODULES・TASK_T7_AND_FOLLOWUPS・TASK_FONTPERF (今の仕様は `docs/design/kernel/module/module_runtime.md`・`docs/design/kernel/sqlite_engine.md`・`docs/design/kernel/v86/v86.md`・`docs/design/kernel/console/font_source.md`・`docs/design/userland/lib/font/font.md`、残りは V3_PLAN §9)、RUST_VS_C11 (今の決まりは MEMMAP_V3 の D36)、boot_platform (消した PC-98 の起動の表の設計。今の起動は `docs/design/init/kernel_start.md`) |
| `realhw/` | 実機の票の証拠の控え (FD144・LAN_PCI・PEGC480・TRIDENT の設計経緯) と、2026-10-28 に移した TASK_PEGC480_REALHW (受入完了 2026-09-30、今の仕様は 05_drivers §5-5) |
| `realhw_v3/` | v3 で受入完了した実機の票 (2026-10-25: TASK_FDRECOV — FD 起動から LAN で HDD 一式を復旧、受入完了 2026-10-17)。2026-11-18: TASK_GF_DRIVER (GeForce 6200 の本番の画面ドライバ、受入完了 2026-10-30)、TASK_GF_BDF と GF_BDF_DESIGN (今の仕様は `docs/design/kdebug/recover_gf_locate.md`・`docs/design/drivers/pci/pci_locate.md`) 2026-12-23: GF_FEAT1〜4・GF_STOP_REF・GF_GUARD_LIFETIME の確定設計 (今の契約は `docs/design/drivers/video/geforce/layers.md`)。2026-12-28: GF_FEATURE_COMPARE (2026-11-02 の nouveau との機能の比較。今の契約は `docs/design/drivers/video/geforce/layers.md`、残りは票 TASK_GF_FEATURES)、PCI_IRQ_ROUTE_DESIGN (作らないと決めた設計。実機の配線は `docs/decisions/realhw/RA266.md` §1-1)、load_row (消したソースの設計。今の作りは `docs/design/hwdev/gf/display/modeset.md`) |
| `ppc/` | PowerPC の移植の起動・LAN・シェル・画面・KAPI の確定設計 37 本と受入完了の票 6 本 (TASK_PPC_BOOT・MMU・KBOOT・LAN・SHELL・KAPI_FILL、2026-12-23)。今の作りは `docs/design/arch/ppc/README.md` と `docs/design/platform/powermac/README.md`。2026-12-29: RAGE128_STUBS (Rage 128 の残りの段の関数の一覧。全部実装済み。今の設計は `docs/decisions/ppc/RAGE128_DRV_DESIGN.md`) |
| `decisions/` | 設計書を `docs/design/` へ移した後の元の決定の文書 (DEP_DIR の各設計・SLIM_KERNEL_DESIGN など、2026-10-31)。2026-11-18: 機種依存の分離の第 1・2・4 段の確定設計 PPC_SEP1・2・4_DESIGN (完了記録。第 3・5 段は試験が契約の出所 (basis) に引いているので `docs/decisions/ppc/` に残した。今の仕組みは票 `docs/tasks/ppc/TASK_PPC_SEP.md` の「現在地」と `docs/design/` の層の検査・ソースの選択・入口の骨格の設計書)。DICT_META_DESIGN (今の仕様は `docs/design/kernel/ime/` と `docs/design/tools/fep_to_sqlite.md`)。2026-12-23: 取り下げの ARCH_KAPI_SPLIT、閉じた GFX_S1_PLANAR、v89 の切替の KAPI_CAPACITY_V89 (表の今の配置は KAPI_SPEC §4-0)。2026-12-24: 撤回した LIBC_SHLIB_DESIGN。2026-12-28: SOURCE_LIST_DESIGN (今の決まりは `docs/design/build/select.md`・`ownership.md`) |
| `gui/` | 表示の HAL の受入完了の票 (2026-11-18: TASK_GFX_MODES — 色数と解像度を形式と能力の表で持つ、受入完了 2026-10-26)。TASK_RASTER_SPLASH と RASTER_SPLASH の設計 4 本 (今の仕様は `docs/design/platform/pc98/boot_splash.c.md` から辿る設計書)。TASK_CONTROL_PANEL と TASK_OSRI_VIEWER (受入完了 2026-12-22、今の仕様は `docs/decisions/gui/` の CONTROL_PANEL_DESIGN・OSRI_VIEWER_DESIGN)。2026-12-24: TASKS_v1 (v1.1 の作業分担票)、撤去したライブラリの設計 libos32gfx_core・libos32ui_core。2026-12-29: GFX3D_STUBS (3D の残りの段の関数の一覧。全部実装済み。今の設計は `docs/decisions/gui/` の GFX3D_DESIGN・GFX3D_RECORDS・GFX3D_GEFORCE・GFX3D_LIB) |
| `fep/` | 日本語入力の 2026-04 の快照 FEP_STATUS・FEP_FUTURE と、実装済みの 02_SCROLL_GUARD (2026-12-24)。今の状態は `docs/tasks/fep/00_INDEX.md`。2026-12-28: 07_BUNSETSU (連文節の計画。今の仕様は `docs/design/kernel/ime/`) |
| `agents/` | 引き継ぎ (HANDOVER_v14 / 2026-09-16 / 09-18 / 09-22 / 09-29 / 10-06 / 10-08 / 10-09)・反省会の記録 (REVIEW_2026-10-06 / 10-14、2026-10-25 に移動)・体制の快照 (RETROSPECTIVE_2026-09-09)・Hermes の最上位プロンプト (SOUL.md、撤収済み・効力なし) |
| 直下 | 領域に属さない単発の記録 (`REFACTORING_PLAN.md` `ROADMAP_v1.0.md` `TEST_INVENTORY_2026-09-14.md` `debug_kcg_load_font.md`) |

**現行の計画・設計・契約・仕様と、その入口になる索引は残す。**
**現行の契約・仕様として参照されていない完了版の計画・契約はアーカイブしてよい (ユーザー決定 2026-10-02)。**
ファイル名だけで判定せず、今の作業・コード・CLAUDE.md・INDEX の正典表からの参照の役割を確認する。
現行の契約として使われるもの、未完了・判断保留のものは元の棚に残す。
別系統の調査の快照や v3 の対象外の草案も移せる。今後の方針の根拠になる中身は、移す前に現行の文書へ写す。
進行中の票は完了した段の記録だけを `…_RESULTS.md` へそのまま切り出し、元票に案内を残す。
未確認・未実施の受入と残件は元票に残し、完了したことにしない。
**ただし (ユーザー決定 2026-10-22)**: 残件が [持越し台帳](../tasks/DEFERRED_TESTS.md) の行にあり、その行が ID だけで (票を開かずに) 何を・なぜ・いつ確かめるか読めるなら、残件のある票もアーカイブしてよい (台帳は 2026-10-06 に延期の正典になり、上の規則はそれより前の 2026-10-02 のもの)。行が票の節を読まないと分からないときは、その節を先に仕様の文書へ移す。移す前に、その票を指す台帳の行を 1 本ずつ読んで確かめる。

## 移し方

手で `git mv` しない。**`tools/move_docs.py`** が `git mv` と参照の書き換えを 1 手でやる。

```bash
python3 tools/move_docs.py --into docs/archive/<領域> docs/tasks/<領域>/TASK_X.md ... --dry-run
python3 tools/move_docs.py --into docs/archive/<領域> docs/tasks/<領域>/TASK_X.md ...
```

リポジトリ中の `.md` を舐めて、動いた文書を指す相対リンクと、地の文の
ルート相対パス言及 (票と `tools/tests/*_tdd.md` が互いを指す書き方) を追従させる。
動いた文書自身の中のリンクは、深さが変わるので全部引き直す。
`--ext` は既定の `.md` を置き換えるため、Markdown とソースの参照更新は別々に実行する。
`--dry-run` で書き換え一覧だけ出せるので、**先に見てから当てる**。

移したあとに回すもの (3 つとも `make check` の列に入っている):

```bash
python3 tools/check_docs_links.py              # リンクと見出しアンカー
python3 tools/check_docs_orphans.py            # 索引から辿れなくなっていないか
make check-tests-inventory                    # 試験の登録を照合する
```

`docs/INDEX.md` の索引行と、上の籠の表は人が書く。

## 移したあとも守ること

* **`check-docs-links` が通ること** — 相対パスが 1 段ずれるのはいちばん起きやすい
  壊し方なので、`docs/archive/` はリンク検査から除外していない
  (`tools/check_docs_links.py` の docstring)。
* **索引には所在を文字で残すこと** — `docs/INDEX.md` の行を消さず、リンクを
  `(アーカイブ: \`docs/archive/…\`)` の文字に替える (`tools/move_docs.py` の後で当てる)。
  現行の文書からアーカイブへのリンクは `check-docs-tree` が 0 件であることを見る。
  アーカイブの文書は索引から辿れないのが正しい形 (`tools/check_docs_orphans.py` の docstring)。
* **本文は書き換えないこと** — 移動でいじってよいのはリンクだけ。完了記録を
  あとから直すと、当時の判断の記録でなくなる。続きが要るなら新しい票を立てる。
* **試験の出所を先に付け替えること** — 検査の宣言の basis がその票・設計を出所に
  引いているなら、それは今の契約。移す前に `docs/design/` へ要約して引き先を替える
  (アーカイブを指す basis は lint が止める)。
