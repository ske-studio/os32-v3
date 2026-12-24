# GUI のホイールのスクロールと、端末の Ctrl+C・dead key

> 状態: **現行 (2026-12-24)** — 設計は確定、段 W0・W1 は実装済み、W2・W3 を実装中。ホイールは表示だけを送る (U1)、端末の Ctrl+C は T-a (U3)、どちらもユーザーが 2026-12-24 に決めた (DECISIONS U114)。**端末の中の sh の扱いは [TERM_CANCEL_DESIGN](TERM_CANCEL_DESIGN.md) が置き換えた** (sh は残り、実行中のコマンドか打ちかけの行だけが止まる。U128)。返事待ちは無い。段の状態は、題 1 は票 TASK_USB、題 2 は票 TASK_INPUT_HAL §3 が持つ。
> 出所: fable が起草し、Opus と sol がレビューした。確定 2026-12-24。

題 1 (ホイール、§1) と題 2 (入力の残り 2 件、§2) は別々に実装できる。KAPI の口は足さない。公開の型 (GuiEvtWheel) を足すので KAPI の版は v110 に上げる ([ABI])。部品の番号は使わない。

## 0. 実物の確認と、計画・票との食い違い

| # | 計画・票の言い方 | 実物 |
|---|---|---|
| F1 | 「ROLL UP/DOWN と同じ行送り」 | ROLL UP/DOWN は行送りでない。listbox (libos32gui/src/widget.rs の `key_listbox`)・filer (filer/src/lib.rs の `on_key`)・edit_gui (edit_gui/src/lib.rs の `edit_key`) は**選択・キャレットを 1 ページ動かし**、表示はそれに付いて行くだけ (ensure_visible libos32gui/src/widget.rs、scroll_to_caret edit_gui/src/lib.rs の `refresh`)。端末は先頭・末尾へ飛ぶ (t5a_display/src/input.rs の `nav`)。表示だけを 1 行送る道は端末の ↑/↓ (t5a_display/src/state.rs の `move_top`) だけ → 未決 U1 |
| F2 | 「Settings の一覧と本文」 | Settings (gshell/src/modal.rs open_wm_settings、boot.rs の `on_key`、screen.rs の `on_key`) は数行の固定の選択で、送る一覧・本文が無い。WM の中で送れるのはファイル選択 (gshell/src/modal.rs の LIST_ROWS=12、scroll) と Start の Programs (startmenu.rs の PROG_ROWS=12) |
| F3 | 「in2_mouse_state を WM にも許す (KAPI を足さない)」 | そのままでは壊れる。読みが破壊的 (kapi_in2.c の `in2_mouse_state` の mouse_ext_read・mouse_ext_read_wheel) で、WM が読むと前景アプリの dx・dy・wheel が減る。窓の中で in2_mouse_state を読む実例: userland/ppc/guiprob.c の `window_trial`・`main`。溜まりを WM 用に分ければ成り立つ (§1-1) |
| F4 | — | gshell のマウスは mouse_poll だけ (gshell/src/input.rs の `capture_mouse`)。MouseInfo (os32_kapi_shared.h) は 10 B で wheel の場所が無い |
| F5 | 「ポインタの下の窓へ送り」 | Pointer・Button は今「前面の窓」だけ (gshell/src/input.rs の focus_target・forward_pointer・forward_button)。下の窓へ送るのはホイールが初めて。excl::append (excl.rs) は KEY 以外を Pointer・Button として押下の台帳に付けるので、WHEEL をそのまま通すと buttons の台帳が壊れる (§1-2) |
| F6 | 受入 | NP21/W にホイールの装置が無い (バスマウス)。gserial の命令は key・type だけ (gserial.rs の `load_timeout`・`Cmd`・`parse`)。INPUT_EVENT_WHEEL を出すのは USB の hid_mouse.c の `mouse_done` だけ → 受入の入口が要る (§1-2 の `wheel`) |
| F7 | proto.rs の頭の註「tools/check_gui_proto.py が三者を突き合わせる」 | その道具は木に無い。配置の検査は tests/support/kapi_layout.py の `layouts` |
| F8 | TASK_INPUT_HAL §3「L の GUI の注入が入った後の動きを見てから」 | L で入ったのは WM 自身の注入 (INPUT_HAL_DESIGN §10.4)。端末アプリの注入は変わっていない。答えは「今も止まらない」(§2-2) |
| F9 | 同 §3「dead/accent を登録・交換で拒否」 | 拒否は実装済み (keymap_registry.c の `dead`・`valid_cell`・`valid_map`、keymap_eval.c の `km_eval`)。交換の口は無く (km_backend_register は 2 回目を INVAL)、登録されるのは JIS の 2 本だけ (pc98/input_keymap.c の `pc98_input_keymap_register`、powermac/input_keymap_backend.c の `pm_input_keymap_boot`)。dead key の入力は今の製品で起きない |
| F10 | 同 §3 GUI-TERM-CTRL | 端末には既に「走っている子を止める」道がある: 接続モードの ESC = launch_cancel (guest.rs の `on_key`・`escape`、launch.c)。票は触れていない |

