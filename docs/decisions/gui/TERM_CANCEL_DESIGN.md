# GUI の端末: コピーの間も窓を移れ、Ctrl+C・ESC でコマンドだけを止める (確定)

> 状態: **現行 (2026-12-25)** — 段 1 は main 93e9b23fd、NP21/W で合格 (req442)。残りは PowerMac の GUI と Ra266。段 2 も両機種のエミュレータで受入済み (2026-12-31、req524)。段の状態は票 TASK_INPUT_HAL §3 が持つ。
> 出所: fable が起草し、Opus と sol がレビューした。U-1 はユーザーが (a) と決めた (DECISIONS U128)。

## 1. 実物の確認

| # | 事実 | 場所 |
|---|---|---|
| 9 | 「読む所」と「譲る所」は別。読む所は `exec_cmd_interrupted()` の 51 か所と、出力のマクロ (kprintf・shell_putchar・sys_write などの呼び出しごと)。譲る所は台本の行頭と外部の待ちだけ。cmp・hsync・tar・fsck は外部コマンド。`rm -r` は無い (断る) | shell/cmd_output.h、cmd_script.c、sh_launch.inc、cmd_file.c |

## 2. 案の比較

| | 案 A | 案 B | 案 C (採る) |
|---|---|---|---|
| 譲る所 | `exec_cmd_interrupted()` の 51 か所全部 | 読み書きの KAPI の出口 (カーネル) | `copy_body` の読みの前と書きの切れ目だけ |
| 取消 | 新しい KAPI で印を読む | 印は結局要る | 今の `kbd_policy_action_read` で印を読む |
| 退ける理由 | 譲る所が後始末と確定の間 (閉じた後・確かめ・rename・破棄・mv の元の削除) にも入る | プログラムが頼んでいない切替 (POLICY_DEV §10) | — |
| 残る穴 | — | — | cat・dd・ls と外部の cmp・tar・hsync は終わるまで窓が止まる (終わった後の Ctrl+C で sh は消えない) |

## 3. 規則 (採否 §2 のまま)

**R1 譲る所**
- `copy_body` の読みの前と、書きの切れ目 (`pos` > 0) だけに足す。端末の時だけ、tick に 1 回。`script_yield_gui` を sh_policy.inc へ移して共用する。
- 書きは端末の時だけ 1 回 `capacity` までに切る。台本の行頭の譲りと外部の待ちの譲りは今のまま。`exec_cmd_interrupted()` と出力マクロは譲らない。
**R2 印 (カーネル)**
- launch.c に `static u8 g_intr_receiver[APP_SLOT_COUNT], g_intr_pending[APP_SLOT_COUNT];`。口は launch.h に `int launch_intr_read(int id);` の 1 本: ID が 2〜5 でないか `con_sink_is_enabled()` が 0 なら 0。それ以外は受け手の旗を立て、印が在れば降ろして 1、無ければ 0。`launch_init` で全部を、`launch_owner_exit` では `id_ok` の直後 (要求表を見る前) にその ID の 2 つを 0 にする。
- `input_provider_action_read` は GUI の子から呼ばれたら受け手の旗を立て、印が在れば降ろして INTERRUPT を 1 件返す。無ければ今の道。
- sh は端末の時、`sh_terminal_input` を決めた直後 (最初の park より前) に 1 回呼ぶ。
**R3 `launch_cancel` (RUNNING の時)**
- 連鎖の末尾から見て最初の受け手 t を探す。居なければ今のまま KILL。
- 居れば t に印を立て、注入リングを捨てる (`kbd_inject_discard`)。t が `APP_STATE_WAIT_KEY` なら、起こすために ESC を 1 バイト入れる。表は RUNNING のまま。
- **戻り値はどちらも 0。** 1・2 の戻り値は作らない。
**R4 印の寿命 (sh)**: 「印は、端末で打った 1 行の実行が終わるまで立ったまま。次の 1 行の始まりで消す」
- 消すのは `execute_command` の入口で `g_exec_depth == 0` の時だけ (`sh_refused_flag` と同じ所)。カーネルの印も 1 回読んで捨て、`sh_interrupted = 0`。`sh_run_builtin` では消さない (端末の時)。
- `exec_cmd_interrupted()` は、端末の時は `sh_command_active` に関係なく読む。立った後は読み直さない。
- 立っていたら 130 で戻る所は 4 つ: 端末の `sh_run_builtin` の前と後、`execute_command_line` の入口 (入れ子の時。`if`・`time`・台本の行)、パイプの段の輪の `sh_refused_peek()` の隣 (次の段の `> file` を開く前)、台本の行頭の譲りの直後。
- 「立っている間は譲らない」は別の旗にしない。中断の後の道に譲る所が無いので成り立つ。例外は R5 の待ちだけ。
**R5 外部の待ち (`sh_launch`)**
- `sys_yield` の後に印を見る。立っていて未送なら自分の token で `launch_cancel`。0 なら送済み、AGAIN なら次の周で出し直す。
- 必ず `launch_poll` で DONE を受けてから抜ける。印が立っていたら `EXEC_KIND_ABORTED` (子が先に終わっていても 130)。表示はコンソールと同じ `[Interrupted]`。
**R6 鍵待ち (U-1 が (a) の時)**
- 印と ESC の両方が届く。行の編集は ESC で行を消し、印は次の行の始まりで消える。`ask` と `yes` の確認は ESC を捨てて輪の頭で印を読み、130 / 取消で抜ける。`yes` まで打った後でも承認にならない。
- **(b) だった時に変わるのは 1 つ**: t が WAIT_KEY なら印と ESC の代わりに今の KILL (`ask`・`yes` の待ちでも sh ごと終わる)。
**R7 端末**
- 取消の時は必ず `self.paste.clear()`。
- `Armed` の時に poll が RUNNING を返したら `Cancel::No` へ戻す (次の Ctrl+C を受ける)。KILL の時は PENDING → DONE と進むので混ざらない。
**R8 窓を閉じる・GUI の終了**: 今のまま (孤児の KILL)。待ちも再送も足さない。cp の途中で閉じると CTRL+STOP と同じく途中のファイルが残る事を手引きに 1 行書く。mv の元は残る。

