# userland/shell — 設計 (GUI 端末の中の sh の対話)

> 状態: **現行 (2026-12-19)** — 出所: ~/os32-tmp/run/sh-gui-fix/DESIGN.final.md (astra 起草・sol レビュー・astra の r2・Opus のレビュー、DECISIONS U82)。中身は変えず写した。末尾の「確定」が本文より優先。

GUI の端末 (t5a_display) から起動した sh.bin が「sh: input policy error -17」で即終了する退行 (2026-11-29 の cb856015a から、NP21/W・実機で再現 2026-12-19) の直し。


## r1→r2 の変更

- P1-1 PowerMac の端末配下は非同期、CUI は同期を維持する。
- P1-2 子の sh に内部引数を引き継ぐ。
- P2-1 前景本人なら内部引数を無視する。
- P2-2 C-GUI 受入像に限って端末と起動権限付き sh を収録する。
- P2-3 実際の main から profile 前の初期化と順序を検査する。
- P2-4 shell.h を入力に持つ7検査を追加する。
- P2-5 受入像の追加容量とビルド時間を別計上する。

## 1. 実物の確認

12 月 19 日の req362 と Ra266 の観測は依頼による。今回はソースを照合した。
owner-start id=3 → owner-exit pages=213 leftover=0 だけでは終了値も発生行も読めない。
以下、C の短いファイル名は userland/shell/、端末の Rust は userland/rust/t5a_display/src/。
同じ診断のうち、**案内の後、最初の sh> の前に終了値 1 を立てるのは ui.c:675–676 → 937–940**。

1. main.c:141–147 → sh_policy.inc:4–12 の LINE_EDIT は案内より先。登録世代が合えば
   前景外でも通る（`sys/kapi/input_policy_provider.c`、`sys/input/input_context.c`）。
2. ui.c:600–645 の案内と両 profile の処理中も、組み込みなら sh_policy.inc:47–68 で
   begin が BUSY となり同文を出し得る。これはそのコマンドの失敗。直接ループを抜けない。
   profile の内容は未採取なので、画面の一行だけから他の発生がなかったとは断定しない。
3. ui.c:673–679 は終了印がなければ ACTION を要求し、成功か NOSYS の時だけ表示へ進む。
   provider:82–95 で前景 snapshot がないか owner が違えば -17。端末が前面なら後者。
   restore lock より先に返る。待機失敗と BYTE 復帰失敗（ui.c:688–691,908–910）は表示後。
   main.c:147 が終了値を返す。値は shell.h:79、`sdk/include/os32/os32_kapi_shared.h`。

prompt.rs:47–49,411–435 の sh は /usr/bin/sh.bin → /bin/sh.bin、絶対パスはそのまま。
guest.rs:304–337 が要求し、`userland/gshell/src/lib.rs` の WM が起動する。
`sys/kern/exec/exec_launch.inc` と exec_entry_commit.inc:10–14,35–48 で一般の子は
RUNNING、GUI 中は前景にしない。条件は呼出側にあり、input_context.c:137–142 は適用だけ。
同 multiapp.rs:1247–1259 と `sys/kern/av_focus.c` は可視窓を選ぶ。sh に窓はない。
guest.rs:91–97,551–559,774–856 の端末は出力の読者として文字・改行・BS を注入する。
`sys/kern/kbd_inject.c` は読者とその子の経路を区別する。
従って、前景外という事実だけでは端末から注入を受けられる証明にならない。

11 月 7 日の比較点 2271e7c23 の ui.c:23,658 は直接 kbd_getkey で待った。
f0cff7517 の owner 登録、6b66581cd の編集文脈・組み込み世代に続き、
11 月 29 日 cb856015a が両シェルに配送切替と Action poll を導入し、終了条件を加えた。
docs/design/`userland/shell/sh_redraw.md` と sh_launch.md:6 が想定する端末内の対話を戻す。
### x86 との比べ

|項目|PC-98|PowerMac|
|---|---|---|
|ポリシー初期化（sys/platform/ 以下）|pc98/input_keymap.c:22|powermac/input_keymap_backend.c:18|
|GUI のバイト入力|pc98/input/kbd.c:392–402,444–446|powermac/input_boot.c:14–43,66–78|
|端末からの期待|sh → tick → exit → 端末|同じ。共通の ui.c と sh_policy.inc で直す|
|現行像の差|`build/programs.mk` に端末あり|`build/targets/ppc-powermac.mk` の GUI 受入用追加は gshell のみ|