## 1. 題 1: ホイールのスクロール

流れ: hid_mouse.c の `mouse_done` → usb_input_wheel (usb_input.c) → in2_state.c の `input_capture` → `mouse_ext_wheel` → (新) WM 用の溜まり → gshell が capture_mouse で読む → 行き先を決める → `GUI_EV_WHEEL` → libos32gui → アプリ。

### 1-1. カーネルの読み口 (KAPI を足さない)

- 採る形: `in2_mouse_state` を WM にも許し、**WM が呼んだ時は WM 用の溜まりを返す**。同じ KAPI が WM の時だけ別の中身を返す前例は in2_status (kapi_in2.c)。WM の判定は今の `av_focus_is_wm()` (av_focus.c、in2_wm_state と同じ門)。
- KAPI を 1 本足す案 (`int in2_wm_wheel(i32 *delta)`) を採らない理由: 構造体も中身も同じで、違いは名前と番号だけ。足すと版上げ・clean ビルド・ほかの設計 (usb-audio・usb-midi・fs-replace) との取り込みの順が要る。
- 溜まりを分ける理由 (F3): 1 つを取り合うと、先に読んだ方が勝ち、窓の中の in2 アプリが wheel を失う。

```c
/* sys/hal/input/mouse_ext.c — wheel は今のまま前景アプリ用 */
static i32 wm_wheel;                       /* 新設。in2_on_focus・in2_reclaim (in2_reclaim.c) では消さない */
void mouse_ext_wheel(i16 delta);           /* 1 文足す: wm_wheel = add32(wm_wheel, delta); */
i32  mouse_ext_read_wm_wheel(void);        /* 新設。irq_save の中で読んで 0 に (mouse_ext_read_wheel と同じ形)。in2_int.h に宣言 */

/* sys/kapi/kapi_in2.c の in2_mouse_state — NULL の検査の後、foreground() の前に入れる枝 */
if (av_focus_is_wm()) {                    /* アプリの dx・dy・wheel は減らさない */
    unsigned f = irq_save();
    o->dx = o->dy = 0;
    o->buttons = pointer_buttons_locked(); /* 5 つ。WM は今は下位 2 つだけ使う */
    o->wheel = mouse_ext_read_wm_wheel();  /* 目盛りの数。正 = 奥へ (HID の値のまま) */
    irq_restore(f);
    return 0;
}
```

- 戻り値: 0 / `OS32_ERR_INVAL` (o が NULL)。アプリの道 (BUSY を含む) は 1 バイトも変えない。
- V86 の間は `mouse_ext_wheel` が呼ばれない (in2_state.c の `input_capture`) ので溜まらない。CUI の間は溜まるだけ。gshell は起動の時、gui_register の後に `wheel::discard` で捨てる。両機種で同じ (sys/hal/input・sys/kapi は共通)。PC-98 のバスマウスはホイールを出さない。

### 1-2. gshell: 読む・行き先を決める・積む

```rust
/* userland/gshell/src/wheel.rs (新設)。route は GuiState を見ない純粋な関数にして、ホストの検査に掛ける */
pub const GUI_WHEEL_LINES: i32 = 3;                         // 1 目盛りの行数。置き場はここ 1 か所
pub enum Dest { Drop, Hold, Modal, Menu, App(usize) }       // App = 窓の index
pub struct Scene { pub gated: bool, pub busy: bool, pub wm_ui: bool,
                   pub modal: Option<bool>, pub menu: Option<bool>,   // Some(一覧・メニューの上か)
                   pub taskbar: bool, pub hit: Option<(usize, bool)> } // (index, クライアントの中か)
pub fn route(s: &Scene) -> Dest;
pub fn read(st: &mut GuiState);       // in2_mouse_state を 1 回。rc != 0 は 0。st.wheel_acc (新設 i32) へ足す
pub fn discard(st: &mut GuiState);    // in2_mouse_state を 1 回読んで捨て、st.wheel_acc = 0
pub fn dispatch(st: &mut GuiState, ctx: Ctx, mx: i32, my: i32, gated: bool);
```

