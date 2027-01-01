# os32gui の部品を追加のライブラリに置き、アプリが使う時に載せる — 確定稿 (枠なし、2026-12-27)

> 出所: PM の作業置き場 `~/os32-tmp/run/guilib/DESIGN.final.md` (2026-12-27 確定)
> 状態: **現行 (2026-12-27)** — GUI の追加の部品を、アプリが使う時に載せる共有ライブラリに置く設計 (確定)。実装はまだ (段 1a から)

経路: 枠の版の確定稿 → ユーザー「Cの方向性でfableに再設計させて」→ fable の r3 → Opus 2 人と sol のレビュー → 別の Opus の採否 → PM。
前提: シングルタスク、前の版との互換は考えない (U152)、両機種を同じ候補で (U146)。**KAPI の口は変えない。** `exec/` は sys/kern/exec/。増分は見込みで、各段の map で測る。
言葉: 「載せる」= ファイルから読んで原本を作る、「当てる」= 原本の番地を書き直す、「張る」= アプリの番地空間に見せる。

## 0. 利用者から見て何が変わるか
1. ファイラの右クリックメニューが窓の外にも出て、Start と同じ見た目・キー操作になる。
2. エディタの「開く」「名前を付けて保存」がフォルダを選べる同じ窓になり、同じ名前なら上書きを聞く。
3. メニューとファイルの窓は、使うアプリを開いた時だけメモリに載り、最後の 1 本が終わると戻る。音も同じ。
4. 共有ライブラリの 1 MB の制限と、本数の上限が無くなる。

## 1. 置き方
**アプリの領域の上端 0x90000000 から下へ、64 KB 境で詰める。アプリのスタックは、自分が宣言したライブラリの一番低い先頭のすぐ下。**
- 表は番地の高い順の 1 本。`top=0x90000000` から `base=(top-大きさ)&~0xFFFF`。次の物の終わり以上なら決まり、駄目なら `top=次の物の base`。`0x88000000+64 KB+1 頁+16 KB` を割れば NOMEM。大きさは text+data+BSS のページ単位。
- 今の大きさなら両機種とも GUI 0x8FFC0000、音 0x8FFA0000。ページ表は増えない。
- 当たらない保証: アプリの物は `stack_top` より下。張るのは exec の時に自分の宣言分だけ。appmem は変えない。
- 基本の GUI も同じ道で起動時に載せて常駐。1 MB の帯は無くす。アプリの先頭 0x80100000 と配置の世代 4 は同じ。shlib_protocol は 3→4 (1b)。

## 2. 作り方・宣言・カーネルの表
**作る**: ld の先頭は `. = DEFINED(__os32_shlib_base) ? __os32_shlib_base : 0;`。番地 0 (製品) と 0x01000000 で 2 回リンクし、`mkshlib.py --alt <2 本目の raw>` に渡す。大きさが違う、または違うバイトが「0→1」以外なら止める。位置 (昇順) は、x86 が差の 1 つ前、PPC が差のバイト。比べるのは穴埋め前の raw。ヘッダの load_addr は 0。

**末尾の表** (LE、ファイルの 64+text_size から。アプリは `shlib_protocol≠0` の時だけ): `'OSLK'`・宣言の数・位置の数 (12 B)、宣言 32 B {名前 24、版、base の位置}、位置 4 B の列。ヘッダ 64 B は不変。

**当てる** (`shlib.c`、両機種同じ 1 関数): 位置 `off` ごとに、`off` と `off+1` のページを別々に引き、その機種の並びの u16 に `base>>16` を足す。`off > text_size-2` は INVALID。全部当てた後に今の先頭ページの検算 (:86-99) を行い、text を命令キャッシュへ公開 (:101)。私有の data は当てた後の原本から写す。