### 3-1. 規則と実コードの対応 (パスは sys/ と userland/ から)

| 規則 | 触る物 (関数・型) | する事 |
|---|---|---|
| R1 | userland/shell/sh_policy.inc `sh_yield_gui` (新設。cmd_script.c の `script_yield_gui` を移す。SHELL_AS_APP でなければ何もしない) | main.c に取り込まれる .inc なので static にせず、shell.h に宣言 (`exec_cmd_interrupted` と同じ形)。端末かどうかは中で見ない (台本の譲りを今のままにするため) |
| R1 | userland/shell/cmd_file.c `copy_body` | 輪の頭の `if (exec_cmd_interrupted()) return -1;` の**前**に `if (sh_terminal_input) sh_yield_gui();`。書きの輪は `if (pos && sh_terminal_input) sh_yield_gui();` を今の `if (pos && exec_cmd_interrupted()) return -1;` の前に置く。長さは `u32 part = used - pos; if (sh_terminal_input && part > capacity) part = capacity;` |
| R1 | userland/shell/shell.h の `#ifdef SHELL_AS_APP` | `#else` を足し、`#define sh_terminal_input 0` と `#define sh_yield_gui() ((void)0)` を置く (常駐シェルには `sh_terminal_input` が無い)。cmd_file.c・main.c・sh_policy.inc の足す行には `#ifdef` を書かない |
| R1 | userland/shell/cmd_script.c `script_exec` の輪 | 呼び先を `sh_yield_gui()` に。直後に R4 の 4 つ目 |
| R2 | sys/kern/exec/launch.c `g_intr_receiver`・`g_intr_pending`・`launch_intr_read` (新設)、`launch_init`、`launch_owner_exit`、launch.h | 上の R2 の 1 行目のとおり。appslot.c・h は触らない |
| R2 | sys/kapi/input_policy_provider.c `input_provider_action_read` | `current_caller` と `appslot_cur()` の確かめの後、`if (max && launch_intr_read((int)caller.owner)) { *out = (KbdPolicyAction){ .action = KBD_POLICY_ACTION_INTERRUPT }; return 1; }`。続けて今の `ikm_policy_action_read` (sh には BUSY が返り、今も無視している) |
| R2 | userland/shell/sh_policy.inc `sh_enter_prompt` の成功の戻りの前 | 端末の時に `exec_cmd_interrupted()` を 1 回。main.c から `sh_terminal_input` の直後に呼ばれる。main.c のその並びは変異 `terminal_late` の目印なので動かさない |
| R3 | sys/kern/exec/launch.c `launch_cancel` の RUNNING の枝 | `launch_chain(r->child, …)` を末尾から見て `if (g_intr_receiver[chain[i]])`。居れば `g_intr_pending[t] = 1` → `kbd_inject_discard()` → `appslot_state(t) == APP_STATE_WAIT_KEY` なら `kbd_inject` で 0x1B を 1 バイト (呼び手の端末が読み手なので通る、kbd_inject.c) → 0。居なければ今の 3 行 |
| R4 | userland/shell/sh_policy.inc `exec_cmd_interrupted` | 端末の時は `sh_command_active` を見ずに、`sh_interrupted` が 0 の間だけ読む |
| R4 | userland/shell/sh_policy.inc `sh_interrupt_reset` (新設、static) と userland/shell/main.c `execute_command` | `if (g_exec_depth == 0) sh_refused_flag = 0;` の次の行で、端末かつ深さ 0 の時に呼ぶ (1 回読んで捨て、`sh_interrupted = 0`) |
| R4 (1) | userland/shell/sh_policy.inc `sh_run_builtin` の `if (sh_terminal_input) return handler(argc, argv);` | 前で立っていれば 130、`handler` の後で立っていれば 130 (コンソールの枝と同じく `sh_exit_flag = 0`)。変異 `terminal_begin` の目印の行 |
| R4 (2) | userland/shell/main.c `execute_command_line` の入口 | この関数の中では `g_exec_depth` は足した後なので、入れ子は `g_exec_depth > 1` |
| R4 (3) | userland/shell/main.c `execute_command_line` のパイプの段の輪 | `sh_refused_peek()` の行の隣に、端末で立っていれば `status = SH_STATUS_ABORTED; break;` |
| R4 (4) | userland/shell/cmd_script.c `script_exec` | 立っていれば `status = SH_STATUS_ABORTED` で輪を抜ける |
| R5 | userland/shell/sh_launch.inc `sh_launch` の待ちの輪 | `sys_yield` の後に `exec_cmd_interrupted()`。未送の旗は関数の中の変数。DONE の枝で立っていれば `sh_launch_kind = EXEC_KIND_ABORTED`。表示は今の `run_cmd_report` (sh_exec.inc) が出す。順は `sys_yield` → `if (!sent && exec_cmd_interrupted() && g_api->launch_cancel(token) == 0) sent = 1;` → 今の `launch_poll`。0 以外 (AGAIN・STALE) は何もせず次の poll に任せる。DONE で印が立っている時も戻り値は今の `EXEC_SUCCESS` のまま、`sh_launch_kind` だけを変える |
| R6 | userland/shell/cmd_script.c `cmd_ask`、cmd_hdprep.c `sh_ask_yes`、ui.c の行の編集 | **変更なし**。どちらの輪も頭で `exec_cmd_interrupted()` を読み、0x20 未満を捨てる。R4 の「関係なく読む」だけで規則を満たす |
| R7 | userland/rust/t5a_display/src/launch.rs `Attach::poll` の `Phase::Running` の枝、guest.rs `escape` | `Armed` なら `Cancel::No` にして `Step::Redraw`。`escape` で `launch_cancel` を出す所に `self.paste.clear()` |
| R8 | 手引き (置き場は PM) | 文だけ |

