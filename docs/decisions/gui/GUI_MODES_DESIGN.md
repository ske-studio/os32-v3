# gui-modes 詳細設計 r2 — GUI を利用者が選んだ解像度・色の深さ・周波数で動かす

> 出所: PM の作業置き場 `~/os32-tmp/run/gui-modes/DESIGN.final.md` (2026-12-23 確定)
> 状態: **現行 (2026-12-23)** — GUI を利用者が選んだ解像度・色の深さ・周波数で動かす設計 (確定)。段の状態は V3_PLAN の該当の行が持つ
> 前提の設計: 画面の大きさ・色・周波数を選ぶ口は [GFX_MODESET_DESIGN](GFX_MODESET_DESIGN.md)

## r1→r2 の変更 (R = Opus の番号、S = sol の表の上からの番号、(a)〜(g) = PM の決め)

- R1・S1: INDEX8 の絵を直接色の面へ写す時は kernel へ積まず、LIB の帯の道 (transfer.c の wide) で LIB の表から引く。
- S2・(a): 表を使うかは描く先の形式で決める。session の色数は見ない (混在で色数 256 でも直接色の先は LIB の表)。
- R2・(d): `Keep?` を聞くのは組み込み (cmd_gfxmode)。gfxmodes.bin は聞かず、結果を終了コード 10・11・12 で返す。
- R3・S3・(d): 子の終了コードが gshell に届く道は無かった (exec.c の `exec_last_result`、exec_finish.inc の `exec_finish`)。終了の知らせの arg に下位 8 bit を載せる (kernel +2、KAPI なし)。
- R4・S8: 借りた GX (shlib.rs の `os32gui_shlib_borrow`) には GUI の 16 色を入れない。入れるのは client.rs の attach の後だけ。
- R5・(f): 表は GX の末尾のポインタ 1 つ。要る時だけ 1,024 B を確保。make clean・両機種の全体・外部の組み直しを段に書く。
- R6: gf_v2_child_palette は INDEX8 の head の有無によらず、渡された色を論理の表 (gfx2_pal_set) に入れる。
- R7・S16: 選べる行が 0 でも、今の mode と `this device has fixed modes` と Back を出す。
- R8・S17・(b): G5 (その場の切り替え) を削る。保存した mode は次に GUI を始めた時から。
- R9・S7: gx_index_colors は検査 → gx_sync → 書く。gfx2_draw_palette は kernel の答えを見た後で表を更新する。
- S4・Opus「削る」: mode の設定が失敗しても GX が生きていれば既定のまま続ける。生きていなければ今の「gx enter failed」の道 (CUI へ)。入り直しは作らない。
- S5: GeForce の直接色の LUT: 子の開始と親への戻りで直線に戻す (+12)。受入に入れる。
- S6・(c): 最初の候補は G1〜G3 を 1 つに。途中の段だけ main に入れない。
- S9: hwscroll_probe は直接色なら色を入れる前に終わる (+3)。M2 確定 F の終わり方を保つ。
- S10: 種類を bootjson.h の列挙の末尾に足す。読む関数は長さつき。書く時と読む時で同じ関数。
- S11: cmd_sys.c の `cmd_gfxmode` の命令の buffer を 64 B にし、あふれを断る。
- S12・(g): CUI への移行の失敗から戻る時は、鍵を読まず直前の GUI の mode で入り直す。
- S13: 保存が失敗したら理由 (戻り値) を出し、Saved と言わない。
- S14: gfxmodes.bin が無い媒体 (起動 FD) では Test を出さず、理由と Back だけ。
- S15: 戻し方の文は起動ページの 4 行 (boot.rs の `button_label`、mount が先) をそのまま使う。
- S18: 案 Y の受入に、両向きの混在・違う pitch・第 2 head の確保の失敗・子が mode を替えた後の親の復元を足す。
- S19・(e): 「RAM の半分」の条件を削る。足りない時は今の NOSPC の道。上限 1600×1200、下限 640×400。
- S20・(c): conn_mask は M3 の欄。候補 1 は M3 の後に置く (§7 の依存の表)。
- 確認 (R・S とも): GeForce の直接色の親の今の道は論理停止で、98 は経由しない (r1 の依頼文の言い方を直す)。

## 0. 前提と結論

- 基点 main b97b327e0 (KAPI v106)。読み取りだけ。ビルド・検査・実機は未実施。前景 1 本・協調切替、整数演算。
- 略: LIB = userland/lib/gfx/v2、GS = userland/gshell/src、GUI = userland/rust/libos32gui/src、C = sys/hal/gfx/gfx_core.c、GF = sys/dev/video/geforce、HO = docs/decisions/gui/GUI_HANDOFF_DESIGN.md、GD = docs/decisions/gui/GFX_DIRECT_DESIGN.md (本体と追記 1)、GM = PM の作業置き場の `gfx-modes-1222/DESIGN.final.md` (M1〜M4)。
- gshell と窓の部品は大きさ・形式を既に変数で持つ。足す物は 4 つ: (1) 直接色での 16 色の持ち方 (LIB)、(2) 鍵 GFXMODE と gshell が起動で当てる所、(3) GeForce の直接色の親子、(4) Settings の Screen ページ。KAPI は足さない。
- 候補は 2 つ: 候補 1 = G1〜G3 (M2・M3 の後)、候補 2 = G4 (M4 の後)。実機 Ra266 で今見える変化は色の深さだけ (Trident は 640×480 まで、GeForce は M4 と W1 の答えまで 640×480@60)。