依頼の想定との差は 1 件。PowerMac で同じ端末を起動できる標準構成を確認できない。
build/ppc-ram-root.json にも端末の記載なし。同条件なら同じ前景判定で止まるが実機再現は未確認。
`userland/ppc/sh/profile.h` は組み込みを絞り、外部起動は同期（sh_launch.inc:132–135）。
GUI アプリの exec_run は exec.c:603–605 で拒否されるため、端末配下は要求表を使う。
tri は cmd_sys.c:723–732 の機種固有例。共通試験には cmd_base.c:314,326–329 の tick と exit を使う。
入力 HAL・WM・注入を共有したまま既存のシェル境界で揃える。端末の収録範囲は §6。
## 2. 案の比べと決定

|案|端末の打鍵と組み込み|CTRL+STOP|exit と復帰|
|---|---|---|---|
|A 起動時に識別（採用）|端末窓が受け、子が注入を読む。begin/end とも 0 回|従来の WM の宛先を維持|印で抜け、端末が DONE を消費|
|A ACTION の BUSY で代用|profile に間に合わず、別の Run や復帰中の BUSY も拾う。begin/end も別途迂回が要る|WM は維持|無関係の子が注入を待つと exit を打てない|
|B 前景を子へ移す|子の begin/end は可能だが可視窓の入力先とずれる。端末への配送と再選択の変更が必要|窓と入力先のどちらを止めるか再調整|正常・中断とも端末へ前景を戻してから次の打鍵|
|C provider を緩める|端末は受信できるが子向け Action は発生せず、下層の配送と begin/end も BUSY|WM の連鎖は残るが子の Action 中断を保証できない|現状の下層では exit まで届かない|

input_context.c:255–292 は配送・begin・end 全てに前景を要求し、配送変更は保留入力にも触る。
multiapp.rs:1293–1317 の通常窓では STOP park の本人優先、次に前面から要求連鎖の末尾。
端末 → sh なら sh を終了、端末 → sh → 外部の通常の子なら末尾だけを終了する。
GUI の組み込みに CUI の割込み世代は作らない。ESC は guest.rs:422–447,803 の取消のまま。
### 境目

端末の prompt.rs:447–456 で解決済みの最終成分だけを見る。ゲストの表示用の原行は変えない。
新設の内部引数を先頭へ置く。既存の Path の push と as_bytes は同 :353–365。

```rust
// command_line の let mut out = *path; の直後。既存の args 結合を続ける。
if path.as_bytes().rsplit(|&c| c == b'/').next()
    .is_some_and(|s| s.eq_ignore_ascii_case(b"sh.bin"))
    && !out.push(b" --gui-terminal") { return None; }
```

main.c:100,141–143 の引数処理で、案内引数の位置も合わせる。新設の印は sh の像ごとに 1 個。
shell.h:135 付近に同じ条件で extern int sh_terminal_input; を宣言する。

```c
#ifdef SHELL_AS_APP
int sh_terminal_input;  /* ファイル域、新設 */
#endif
/* main 内、sh_enter_prompt より前 */
#ifdef SHELL_AS_APP
u32 app, owner, generation;
sh_terminal_input = 0;
if (argc > 1 && str_eq(argv[1], "--gui-terminal")) {
    sh_terminal_input = g_api->caller_identity(&app, &owner, &generation) == 0
                        && g_api->av_focus_get() != (int)app;
    ++argv; --argc;
}
#endif
```

LINE_EDIT の登録確認は残す。ui.c:675 の代入だけを次の形にする（常駐は元の一文）。
```c
#ifdef SHELL_AS_APP
if (sh_terminal_input) rc = OS32_ERR_NOSYS;
else
#endif
    rc = input_policy_delivery_set(g_api, KBD_POLICY_DELIVERY_ACTION);
```
ここでの NOSYS は既存のローカル分岐用。実際のエラー値を上書きしない。
ui.c:23–46,677,685,908 の actions=0 で待ち、BYTE 復帰も不要。打鍵ごとの判定は増えない。
sh_policy.inc:30–34 の先頭に同じ ifdef で次の 1 行を置く。
`if (sh_terminal_input) return handler(argc, argv);`
sh_exec.inc:377 の共通入口なので profile・time の内側も同じ。active は 0 のまま、
sh_policy.inc:19–26 の Action 読みもない。通常は外側だけ成功した begin に end を 1 回。
この印は入力方式を指定するだけで、注入の資格を与えない。別名の実行ファイルは自動判定しない。

