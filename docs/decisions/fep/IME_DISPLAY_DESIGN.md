# 変換候補の表示を両機種で 1 本にする (揃える仕事の段 2) — 確定稿
> 状態: **確定 (2026-12-27)**。段 4 (媒体の口) はここに無い。段 5 と一緒に設計し直す。
> ユーザーの決定 (2026-12-27): 「ゴールは「ソースが揃う」です」「この事の本質は手を入れないといけない物を減らすもしくは無くす事が目的です」「検査も前との比較をせず、増やさない」。

基準は 373dd44a4 (読んだだけ。大きさは見込み)。前提: シングルタスク、前の版との互換は考えない (U152)、UX/UI は両機種で同じ・基準は PC-98 (U147)。
略: `98/` = sys/platform/pc98/、`pm/` = sys/platform/powermac/。

## 1. 形
- `sys/kern/ime/ime_display.c` 1 本に、格子・退避と戻し・既定の描画の表を置く。機種の側の IME の物は 0 (今は 5 本・241 行)。
- 格子は 80×25 固定 (`IME_GRID_COLS`・`IME_GRID_ROWS` を `ime_display_private.h` に置く)。画面の行は `console_get_size` の行数 − 25 + y (PC-98 は 25 行なので y のまま、PowerMac は下端に寄る)。
- 描くのは `tvram_putchar_at`・`tvram_putkanji_at`、読むのは `tvram_readchar_at`。番地・`P2V_IO`・`pc98.h` は使わない。**口も fep_imports の項も足さない**。
- 読んだセルの code の形を両機種で揃える (§2)。戻しは今の PowerMac の式を両機種で使う。
- 退避は `ime_display.c` の固定の配列 (code 480 バイト + 属性 240 バイト = 720 バイト)。確保が無いので、起動の時の失敗も無い。
- 既定の描画の表の名前は `g_ime_render_tvram` のまま (`ime_render.h`:27 に宣言があり、試験の代役 `input_policy/wire.c` もこの名前)。`#define IME_DEFAULT_RENDER (&g_ime_render_tvram)` は `ime_display_private.h` へ移し、`ime.c`:17 の `#include <platform_ime_render.h>` を消す。
- 残す関数の名前と型は変えない: `ime_display_cols`・`_preedit_row`・`_save`・`_restore` (試験の代役 `wire.c`・`ime_convert_keys/bun.c` に触らないため)。

## 2. 画面の口: 読む値を JIS に揃える
`con_backend_readchar` (98/console.c:63) は今、TVRAM の生の語を返す。上位バイトが 0 でない語 (全角) を JIS に直して返す形に替える:

```c
/* 全角は左右とも同じ JIS (fbcon と同じ)。半角はそのまま。 */
if (code >> 8) code = (u16)(((code & 0x7f) + 0x20) << 8 | code >> 8);
```

- `0x7f` と `0x20` は pc98.h:307-308 の `TVRAM_KANJI_RIGHT` (0x80)・`TVRAM_JIS_HI_BIAS` (0x20) から作る ([C4])。`con_backend_putkanji` (同 :71) の逆。
- 範囲の外で何も変えない事、属性の読み、`con_backend_reverse` (TVRAM を直に読む) は変えない。fbcon は変えない。
- KAPI の `tvram_readchar_at` が PC-98 で返す全角の値も変わる。型・番号・版は変わらない。変わって見えるのは `tvdump` の漢字の所の化け方だけ (rshell.c:877 は下位 8 ビットだけを送る)。ほかの読み手 (98/kernel.c:377、userland/diag/audit_test.c、kselftest の con_sink_render_gate.inc) は、半角と比べるか、読んだ値どうしを比べるだけ。

戻し (`ime_display_restore`、今の pm/ime_display.c と同じ):

```c
if (code > 255) { tvram_putkanji_at(x, row, code, attr); x++; }   /* 2 セル */
else tvram_putchar_at(x, row, code, attr);
```

片側だけ残った漢字は元どおりに戻らない。見た目だけの事で、PowerMac には元から無い。**戻す専用の口は足さない** (PM の決定)。

## 3. 旧い関数の副作用と対応先
| 旧 | 副作用・戻り値 | 新 (`sys/kern/ime/ime_display.c`) |
|---|---|---|
| 両方 `ime_display_cols`・`_preedit_row` | 80・24 | 同じ (`IME_GRID_*`) |
| 98 `ime_display_boot(fault)` | 2 本を kmalloc。故障の注入 2 種。取れなければ -1 | 消す。`ime.c`:119 の呼び出しも消す |
| 98 `ime_display_bytes` | 2 本の大きさ + ヘッダ | 消す。`ime.c` の `ime_boot_bytes` は 0 を返す (今の PowerMac と同じ値) |
| 98 `ime_display_abort` | 2 本を kfree | 消す。`ime.c`:141 の呼び出しも消す |
| pm 同じ 3 本 | 何もしない・0 | 消す |
| 98 `ime_display_save` | 退避が無ければ 0、ほかは 1。画面の経路が別なら読まず、中身は前のまま | **いつも 1**。行は「画面の行」に直して読む |
| pm `ime_display_save` | いつも 1 | 同じ |
| 98 `ime_display_restore` | 退避が無ければ 0。TVRAM へ直に書く (経路の門・範囲の検査なし)。1 | §2 の式。いつも 1。**変わる**: 画面の経路が別の時は書かない (その時は save も読めていない) |
| pm `ime_display_restore` | code > 255 は全角で書いて 1 セル飛ばす | 同じ |
| 98 `putc`・`clear_row` | 80×25 の外は描かない | 同じ |
| pm `put_ank`・`clear_row` | 格子の検査なし (下の口が画面の外だけ断る) | PC-98 の形。**変わる**: 画面が 80 桁より広くても x ≥ 80 には描かない |
| 98 `putw` | 外は 0。半角 1。全角は 2 セル無ければ 0。JIS に無い字は □ (0x2222)。2 | 同じ |
| pm `put_wide` | 半角は格子の外でも 1。ほかは同じ | PC-98 の形 (外は 0) |
| 両方 `begin`・`end` | 空 | 空の関数 1 つを 2 か所に入れる |
| pm `screen_row` | 画面の行数 − 25 + y | 共通に入る |