## 1. 今の姿 (file:line)

| 物 | 所 | 大きさ | 形式 |
|---|---|---|---|
| 画面を始める | GS/lib.rs の `main` → GS/gx.rs の `enter` (mode 0)。入り直しは lib.rs | mode を選ばない (装置の既定) | 同左 |
| 大きさ・形式を読む | gx.rs の `refresh_info`、GS/wm.rs の `read_screen_info` | 変数 (screen_w/h、約 50 か所) | 変数 |
| 決め打ちの残り | wm.rs の `id` (初期値、すぐ上書き)、GS/gserial.rs の `px_available` (試験用の画素読みは PEGC 640×480 だけ) | 直さない | 直さない |
| 色 | gx.rs の `index` (全部 INDEX)、wm.rs の `install_system_palette` (16 色を gfx2_draw_palette で入れる)、背景は番号 (GS/settings.rs) | — | **直接色では表が入らず (NOSYS)、番号が LIB の既定の 16 色 (lib/gfx2_pixel.h の `gfx2_px_default_color`) で引かれて色が違う** |
| 窓の部品 | GUI/draw.rs の `index` (INDEX)、GUI/surface.rs の `create` (窓の面は画面の形式、絵は INDEX8)、draw.rs (絵を鍵 255 で写す) | 作業域から割る | 面は対応済み。色は gshell と同じ問題。絵の写しは kernel が既定の表で替える (sys/hal/gfx/v2/plan_actual.c の `gfx2_prepare_actual`) |
| 窓の写し・カーソル・文字 | sys/hal/gfx/v2/window_copy.c の `gfx2_bind_window`、cursor_blend.c の `cursor_blend`、GS/text.rs の `put_cell` (1 bit の模様) | 依らない | 対応済み |
| 壁紙・端末 | 壁紙は無い (単色、GS/desktop.rs の `fill`)。端末は libos32gui の窓 (userland/rust/t5a_display) | 依らない | 色だけ |
| 14 色の貸し出し | GS/lease.rs の `request` | — | 色数 0 で NOSYS (既に有る) |
| mode の口 | GS/ffi.rs の `unicode_to_ank`、LIB/context.c の `gfx2_draw_mode` (gfx2_draw_mode) | 口は有る。**gshell に呼び手が無い** | 同左 |
| 子の終了 | sys/kern/exec/exec_finish.inc の `exec_notify_owned` (種別と復元の印だけ)、GS/handler.rs の `gshell_gui_handler` | — | 終了コードは届かない |

- 4 bit (98 標準) は今のまま。対象は INDEX8・RGB565・XRGB8888。
- GFX=geforce で GUI=1 の時は 98 標準を選ぶ決まりが今も効く (sys/platform/pc98/gfx_config.h の `gfx_geforce_pref`、kernel_gfx_config.inc の `kernel_gfx_config`)。GeForce の画面の GUI は CUI から `gui` で始めた時 (未決 U2)。

## 2. 直接色の GUI の色の持ち方

| 案 | 中身 | 判定 |
|---|---|---|
| A HAL が論理の表を持つ | 直接色でも kernel が 256 色の表を返し設定も受ける (kernel +40) | 採らない。M2 の確定 (直接色は色数 0・設定は NOSYS、GD §4) を覆す |
| **B LIB が GX ごとに表を持つ** | 直接色の先へ INDEX を引く表を LIB に置く (LIB +43、GUI +9、gshell +1) | **採用 (PM)** |
| C gshell と部品が自分で ARGB に替える | index() の 2 か所で替える | 採らない。全画面アプリと INDEX8 の絵が救われない |