**宣言**: `os32_kapi_shared.h` に `OS32Import {char name[24]; u32 version; u32 base;}`。
- C: `static volatile OS32Import x __attribute__((section(".os32_imports"),aligned(4))) = {"libos32snd", 1, 0};`、読みは `x.base`。
- Rust: `#[link_section=".os32_imports"] static mut`、読みは `read_volatile(addr_of!(X.base))`。
- app.ld 2 本の `.data` の先頭に `. = ALIGN(4); __os32_imports_start = .; *(.os32_imports) __os32_imports_end = .;`。KEEP・used は付けない (使う物だけ残る)。app_sys.ld は変えない。
- mkos32x がこの区間から表を書き、1 件以上なら protocol を刻む。同じ名前が 2 件なら止める。旗 0x80・0x100、目印の記号 2 つ、`__os32_sound_image` は廃止。

**カーネルの表**: `struct shlib {next, name[24], base, version, text_pages, data_pages, users, resident, pages[]}` を kmalloc。口:
- `shlib_init()`: libos32gui を常駐で載せる。`shlib_reject_*` はこの時だけ書く。
- `shlib_acquire(名前, 版, cancelled, &lib, &why)`: 無ければ `/sys/lib/<名前>.shlib` を読む。版が違えば INVALID。失敗は、ページ・構造体・fd を返し、連なりに入れない。戻りは 0・INVALID (無い・形式・版)・NOMEM・GENERAL (STOP)、`why` は固定の英文。載せたら serial に `[shlib] 名前 先頭番地` を 1 行 (serial_gate_active なら出さない)。番地 − 先頭 = 記号の番地。
- `shlib_attach(as, lib)`: text、data の順に張る。1 枚目が張れたら users++。失敗は −1 を返すだけ (片付けない)。
- `shlib_addrspace_detach(as)`: 先頭ページが原本と一致する物だけ。text は `as_va_to_pa_read` が通る頁だけ外し、data を返して users--。空の PT は destroy が返すので `drop_empty_pt` は消す。
- `shlib_release_unused()`: 常駐でなく users==0 の物を全部返す。`shlib_read_page` の形は同じ。

**exec の順** (今の行に対して):
|位置|する事|失敗|
|-|-|-|
|入口|今の exec_launch を `exec_launch_image(…, &im)` に改名。新しい `exec_launch` は `im` を 0 で作って呼び、戻ったら kfree(im.items)→`shlib_release_unused()`。全部の出口がここを通る。im は setjmp の後に変えない|—|
|:196 の後|protocol≠0 なら、`resolved` を開き 64+text_size から表を読んで **閉じ**、1 件ずつ acquire。旧 :227-237 と exec_image_map.inc:95 は消す|下の「宣言の段の失敗」|
|:200|`stack_top` = 宣言の最小の base (無ければ 0x90000000)。`exec_stack_bytes` に渡す|INVALID|
|:238|data_pages の和を足す。PT は像・ヒープ・スタック・各ライブラリの区間が触る PDE の和|NOMEM|
|:322|宣言の順に `shlib_attach`|今の abort (teardown が detach する)|
|:363 の後、:364 の前|`app_store(ctx, load_base+位置, &base, 4)`|abort INVALID|
`exec_free_private` の detach の直後にも `shlib_release_unused()`。

**宣言の段の失敗** (`exec_launch_image` の中。片付けは入口の行のとおり外側)。開いた後の失敗は、どれも fd を閉じてから返す。`im.items` は外側が返す。`why` は 0 以外の全部の戻りで入れる (部品の無い像の口 exec_shlib.h:17 も):
- **表の形が悪い** (seek の失敗、短読、印が `'OSLK'` でない): 文なしで `EXEC_ERR_INVALID`。像の読み (exec_image.inc:7-22) と同じ扱いで、PATH は次を探す。
- **起動できない**: `Error loading <パス>: <why>` を 1 行 (今の :234 と同じ shell_print) 出し、**`EXEC_ERR_GENERAL`** を返す。
  - `resolved` を開けない (fd の枠が無い、vfs_fd.c:240): パスは `resolved`、why は `cannot open`。
  - 宣言の並びを確保できない: `resolved`、`out of memory`。
  - `shlib_acquire` が 0 以外 (INVALID・NOMEM・GENERAL のどれも): `/sys/lib/<名前>.shlib`、acquire の `why`。