- 読む所: capture_mouse (gshell/src/input.rs) で mouse_poll の直後に `read`。早い戻り (`end_batch || !excl.open(MOUSE) || fullscreen::active()`) の枝は `dispatch(gated = true)`。
- 決める所 (クリックとの順): どの枝も**ボタンの縁を処理した後**。
  - X3 の枝: 離し・押下の縁の後。同じ周に前面が替わって戻る所では、戻る前に溜まりを 0 にする。替わらなければ Pointer の配送の後、`st.delivered_button = click_button` の前で `dispatch`。
  - モーダルの枝: 縁の処理の後、戻る前に `dispatch`。
  - Pump: WM の縁を X3 へ回して戻る所 (hold_l・hold_r) では決めない。読んだ分は st.wheel_acc に残り、X3 でクリックの後に決まる。それ以外は押下の配送の後で `dispatch`。
- 余分な呼び出しは 1 回の取り込みにつき KAPI 1 本 (irq_save と 2 語)。これは機能そのものの費用で、ほかに待ち・読み直しは足さない。

| 順 | 場面 | 行き先 | 理由 |
|---|---|---|---|
| 1 | gated: 全画面アプリ・前面が in2 でマウスを独占・前面が替わった周 | Drop (溜まりを 0 に) | 画面と入力はそのアプリの物 (アプリは自分の wheel を in2 で読める)。戻った時に古い分が一度に出ない |
| 2 | busy: 窓のドラッグ中 (drag_index)・キーでの移動中 (kmove_busy) | Drop | 枠だけ動かしている間に中身を動かさない |
| 3 | モーダルが開いている | X3 (wm_ui): 一覧の上なら Modal、ほかは Drop。Pump: Hold | 契約 U4 (新しい入力はダイアログだけ)。後ろの窓へは送らない |
| 4 | Start が開いている | X3: メニューの上なら Menu、ほかは Drop。Pump: Hold | forward_pointer と同じ |
| 5 | タスクバーの上 | Drop | 契約 D1 |
| 6 | 窓が無い (デスクトップ)・題字と枠の上 | Drop | 送る物が無い |
| 7 | 窓のクライアントの上 (前面でなくてよい、wm.rs の hit_window) | App。Pump でも X3 でも配る | ポインタの下の窓。焦点と重なりの順は変えない |

- Hold = `st.wheel_acc` を残して次の X3 で決める (WM の画面は Pump で動かさない、契約 T8)。ほかは処理の後に 0。
- Hold の行き先が無くなった時: モーダルが閉じる所 (gshell/src/modal.rs の `used = false` の 2 か所) と Start が閉じる所 (startmenu.rs の `close`) に `crate::wheel::discard(st)` を 1 行ずつ (カーネル側の溜まりも捨てる)。閉じた後の X3 で後ろの窓へ漏れない。行き先を覚える仕組みは足さない。
- 全画面から戻った時: after_exec の `if pending && !fullscreen::active()` の中に `wheel::discard(st)` を 1 行。全画面の間に取り込みが 1 回も走らなかった時 (KAPI を呼ばない子、pump.rs の頭の註) でも、戻った直後に古い分が出ない。
- アプリの起動待ち (`exec_start` は最初の park まで戻らない) から戻った時: `end_start` の直後に `wheel::discard(st)` を 1 行 (W2 のレビュー、2026-12-24)。待ちの間に回した分で、下の窓が一度に動かない。
- 前面でない窓の持ち主は、リングに物があれば起きる (multiapp.rs の `input_ready`)。Paint と同じ道。
- 積む: `ring::ev_wheel(window, x, y, lines, serial)` (新設、ev_pointer ring.rs の隣)。`lines = 目盛り × GUI_WHEEL_LINES` (i16)。座標は target_of (gshell/src/input.rs) のクライアント原点から。演算はふつうの加算と乗算で、検査もしない (実機は 1 回の取り込みに数目盛り、gserial は ±20 まで)。
- 畳み込み: ring::append (ring.rs) に、末尾が**同じ窓で x・y も同じ** WHEEL なら lines を足す枝 (Pointer の畳み込みと同じ形)。理由: 描き直しの遅いアプリで、回した分が後から 1 目盛りずつ遅れて再生されるのを防ぐ。座標が違えば別の 1 件 (filer の左で回してすぐ右で回した分が、右に集まらない)。
- 台帳 (F5): 専用の口は作らず、dispatch が `excl::append_delivery` (excl.rs) を直に呼ぶ。delivered の表には触らない (ホイールに押下と離しの対は無い)。呼ぶ前の条件は 2 つ: MOUSE が開いている (gated で済み)、その窓に離しの再配送の待ちが無い (`excl::retry_pending(st, index) -> bool` 新設 3 行、今の門 excl.rs の `append` と同じ見方)。待ちがある時とリングが満杯の時は捨てる (再送しない)。
- 受入の入口 (F6): gserial に `wheel <n>` (Cmd::Wheel(i32)、parse gserial.rs)。n は -20〜20 の 0 でない整数、外は今の `error(id, "args", 1)` (`execute`) で断る。`st.wheel_acc` に n を足すだけで、その先は実機と同じ道。
- WM の中の一覧 (未決 U1 の推奨の形): `modal::on_wheel(st, mx, my, lines)` = ファイル選択の list_band (gshell/src/modal.rs) の上で `m.scroll = view_top(m.scroll, lines, nentries, LIST_ROWS)`。`startmenu::on_wheel(st, lines)` = KIND_PROGS の時 `mm.scroll = view_top(..., nitems, PROG_ROWS)`。どちらも cursor は動かさず、帯を dirty_screen。次の ↑↓・ROLL・HOME は今の move_cursor が表示を cursor へ戻す。Settings は何もしない (F2)。