前景除外を別関数や別の状態に分けず、引数を消費する枝の代入だけで済ませる。引数だけでは
本人を判別できず、既存の2口は必要。av_focus_exec_enter が選ぶ app ID と比較する
（av_focus.c:51–59、kapi_generated.c:923–927）。owner は台帳用。印なしでは両方とも呼ばない。

### 子の起動

sh_launch.inc の sh_launch_nogui、sh_launch_name と要求・待機部を両機種でコンパイルする。
長さ・パイプ・リダイレクトの拒否後、SH_LAUNCH_SYNC の早期成功を !sh_terminal_input に限る。
sh_exec_result の sh_exec_sync_result 呼出にも同じ条件を加える。端末配下の全外部コマンドは
launch_req → sys_yield → launch_poll を通し、DONE はコード 0、FAILED は従来の種別を返す。

要求直前、印ありの親だけが元の cmdline の先頭語を末尾まで調べる（診断用64 B名は使わない）。
最終成分が ASCII 大小無視で sh.bin または裸の sh なら、語と残りの間に「 --gui-terminal」を
挿入して NUL ごと LAUNCH_CMDLINE_MAX の局所配列へ写す。元から先頭引数が同じなら重ねない。
他の候補は元の行を渡す。PATH 再試行ごとに元の引数から作り、親の入力方式を変えない。
## 3. 失敗の出口

- 編集上限 160 B、要求 255 B（prompt.rs:24–30）。追加 15 B と探索接頭辞・拡張子は収まる。
  結合不能なら None → guest.rs:324–328 で長さ診断、要求なし。引数配列の先頭側に印を置く
  （`sys/kern/exec/exec_argv.inc`）。sh が参照する既存の案内引数を保持する。
  子の要求も追加後の長さが LAUNCH_CMDLINE_MAX 以上なら既存の sh_refuse と EXEC_ERR_GENERAL で戻し、送らない。
- 未発見・CUI 専用・要求表満杯・起動時の確保失敗は guest.rs:304–356,361–410 の既存表示と復帰。
- context 設定異常は案内前に 1。通常の配送・begin/end の BUSY を握り潰さず、NOSYS は従来通り。
- profile の exit は初回表示前に終了。
  exit N は main.c:53–78,147 の値を返す。窓切替で印を変えず、再選択後も同じ入力を使う。
- 端末と sh を同時配備する。旧端末から新 sh には印が付かず、旧 sh も修正されない。
  CUI の明示指定は消費して通常配送と begin/end を保つ。端末のない Run から指定する用途は対象外。
## 4. ファイルごとの変更と大きさ

|段|変更（既存ファイル）|概算|
|---|---|---|
|1 端末|prompt.rs の要求組立と単体試験。guest.rs は既存の呼出を利用|製品 4 行、試験 20 行|
|2 sh|main.c に印と初期化、shell.h に宣言、ui.c に配送選択、sh_policy.inc に対の迂回|各 7、3、4、3 行|
|3 検査|tests/support/fixtures/input_policy/{prompt,shell}.c と tests/registry.toml|各 30、25、12 行|
|2 子起動|sh_launch.inc の分岐と引数継承、main.c は上記概算に約5行追加|約30行|
|3 統合試験|shell.c の main 用スタブ、起動要求の記録と変異|約70行|
|4 受入像|build/ppc-user.mk と build/targets/ppc-powermac.mk（§6）|約30行と2行|

1 と 2 は並行可。3、4 と統合して概算1〜2日。新規翻訳単位なし。
## 5. 受入と試験・変異

- 1 は Rust の既存試験（prompt.rs:882 以下）に裸名、拡張子付き、絶対パス、引数保持、別名、
  非 sh、長さ超過を追加。印の削除と無条件付加で失敗させる。端末の表示行に印を出さない。
- shell.c が include する実 main を呼ぶ。登録・環境初期化・出力をスタブ化し、印の初期値は毎回期待の逆にする。
  context_set の時点と shell_run 入口の両方で印を記録し、後者で最初の profile 相当の help を
  run_cmd_internal へ渡す。別 app 前景＋印なら begin が BUSY の設定でも実行成功、案内引数も保持。
  印なしと本人前景＋印は通常配送・begin/end を確認。app と owner は異なる値にする。
  代入削除、sh_enter_prompt 後への移動、本人比較削除を各々検出する。
- sh_launch の要求文字列と同期呼出数を記録。子 sh のパス・引数・既存印・長さ境界と非 sh を照合。
  SH_LAUNCH_SYNC 有無で端末配下の同期0回、PowerMac CUI で同期1回を確認。継承削除と同期固定で失敗。
