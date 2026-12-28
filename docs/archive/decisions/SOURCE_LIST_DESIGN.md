# ソースの一覧の手入れを無くす (揃える仕事の段 0)

> 状態: **確定 (2026-12-27)**
> ユーザー (2026-12-27)「手を入れないといけない物を減らすもしくは無くす事が目的です」「検査も前との比較をせず、増やさない」「ASTRAもソルも心配性なので増やしたがりますが、実効性の高いものだけ採用して」

行の基準は wt/next の `4a876dbb1` (票 14 の段 2 の後)。
前提: シングルタスク、前の版との互換は考えない (U152)。新しい検査・変異は足さない。前の像・前の一覧との比べはしない。
略: `own` = build/sources/ownership.mk、`reg` = tests/registry.toml、`P.mk` = build/targets/ppc-powermac.mk。

## 0. 手を入れる所 (今 → 後)

| 操作 | 今 | 後 | 無くなる所 |
|---|---|---|---|
| 共通のカーネルのソースを 1 本足す | 3 | **1** (common.mk) | order.mk、生成表の作り直し |
| PC-98 の機種・装置のソースを 1 本足す | 3 | **1** (pc98.mk か features/) | 同上 |
| PowerMac の機種のソースを 1 本足す | 2 | **1** (powermac.mk) | 生成表 |
| ユーザーランドの C を 1 本足す | 2〜3 | **0〜1** | own の `OWN_COMPILE`、生成表 |
| 新しいフォルダを足す | 4 | **1** (`INCLUDE_*` の 1 行) | order.mk の -I の写し、`OWN_PLACEMENT`、生成表 |
| 固定名のヘッダ `platform_x.h` を両機種に足す | 2〜3 | **0** | `OWN_HEADER` 2 行、生成表 |
| 「無い」と答える関数を、無い機種に足す | 2〜3 | **0** (共通の弱い既定 1 つ) | 空の .c、<機種>.mk、order.mk、`OWN_STUB` |

- 持ち主がフォルダと違うソースは、`OWN_FILE` の 1 行が加わる (今と同じ)。
- PowerMac で新しいフォルダのヘッダを引く時は、`P.mk` の `KB_INC_EXTRA` にも 1 か所 (今と同じ。ここでは触らない)。
- 個別の検査がそのソースを直に組む時は、その検査の `sources` に足す (今と同じ)。
- 消える行: order.mk 60、own の約 760、生成表 9,898・補足 366・道具 319・週次の検査 1 本。

## 1. 決まり

1. **一覧**: 両機種の像に入るソースは `common.mk` か `sys/conf/features/` の 1 か所。`<機種>.mk` はその機種の像だけに入る物。リンクの順と -I の順は宣言の順で、意味を持たせない (入口はリンカスクリプトが先頭に置く: build/os32.ld、sys/arch/ppc/kernel.ld)。
2. **既定の置き方**: 両機種に実体がある口 (起動の口など) は、共通が直に呼ぶ。それ以外の「無い」と答えるだけの関数は、共通の 1 か所に弱い既定 (`__attribute__((weak))`) を置く。必ず要る口には弱い既定を置かない (書き忘れはリンクで止める)。弱い供給者を own に宣言する義務は無くす。実行時に装置を選ぶ口と .mod をまたぐ口は、今ある HAL の表の NULL のまま。新しい表は作らない。機能を外した像だけの空は、`exec_gfx.h` の形 (ヘッダの空の inline) でもよい。手を入れる所が少ない方を選ぶ。
3. **所属**: own には「決まりから引けない例外」だけを書く。何を組むかは make の一覧が唯一。
4. **検査の選び方**: `sources` に書いたパス (ファイルかフォルダ) と持ち主だけで選ぶ。生成した表は持たない。
5. 今ある弱い記号と `sys/kern/exec/absent/` は、この仕事では動かさない。その束を直す時に 2 の形へ移す。

## 2. 段 1 — 一覧を 1 か所に (元の 1 + 2。半日〜1 日)