### 1-3. プロトコル (末尾に 1 種、版は 3 のまま)

```c
/* sdk/include/os32/os32_gui_shared.h (HOST_NOTICE の次)。proto.rs と docs/tasks/gui/PROTO_LAYOUT.md に同じ値 */
#define GUI_EV_WHEEL 18  /* sub = 0。payload: i16 x, y (クライアント座標)、i16 lines、u8 pad[2] = 0。
                            lines > 0 = 奥へ回した = 前 (上) の行が出る。知らないアプリは無視する */
```
```rust
/* sdk/rust/os32api/src/gui/proto.rs */
pub const GUI_EV_WHEEL: u8 = 18;
#[repr(C)] #[derive(Clone, Copy)] pub struct GuiEvtWheel { pub x: i16, pub y: i16, pub lines: i16, pub _pad: [u8; 2] }
impl GuiEvent { pub fn wheel(&self) -> GuiEvtWheel }      // pointer() と同じ読み方。offset の assert を 1 本
/* sdk/rust/os32api/src/gui/wheel.rs (新設)。WM・libos32gui・アプリが同じ式を使う */
pub fn view_top(top: i32, lines: i32, count: i32, vis: i32) -> i32   // (top - lines) を 0..=max(0, count - vis) に
```

- 行数を WM が掛けて運ぶ理由: 行数の決まりが 1 か所 (WM) になり、アプリは定数を持たない。目盛りの生の値が要るアプリは今は無い。 古い libos32gui は `_ => {}` (libos32gui/src/app.rs の `dispatch`) で無視する。C のアプリ (sdk/gui/stub.c) は HOST_NOTICE (16) と同じ「知らない種類は無視」。

### 1-4. libos32gui とアプリ (AppVTable は変えない)

- 渡し方: dispatch は種類を見る前に必ず `app.on_raw(ui, ev)` を呼ぶ (libos32gui/src/app.rs)。右ボタンと同じく、自前で送る物は on_raw で受ける。shlib の表・スタブは増えない。
- libos32gui: dispatch に `GUI_EV_WHEEL => widget::on_wheel(slot, x, y, lines)` (新設)。`hit()` (libos32gui/src/widget.rs) が WK_LISTBOX の時だけ `top = view_top(top, lines, item_count, visible_rows(idx))`、変わったら `scrolling::list_damage(idx, old_top, sel)` (widget_scroll.rs、ROLL UP/DOWN と同じ描き直し)。sel・焦点・WEV_SELECT は出さない。
- key_listbox (libos32gui/src/widget.rs): 今は選択が変わった時だけ ensure_visible を呼ぶので、ホイールで選択が隠れた後に「先頭で ↑」「HOME」を押しても表示が戻らない。選択が同じ時も ensure_visible を呼び、top が変わっていれば list_damage だけ行う (WEV_SELECT は出さない)。filer の右の一覧 (filer/src/lib.rs の `on_key`)・edit_gui の refresh・WM の move_cursor は今も毎回寄せる。

| アプリ | 受ける所 | 中身 (どれも選択・キャレットは動かさない) |
|---|---|---|
| filer | on_raw (filer/src/lib.rs) に枝。メニューが開いていれば先に `close_menu()` で閉じ、その後はふつうに送る (左の木も libos32gui が送る)。メニューが出たまま後ろが動く事は無い | 右の一覧 (right_pad の矩形の上): `list_top = view_top(list_top, lines, nent, visible_rows)` → `repaint_sel(list_sel, old_top)` (キーと同じ写しの道)。左の木は listbox なので libos32gui が送る |
| edit_gui | on_raw を新設 | 本文 (area の矩形の上): `refresh` (edit_gui/src/lib.rs) に `Option<usize>` の引数を足し、ホイールは `Some(view_top(self.top, lines, d.vrow_total(cols), height))` を渡す。refresh は old_top を控えた後、Some ならその値、None なら今の scroll_to_caret で top を決めるので、今の写しの道 (textarea_scroll) に入る。キャレットが外へ出たら今の (-1, 0) の枝。ほかの呼び手 6 か所は None |
| 端末 (t5a_display) | on_raw (guest.rs) に枝。プロンプトでも接続でも同じ、注入しない | `Movement::By(i32)` を足し (t5a_display/src/state.rs)、move_top の枝で `top + n` を 0..=last に。navigate (guest.rs) を通し repaint は 1 回。追従は `By` の後に末尾に居れば戻す (`Display::at_last(visible) -> bool` 新設 4 行) |