案 B の中身 (どれも「描く先の形式が INDEX8 でない時」だけ働く):
- struct GX (LIB/gx_internal.h) の**末尾**に `u32 *index_rgb;` (新設、NULL = 表なし)。借りた GX は g->owner の表を見る。gx の解放で表も返す (+1)。
- `int gx_index_colors(GX *g, u32 first, u32 n, const u32 *rgb)` (新設、surface.c): first ≤ 256・n ≤ 256 − first・rgb を検査 → gx_sync → 表が無ければ 1,024 B を確保して default_color (surface.c) で埋める → 書く。
- `int gx_index_palette(GX *g, u32 dst_fmt, u32 *rgb, u32 *n)` (新設): dst_fmt が INDEX8 なら今の gx_palette_read (kernel の表)。そうでなければ LIB の表、無ければ既定の 256 色。fallback.c の `gx_draw_band` と raster.c の `gfx2_draw_raster_present` の gx_palette_read をこれに替える (各 1 行)。
- gx_pack (surface.c): 直接色の枝の default_color を表の参照に (+2)。
- blit (transfer.c): 鍵の設定の後、src が INDEX8・dst が INDEX8 でない・表が有る時は wide() へ (+4)。表が無い時は今のまま kernel (既定の表で同じ答え)。
- gfx2_draw_palette (surface.c): 今の検査と kernel の呼びの後、画面の DRAW の形式 (g->session.transfer_fmt) が INDEX8 でなく、kernel の答えが 0 か NOSYS の時に gx_index_colors に入れ、NOSYS は 0 に替えて返す。INDEX8 の画面では表を作らない (記憶は増えない)。kernel の口の NOSYS は変えない。
- GUI/client.rs の `init` (gfx2_draw_attach の後): init.fmt が INDEX8 でない時、GUI_SYSTEM_PALETTE (sdk/rust/os32api/src/gui/proto.rs) ×17 を gx_index_colors で入れる。窓のアプリは別プロセスで WM の表が見えないため。
- gshell: mode を当てた後に wm::install_system_palette を呼ぶ (§3-3 の順)。gx::palette16 は変えない。背景色とテーマは番号のまま。
- userland/diag/pc98/hwscroll_probe.c の `observe` の前: 画面が直接色なら −1 で終わる (+3)。

答え:
- INDEX で描くアプリは直接色で同じ色に見えるか → 表を入れてから描く物と GUI の部品は同じ色。0〜15 を表なしで使う物は既定の 16 色 (INDEX8 の装置の初期の色と同じ)。16〜255 を表なしで使う物は直接色では黒で、INDEX8 の装置 (立方体と灰) と違う (§9)。
- 色の表を書き替えるアプリ → 通るが、**その後に描く物だけ**新しい色。描いた画素は変わらない。userland の呼び手 6 か所は描く前に 1 回入れるだけ。
- 14 色の貸し出しは NOSYS のまま。混在 (head 0 が INDEX8) では表を作らず、直接色の面は既定の表 (M2 のまま)。

## 3. 保存と適用

### 3-1 鍵と選ぶ関数

- `GFXMODE` = `<W>x<H>-<bpp>bpp[@<Hz>]`。例 `1024x768-32bpp@60`、周波数を言わない装置は `640x480-16bpp`。空 = 鍵なし = 装置の既定。装置の名は持たない。
- lib/bootjson.h の列挙の末尾に種類を 1 つ (新設)、lib/bootjson.c の `bootjson_kind` に登録と検査。`int bootjson_mode(const char *s, unsigned n, unsigned *w, unsigned *h, unsigned *bpp, unsigned *hz)` (新設、長さつき): W 640〜1600、H 400〜1200、bpp 8・16・32、Hz 40〜200 か省略。検査・命令・gshell が同じ関数を使う。kernel は検査するだけ。
- LIB/modekey.c (新設、約 70 行、宣言は sdk/include/os32/os32_gfx2_draw.h、C89):
  - `typedef struct { unsigned short w, h, bpp, hz; } GFX2_ModeWant;` (新設、hz 0 = 言わない)
  - `int gfx2_draw_mode_pick(GX *g, const GFX2_ModeWant *want, GFX2_ModeInfo *out);` (新設): 今の head の fmt を mode_count・mode_get で回す (gfxmodes.c の `collect` と同じ流れ、GX_CALL なので gshell からも同じ)。規則は GM §3-3 (w・h・fmt 一致、`i`・`d` を除く、Hz は四捨五入で一致・省略は 60 に最も近い物) + 今の接続 (conn_mask、0 の行は通す) + 大きさ 640×400〜1600×1200。無ければ OS32_ERR_NOSYS。
  - 記憶の上限は見ない。足りない時は mode の設定・窓の作成・子の起動が NOSPC で断る今の道。

### 3-2 命令 (userland/system/gfxmodes.c、入口は userland/shell/cmd_sys.c の `cmd_gfxmode`)

| 命令 | する事 | 文言 (両機種同じ) |
|---|---|---|
| `gfxmode set <bpp>` / `set <WxH> [bpp] [Hz]` | 入る → pick (前者は今の大きさと Hz) → 出る → bootcfg_update。映さない | `gfxmode: saved 1024x768-32bpp@60 (the GUI uses it from its next start)` |
| `gfxmode set default` | 鍵を空にする | `gfxmode: saved default` |
| 保存の失敗 | bootcfg_update の負の値 | `gfxmode: could not save (rc)` |
| `gfxmode list` | 保存の行に `=` | — |
| 断る時 | 一覧に無い・範囲の外 | `gfxmode: not in the mode list of this device and monitor` |