GENERAL にする理由: 今ある種別で、どの入口でも探索が止まり、裸の名前とパス直指定では誰も文を足さない。INVALID は PATH が続き、NOMEM は GUI の端末の sh が文を足して 2 行になる。

「起動できない」の全部 (無い・版や形式の違い・NOMEM・STOP・open・確保) で同じ。
|入口|見える物|PATH|`$?`|根拠|
|-|-|-|-|-|
|CUI のシェル|上の 1 行だけ|止まる|126|exec.c:585、sh_exec.inc:317・444・354-365、main.c:55|
|GUI の端末の中の sh|同じ 1 行 (con_sink) だけ|止まる|126|sh_launch.inc:180・188|
|台本|同じ 1 行。次の行へ進む (STOP の時は台本も止まり 130)。`set -e` なら今の「行 N」の文で止まる|止まる|126|cmd_script.c:321|
|内蔵の `exec`|1 行の後に今の `exec: general error` (変えない)|探さない|126|cmd_mnt.c:212-236|
|GUI の端末のプロンプト|1 行の後に端末の `launch failed (-1)` (どの失敗にも今付く。変えない)|探さない|—|guest.rs:292・386|
|GUI からの起動|gshell の箱。文は言語別 (en `Launch failed (not found, not executable, or out of memory)`、ja「起動できません (見つからない、実行できない、メモリ不足のどれか)」)。1 行は con_sink に入る|—|—|lib.rs:511・589|

「表の形が悪い」は今の不正な像と同じ: 裸の名前なら次を探し、無ければシェルの「正しい実行ファイルではありません」1 行で 126。パス直指定は文なしで 126 (今と同じ)。

使用数 = 先頭ページを張った AS の数 (保留・park 中も)。待ちの列 (shlib.c:128-192) は消す。ポインタの許可は下限だけ MEM_EXEC_LOAD_ADDR に替える (上は exec.c:391 で足りる)。#PF は `[shlib band]` だけ消す。
**費用**: GUI の表は x86 2.2 KB・PPC 5.3 KB。BSS −1.5 KB。カーネル +0.5〜1 KB (見込み)。

|直す所|段|内容|
|-|-|-|
|shlib.ld 2 本、programs.mk:638・os32snd.mk・ppc-user.mk、mkshlib.py、gen_memmap.py の写し 5 行、shlib.c の load_image|1a|§2 の作る・表・当てる。ASSERT は外す|
|shlib.c・.h の残り、exec_shlib.h、absent/exec_shlib.c、exec_launch.inc、exec_image_map.inc、exec_finish.inc:46、exec.c:382|1b|上のとおり|
|memmap.h:365-380 (MEM_EXEC_LOAD_ADDR は 0x80100000 を直に)、paging.c:126・129・608、paging_app.c:174、paging_addrspace.inc:181、isr_handlers.c:423、cmd_sys.c:108|1b|帯を消す。監査は USER・RO・原本一致を残す|
|os32x_hdr.c・.h・.py、mkos32x.py、app.ld 2 本、sndl/stub.c (:10・:151)、gui/stub.c、stub.rs、export_table.rs:27、os32_sndl_table.h、kapi.json の shlib_protocol、gen_memmap.py:352・462・465|1b|宣言。生成物は作り直す|
|検査|1a|ppc_sndl_image.py:19、ppc_sndl_probe.py (リンクの番地と張る番地を分ける)、midi_abi.py:38、gfx2_draw_abi.py、gfx2_mpeg_export.py|
|検査|1b|ppc_sndl/layout.c・app.mk・app.c、ppc_sndl_exec.py・_probe.py、gfx2_draw_abi/loader.c・child.c・probe.rs:296、gfx2_mpeg_child.c:30、midi/abi.c、ring3_guard.c (ガードは `mem_stat(-1)` の guard_b、RO は宣言の base、error 7)|
|変異|1b|gfx2_force_gui・gfx2_detach_gui・gfx2_gui_only_flag・snd_gui_flag・snd_ppc_gui・_ring・_zero・snd_private_leak は付け直すか消す。文書は r3 のまま|