- 注: 「メニュー中は目盛りごと捨てる」にするなら、on_raw から「この生イベントをウィジェットへ渡さない」と言う口 (shlib の末尾に 1 本、約 20 行) が要る。足さない。

- `on_configure` は寸法が変わった時だけ確定の通知で 1 回呼ぶ (窓ごとの印 1 つ)。先行する共通 POLL の寸法更新を保ち、題字の押下・移動で表示が選択やキャレットへ戻るのを防ぐ。

### 1-5. 行数・向き・ボタン

- 1 目盛り = 3 行 (定数 1 か所)。一覧が全部見えている時は動かない (view_top の上限が 0)。
- 向き: 奥へ = 前の行、手前へ = 次の行。両機種・全アプリで同じ。
- 選択が見えていない時の Enter など、ダブルクリック以外の決定は、選択中の項目に効く (ファイル選択・Start・listbox・filer で同じ決まり。表示は動かさない)。U1 で「選択も動かす」になればこの場面は無くなる。
- 4・5 番目のボタン: WM は使わない。§1-1 の buttons に 5 つが載るので、後で使う時にカーネルは触らない。

## 2. 題 2: TASK_INPUT_HAL §3 の残り (題 1 と独立)

### 2-1. INPUT-KM-DEAD (dead key) — 作らない (PM 決定)

- 今の動き: dead の群 (0x0300〜0x036f)・BSD_SPECIAL の op 0x89〜0x97・accent_count ≠ 0 の表は登録で `OS32_ERR_INVAL` (keymap_registry.c の `dead`・`valid_cell`・`valid_map`)、評価も拒む (keymap_eval.c の `km_eval`)。KmAccent (keymap.h) は型だけ。表は JIS の 2 本で、入れ替える口も利用者の命令も無い (F9)。拒否を見る登録検査は見当たらない (tests に 0x0300・accent の照合なし)。
- 決まり: 「JIS の 2 本のあいだは dead key なし、登録で拒否」を仕様として確定し、TASK_INPUT_HAL §3 の行を閉じる。実装は今のまま。dead key を持つ配列 (US-International・独・仏など) を足す票が立った時に、その票で作る (手本は NetBSD wskbd.c の合成、tools/keymap/netbsd_wscons_sources.json の固定の版)。足すのは拒否の検査 1 本 (段 D1)。

### 2-2. GUI-TERM-CTRL (端末の Ctrl+C)

- 今の動き: gshell は Ctrl+C を `ch = 0x03` の KEY で窓へ配る (gshell/src/input.rs の translate)。端末の on_key (guest.rs) は mods を見ず、接続モードで注ぐのは RETURN・BS・TAB だけ (inject.rs の from_key)。TEXT は印字できる字だけ。→ 何も注がれない。カーネルも、GUI の文脈では端末の操作を評価せず (input_policy.c の `capture_terminal`)、kbd_inject は中身を見ない (kbd_inject.c)。
- 今ある止め方: ESC = 端末が起動した子を取り消す (F10)。CTRL+STOP = WM が連鎖の末尾を畳む (stop_dispatch.rs の `top_level_abort`・`abort_at_top_level`)。
- 境目: ふつうの GUI の窓では Ctrl+C はコピー (INPUT_BIND_DESIGN §5)。端末の窓は CUI の文脈 (§3) なので、Ctrl+C は CUI と同じ「実行中は中断、行の編集中は行の取消」。端末のコピーと貼り付けは今の専用キー (guest.rs の `SCAN_COPY`・`SCAN_PASTE`・`on_key`) のまま。U3 が決まったら §5 の GUI の 2 行にこの注を足す (T1)。
- 両機種の GUI の窓では Ctrl+C は IME の未確定を先に取り消して消費し、未確定が無ければ通常の操作へ渡す。
- 判定は純粋な関数 `fn is_interrupt(scan, mods, down) -> bool`: `down && (scan & 0x7F) == 0x2B && (mods & 0x10) != 0` の 1 つ。ch は見ない (ROLL DOWN の scan 0x37 も ch = 0x03、Caps Lock 中の C は 0x03 にならない、translate)。