- `gfxmode test` の終了コード (新設): 10 = seen (Enter)、11 = cancelled、12 = timeout、1 = 失敗、2 = 使い方。0 は返さない (0 しか渡らない道で seen と読まれないため)。
- 組み込み (cmd_gfxmode): test の結果が「終了・10」の時だけ `Keep this mode for the GUI? (y/N)` を聞き、y なら同じ引数で `gfxmodes.bin set …` を起動する。10〜12 は sh の状態 0。GUI の端末の sh には終了コードが渡らない (userland/shell/sh_launch.inc の `sh_exec_result`) ので聞かない (GUI では Settings を使う)。
- 命令の buffer (cmd_sys.c の `cmd_gfxmode`) を 64 B にし、入らない引数は使い方で断る。

### 3-3 gshell が当てる (GUI の起動の時だけ)

GS/screenmode.rs (新設、約 70 行) の `enter_screen(st, fresh)` を lib.rs (fresh) と lib.rs の入り直しの所から呼ぶ。
1. gx::enter() (今のまま)。負なら今の失敗の道。
2. fresh: bootcfg_get("GFXMODE") → bootjson_mode → gfx2_draw_mode_pick。入り直し: 覚えておいた id (`applied`、新設の u32、0 = 既定)。鍵は読まない。
3. id が今の head の mode_id と違えば gx::set_mode(id) (新設、gx.rs +10: gfx2_draw_mode → refresh_info)。成功で applied = id。
4. wm::read_screen_info → wm::install_system_palette → マウスの範囲 → cursor::install (lib.rs の今の順)。

- 当てられない時: 2 で無い、または 3 が失敗して refresh_info が通る (GX が生きている) → 既定のまま続け、1 行をコンソール (シリアルにも出る) と Screen ページの 1 行目に出す: `GFXMODE 1024x768-32bpp@60: not in the mode list of this device and monitor, using the default`。鍵は消さない。3 の後に refresh_info も負なら gx::close して 1 の失敗と同じ道 (CUI へ)。
- 全画面の子から戻った時 (lib.rs): kernel が親の保存した mode を当て直す (HO §4、GD ADDENDUM 確定)。gshell は当て直さない。
- CUI の文字の画面と、CUI から起動した全画面アプリは変えない。GFXMODE を読むのは gshell だけ。

### 3-4 Settings の Screen ページ (G4)

Start → Settings... の 5 行目 `Screen : 1024x768 32bit 60Hz...`。起動ページ (GS/boot.rs) と同じ作りで GS/screen.rs (新設、約 220 行)。

| ページ | 操作 | 表示と結果 |
|---|---|---|
| 選択 | ↑↓ で行、←→ で値、Return で Test、Esc で親へ | `Size`・`Colors`・`Refresh` の 3 行。値は pick が通す行だけ。今の値に `*`、保存の値に `=`。ボタンは Test・Back |
| 試す | Test | 設定の窓を閉じ、`/bin/gfxmodes.bin test <WxH> <bpp> <Hz>` を全画面の子として起動 (lib.rs の run_program)。色の帯が出て、鍵か 10 秒で親の画面に戻る |
| 確認 | 子が「終了・10」で戻り、親の画面が復元できた時だけ開く | `Keep 1024x768 32bit 60Hz for the GUI?`、次に GUI を始めた時から効く事、戻し方の 4 行 (boot.rs の `button_label` と同じ)。Back (既定)・Keep。Keep で bootcfg_save。失敗は `Save failed (rc)` と Back・Retry |
| 残さない時 | 12 / 11 / ほか | `No answer in 10 seconds. Nothing was saved.` / `Cancelled. Nothing was saved.` / `The test failed (kind, code). Nothing was saved.` |

- 使えない時 (どれも理由 1 行と Back だけ): 選べる行が 1 以下 → 今の mode と `this device has fixed modes` (98 標準・Cirrus・PEGC・PowerMac)。system.cfg が使えない (boot.rs の `writable` と同じ判定)。`/bin/gfxmodes.bin` が開けない (起動 FD) → `The screen test is not on this boot medium`。
- 終了コードの道: exec_finish.inc の exec_notify_owned で、種別が EXITED の時に exec_exit_status (同じ関数の前の方で先に置く) の下位 8 bit を arg の bit 8〜15 に載せる (+2)。GS/handler.rs の `gshell_gui_handler` は種別を下位 8 bit で読み (ABORTED の比べを直す)、GS/fullscreen.rs が最後の (種別, コード) を 1 組持つ (+12)。約束は kernel と gshell の間だけで、KAPI ではない。
- 映らなくなった時の戻し方は起動ページと同じ。シリアルが有れば `gfxmode set default`。

## 4. アプリ