- shell.c は begin が BUSY を返す設定で印ありの入れ子と exit を実行し、handler の結果・終了印と
  begin/end/read 各 0 回を照合。迂回削除で失敗。印なしの拒否、世代の対、NOSYS を維持。
- prompt.c:16,204–249 は app 用に印の実体を用意。配送呼出を数え、kbd_getkey から tick と
  exit の各 CR 終端を順に返す。実編集ループで 2 行を照合し終了印を立てる。配送・poll は 0 回。
  ACTION 強制で失敗。印なしで配送 BUSY なら表示前に 1、profile 終了なら待機なしも照合。
- 完了基準は上の正常・変異、両機種ビルド、次の GUI と CUI の全手順合格。未配備の項目は別記。
## 5b. 受入の 4 欄

1. PC-98 は make all（`build/programs.mk`）で userland/sh.bin と userland/diag/t5a_display.bin。
   PowerMac は make ARCH=ppc PLATFORM=powermac all と同指定の sh。`build/ppc-user.mk` の
   build/out/ppc-user/sh.bin（既定）。両機種の常駐 shell.bin に印を入れない。
2. 通常は §5c と src_owner、build_sources、include_layers、link_layers。変更検査は
   python3 -B -m tests.infra.ci run --check 各ID --mutate。既知4本の小計312秒に
   ビルド・変異・層検査を加える。週次専用 link-sh は PM が pc98emu で実施。追加所要は未測定。
3. PM は req362 と同条件の NP21/W 用 NHD に同一候補の両 bin を /usr/bin に配備し、gshell から
   t5a_display.bin → sh → sh> → tick → sh> → exit → > で再入力。PC-98 は tri modes も試す。
   profile 組み込みと exit 7、窓往復、再起動後 CTRL+STOP、外部の子を止め sh に戻る場合も分ける。
   両機種で sh → sh → tick → exit → 親で tick → exit → 端末も確認。CUI は内部引数付きでも比較。
   CUI 常駐と直起動 sh で文字・BS・取消・長い組み込みの中断と次の入力を比較。画面、SHA、
   配備物のハッシュ、開始終了のシリアルを保存。PowerMac は §6 の構成で同じ共通操作を照合。
4. 両機種の一般像は text+bss ≤ 0x88000000 − 0x80100000 = 127 MiB、常駐は約 3.6 MiB ([SHELL_EXTENT_DESIGN](../../../decisions/mm/SHELL_EXTENT_DESIGN.md))
   （`sys/include/memmap.h`、exec_launch.inc:91–102、exec_image_map.inc:68–78）。
   sh の追加コードは概算1 KiB、BSS は PC-98 4 B、PowerMac 8 B（nogui 込み）、子要求用スタック最大1行分。端末の変更は概算1 KiB。
   PowerMac は同一条件の変更前 C-GUI 像に対して端末・sh 各 bin 全量（各2 KiB単位切上げ）と
   ISO 管理領域差を加算し、ISO と圧縮後の実サイズ差・配置上限までの残量を記録する。
   時間は端末 Cargo・リンク・両像化・root 再生成を含む同条件のクリーンビルド前後差を秒で別計上。
   暫定予算は追加4 MiB、300秒（未測定の見積り）。超過時は実測内訳を PM に報告。
   常駐、起動 FD のカーネル、MINIMAL、kdebug.bin の増分見込み 0。KAPI・ヒープ追加なし。
## 5c. 触る既存の検査と固定の一覧

|段・登録|入力と追従|
|---|---|
|1 端末|registry に prompt.rs の直接指定なし。t5a_display の Cargo 単体試験を別途実行|
|2–3 input_shell_prompt（6 秒）|ui.c と prompt.c。登録 4094–4117 の取消・EOF・halt の変異を保持し配送強制を追加|
|2–3 input_shell_policy（2 秒）|main.c と sh_policy.inc。4120–4139 の skip_end、ignore_begin_error 等の置換元を保ち迂回削除を追加|
|2 input_policy_abi（145 秒）|3434 以下、常駐 legacy_shell.c の NOSYS と ime_getkey は変更なし|
|2 input_exec_command（159 秒）|4406 以下、停止・終了印の変異 ex_exit_shell の置換元を保持|
|2 ppc_ata_guest|632 以下、main.c を読む。引数と登録の既存部分を保持し週次 link-sh（690 秒）を PM が確認|
|2 shell.h|input_rshell_repeat、shell_format、pc98_loop_mount、pc98_loop_mount_regress、hdprep_default、hdprep_pc98、input_kbd_diag|
|4 PowerMac|両 mk を入力にする登録を変更検査の選択結果で追加し、週次専用は PM に列挙|