### 3-2. 利用者から見た動き (端末の中。コンソールは変えない)

| 場面 | 今 | この設計 |
|---|---|---|
| cp・mv の途中で Ctrl+C・ESC | 終わるまで効かず、その後 sh ごと終わる | 1 単位で止まり sh は残る。`$?` は 130。宛先は 3 通り: 新規 = 消える / 一時名で置き換え = 元のまま・`~R*.TMP` 無し / 直接の上書き = 途中まで残る (コンソールと同じ) |
| sh から起動した外部コマンド (sleep・mucom play・less) | sh ごと終わる | 外部コマンドだけ止まる。`[Interrupted]` と 130 (コンソールと同じ)。台本の次の行は走らない |
| sh の行の入力中、`ask`・`yes` の待ち | sh ごと終わる | 行が消える / 取消で抜ける。sh は残る (U-1 の (a)) |
| cmp・cksum・md5sum・sha256sum・tar・hsync | 窓が止まる | 読みの合間に窓を移れる。移った先だけが進み、端末の仕事は戻るまで止まる。Ctrl+C・ESC で外部コマンドだけ止まり、表示は `[Interrupted]`、終了値は 130。tar x は書きかけが残り、hsync の一時名は再実行で掃除する |
| cat・dd・ls | 終わるまで窓が止まり、その後 sh ごと終わる | 終わるまで窓が止まるのは同じ。終わった後に sh は残り、打った行の残りは 130 で止まる |
| 端末から直に起動したプログラム、CTRL+STOP、窓を閉じる | — | 今と同じ |

### 3-3. 段 2 の譲り方