## 3. 追加の GUI ライブラリ `/sys/lib/libos32gui2.shlib`
メニューとファイルの窓の実体を持ち、アプリの番地空間で動く (gshell にも基本にも足さない)。
- 基本は、アプリと同じ包み (libos32gui_stub) で呼ぶ。追加の側は基本の表の解決だけを行い、基本の初期化 (KAPI 渡し・OP_INIT) はアプリの 1 回だけ。追加の入口 0 は自分の KAPI を入れる。
- **宣言 (段 2 で足す)**: ライブラリも `.os32_imports` を持てる。相手は常駐の物だけ (今は基本)。載せる時に原本の `base` へ書く。常駐でなければ INVALID。追加を使うアプリは基本も自分で宣言する。段 1 では、宣言を持つライブラリを断る。
- 入口 5 本: 初期化・`run`・`menu_open`・`file_dialog`・`result`。アプリは基本の `run` の代わりにこの `run` を呼ぶ。自分のハンドラ表を基本に渡し、部品の番号と確認の番号で自分の物を処理し、残りはアプリへ渡す。Quit・overflow・after_commit は全体へ。
- 開く口は番号 (メニューは 0x8000、ファイルの窓は 0x8001 で固定。WM は 1〜0x7FFF) を返して待たない。終わると `on_modal(番号, 結果)` を呼び、値は `result` で取る。
- 閉じる順: `show(false)` → 破棄 → 開いている印を消す → 同じハンドラの中で `on_modal` を 1 回。その中の `menu_open` は通る。メニューの結果は項目の番号 (取消は 0) で、`result` に値は無い。
- POPUP の窓あての事象は、on_raw も含めてアプリへ渡さない (app.rs:292)。
- 親は座標の変換にだけ使い、覚えない。親が先に破棄されても、閉じるまで動く。Quit では閉じない。開いたままアプリが終われば、窓は持ち主の回収で消え (wm.rs:801)、on_modal は呼ばない。

## 4. メニュー
小さい窓 (旗 `GUI_WF_POPUP` = 0x0010)。`menu_open(親の窓, 点, 項目 16 個まで)`、項目は {番号 1〜255、選べない・区切り線の旗、文言 44 バイト (43 + NUL)}。
- 戻り値は i32。成功は番号 0x8000。失敗は負の値をすぐ返し、on_modal・窓を残さない。項目が 0 個か 17 個以上、選べる項目が 1 つも無い: `OS32_ERR_INVAL`。メニューが開いている間: `OS32_ERR_FULL` (開いている物は変えない)。親が自分の窓でない、窓や面を作れない: 元のエラーのまま (wm.rs:1477・1494、window.rs:80-94)。
- 窓は隠して作り、面まで揃ってから `show(true)` (先に見せると、面の確保の失敗で親の焦点の枠が消えたままになる)。
- 点は `win_client_rect` で画面の座標に直して左上に置き、作業域をはみ出す分は WM がずらす。
- キー: 初めのカーソルと HOME は最初の選べる項目。↑↓ はその向きの次の選べる項目へ動き、無ければ動かない (回り込まない)。RETURN/SPACE で決定。ESC と ← で閉じる。ROLL UP は HOME と同じ、ROLL DOWN は最後の選べる項目へ。ほかのキーは捨てる。
- マウス: 選べる項目を左で押すと決定。選べない項目・区切り線・縁の左押下は何もしない (閉じず、カーソルも動かない)。右押下は内側でも閉じる (結果 0、Start と同じ、input.rs:867-872)。ポインタを動かしてもカーソルは動かない。外を押すと閉じ (結果 0)、その押下と離しはどこへも渡さない。
- 項目の決定・ESC・←・内側の右押下のほかに閉じるのは、POPUP あての Close (外の押下・ホイール) と Focus(out) だけ。全画面への切替では閉じない (戻ると描き直される)。
- 寸法 (1 行 18 px、縁 2 px)・カーソルの動き・行の当たり判定は `os32api::gui` の 1 つのソースを gshell の Start と使う。カーソルの関数は「選べるか」の判定を引数に取り、gshell は常に真を渡す (Start と窓メニューの動きは変えない)。
- 幅は max(160, 一番長い文言の幅 + 16) (startmenu.rs:52・803)。高さは 行数 × 18 + 4。最大 360 px なので文言は切らない。見た目は startmenu.rs:694-744 のカラーの側。文字は行の左 4・上 1、選べない項目は SHADOW。区切り線も 1 行 18 px を取り、中央に SHADOW の横線 1 本 (左右 4 px 空ける)。
- ファイラの自前のメニューは消す (自前の描画と、ホイールで閉じる行も)。今の項目 (空白・`..`・bin・禁止・印刷) と、右押しで選ぶ動きは保つ。
  - ファイラは開いている番号 (0 = 閉) を持ち、今の `menu_open` の 4 か所の判定 (filer/src/lib.rs:1257・1333・1354・1370) をこれに替えて残す。親あての押下・打鍵・選択は捨てる (開く前に溜まった分で、別のファイルが選ばれるため)。
  - `on_modal` の頭で番号がメニューの物なら、`modal_result` を呼ばず `pending` に触れず、印を消し、結果が 0 以外なら `invoke` して戻る。
  - `menu_open` が負なら、右押しの選択はそのままで `error(tr(m::MENU), code)`。文言 `menu` =「メニュー」/「Menu」を、公開の側の ja.po と en.po に足す。見える文は「メニュー: 失敗。空きがありません (-13)」。