始める時: 票 14 の段 2 が main に入った後。**起動の 1 本化の段 3 より前に入れる** (その仕事のファイルの出し入れが 1 か所で済む)。

### 2-1. .mk (そのまま当てられる差分がある)

PM の差分を当てる (段 1 は済み。`4a876dbb1` に当たる事と、下の集合を make の変数の問い合わせで確かめた。基点が進んで当たらない所は手で合わせる)。中身:

| ファイル | 変更 |
|---|---|
| build/sources/order.mk | 削除 |
| build/sources/common.mk | 先頭に `SOFT_OPNA_SOURCES`。末尾に `C_SELECTED`・`C_KERNEL = $(C_SELECTED) $(C_DIAGNOSTICS)`・`ASM_KERNEL = $(ASM_ARCH) $(ASM_FEATURES)`・`KERNEL_SRC_DIRS` (`INCLUDE_COMMON`・`_ARCH`・`_PLATFORM`・`_FEATURES` を並べ、`INC_MACHINE` が pc98 でない時は `sys/platform/pc98` とその下を外す)。`kstring_c.c` の直書きを `$(KSTRING_C_SRC)` に (x86 は空)。`C_COMMON_USB` を消す |
| 同 (移して来る物) | EXEC の組へ: `kdebug_call.c`・`iso9660.c`・`iso9660_media.c`・`gfx_osri.c`・`gfx_osri_view.c`・`kapi_osri.c`、LINK もある時の `nic_module.c`。USERSHELL の組へ: `hid_jp.c`・`usb_parts.c`・`usb_input.c`、LINK もある時の `netcd.c`。IDE の組へ: `atapi_module.c`・ext2 の 6 本・`$(C_EXT2_FORMATTER)`。`C_COMMON_PC98_PENDING` から同じ物と `debug_probe.c`・`kapi_db.c` を外す |
| build/platform/pc98.mk・powermac.mk | 上の物の行を消す。pc98.mk に `INCLUDE_PLATFORM += sys/platform/pc98/time sys/platform/pc98/storage` (order.mk:4 にあった物) |
| build/select.mk | `include build/sources/order.mk` を消す。`cd` の機能を消す (`FEATURES`・139-147・241-245)。kdebug の PowerMac だけの枝を消し、両機種とも `features/kdebug.mk` |
| sys/conf/features/ | `cd.mk` を削除 (中身は共通へ)。`kdebug.mk` = `kdebug_module.c`・`debug_probe.c`。`kcg.mk` に `device_kcg.c`。`sqlite.mk` の両機種の行に `kapi_db.c`・`ktime_ticks.c` (`fep.mk` と機種の枝から消す) |
| sys/conf/modules.mk | `MOD_atapi_NEED := IDE` |
| build/targets/ppc-powermac.mk | order.mk の名前を消す |

確かめた事 (問い合わせだけ、ビルドはしていない): pc98 487 本・powermac 382・kboot-core 77・kboot-link 83 本、救済の CD の組み合わせ (SQLITE・KDEBUG・FEP = 0) 368 本の C が、**集合として今と同じ**。部品の一覧も同じ。PC-98 の -I は集合が同じで、`sys`・`lib` の `#include` の解決先が変わる所は **0**。だから include の直しは要らない。`FEATURE_USB` の値と、部品の採否は変えない。

### 2-2. 検査と文書

- `tests/infra/x86_pcat_common_compile.py` の `"-f", "build/sources/order.mk",` を消す。`:110-111` の `empty` を `C_PLATFORM`・`C_FEATURES`・`ASM_FEATURES` の 3 つにする。
- `reg`: `build_sources` の変異 `missing_translation` (:376) を消す (目印の行ごと無くなる)。`sources` の `build/sources/order.mk` 4 か所 (`gfx2_final_i1`・`_i2`・`_i3`・`gf_display_data`) を `build/sources/common.mk` に。
- 生成表はこの段ではまだ要るので 1 回作り直す。
- 文書: `docs/design/build/select.md` §3-2・§4 (順の式を §1 の決まり 1 に書き直す)、`docs/design/build/pcat.md`、`docs/SRC_MOVE.md`、`arch/README.md`。docs/decisions の古い記述は直さない。