両 shell 検査の spec は INPUT_HAL_DESIGN §10.4。端末例外を expect に明記し、sources に不足する
shell.h と fixture を補う。通常 pc98、週次 link-sh で resident と sh を各々 QEMU で走らせる。
## 6. PowerMac の受入像（PM 決定、未決なし）

PPC_C_GUI=1 の KB_GUI_BINS に gshell.bin と並べて $(KB_SH_OUT)/c-gui/term.bin と
同ディレクトリの sh.bin を追加。ROOT_BINS → ram-root.mk の --bin で /bin/term.bin、
/bin/sh.bin に配置する（ISO 8.3）。製品の既定リスト・通常 sh.bin の規則には加えない。

build/ppc-user.mk で userland/rust の cargo build --release -p t5a_display を PPC_CLIENT_LIB
と同じ PowerPC JSON、SDK_TARGET、stamp、専用 target-dir で実行。通常アプリの PPC_USER_LINK で
PPC_USER_CRT、libt5a_display.a（GUI stub 込み）、PPC_GFX2、PPC_USER_LIBS の順でリンクし、
objcopy -O binary 後 mkos32x.py に --target、--elf、--launcher を渡す。
受入専用 sh.bin は既存 sh.raw と sh.elf から同じ stack 65536、heap 131072 に --launcher を追加。
両ヘッダの権限と root の配置、製品像に追加がないことを検査する。

PM は C-GUI の gshell から /bin/term.bin を開き、§5b の sh → tick → exit と再入力、
入れ子の復帰を画面・シリアルで確認する。両 ABI の fixture 合格だけでは GUI 実操作は未合格。

## 確定 (2026-12-19、U82: sol のレビュー REVIEW.r1.md → astra の r2 → 4 段目 Opus ~/os32-tmp/run/sh-gui-fix-opus/REVIEW.md、PM が反映。本文と食い違う所はこの節を優先)
- O-1 (Opus S1): 子の sh への内部引数の引き継ぎは、try_exec (userland/shell/sh_exec.inc) で bin_path を写した直後に「 --gui-terminal」を足し、try_exec_len の上限で長さを一度だけ確かめる。sh_launch の中で起動の行を写し直す形と、二重の長さの確かめはやめる。
- O-2 (Opus S2): 「元から同じ印があれば重ねない」と「裸の sh」との照合を削る。最終成分が sh.bin かの比べだけを残す。§5 の試験の「既存の印」「裸名」の場合も削る。
- O-3 (Opus S3、PM 決定で削る): 「前景の本人なら内部引数を無視する」(caller_identity・av_focus_get の確かめ、その試験の組み合わせと変異、§5b の「CUI は内部引数付きでも比較」) を削る。利用者が CUI で内部引数を自分で打った時の害は「組み込みが CTRL+STOP で止まらない」だけで、U79 のシンプルさを採る。
- O-4 (Opus S4): §2 末尾の言い回しを「印なしは従来どおり begin/end の対」にする。
- PM 決定 (r1 の未決): PowerMac は C-GUI の受入像に端末と sh を収録し、同じ操作で受け入れる。製品の像には足さない。
- PM 決定 (2026-12-19、NP21/W 依頼 364): §6 の「PM は C-GUI の gshell から /bin/term.bin を開き」は今の C-GUI の受入像 (自動の probe 専用) ではできない。PowerMac の GUI の実操作は製品 HDD まで持ち越した。
- PM 決定 (2026-12-24): 試しの像から term.bin と sh.bin を外した。端末は GUI の共有ライブラリが要り、当時の PowerMac には無くて起動できず、像も 1 MiB の枠を越えたため。§6 の収録はこれで置き換える。端末は製品の HDD の荷物に入れる (PowerMac の GUI の共有ライブラリの段 G2)。
- 前提外: caller_identity の失敗、印のない古い端末と新しい sh の混在配備、gshell の Run から窓なしで起こした sh (今のまま -17、対象外)。

2026-12-24、製品 CD の Normal を導入した mac99 7450・7400 の端末で §5b の sh・tick・exit、再入力、入れ子からの復帰を確認した。証拠は `~/os32-tmp/run/ppc-gui-g2/work/final/{7450,7400}/hd/` の return・resumed・end の PNG と端末出力。