**WM の側 (POPUP)**: 題も枠も描かずクライアント = 外形。最小の大きさを掛けない。タスクバーと窓の切替に入れない。最前面がこの窓の間は、外の押下 (左右) は Close を送って離しまで捨て、窓メニューと GRPH+ESC は無視し、キーは FEP に通さず、ホイールは Close を送って捨てる。判定は関数 1 本にして全部の道で使う。
GRPH などの近道は、`run_shortcut` の `startmenu::is_open()` の前の 1 塊で扱う: 最前面が POPUP なら、CTRL+ESC (Start) と GRPH+f･4 (閉じる) は Close を送るだけ、窓の切替は通し、残り (窓メニュー・GRPH+ESC など) は無視する。旗に HAS_CLOSE は足さない。

## 5. ファイルの窓
普通の窓に基本の部品 (一覧・1 行の欄・ボタン) を並べ、フォルダは KAPI で読む。640x400 の作業域に入る大きさ (560×320 が目安)。
- `file_dialog(親, 開く/保存, 初めのパス)`。そのフォルダから始め、保存では名前を入れておく。空なら `/`。
- TAB で 一覧 → 名前 → ボタン。ファイルを選ぶと名前に入り、フォルダは RETURN かダブルクリック (on_raw の時刻と選択行で作る) で入る。ESC と × で取り消し。
- **長い名前**: 部品の TEXT_CAP を 64 → 128 (uistate.rs:21、アプリごとに +4 KB)。一覧の 40 バイトは表示だけで、元の名前 (255 バイトまで) はライブラリが持つ。選んだ後に欄を触らなければ元の名前、触れば欄の名前を使う。フォルダと合わせて 255 バイトを越えたら、切らずに理由を出して断る。edit_gui の PATH_CAP は 128 → 256。
- 一覧は 128 件。越えたら窓に 1 行で知らせる (名前を打てば開ける)。
- **上書き**: 同名があれば WM のメッセージの窓 (はい・いいえ) で聞き、いいえなら元の窓へ戻る。初めのパスと同じなら聞かない。stat が「無い」以外で失敗したら書かない。
- エディタの名前入力での代用・上書きの確認・gshell の「開く」の呼び出しは消す。取消・失敗では after_save を消す。

**親を止める (旗 `GUI_WF_DIALOG` = 0x0020)**: `bring_to_front` は、同じ持ち主に見えている DIALOG があればそれを一番上に置き、実際の前面の番号を返す。呼び手 6 か所 (input.rs:806・892、wm.rs:1302・1353・1398・1691) は返った番号で Focus を出し、前と同じ窓なら出さない。DIALOG は最小化と GRPH+ESC を無視する。親には打鍵も × も届かず、ほかのアプリへは切り替えられる。