### 2-3. 確かめ方

両機種の `make all`、`x86_pcat_common_compile --mutate`、`build_sources`・`include_layers`・`link_layers` (pc98)、`ppc_common_compile`、lint。取り込みは両機種の起動の確かめ付き (リンクの並びが変わる)。PC-98 のカーネルの大きさは `os32.ld` の ASSERT と FD の圧縮像の判定が見る。
読む節: この文書 §1・§2、select.md §3-2・§4、pcat.md「登録と合否」。

## 3. 段 2 — own を例外だけにする (1 日)

始める時: 段 1 の後 (`own` と `reg` の同じ所を触る)。カーネルの像は変わらない。

### 3-1. own (1,164 行 → 約 400 行)

| 種類 | 直し方 | 行 |
|---|---|---|
| `OWN_COMPILE`・`OWN_COMPILE_SET` | 全部消す | 393 → 0 |
| `OWN_PLACEMENT` | 全部消す。`OWN_LOCATION_TARGET` 4 行は残す | 184 → 0 |
| `OWN_STUB` | 全部消す | 3 → 0 |
| `OWN_FILE` | 一番近い `OWN_DIRECTORY` と**種類も対象も**同じ行を消す (例: 種類だけ同じ `sys/dev/usb` のような物は残す)。`Makefile` の行は残る | 173 → 99 |
| `OWN_HEADER` | 名前から引ける行を消す。残すのは named 4 行 (`v86_call.h`・`pc98.h`・`pegc.h`・`wab_xe10.h`)。`sys/platform/pc98/platform_fm_probe.h` と `sys/platform/powermac/platform_ppc_memmap.h` は契約でないので `ordinary` を 2 行足す | 109 → 6 |
| ほか (`_DIRECTORY`・`_CONTRACT`・`_BUILD_ROLE`・`_OPTIONAL`・`_ASM_CONTRACT`・`_GENERATED` など) | そのまま | 302 |

消す行は一度きりのスクリプトで引く (スクリプトは残さない)。

### 3-2. 読み手

| ファイル | 直し方 |
|---|---|
| tools/ownership.py | `OWN_PLACEMENT` の照合 3 行を消す。73-76 の `OWN_LOCATION_TARGET` は残す |
| 同 :77 | 役目の既定: `OWN_HEADER` に行があればそれ。無くて `sys/platform/<機種>/platform_*.h` か `sys/arch/<CPU>/arch_*.h` (その直下だけ) に合えば `fixed_contract`。ほかの .h は `ordinary` |
| tests/support/product.py | `declared_sources` を消す。代わりに `product_recipes(config)` を置く (build_sources.py:42-43 の「`all` と媒体の目的で `recipes()`」を移すだけ) |
| tests/infra/build_sources.py | `verify` は、USER の照合 (今のまま) と「どこにも組まれないソース」だけにする。組まれた物の集合は `pc98`・`powermac`・`core`・`link` の `product_recipes` の和 (`sh`・`link-sh`・`neg1` は同じソースの集合)。宣言との差・消えた入力の照合は消す |
| tests/infra/link_layers.py | `declared_sources` と「unselected link input」を消す。CPU・機種の食い違い (:55-56) は残る |
| 同 :168-171,247 | 弱い供給者の宣言の照合と `OWN_STUB` を消す。`:153` の未解決の弱い参照 (`OWN_OPTIONAL`) は残す |
| tests/infra/x86_pcat_common_compile.py | `registrations` をやめ、構成ごとに `product_recipes(config)` のソースの集合を使う (`for src in selected | built`) |
| tests/support/impact.py | ユーザーランドの分類を持ち主で決める: 対象が ppc・powermac か `userland/ppc/` なら `ppc-userland`、x86・pc98 なら `userland`、ほかは `shared-userland` |
| 同 :180-182 | `OWN_COMPILE` を足す繰り返しを消す (その上の `declared_configs` が make の依存から引いている) |
| tests/infra/collection_contract.py、landing_evidence.py:142,199-200,296-297,489 | 仮の木の `OWN_PLACEMENT` の行を消す。期待の表は変わった分だけ直す |