故障の注入 `SERVICES_FAULT_FEP_TEXT`・`SERVICES_FAULT_FEP_ATTR` は `sqlite_engine.h`:24 から消す (使うのは消える関数だけ)。`FEP_CRC` ほかは残す。

## 4. 消えるファイルと一覧
- 消える 5 本: `98/ime_display.c`・`98/ime_render_tvram.c`・`98/platform_ime_render.h`・`pm/ime_display.c`・`pm/platform_ime_render.h`。残る物理の違いは TVRAM の語と JIS の変換だけで、画面の口の中にある。
- 部品の組み方: `sys/conf/modules.mk` の `MOD_fep_SRCS` に `sys/kern/ime/ime_display.c` を足し、`FEP_DISPLAY_SRCS` の行を消す。`98/`・`pm/` の表示のソースを組む規則は要らなくなる (PowerMac の `ime_display.o` も本体と同じ束へ)。
- `build/sources/ownership.mk`: 344・378・1032・1033・1065 の 5 行を消し、`OWN_COMPILE += sys/kern/ime/ime_display.c|link-sh|pc98|sh|powermac` を 1 行 (`ime.c` の行と同じ像の並び)。
- `build/kdebug.mk`:107 と `build/ppc.mk`:40 のヘッダの並びから `platform_ime_render.h` を 1 つずつ消す。
- `tools/source_roots.py` の p2v から `98/ime_render_tvram.c`・`98/ime_display.c` を消す (新しい物は P2V を使わない)。
- 文書: `docs/KAPI_SPEC.md` §4-8 (`tvram_readchar_at` の全角は左右とも JIS)、`docs/design/platform/pc98/console.md` と `docs/design/kernel/console/console_backend.md` (readchar の値)、`docs/design/tools/check_layers.md`:39 の例から `platform_ime_render.h`、`docs/pcat/16-os32-map.md`:60、`docs/decisions/ppc/PPC_USB_IME_DESIGN.md`:27。

## 5. 検査 (足さない)
| 物 | 直し |
|---|---|
| `tests/registry.config_sources.toml` (旧い 5 パスが 13 行) | `python3 -B -m tools.ci.config_sources` で作り直す |
| `tests/infra/x86_pcat_common_compile.py`:521 | `platform_*.h` の名前の並びから `ime_render` を消す |
| `input_policy/wire.c`・`ime_convert_keys/bun.c` の代役 | 触らない |

確かめ方: 両機種の `make all`、触った検査 (os32-touched-checks、`tests/input/ime_*` と `input_policy_*`)、受入。受入は両機種で同じ手順: CUI で IME を入れ、漢字と半角の混ざった行の上に候補の一覧を出し、選ぶ・取り消すの両方で下の 3 行が元に戻る事。PowerMac は 25 行より多い画面で下端に出る事。

## 6. 実装者への注意・数
- PC-98 の候補の描画の結果は 1 セルも変えない (`screen_row` の引き算が PC-98 で 0 になる事を読みで確かめる)。変わるのは、片側だけ残った漢字の戻りと §3 の「変わる」だけ。
- 固定の配列は fep.mod の中に置く。カーネルと fep.mod は同じビルドで配る (今もそう)。
- 手を入れる所: 手順のソース 3 本 → 1 本、機種の側 241 行 → 0 行 (PC-98 の `readchar` に 1〜2 行)。
- 大きさ (見込み): カーネルは PC-98 +0.05 KB 未満、PowerMac ±0。fep.mod は PC-98 で配列 720 バイトが増えて確保の 3 関数が減り (ヒープの 2 本も無くなる)、PowerMac はほぼ同じ。HDD に書く道は変わらない。

## 7. PM の決定 (2026-12-27)
1. 部品の口 `boot_bytes` は、いつも 0 になるので消す。消す所: `fep_module.h`:10、`fep_module.c` の stub の行と `ime_boot_bytes`、`ime.c` の `ime_boot_bytes`、`fep_body.c`:23、`ime.h`:110。`sqlite_engine.c` の 2 か所は変数 `fep` を消し、`fep_bytes=%u` の欄を消し、`quarantine_bytes` は `(pages + fep_pages) * PAGE_SIZE`。コメント「FEP buffers are in KHEAP」も消す。§3 の表の「0 を返す」はこの決定で置き換わる。
2. `fep_imports.def` の `kmalloc`・`kmalloc_block_size` は、組んで使う人が居ない事を確かめて消す。`ime.c` の使わない include も消す。
3. 組み方の一覧は `sys/conf/modules.mk` の `MOD_fep_SRCS` の 1 か所。`FEP_DISPLAY_SRCS` の行 (`build/targets/x86-pc98.mk`:20・`build/targets/ppc-powermac.mk`:392) を消す。