## 6. gshell に残る物と大きさ
Start・デスクトップの右クリック・窓メニュー、「開く」(種別 3)、メッセージと入力の窓は残す。POPUP と DIALOG で像が 660 KiB を越えたら、両機種とも[常駐シェルの配置](../mm/SHELL_EXTENT_DESIGN.md)に従い、起動時に超過分のページを取る。

## 7. 段・受入・試験 (1 段 = 1 本の候補、両機種同じ)
**段 1a: 再配置だけ。** 番地は今の 0x80000000・0x80080000 のまま、カーネルが当てる。アプリ・宣言・protocol 3 は不変。古い .shlib は load_addr で断る。
- 受入: 両機種で GUI が立ち、`sndl_test` と mucom が鳴る。
- 試験: ホスト検査 1 本。製品の `shlib.c` を qemu-i386・qemu-ppc で動かし、飛び飛びのページに製品 4 像を載せ、原本 = その番地でリンクした像、全バイト (protocol の語は合わせる)。頁末 1 バイトの位置を手で 1 件。変異: 最後の 1 件を当てない。

**段 1b: 置き場・宣言・使用数・帯の廃止。** protocol 4。`make clean` から両機種。
- 受入: CUI と GUI の端末で mucom を 2 回ずつ鳴らし、終わると `mem` の空きが戻る。GUI+音のアプリ (PPC は window.elf) と音だけのアプリを重ね、片方を終えても鳴り、両方終えると戻る。メモリ不足で起動に失敗しても空きが戻り、次は起動する。音のファイルを外し、CUI と端末の中の sh で `mucom` と打つと `Error loading /sys/lib/libos32snd.shlib: …` の 1 行だけが出て `echo $?` は 126、PATH の後ろの同じ名前の別の物は起動しない。
- 試験: 1a の検査に、載せる順を替えても全バイト一致、2 つの AS で張る・外す・返す、隙間の再利用、n 回目の確保の失敗で使用数 0・ページが元どおり、を足す。`ppc_sndl_exec` は「終了で原本も返る」に直す。変異: detach で users を減らさない。

**段 2: §3・§4**。最初に、追加 → 基本の宣言と包みのリンクを試す。
- 受入: ファイラを画面の端で右クリックすると窓の外まで出る。外の押下で閉じ、下は反応しない。日本語入力中も操作できる。閉じると親の焦点の枠が戻る。
- 試験: ホストでカーソルの決まり (端で止まる、初め・HOME・ROLL の位置) と引数の誤りの INVAL、GUI の台本で 右クリック → 項目 → 結果。変異: 選べない項目を飛ばさない / 外の押下で閉じない。

**段 3: §5**。
- 受入: フォルダへ入って保存 → `cat`。同名 → いいえ → はい。親を押してすぐ打っても本文は変わらない。40 バイトを越える日本語名を開く・保存する。閉じるとキャレットが戻る。
- 試験: ホストで名前とパス (欄を触った時・触らない時、255/256 バイト)。GUI の台本で「親の押下 + 打鍵を同じ周期」と上書き。変異: 親の代わりに DIALOG を上げない / 確認を飛ばす。

## 8. 引き換えと未確認
- 番地は載せた順で変わり、使うアプリはスタックも動く。ビルドのリンクは 2 回。
- 絶対番地を定数で書いたコードは差にも試験にも出ない (帯の定数を消して防ぐ)。
- 前の GUI・音のアプリ (apps・game も) は組み直すまで断られる。カーネルと部品は同じビルドで配る。

**未確認**
- Rust の `.os32_imports` が LTO と gc で正しく残る・消える事 (C は両機種で確認)。1b の最初に見る。
- カーネルの増分、起動の時間、実機、追加 → 基本のリンク (段 2)。ビルド・登録検査・ゲストは未実施。
- GUI からの起動で、端末が開いている時に理由の 1 行が端末に出る事。STOP の `$?` は、その行だけなら 126、台本・内蔵 `exec` の中なら 130 (今と同じ)。