| 案 | 中身 | 利用者から見た動き | 費用 |
|---|---|---|---|
| T-a (推奨) | 端末の on_key で上の判定。接続モード: ESC と同じ `self.escape(ui)`。プロンプト: 打ちかけの行を消す (端末は閉じない。ESC は今のまま)。prompt.rs の step に Event::Interrupt | 走っている子が止まりプロンプトへ戻る。端末で sh を走らせている時は、sh の行の編集中でも実行中でも sh ごと止まる (sh の中の子だけを止めるのは CTRL+STOP のまま)。KAPI を呼ばず譲らない子は止まらない (CTRL+STOP だけ) | 端末だけ 20 行 + 単体試験 4 本。カーネルは触らない |
| T-b | 0x03 を注ぐだけ | 鍵を読む子にしか届かず、読まない子は止まらない。票の受入を満たさない | 5 行 |
| T-c | カーネルが注入の 0x03 を評価し、連鎖の末尾の実行中の子へ CUI と同じ中断を届ける | sh の中の子だけが止まり、終了値と表示も CUI と同じ | 入力の文脈の「前景」を窓の持ち主 (av_focus.c の `av_focus_set`) から連鎖の末尾へ広げる (sys/input/input_interrupt.c の `input_interrupt_take`・kbd_inject)。150〜250 行 + 両機種の検査。INPUT_BIND_DESIGN §3 の「GUI の注入のバイトを解釈し直さない」を変える事になる |

## 3. 触るファイルと行数・大きさ

| 段 | ファイル | 行 (概数) |
|---|---|---|
| W0 | os32_gui_shared.h +8、proto.rs +15、PROTO_LAYOUT.md +3、os32api gui/wheel.rs 新設 15、検査 gui_wheel_view 50 | 90 |
| W1 | sys/hal/input/mouse_ext.c +12、in2_int.h +1、sys/kapi/kapi_in2.c +9、sdk/include/os32/os32_in2.h と docs/KAPI_SPEC.md の注 +4、台 focus.c・loader.c・hid_enum.c +30 | 55 |
| W2 | gshell: wheel.rs 新設 100、input.rs +16、ring.rs +18、excl.rs +3、gserial.rs +16、wm.rs +2、lib.rs +4、modal.rs +18、startmenu.rs +15、fullscreen の戻りは lib.rs に含む、台と検査 150 | 340 |
| W3 | libos32gui app.rs +6・widget.rs +30、filer +20、edit_gui +25、t5a state.rs +12・guest.rs +14、単体試験 30、検査 term_host 40 (T1 が先に入るならそちらで) | 175 |
| T1 (題 2、U3 が T-a の時) | t5a guest.rs +12、prompt.rs +8 と試験 4 本、INPUT_BIND_DESIGN §5 の注 | 45 |
| D1 (題 2) | 拒否の検査 30、TASK_INPUT_HAL §3 と INPUT_KEYMAP_DESIGN の書き直し | 30 |

- 大きさ: 常駐 +約 80 B (text) と +4 B (bss)、両機種。部品は変わらない。gshell +約 1 KB、libos32gui +約 0.3 KB、filer・edit_gui・端末は各 +約 0.2 KB。起動 FD の空き (c7809e9ee の記録で 140 KB) に対して合計 2 KB 未満。実寸は測っていない。 KAPI: 口の追加なし。公開の型を足すので版は v110。`in2_mouse_state` の意味の追加 (WM が呼んだ時) を KAPI_SPEC に書く。

## 4. 触る既存の検査と新しい検査