| 種類 | 大きい画面 | 直接色 | 直す物 |
|---|---|---|---|
| 窓のアプリ (filer・edit_gui・about・gui_demo・gui_bench・t5a_display) | 動く (位置と大きさは作業域から) | §2 で同じ色 | 無し |
| lease_test | 動く | 貸し出しが NOSYS と出る (正しい) | 無し |
| 全画面のアプリ (親の mode のまま) | 左上に描く | INDEX で描く・表を入れる・INDEX8 の絵を写す物は同じ色 | 下の表 |

**640×480 を決め打ちした全画面アプリ = 左上に描く。足す物は無い。** 理由: 子は親の mode のまま (ユーザー決定) で、小さい絵は LIB の切り抜きにそのまま入り、残りは子の開始で黒に消してある (HO §3・追記 4)。中央は LIB の全部の描画・present・マウスの座標に原点のずれを足す口が要る。自分で 640×480 を選ぶのはアプリごとの直しで、起動と戻りでモニタが同期し直す (今の口で出来るので禁じない)。

| 物 | 直接色・大きい画面の親の下で | 扱い |
|---|---|---|
| 画面へ生の INDEX8 の画素を書く見込みの診断 12 本 (put・lock を使う: blit_test・blit_test2・bench_scale2x・rotate_test・pegcchk・gfx2ext・gxlayer・paldac・gfx2_i1・gfx2_i2・dispprb・gfxdiag) | 直接色で絵が化ける | 直さない (CUI から既定の mode で使う) |
| CLIENT・DISPLAY の面を直に借りる診断 (hal_test・gfx2_rh・gfx2_i3・gfx2draw・gfx2_ge ほか) | GeForce の直接色では映らない (自分で直接色にした時と今も同じ) | 直さない |
| 200 行を求める物 (gfx200_test・gfx_demo200・hwscroll_probe) | 98 標準へ切り替わる今の道 | 直さない |
| 決まった場所に INDEX で描く物 (gxfull・hello_gfx・font_test・gdi_test・bench・demo_tile・tile_bench) | 左上に同じ色で出る | 直さなくてよい |
| 外のリポジトリ (apps・game) | H-7 で止まっていて見ていない | 再開の時に組み直し、同じ決まりで見る |

- 直しが要る製品のアプリは 0。12 本が画面宛てかどうかは 1 本ずつ見ていない。

## 5. GeForce の直接色の親子 (gfx-direct の段 1b)

今 (M2 の後): GeForce は固定の CLIENT が INDEX8 640×480 (GF/backend_geforce.c の `geforce_shutdown`) なので、C の `inherit_draw` の条件 (固定面が PACKED8 なら全 head が INDEX8) で結び直しを断り、論理停止の stop → start へ行く (C の `stop_session_display`。98 は経由しない)。Trident (M2) は親の mode のまま結び直すので、装置で見え方が違う。

**案 Y (採用): 結び直しを通す。**
- C の `inherit_draw` を消す (−6 +2)。rebind_child (C) は head ごとに今の mode で gfx2_bind_draw を呼ぶので分岐は足さない。共通層に装置名は入らない。
- GF/gf_v2_display.c の gf_v2_child_palette: palette_rgb を keep 真で呼び (INDEX8 の head が無くても NOSYS にしない)、渡された 256 色を gfx2_pal_set で論理の表に入れる (+5、gf_v2_enter_palette の中の写しと同じ形)。
- LUT: `int gf_v2_linear_lut(void)` (新設、gf_v2_display.c +12): head ごとの gamma の表を直線に書き (式は GF/display/service.c の `svc_initial`)、直接色で映っている head は ops->gamma (gf_v2_display.c) で装置にも入れる。呼ぶ所は geforce_child_defaults (backend_geforce.c) と、geforce_init の active の枝 (親への戻りと stop → start の子の開始)。親 (gshell) は gamma を変えないので、戻りの直線が親の LUT の復元になる。
- geforce_clear_fronts は front の形式のまま色 0 で塗るので変えない (注釈だけ直す)。
- 固定の CLIENT は直接色の head に映らない。userland の全画面アプリは全部 DRAW に描く (v1 の関数は kapi.json に無い)。直に借りるのは §4 の診断だけ。
- 戻りは今の道のまま (HO §4)。戻りの時に mode の設定が何回起きるかは G3 の最初に host で記録する。回数を減らす工夫は足さない。
- Trident は M2 で済み。Cirrus・PEGC・PowerMac (of_fb) は INDEX8 の 1 行で、この場面は起きない。

## 6. 性能と記憶

- 一覧の条件: 640 ≤ W ≤ 1600、400 ≤ H ≤ 1200、INDEX8・565・8888、`i`・`d` でない、今の接続。記憶の独自の上限は作らない。
- DRAW 1 枚 (RAM、sys/hal/gfx/v2/draw_bind.c の `gfx2_bind_prepare`)。全画面の子の起動の山 = 親の DRAW + 退避 (固定面 + DRAW、GD §3) + 子の DRAW。

この表の子の起動時の必要量は [大きい画面の設計](BIGFB_DESIGN.md) の段 2・3 で変わる。