- sh と外部コマンドは CRT の `os32_yield_tick` を使う。前回の復帰と同じ tick なら戻り、違えば `sys_yield` から戻った後に tick を読み直す。外部コマンドはコンソールでも同じ関数を使う。
- cmp・cksum・md5sum・sha256sum だけ `read` と `_read` の入口で譲る。両機種の cmp は newlib の `_read_r` から `read` を呼ぶ。
- tar は読みの前とパスの処理の入口で譲る。一覧は端末の 8 KiB のバッファをあふれさせないよう、約 1 KiB ごとにも tick を待たずに譲る。
- hsync は辞書停止前の目録の分割読み、比較・手元の CRC・写し・読戻しで譲る。辞書停止中、直接上書き、最後の再確認から改名・同期・後始末までは譲らない。

## 4. 譲る頻度と費用
- 単位は `capacity` = 128 KiB (取れなければ 64 KiB。`cp -r` は 64 KiB)。HDD → HDD で約 0.12 秒、LAN → HDD で約 0.09 秒 (RA266.md の 1.05・1.50 MB/s から)、FD は約 4 秒 (DECISIONS U122 の文。実測の表は見つからない)。
- 譲りは tick に 1 回まで。1 回の値段は測っていない。受入で端末の cp の時間を前後で比べる (ホストの時計)。
- 段 1 の cp はコンソールで `sh_terminal_input` が 0 で、足した行は比較だけ。書きを切るのも端末の時だけ。FD の単位は変えない。

## 5. `copy_body` で譲っている間に起きる事
- ほかの窓が同じファイル・区画に触る、同じ宛先を 2 か所から書く: 今のファイラの写し (周ごとに進む) とエディタの間と同じ扱いで、足さない。同一性の確認もしない。
- umount: 開いた FD が在れば BUSY (vfs.c)。強い umount は FD を失効させ、cp は書きの失敗として片付ける。
- リダイレクト: 標準 FD の表は ID ごとの枠に入れ替わる (appslot.c)。`cp … > log` の途中にほかのアプリの出力は混ざらない。
- 借りた 1 MiB (U122): 空きが 5 MiB 以上の時だけ借りる。足りなければ後から起動する側が今の「メモリ不足」で断られる。KILL の時は sh の回収で返る。
- 端末の窓を閉じる: R8。もう 1 枚の端末の cp: 起きない。

## 6. 両機種
触るのは共通のソースだけ。文言は増やさない。PowerMac の GUI の受入は段 G で同じ手順とし、持越し台帳に 1 行立てる。

## 7. 段・変更・検査

| 段 | ファイル | 目安 |
|---|---|---|
| 1-K | sys/kern/exec/launch.c・launch.h、sys/kapi/input_policy_provider.c、docs/KAPI_SPEC.md | 約 40 行 |
| 1-S | userland/shell/sh_policy.inc、shell.h、main.c、sh_launch.inc、cmd_script.c、cmd_file.c | 約 40 行 (R6 が変更なしなので減る見込み) |
| 1-T | t5a_display/src/launch.rs、guest.rs | 約 10 行 |
| 2-A・2-B | CRT・sh・cmp・照合コマンド・tar・hsync (§3-3)、ファイラの書き込みも最大 128 KiB | 1 候補 |

段 1 は 1 つの候補。sdk/kapi.json と生成物は変えない (版上げが要るかは PM が確かめる)。

**触る既存の検査** (tests/registry.toml の sources と変異から引いた)
- `input_shell_policy` (sh_policy.inc・main.c・sh_launch.inc): expect の「組込は世代なし」は残り、印の項を足す。変異 `terminal_begin` の目印 (`if (sh_terminal_input) return handler(argc, argv);`) は R4 (1) で書き換わるので直す。`terminal_late`・`terminal_unset`・`skip_end`・`keep_outer_remote_generation`・`ignore_begin_error` の目印は動かさない。
- `input_exec_command` (cmd_file.c・sh_policy.inc・main.c・sh_launch.inc): 変異 `ex_omit_copy` の目印は `if (exec_cmd_interrupted()) return -1;\n        u32 room =` の 2 行。譲りの行をその前に置けば動かない。`ex_exit_shell` の目印も動かさない。模型 tests/support/fixtures/input_policy/command.c に `sh_terminal_input` と `sh_yield_gui` を足す。
- `bootcfg` (cmd_script.c を組む。模型 tests/support/fixtures/bootcfg/shell.c)、`ppc_bulk_vfs` (cmd_file.c): `sh_yield_gui` の模型が要るかを確かめる。
- `term_host` (launch.rs): `Armed` が RUNNING で残る前提の試験が在れば直す。
- `input_policy_abi`・`input_exec_entry`・`input_exec_boundary` (input_policy_provider.c): 変異の目印は `key_read` と `registered_caller` の行で、動かさない。
- `gfx2_layer_park` (launch.c): 模型が要るかを確かめる (「確定」の 2)。ほかに差分で選ばれる物は os32-touched-checks で引く。