### 3-3. reg の変異と登録

- 消す: `build_sources` の `nonexistent_translation`、`link_layers` の `crt_wrong_provider`・`crt_wrong_config`。
- 付け替える (数は同じ): `src_owner` の `misplaced_cpu_header`。`old` = `OWN_LOCATION_TARGET += sys/arch/x86|CPU固有実装|x86`、`new` = その行 + `OWN_FILE += sys/arch/x86/x86_flags.h|CPU固有実装|ppc`、`fail` = `misplaced sys/arch/x86/x86_flags.h`。
- `build_sources` は `arch` を `x86 = ["pc98"]` だけにし、`weekly_only`・`ppc_seconds` を消す (PowerMac の行が見る物は無くなる)。`x86_seconds` は約 30 (今の構成ごとの値の和からの見込み。CI の実測で直す)。`expect` を中身に合わせる。
- 生成表を 1 回作り直す。

### 3-4. 文書と確かめ方

- 文書: `docs/design/build/ownership.md` (「追跡パスの所有と配置」の配置の表と「構成別のコンパイル登録」を今の形に)、`docs/design/tools/check_layers.md` §8・§10 (§1 の決まり 2 を書く)、`docs/tasks/agents/ROLES.md`、`docs/SRC_MOVE.md`、`docs/08_build.md`、`AGENTS.md:12`、スキル os32-delegate:43・os32-arch-sep:34。
- 確かめ: 両機種の `make all`、`src_owner`・`build_sources`・`include_layers`・`link_layers` の `--mutate` (powermac の構成は週次)、`x86_pcat_common_compile`、`collection_contract`・`landing_evidence`、lint。起動の要否は `tools/ci/land_gate.py --needs-boot` に従う。
- 読む節: §1・§3、ownership.md 全体、check_layers.md §3・§4・§8・§10。

## 4. 段 3 — 生成表を無くす (1 日)。**採る**

始める時: 段 2 の後で、ほかの枝が `reg` を触っていない時に 1 本で入れる。

### 4-1. 選び方

`config_sources = true` の 9 行からこの項目を外すだけで、今ある `direct_checks` の「`sources` のパス (フォルダも可) + 持ち主」の道 (impact.py:290-296) に乗る。新しい仕組みは要らない。

| 検査 | `sources` に足す物 (今の行は残す) |
|---|---|
| include_layers | `sys` `lib` `sdk` `userland/shell` `userland/system` `userland/lib` |
| link_layers | `sys` `lib` `sdk/crt` |
| c_dialect | `sys` `lib` `sdk` `boot` `userland` |
| ring3_instructions | `sys` のうちユーザーランドにも入る `sys/dev/pci` `sys/fs` `sys/hal/gfx/v2` `sys/platform/pc98` と `sys/kern` の 3 本、組み方の `build/*.mk` 8 本 `sdk` `lib` `userland` `rust-toolchain.toml` `.cargo/config.toml` |
| gfx_provider_boundary | `sys/hal/gfx` `sys/dev/video` `sys/platform` `sys/kern/exec` `sys/kern/gfx` `sys/include` と `lib/gfx2_pixel.h` `lib/gfx2_video.h` |
| hal_contracts・vfs_mount_route・input_exec_boundary・gfx2_session_switch | フォルダにしない。生成表にあって `sources` に無いファイルを 1 回だけ写す (4・1・30・1 本) |

含まれる事になった古いファイルの行は消してよい。上の 5 本は devtool の組なので、フォルダで当たってもほかの検査を外さない (`covered` に数えない)。直近 14 コミットの製品のソースの差分で試算した直接の選択 (検査 × 構成、週次を除く) は平均 50.9 → 51.4 で、CI はほぼ増えない。

### 4-2. 消す物・直す物