| 大きさ | 8 bit (B) | 16 bit | 32 bit | 子の起動の山 (32 bit、単頭) |
|---|---:|---:|---:|---:|
| 640×480 | 307,200 | 614,400 | 1,228,800 | 約 4.0 MB |
| 800×600 | 480,000 | 960,000 | 1,920,000 | 約 6.1 MB |
| 1024×768 | 786,432 | 1,572,864 | 3,145,728 | 約 9.7 MB |
| 1280×1024 | 1,310,720 | 2,621,440 | 5,242,880 | 約 16.0 MB |
| 1600×1200 | 1,920,000 | 3,840,000 | 7,680,000 | 約 23.3 MB |

- 窓 1 枚 = 中の大きさ × cpp (RAM)。1024×768×32 で最大化した窓は約 3 MB。Ra266 (64 MB) では 1024×768×32 までは余裕が有り、それより上は窓の数で NOSPC になり得る (断られるだけで、画面は保つ)。
- VRAM: GeForce は走査の面 + DRAW の裏 + 切替の間の候補で最大 3 枚 (GM §6)。1024×768×32 で約 9.4 MB、1600×1200×32 で約 23 MB。最低の 16 MiB (GF/production.h の `GF_PRODUCTION_PFB_MIN`) では後者が NOSPC になり §3-3 の「当てられない時」。実機の量は M1 の記録待ち。Trident (2 MiB) は 640×400・480 の 6 行、32 bit の DRAW は RAM だけ。
- 直接色への絵の写しは LIB の帯の道 (ソフト) になる。速さを上げる仕組みは足さない。

## 7. 段

| 候補 | 段 (実装の単位) | 利用者に見える事 | 触るファイル (行) | 依存 |
|---|---|---|---|---|
| 1 | G1 色の表・鍵・命令 | `gfxmode set` → `saved`、list の `=`、CUI の `Keep?` | LIB: surface.c +32、gx_internal.h +4、transfer.c +4、fallback.c・raster.c 各 1、context.c +1、modekey.c 新設 70。os32_gfx2_draw.h +8、lib/bootjson.c・.h +32、gfxmodes.c +50、cmd_sys.c +22、hwscroll_probe.c +3、docs/07_shell.md +8 | M3 (conn_mask の欄と Trident の Hz)。**struct GX が 4 B 増える**: make clean → `make all` と `make ARCH=ppc PLATFORM=powermac all`。外のリポジトリ (apps・game) は H-7 の再開の時に組み直す (H-7 の項目に 1 行) |
| 1 | G2 gshell が当てる | `gui` で GUI が保存の色の深さで映る (M4 の後は大きさ・Hz も)。色は同じ | GS/screenmode.rs 新設 70、gx.rs +10、lib.rs +8 −10、GUI/client.rs・ffi.rs +9 | G1、M2 (Trident の直接色の親から子を起動する道) |
| 1 | G3 GeForce の直接色の親子 | GeForce の 16・32 bit の GUI から全画面アプリが親の mode のまま始まる | C −6 +2、GF/gf_v2_display.c +17、GF/backend_geforce.c +3 | G2、M2 |
| 2 | G4 Settings の Screen ページ | 選ぶ → 試す → 映ったと答えた時だけ残す | GS/screen.rs 新設 220、modal.rs +40、settings.rs +15、handler.rs・fullscreen.rs +12、exec_finish.inc +2、docs/decisions/gui/CONTROL_PANEL_DESIGN.md +15 | 候補 1、M4 (`test <WxH> [bpp] [Hz]` の形。M4 が未着なら G4 が pick を使ってこの形を足す +15) |

- 候補 1 は G1 → G2 → G3 の順に実装し、3 つ揃ってから 1 回で main へ。G1 だけでは `saved` の文言が嘘になり、G2 だけでは GeForce の子がユーザー決定に反する。
- どの段も両機種で組む。PowerMac は 1 行なので見えるのは同じ文言だけ。新しい検査は作らず、下の既存の検査に例を足す (登録は os32-test-basis)。