| 検査 | 何を | 変異 (1 段 2 本まで) |
|---|---|---|
| input_work_hid (既存、台 hid_enum.c) | 台の input_capture の代替 (hid_enum.c) の WHEEL の枝で mouse_ext_wheel を呼ぶ。ホイールの報告の後、アプリ用と WM 用の読みが同じ値を返し、片方を読んでも他方が残る。失敗名 `wm wheel not accumulated` | `wm_wheel = add32(wm_wheel, delta);` を消す |
| input_focus (既存、台 focus.c は av_focus_is_wm = 1) | WM が呼んだ in2_mouse_state が dx = dy = 0 と WM 用の wheel を返し、アプリ用の溜まりが減らない。失敗名 `wm read stole app wheel`。loader.c・focus.c に mouse_ext_read_wm_wheel の代替 | `mouse_ext_read_wm_wheel()` を `mouse_ext_read_wheel()` に |
| gshell_wheel (新設、gshell_excl と同じ rustc の台。wheel.rs と ring の畳み込み) | §1-2 の表の 7 行、Pump の Hold、行数、座標が同じ時だけ畳む・違えば 2 件。失敗名 `wheel routed past modal`・`wheel line count`・`wheel folded across positions` | `if s.modal.is_some()` の枝を外す / 畳み込みの座標の条件を外す |
| gui_wheel_view (新設、W0。os32api gui/wheel.rs を rustc で) | view_top の端: 先頭・末尾で止まる、全部見えている時は動かない。失敗名 `view scrolled past end` | 上限の `count - vis` を `count` に |
| term_host(新設。t5a_display の今の #[test] 70 本余りと新しい分をホストで回す。回し方は cargo test か、純粋なモジュールを #[path] で引く rustc --test の台かを、段の最初に実物で決める) | `Movement::By` の端と at_last。T1: Ctrl+C が接続で取消・プロンプトで行の取消、ROLL DOWN (scan 0x37・ch 0x03) では修飾なし・Ctrl 付き (mods 0 と 0x10) の 2 通りとも起きない、Caps Lock 中でも起きる。失敗名 `terminal scrolled past end`・`roll down treated as interrupt` | `By` の上限の clamp を外す / 判定で scan 0x37 も受ける |
| gshell_excl (既存) | 変異の目印の文 (`rec.buttons = ev.sub;` など 16 本) を動かさない。input.rs・excl.rs は足すだけ | — |
| kapi_layout・gfx2_gui_client 等 (os32_gui_shared.h を源にする 45 本) | ヘッダは末尾に足すだけ。GuiEvent の 16 B は変わらない | — |

- 単体の検査で見られない物 (Hold の後の行き先、全画面からの復帰、ペインをまたぐ操作、クリックとの順) は §5 の受入 (h)〜(j) で見る。

## 5. 段分けと両機種の受入

| 段 | 中身 | 大きさ | 前後 |
|---|---|---|---|
| W0 | W2・W3 の共通の先行差分: 定数・`GuiEvtWheel`・`GuiEvent::wheel`・`view_top` と gui_wheel_view | 半日未満 | 最初。W1 と並列にできる |
| W1 | カーネルの読み口 (§1-1) | 半日 | **W2 より先に入れる**。逆だと、焦点のアプリの中で WM が in2_mouse_state を呼んだ時にアプリの道を通り、アプリの dx・dy を食う |
| W2 | gshell (§1-2)、gserial の `wheel` | 1 日 | W0・W1 の後。W3 と並列にできる |
| W3 | libos32gui と 3 アプリ (§1-4) | 1 日 | W0 の後 |
| T1・D1 | 題 2 (T1 は U3 が決まった後、D1 はいつでも) | 各半日未満 | 題 1 と独立。W のどの段とも並列 |

- ほかの設計との境目: KAPI の口・部品の番号・sys/conf/modules.mk に触らないので (版だけ v110 に上げる)、usb-audio・usb-midi・usb-stor・usb-ehci・fat-mod・fm-se・fs-replace のどれが先でも成り立つ。hid_mouse.c と usb_input.c は変えない。fs-replace が rshell・sh を触っても、T1 は t5a_display だけ。

| 受入 (利用者の入口) | PC-98 (NP21/W) | PC-98 実機 Ra266 | PowerMac (QEMU) |
|---|---|---|---|
| 回し方 | emu_mouse で位置、gserial `wheel ±n` (F6) | USB のホイール付きマウス | usb-mouse のホイール (モニタの mouse_move の 3 つ目) |
| (a) filer の右の一覧の上で手前へ 1 目盛り → 3 行進む。選択の行は変わらない。奥へで戻る。端で止まる。左の木も同じ。木の選択が隠れた状態で HOME・先頭での ↑ → 表示が選択へ戻る。送った後に題字を押す・窓を動かす → 表示が変わらず、押した行が選ばれる | ○ | ○ | ○ |
| (b) 前面でない窓の上で回す → その窓だけ動き、前面と焦点は変わらない | ○ | ○ | ○ |
| (c) edit_gui の本文が 3 行動き、キャレットの位置 (行・桁の表示) は変わらない。次の打鍵でキャレットの所へ戻る。送った後に題字を押す・窓を動かす → 表示が変わらない。窓の大きさを変えると折り返し直す | ○ | ○ | ○ |
| (d) 端末で長い出力の後に奥へ → 前の行。手前へ末尾まで → 新しい出力に追従 | ○ | ○ | ○ |
| (e) デスクトップ・タスクバー・題字の上 → 何も起きない。ファイル選択の間は一覧だけ動き、後ろの窓は動かない。Start の Programs が動く | ○ | ○ | ○ |
| (f) 全画面アプリの間は GUI に何も起きず、戻った直後に勝手に動かない。クリック・ドラッグは今と同じ | ○ | ○ | ○ |
| (h)ファイル選択か Start を開いたまま回し、すぐ閉じる → 後ろの窓は動かない。端末で `stop_loop none 10 5` を走らせ、待ちの 10 秒の間に Start の Programs を開く。待ちの間に回す → すぐ動く。空回りの 5 秒の間に回す → 終わった後に動き、後ろの窓は動かない | ○ | ○ | ○ |
| (i)全画面の間に回し (KAPI を呼ばない子でも)、戻る → 何も動かない | ○ | ○ | — (全画面の子が無ければ) |
| (j)filer の左の木の上で回し、すぐ右の一覧へ動かして回す → それぞれが自分の分だけ動く。前面でない窓の上で回してからその窓を押す → 回した分は元の重なりの時に動き、押した後に余分に動かない。filer のメニューを開いて回す → メニューが閉じる | ○ | ○ | ○ |
| (g) 題 2 T-a:端末で `stop_loop none 60 1` を走らせ、待っている 60 秒の間に Ctrl+C → プロンプトへ戻る。プロンプトで字を打って Ctrl+C → 行が消え端末は残る。ROLL DOWN では止まらない。最後の 1 秒の空回り (譲らない子) は Ctrl+C では止まらず CTRL+STOP だけ | gserial `key 2b+c` | 実鍵盤 | sendkey ctrl-c |

## 6. ユーザーが決めた物 (2026-12-24、どちらも推奨の形。見せた文は §8)

| # | 問い | 推奨 |
|---|---|---|
| U1 | 一覧と本文で、ホイールは**表示だけ**を送るか、**選択・キャレットも**動かすか (F1。ROLL UP/DOWN・↑↓ は後者) | 表示だけ (本書の形)。「選択も動かす」なら §1-4 の中身が「↑/↓ を 3 回」になり、W3 は 60 行ほど減るが、ポインタの下でなく焦点の部品が動く所の手当てが要る。 |
| U3 | 端末の Ctrl+C (§2-2) | T-a: 接続モードは ESC と同じ取消、プロンプトは行の取消。端末の中の sh が sh ごと止まる点を含めて確認する。sh の中の子だけを止める T-c は、要る場面が出た時に別の設計で |

## 7. 作らない物・未確認

- 作らない: 横のホイール・Resolution Multiplier・滑らかな送り・慣性。1 目盛りの行数の設定の画面。スクロールバーの部品。4・5 番目のボタンの割り当て。Settings の中の送り (F2)。CUI (シェル・less) のホイール。全画面アプリへ WM が配る事 (アプリが in2 で読む)。WHEEL の再送。dead key の合成 (§2-1)。Hold の行き先を覚える仕組み・飽和の演算の指定・on_raw からの拒否の口。
- 未確認: QEMU の usb-mouse の wheel の符号 (USB_HID2_DESIGN §10 のまま。逆なら直すのは HID の側で、本書の向きの決まりは変えない)。PowerMac の GUI に gserial の入口があるか (無ければ QEMU のホイールだけで受け入れる)。PowerMac に全画面の子があるか ((i))。term_host の回し方 (t5a_display は no_std の staticlib で、libos32term に依る)。CUI の中断の時の表示の文言 (T-a で端末が出す行はそれに合わせる)。PowerMac の Cmd+. が GuiEvtKey.mods で見分けられるか (見分けられれば T-a に足す)。大きさの実寸。

## 8. ユーザーに見せる文 (U1・U3)

**U1 マウスのホイールを回した時の動き**
ファイルの一覧や文章の上でホイールを回した時、「画面だけが 3 行ずつ動く」形をお勧めします。選んでいる行やカーソルの位置はそのまま残り、キーを押すと元の場所に戻ります (ほかのパソコンと同じ動きです)。
もう 1 つは「選んでいる行やカーソルも一緒に動く」形です。今の ROLL UP・ROLL DOWN や ↑↓ キーに近い動きですが、回しただけで選ぶ物が変わります。
どちらにしますか。

**U3 画面の中の端末で Ctrl+C を押した時の動き**
今は何も起きません。「動いているコマンドを止めて入力待ちに戻る、入力の途中なら打ちかけの行を消す」形をお勧めします (ESC で止めるのと同じ止め方で、端末は閉じません)。
(U128 で変えた。端末の中でシェル (sh) を動かしている時の Ctrl+C は、実行中のコマンドか打ちかけの行だけを止め、sh は残る。)
これでよいですか。「sh の中のコマンドだけ止まる」形が要る場合は、OS の中の作り替えが要るので別に設計します。