**足す検査** (期待の出所はこの設計の §3 の R2〜R7)
- `launch_intr` (新設、ホスト。`kbd_inject_fifo` の台と同じ組み方で launch.c と kbd_inject.c の実物を使う): `launch_report` より前の登録が効く / 受け手なし = KILL / 入れ子はいちばん深い sh / 印は 1 回だけ読める / WAIT_KEY の時だけ ESC / リングが捨てられる / 枠の退場で消える。
- `input_shell_policy` に: パイプの次の段の `> file` を開かない / 台本の外部コマンドの次の行へ進まない / `if`・`time` の中 / 前の行の印が次の内蔵・外部を止めない / AGAIN の後の再送 / DONE の先着で 130 / `ask` と、`yes` を打った後の取消。
- `term_host` に: 取消で貼り付けの残りが消える / Armed + RUNNING で次の Ctrl+C が通る。

**変異 2 本と目印の場所**
- (a) sys/kern/exec/launch.c `launch_cancel` の、受け手を探す輪の `if (g_intr_receiver[chain[i]])` を偽にする (受け手が居ても KILL を積む) → `launch_intr` が `receiver was killed`。
- (b) userland/shell/main.c `execute_command` の `if (g_exec_depth == 0) sh_interrupt_reset();` の行を消す → `input_shell_policy` が `stale interrupt cancelled next line`。

## 8. 受入
NP21/W の GUI (端末 → `sh`):
- 1) 32 MB の cp を新規の宛先と既存の宛先で、Ctrl+C と ESC。新規は消え、既存は元のまま、`~R*.TMP` 無し、`$?` = 130、cd と変数が残る。 2) cp の間に窓を動かし、ファイラを開く。ファイラに移ると cp は止まり、端末に戻ると続く。端末の cp の時間を前後の版で比べる。
- 3) `sleep 60` に Ctrl+C。sh の中の sh でも同じ。 4) 台本 2 種 (cp を 3 行 / `sleep 60` の次に `echo x > f`)。止めた後に次の行が走らず f が出来ない。
- 5) 行の編集・`ask`・`yes` の確認で Ctrl+C (U-1 の返事に合わせる)。 6) 「cp」と「echo」の 2 行を貼り付け、cp を止めると echo が走らない。
- 7) 端末から直に `stop_loop` → 今と同じ。 8) 別 FS への mv を途中で止めると元が残る。

両機種: コンソールの cp の時間と Ctrl+C を前後で比べる (NP21/W と QEMU)。実機 Ra266 は 1・2 とコンソールの時間。PowerMac の GUI の 1〜8 は段 G。

## 9. 未決
無し。U-1 (端末の中の sh が鍵を待っている時の Ctrl+C・ESC) は (a) = 行の取消で sh は残る、とユーザーが決めた (DECISIONS U128)。

## 10. 作らない物
出力マクロと `exec_cmd_interrupted()` での譲り、CRT の譲り、窓を閉じる時の待ち、コピー中の同一性の確認、新しい KAPI、カーネルが注入のバイトを解釈する形、読み書きの KAPI の出口での自動の park、FD の単位の変更、cat・dd などの長い内蔵コマンドの譲り (要る場面が出たら輪に R1 の 1 行)、CTRL+STOP の変更。
直す文書: KAPI_SPEC の `launch_cancel` の行 (1828) と `kbd_policy_action_read` に「受け手が居る時」、GUI_SCROLL_DESIGN §2-2、DECISIONS U114 (2) (U-1 が (a) の時)。

## 確定 (2026-12-24、Opus の最終確認、PM が 6 点を反映)
- 「GUI の子」= ID が 1 でなく `con_sink_is_enabled()` (`launch_req` と同じ)。`kbd_inject_discard` はリング全部を捨ててよい (子の退場でも今そうしている)。回収が遅れた KILL で `Armed` が外れてもよい (もう 1 回押せば再送)。入れ子は `g_exec_depth > 1`。
- launch.c が `kbd_inject`・`kbd_inject_discard` を、input_policy_provider.c が `launch_intr_read` を新しく呼ぶ。この 2 つを組むホストの台 (`gfx2_layer_park`、tests/support/fixtures/input_policy/ の台など) に模型が要るかを確かめる。
- U-1 は (a) で実装した (DECISIONS U128)。