| 段 | host の試験と変異 | NP21/W・QEMU | 実機 Ra266 (シリアルの rshell を開いたまま) |
|---|---|---|---|
| G1 | gfx2_draw_l0: 565・8888 の DRAW で表を入れて番号 6 を塗る・INDEX8 の絵を鍵 255 で写す → 表の RGB を別にシフトした値。表なしは既定のまま。INDEX8 の画面は生の番号で、表が確保されない。借りた GX は持ち主の表。混在 (色数 256) でも直接色の先は LIB の表。kernel が負を返した時は表が変わらない。変異: wide への分岐を消す、表を見ない、色数で決める、kernel の前に表を書く。bootcfg: `1024x768-32bpp@60`・`640x480-16bpp`・空は可、`24bpp`・`100x100`・Hz 300・長さ切れは不可。変異: bpp の検査を外す。gfx2_gf_user_mode: pick (59.94 → 60、Hz 省略、`i`/`d`、範囲の外、別の接続)、test の終了コード 10・11・12、set の保存の失敗で saved と出ない。変異: 丸めを切り捨てに、timeout を 10 に | Cirrus・PEGC: `set 640x480 8` が saved、`set 800x600 16` を断る、`test 8` → Enter → `Keep?` → y → list に `=`。QEMU: 同じ文言 | Trident・GeForce: `test 16` → Enter → y → list に `=` → `set default`。何も押さず 10 秒 → 聞かれない |
| G2 | gfx2_wm_gx: 鍵あり → mode_set 1 回・screen_w/h が mode の値・16 色の表。鍵が一覧に無い → mode_set 0 回・既定・1 行。mode_set 失敗で GX が生きている → 既定で続く。入り直しは鍵を読まず applied の id。gui_client・gui_pixels: 直接色の窓の FACE と絵の画素値が gshell の枠と同じ、INDEX8 では表を入れない。変異: 鍵を読まない、入り直しで鍵を読む、1 行を出さない、mode の後に大きさを読み直さない、部品の表の設定を消す | Cirrus: `set 640x480 8` → GUI が今と同じ。鍵を手で `800x600-16bpp@60` にして起動 → 1 行と既定の GUI。QEMU: 同じ文言 | Trident: `set 640x480 16` → `gui` → 写真 (8 bit の時と色が同じ)、filer と端末、窓を動かす、Start → CUI → `gui`。続けて 32。GeForce (GUI は 1 でない): 16・32 (信号は今の 640×480@60)。映らなければシリアルから `gfxmode set default` → `reboot` |
| G3 | gfx2_handoff_devices: 最初に今の回数を記録。GeForce 単頭の XRGB8888 の親 → 子: stop/start 0/0・mode_apply 0・子の DRAW が親の形式と大きさ・色数 0。親へ戻って画素一致。双頭の混在の両向き、違う pitch、第 2 head の確保の失敗で親が戻る、子が mode を替えた後の親の復元。子が gfx2_gamma で変えて終わる → 親と次の子の LUT が直線。子が INDEX8 へ替えて palette_get が既定の色。変異: C の条件を戻す、keep を偽に、論理の表への写しを消す、直線の 2 か所を各々消す、head 0 だけ結ぶ | GeForce が無いので host だけ | GeForce の 32 bit の GUI → Start から gxfull → 戻る。起動でモニタが同期し直さない事、戻りの絵、`gfxmode test 32` の階調の帯が素直な事 |
| G4 | gfx2_exec_exit: 終了コード 10 が arg の bit 8〜15、ABORTED は 0。gfx2_wm_gx: 値の回し (640×350 と範囲の外が出ない)、Test の命令の行、10 で確認が開く・11 と 12 と失敗は文だけ、既定の Back で鍵が変わらない、Keep で保存 1 回、保存の失敗で Saved と出ない、0 行・FD・cfg 不可は理由と Back。変異: コードを載せない、種別の mask を外す、12 でも確認を開く、既定を Keep に | Cirrus・QEMU: `this device has fixed modes` と Back | Trident: Screen → 640×400 16bit → Test → 帯 → Enter → Keep → CUI → `gui`。もう 1 回は何も押さず 10 秒 → 残らない。GeForce の大きさは M4 と W1 の後 |

## 8. 像・常駐・媒体の予算、KAPI

| 物 | 増え |
|---|---|
| kernel の text + rodata | G1 +0.3 KiB (bootjson の検査)、G3 ±0.1 KiB、G4 数十 B。常駐の RAM は 0 |
| geforce.mod | G3 +0.3 KiB、.bss +1,536 B (直線の表を置く時) |
| LIB (静的) | 色の code +0.4 KiB が LIB を使う全部のプログラムに。GX 1 個に +4 B。表の 1,024 B は直接色の画面で色を入れた GX だけ。modekey.c +0.8 KiB は gfxmodes と gshell だけ |
| gshell.bin (約 340 KB) | G2 +2 KiB、G4 +5 KiB。シェル帯の上限の余りは実装者が今の像の検査で確かめる |
| os32gui +0.2 KiB、gfxmodes.bin +1.5 KiB (HDD、起動 FD に入れない)、sh +0.4 KiB (起動 FD に入る) | — |

- **KAPI は足さない** (M3 の v108 のまま)。足すのは静的な LIB の関数 2・型 1 (SDK ヘッダ) と LIB の内側の関数 2、kernel と gshell の間の arg の約束 1 つ。

## 9. 作らない物・確かめていない事・未決