| ファイル | 直し方 |
|---|---|
| tests/registry.config_sources.toml・tests/config_sources.toml・tools/ci/config_sources.py・tests/infra/config_sources_current.py | 削除。`reg` の `config_sources_current` の行 (変異 2 本ごと) も |
| tests/support/registry.py | `config_sources` の項目・`GENERATED`・`joined` を消す。`load` は `declarations(text)` を使う |
| tests/support/impact.py | `GENERATED` の参照 (`scope`・`check_scope`・`comparison`) を消す。`direct_checks` の `match` は `legacy and target_matches` だけ |
| tools/ci/build_candidate.py | 生成表の確認・除外・生成・2 回目の `yes`・`--check` を消す。段の適用 → 確認 1 回 → commit → lint → plan (plan の出力先は今と同じ git-dir の下) |
| tools/ci/land_gate.py | `rows = validate(declarations(blob.decode()))` |
| tests/tools/third_party_licenses.py | 生成表をやめ、`PC98_ONLY = ("sys/arch/x86/", "sys/platform/pc98/", "sys/dev/video/geforce/", "sys/dev/video/trident/")` で始まらない物を PowerMac の対象にする。今の木で新しく落ちる物は 0 (読むだけの試算) |
| `reg` の `sources` | `registry_fields`・`collection_contract`・`collection_contract_regress`・`test_registration`・`third_party_licenses` から生成表の名前を消す |
| `reg` の変異 | 消す: `partial_config_sources`・`logical_config_source` (registry_fields)、`drop_generated_scope`・`candidate_base_table` (collection_contract) |
| tests/infra/registry_fields.py、collection_contract.py (:20,59,238-239,395,430-433,448,623-625,735-790,867-885,899)、collection_contract_regress.py:62、landing_evidence.py:307,661 | 生成表の場面を消し、残る場面の期待を新しい選択に合わせる。`fixture_route` の場面は `sources` だけの形で「消えた入力は基点の登録で拾う」を残す |
| 文書・スキル | ci_v2.md「構成別入力の更新」の節を消し、§10 の「生成表」「結合後の config_sources」の段落を直す。registry_v2.md:5 と「構成別入力」の節、08_build.md:953,1212-1217、PM_BRIEF.md:30、DECISIONS U75 の行 (「照合」を外す)、os32-land・os32-land-docs・os32-delegate:20・os32-touched-checks:18 |

最初の候補だけは、基点の登録に古い項目が残るので検査の全件が選ばれる (今ある「基点が読めなければ全件」の動き)。1 回だけなので手当てはしない。

### 4-3. 確かめ方

`lint`、`registry_fields`・`test_registration`・`collection_contract`・`landing_evidence`・`third_party_licenses` の `--mutate`、`collection_contract_regress`。`build_candidate.py` は、次の候補を組む時に使って確かめる。製品のファイルは変わらない (両機種の `make all` は 1 回)。
読む節: §1・§4、ci_v2.md §10、registry_v2.md「構成別入力」。

## 5. move_map.json と tools/ci/replay/

どの段でも触らない。ユーザーの決定 U20 が「`tools/ci/replay/` はリポジトリに残す」なので、消すにはユーザーの答えが要る。
**今後ソースを移しても `move_map.json` には足さない** (v3-pre-restructure からの記録で、ふだんの検査と CI は読まない)。段 1 で `docs/SRC_MOVE.md` §3 にこの 1 文を書く。これで手入れは 0 になる。

## 6. 段の順

票 14 の段 2 (今の枝) → **段 1** → **段 2** → **段 3**。段 1 の後は起動の 1 本化と並べてよい。段 2・3 は `reg` と `own` を広く触るので、同じ時に 1 本ずつ。

## 7. 確かめていない事

- 何も組んでいない。並びが変わった像の大きさと起動は、段 1 の `make all` と起動で分かる。
- 段 2 の `collection_contract` の期待の表がどれだけ変わるか。`build_sources` の所要の実測。
- 段 3 の試算は直接の選択だけで、媒体の追加と所要時間は含まない。