| 作らない物 | 理由 |
|---|---|
| その場の切り替え (G5)、窓が開いたままの切替 | PM の決め (b)。次に GUI を始めた時から |
| 記憶の独自の上限、失敗の後の入り直し | PM の決め (e)。今の NOSPC と失敗の道で足りる |
| 640×480 の絵を中央に置く・拡大する | 口が増える。拡大は速さの仕組み |
| 直接色で、描いた後の色の書き替えを絵に反映する | 全部の画素の描き直しが要る |
| 16〜255 の既定の色を立方体・灰に揃える | M2 の決めの範囲。GUI は 0〜15 だけ |
| kernel が GFXMODE を読む、CUI のアプリに当てる、映らない時に自動で戻す仕掛け | ユーザー決定。試す時は 10 秒で戻り、保存は答えた後だけ |
| 親が gamma を変えた時の退避、GeForce の戻りの切替を減らす工夫 | 親 (gshell) は gamma を変えない。速さの工夫 |
| 装置の名つきの鍵、4・15 bit と 24 bit 詰め、外のリポジトリの直し | 一覧に無ければ既定で始める。見せ方は決定済み。H-7 |

確かめていない事 (段の最初に見る):
- gshell の WmGfx 経由の mode_set は今まで呼ばれていない (G2)。
- gf_v2 の層から head ごとの gamma の表を書いてよいか、層の検査が通るか。だめなら表示の層に 1 口足す (G3)。
- GeForce の戻りで mode の設定が何回起きるか (geforce_init の active の枝は今の走査を保つと書く。GD ADDENDUM §1 の表は init が home に戻すと読んでいる) (G3)。
- lib/bootjson を gfxmodes.bin と gshell に結べるか。gshell.bin の上限の余り。GeForce の実機の VRAM の量。診断 12 本が画面宛てか。

未決 (ユーザー):
- **U2 GFX=geforce で GUI を自動起動 (GUI=1) にした時、98 標準で始まる今の決まりを変えるか** — 推奨: 今回は変えない。候補 1・2 が実機で通った後に別の票で。
  - 変える所: gfx_config.h の `gfx_geforce_pref` と sys/kern/init/gf_production_cfg.c の `gf_production_configure` の GUI=1 の拒否を外す (数行)、設計書 3 つ (gf_production.md・sysconfig.md・gfx_core.md) と「GUI=1 拒否」の host の例、起動ページの geforce の注。
  - 危険 1: 電源を入れると 98 の文字の画面を経ずに GeForce の画面へ入る。配線やモニタが合わず映らない時、戻すのは FD 起動 → rm かシリアルだけ。
  - 危険 2: 決まりの理由 (F5・N4、2026-10-29) の出所はアーカイブで読んでいない。devinit の失敗で 98 標準へ落ちる道を GUI=1 の起動で通した試験は無い。
  - 変えない間: この構成では保存した mode が使われず、起動のたびにコンソールに 1 行出る (窓は出さない)。GeForce の画面の GUI は CUI から `gui` と打つ。
- **W1 (gfx-modes から持ち越し)** — モニタの型番と受ける範囲、今の配線が 31 kHz より上を通すか。答えが出るまで、実機の GeForce で試すのは 640×480@60 の 16・32 bit だけ。

## 確定 (2026-12-23、Opus の r2 の確認、PM が追記。**上の本文と食い違う所は、この節が正**)
- A (G1): 合成の口 `gfx2_draw_extended` の COMPOSITE も、src が INDEX8・dst が INDEX8 でない・表が有る時は、gx_sync の後に直接 `gx_ext_fallback` へ (+3 行、変異 1)。
- B (G1): 形式は `g->owner->session` を見る (借りた GX の session は 0 のまま)。試験に「INDEX8 の画面で借りた GX から色を入れても表を確保しない」。
- C (G4): 終了コードは全画面の子の owner の時だけ覚え、Test を押した印が有る時だけ使う。確認のページは after_exec の Restored の後に開く。
- D (G4): tests/gfx/gfx2_session_exit.py を回帰に入れる。
- LUT (G3): sys/dev/video/geforce/display/gamma.c に「直線に戻す」関数を 1 つ置き、ops から呼ぶ (gf_v2 から head の状態を書かない)。表はその場で書き、.bss を足さない。ops の契約の再生成を段に入れる。
- shlib から借りた GX に色を入れない (R4) 理由を注釈に残す。wide() へ分岐するのは鍵の設定の rc を見た後。
- U2: 今回は変えない (PM)。GFX=geforce・GUI=1 で 98 標準になるのは、ユーザー決定 2026-11-02「決定８はGUIの起動時に」(GF_FEAT1_DESIGN.md、起動時に GeForce の資源の予約と部品の登録をしない) に基づく。変えるには、起動時の部品の読み込み (kernel.c)・拒否 2 か所 (gfx_config.h・gf_production_cfg.c)・文書 7 つ以上の見直しが要り、別の票にする。候補 1・2 が実機で通った後にユーザーへ改めて聞く。それまで GeForce の GUI は CUI から `os32gui` で始める。
- W1 (モニタの範囲と配線) はユーザーの返事待ち。640×480 以外の実機の確かめだけが依る。
- 実装の順: gfx-modes の M2 → M3 の後に候補 1 (G1〜G3)、M4 の後に候補 2 (G4)。
