# PowerMac の画面を整数倍に広げて出す設計 (960x600・640x400)

> 出所: fable 起草、Opus・sol のレビュー、Opus の採否 (2026-12-27)。§8 は PM の追記で、実装と一緒に Opus がレビューした。
>
> 状態: **現行 (2026-12-27)** — 実装済み。QEMU で確認、G4 の実機は未確認。本来の解像度の切り替えは [RAGE128_HAL.md](RAGE128_HAL.md) で別に進める。

理由: G4 の OF の画面は 1920x1200 で字が小さい。ユーザー「取り急ぎ１。」(960x600 を縦横 2 倍)、「足していい」(PowerMac だけ、起動の絵・文字の画面にも効かせる)、「640 480の上下40pxをスキップして擬似的に対応するのは？」「取り急ぎその解像度で。」(640x400)。DECISIONS U160。

略: OF = sys/dev/video/of_fb、PM = sys/platform/powermac、V2 = sys/hal/gfx/v2、C = sys/hal/gfx/gfx_core.c。§1〜§7 は 960x600 の分。`modes`・転送・例外の行の倍率は、§8 の形が今の物。

## 1. 結論

この文書の行・倍率・既定は、of_fb で画面を出す時の物。Rage 128 の起動の画面は [RAGE128_DRV_DESIGN §8.3](RAGE128_DRV_DESIGN.md)。

- of_fb の mode の行を増やす。id 1 = 実の大きさ (1920x1200)、id 2 = 縦横 1/2 (960x600)。上の層は 960x600 の普通の画面として動き、VRAM へ書く `transfer` だけが 2 倍に広げる。
- 選び方は今の `gfxmode set 960x600` と Settings の Screen ページ。鍵 GFXMODE も今のまま。
- 起動の時に PM/console_text.c が GFXMODE を 1 回読み、合う行を of_fb の `default_mode` に入れる。次の起動から、起動の絵・文字の画面 (120 桁 37 行)・CUI から起動するアプリ・GUI の全部が 960x600 になる。
- 鍵が無い時の既定は 1920x1200 のまま。インストール CD も同じ。
- KAPI・SDK・LIB・gfxmodes.bin は変えない。共通の層は gfx_console.c の 1 行、gshell は §8-4 の判定だけ。

## 2. 今の道の事実 (実装に要る分)

- `of_fb_unbind` は表示を止めるたびに呼ばれ (of_fb_v2.c shim_stop)、mode_count と selected_mode を 0 にする。次の `of_fb_bind` が行を作り直す。**default_mode はどちらも触らない** — このまま触らない事 (触ると GUI から戻った時に実の大きさへ戻る)。
- 行の選び: `gfx_mode_pick` = modes[default_mode] (sys/include/gfx_hal.h)。文字の画面 (C の internal)、起動の絵と CUI のアプリ (C → try_backend)、GUI の準備 (C) が全部これを通る。
- 選んだ後は必ず init → enter → `of_fb_enter_frame` → `of_fb_reset_frame` (sys/hal/gfx/gfx_core_init.inc)。
- 起動の順: `gfx_boot_reserve()` (この中で最初の bind) → `gfx_console_init()` → `open_target()` → 起動の絵 (PM/console_text.c、PM/ppc_kernel.c)。default_mode は 1 つ目と 2 つ目の間で入れれば間に合う。
- 影 (v1 の CLIENT) と saved は実の大きさで確保済み。取り直さない。
- 全画面の子から戻る時、C は **hw_mode** で親の行を探す。2 行とも 0 だと必ず modes[0] になる。その後 C が親の id を v1 の別名の面 (実の大きさ) で当て直そうとして失敗し、GUI が落ちて CUI に戻る。だから modes[1] にだけ hw_mode = 2 を入れる。

## 3. 後端 (OF/backend_of_fb.c・.h)

1. `static GfxMode modes[2]` (今の `mode` を置き換える)。`.modes = modes`。
2. `of_fb_bind`: modes[0] は今の式のまま。幅が 8・高さが 2 で割れ、半分が `OF_FB_HALF_MIN_W` (640) × `OF_FB_HALF_MIN_H` (400) 以上なら
   `modes[1] = {.width = d->width/2, .height = d->height/2, .format = GFX_FMT_PACKED8, .pitch = d->shadow_pitch, .hw_mode = 2}`、mode_count = 2。それ以外は 1。`of_fb_reset_frame()` より前に入れる。定数 2 つは backend_of_fb.h に `#ifndef` で囲んで置く (検査が小さい値を入れる)。
   - 1920x1200 → 960x600、1600x1200 → 800x600、1280x1024 → 640x512。1024x768・800x600 は 1 行のまま。
3. `static void use_mode(void)`: `gfx_backend_mode(&gfx_backend_of_fb)` の width・height を fb.width・fb.height に写す。**fb.width・fb.height は論理の大きさ**になる。実の大きさは modes[0]、実の行の送りは fb.pitch。
4. `of_fb_reset_frame` の**先頭**で `use_mode()` を呼ぶ (`external_scanout = 0;` と `reset_origin();` の間、`transfer(...)` と `of_fb_scroll` の間には何も入れない。変異の目印)。
5. `void of_fb_select(const GfxMode *m)` (新設、公開): selected_mode = m、`use_mode()`。消さない。
6. `query`: `mode.` を今の行 (`gfx_backend_mode`) に替える。
7. `transfer`: dest_row の計算 の直後、`protected_rows` の比べ の前に
   `if (fb.width < modes[0].width) { transfer2(row, dest_row, first, end); continue; }`。
   比べは `<` (`!=` にすると、bind を通らない gfx2_endpoint_restore が 2 倍の道に入る)。ほかの行は変えない。
8. `transfer2` (新設、static、約 18 行):

```c
/* Double each committed logical pixel onto two physical rows. */
static void transfer2(u32 row, u32 dest_row, u32 first, u32 end)
{
    const u8 *in = saved + row * fb.width + first;
    /* A half-size image leaves three quarters of saved free. */
    u8 *line = saved + fb.width * fb.height;
    for (u32 i = 0; i < end - first; i++)
        line[2 * i] = line[2 * i + 1] = scan_index[in[i]];
    for (u32 y = 2 * dest_row; y < 2 * dest_row + 2; y++) {
        if (y < fb.protected_rows) continue;
        volatile u32 *dest = (volatile u32 *)(fb.display + y * fb.pitch + 2 * first);
        for (u32 i = 0; i < (end - first) / 2; i++) dest[i] = ((const u32 *)line)[i];
        KDEBUG_ACCOUNT(gfx_counters.present_bytes += 2 * (end - first));
    }
}
```

   端の語の隣の画素は saved から出るので今と同じに保たれる。scan_index は引き直しが無い時は恒等。protected_rows は実の行。
9. `set_mode` フック・`of_fb_scroll`・色・カーソルは触らない。

## 4. 切り替え (OF/of_fb_v2.c)

- `surface_copy` の面の検査を `surface_check(c, head, s, m)` に分け、大きさを引数の行 m と比べる。条件の字面 `s->fmt != GFX2_FMT_INDEX8 || s->w` は残す。`shim_flip` は今の行で check → of_fb_replace。
- `shim_mode_set`: m が無い・cm != 1・INDEX8 でない・`m->id - 1 >= mode_count`・w・h が `modes[id-1]` と違う → NOSYS。
  順: surface_check (行き先の行) → `of_fb_select(行)` → `gfx_current_height = 行の高さ` → `of_fb_replace`。select より後に失敗する所は無い。同じ行でも同じ道でよい。
- `gfx_current_height` は of_fb_v2.c に `extern int` で宣言する (backend_geforce.c と同じ書き方)。backend_of_fb.c には置かない。
- 確保 (DRAW・走査の面) は共通が mode_set の前に済ませる (V2/modeset.c)。足りなければ画面は変わらない。

## 5. 文字の画面と起動

1. PM/console_text.c に `static void default_mode_from_config(void)` を足し、`gfx_boot_reserve();` の次の行で呼ぶ:
   `bootcfg_get("GFXMODE", key, sizeof(key)) == 1` かつ `bootjson_mode(...)` が 1 かつ `hz` が 0 か 60 の時だけ、modes を順に見て w・h が同じ番号を `gfx_backend_of_fb.default_mode` に入れる。どれか欠けたら何もしない (実の大きさ)。保存した深さは見ず、同じ大きさの 8 bit の行を選ぶ。読むのは起動の時の 1 回だけ。
2. sys/kern/console/gfx_console.c を `rc = gfx2_mode_find(a, head, a->head[head].mode_id, &mode);` にする (0 番目の行 → head の今の行。`gfx_console_init` が先に mode_id を入れている)。
3. `display_provider_console_return`: `open_target()` が通った後に `mouse_set_bounds(0, 0, target.width - 1, target.height - 1)` を 1 行 (sys/hal/input/mouse_pointer_contract.h)。GUI の大きさが文字の画面と違う時 (選んだ後の再起動の前など) に、マウスが届かない所・はみ出す所が出るのを直す。
   `if (!rc) of_fb_leave_palette();` と `if (!rc) rc = open_target();` の 2 行の並びは変えない (変異の目印)。
4. `fault_line`: 引数を行番号 (0・1) にし、`u32 scale = target.width * 2 == fb->width ? 2 : 1;`、top = PM_RH_TOP + 行 × 16 × scale、1 画素を scale × scale で書く。範囲の比べも scale 倍。64 字 × 16 = 1024 画素で収まる。
5. 触らない: PM/display_provider.c、PM/ppc_kernel.c、PM/usb_platform.c (座標は論理のまま合う)、起動の絵 (960x600 の中央に 640x400)。

動き:

| 場面 | 大きさ |
|---|---|
| `gfxmode set 960x600` の直後、再起動の前 | 文字の画面は 1920x1200 のまま。次に始めた GUI は 960x600 |
| 再起動の後 | 起動の絵・文字の画面・CUI のアプリ・GUI の全部が 960x600 |
| その後 `gfxmode set 1920x1200`、再起動の前 | GUI は 1920x1200、文字の画面は 960x600 |
| その後 `gfxmode set default`、再起動の前 | GUI も 960x600 のまま (装置の既定がまだ 1/2)。再起動で全部 1920x1200。直さない |
| 全画面の子が 1920x1200 に替えて終わる | 親の 960x600 に戻る |

## 6. 触るファイル

| ファイル | 中身 | 見込み |
|---|---|---|
| OF/backend_of_fb.c・.h | §3 | +45 −5 |
| OF/of_fb_v2.c | §4 | +14 −8 |
| PM/console_text.c | §5 の 1・3・4 | +24 −8 |
| sys/kern/console/gfx_console.c | §5 の 2 | +1 −1 |
| tests/support/fixtures/gfx2/ | §7 | +35 |
| docs (PM) | GUI_MODES_DESIGN §3-3 と §9 に PowerMac の例外を 1 行ずつ。この稿を docs/decisions/ppc/ へ | — |

## 7. 検査 (新設 0・変異の追加 0)

- **gfx2_of_pixels に場面 1 つ**: 取り込みの前に下限を 4 と 2 に定義。今の場面は高さ 5 なので 1 行のまま変わらない。最後に高さ 4・protected_rows 2 で bind → mode_count 2 → id 2 で 4x2 の面を出す → 実の 0・1 行目は 0xab のまま、2・3 行目に各画素が 2 つずつ並ぶ、行末の詰め物は 0xab → id 1 で 8x4 の面を出すと等倍 → unbind。
- 模型に足す記号:
  - gfx2_of_pixels.c: `int gfx_current_height;`
  - gfx2_of_model.inc: `bootcfg_get` (0 を返す)、`extern int bootjson_mode(...)` の宣言 1 行 (実体を出す。wm_mode.c と同じ)、`mouse_set_bounds` (空)
  - gfx2_session_switch.c (console_text.c を直に取り込む): `mouse_set_bounds` (空)。リンクで足りなければ上の 2 つも
  - 取り込むヘッダが増えた検査は registry の入力の一覧も直す。
- 字面を保つ変異の目印 — backend_of_fb.c: gfx2_child_external・_remap・_of_shadow・_of_transfer・_of_saved・_of_origin・_of_reset、of_pixels_front_shift、gfx2_of_span・_physical_index・_origin・_rgb444・_palette_grant・_session_palette_grant・_repaint_shadow、of_skip_first、of_dac_direct・_leave・_reenter・_fixed・_kernel、ppc_palette_fixed。of_fb_v2.c: gfx2_video_scanout_rgb・gfx2_of_fake_flip。console_text.c: fbcon_swap_rb・attach・of_dac_console_start・of_dac_console_return。gfx_console.c: bigfb_flip。
  `if ((u32)dest_row < fb.protected_rows) continue;` を 2 か所に書かない (transfer2 は変数 y)。
- 回す物: gfx2_of_pixels・of_session・of_dac・session_switch・endpoint_restore・video_alloc・video_sdk・sdk_golden・ppc_fb_band・ppc_palette_dac。確定は os32-touched-checks で引く。gfx_console.c に触るので、ビルドは os32-delegate の決まりに従う (PowerMac は必ず)。

## 8. 640x400 の行

信号は OF の作った大きさのまま。640x400 を入る最大の整数倍に広げ、中央に置き、余りは黒くする。

### 8-1 行
- n = min(実の幅 / 640, 実の高さ / 400) (整数の割り算)。n >= 1 で、実の大きさが 640x400 そのものでなく、1/2 の行も 640x400 でない時に、行 {640、400、PACKED8、pitch = 影の pitch、hw_mode = その行の id} を最後に足す。`modes[3]`。
- 例: 1920x1200 → 3 倍・余白なし。640x480 → 1 倍・上下 40 行ずつ。800x600 → 1 倍・左右 80、上下 100。1280x1024 → 2 倍・上下 112。1600x1200 → 2 倍・左右 160、上下 200。
- 1/2 の行の条件は変えない。1/2 の行が無い画面では 640x400 が id 2 になる。hw_mode は 0 でない id と同じ値 (§2 の親の復帰のため)。
- 640・400 は§3 の下限の定数 2 つと同じ値なので、同じ定数を使う (検査の模型が小さい値を入れられる)。

### 8-2 転送
- 今の行の倍率 n と、置く所 (x0, y0) を use_mode で 1 回だけ計算して static に持つ。n = min(実の幅 / 論理の幅, 実の高さ / 論理の高さ)、x0 = ((実の幅 − n×論理の幅) / 2) を 4 の倍数に切り捨て、y0 = (実の高さ − n×論理の高さ) / 2。1/2 の行では n = 2・余白 0 で今と同じ動き。
- transfer2 を n 倍に広げる: 1 画素を n 個並べて行の作業域へ、同じ行を n 行、`fb.display + (y0 + n×dest_row + k) × fb.pitch + x0 + n×first` へ 32 bit の語で写す。保護する行は実の行で比べる。作業域は saved の論理の面の後ろ (n×幅 バイト。上の例の全部で収まる)。
- 2 倍・3 倍の道に入る判定を `fb.width < modes[0].width` から「論理の画素の数 < 実の画素の数」(幅×高さ) に替える。640x480 に 640x400 を置く時は幅が同じだから。modes[0] が 0 のままの gfx2_endpoint_restore は今の道に留まる。
- 余白: 余白のある行を選んだ時 (of_fb_select) と of_fb_reset_frame で、実の画面の余白だけを番号 0 (scan_index を通した値) で塗る。余白の無い行では何もしない。保護する行は飛ばす。32 bit の語で書く。行末の詰め物には書かない。
- 色の引き直し (scan_index が変わる時) の全面の転送の所でも、余白を同じ関数で塗り直す。

### 8-3 例外の行 (fault_line)
- `scale = target.width ? fb->width / target.width : 1` (整数、1〜3。文字の画面を開く前の例外では target.width が 0)。置く所は今のまま実の画面の左上。64 字 × 8 × 3 = 1536 で 1920 に収まる。収まらない時は今の範囲の比べで切れる。

### 8-4 画面で動かして見つけた 2 つ

- 面の上限 (`caps` の max_w・max_h・max_pitch) は modes[0] (実の大きさ) から決める。今の行から決めると、960x600 で起動した後に 1920x1200 の面を作れず、`gfxmode test 1920x1200` も Settings の Test も断られる。
- Settings の Screen ページは「設定ファイルが読めるか」(`boot::cfg_usable`) だけを見る。前は起動の画面ドライバの候補の数も条件で、候補の無い PowerMac では必ず断った。

## 9. 受入

QEMU の mac99 (7400) に HDD からの起動で、2026-12-27 に見た物:

| 画面 | 見た事 |
|---|---|
| 1920x1200 | `gfxmode list` が 3 行。`gfxmode test 960x600` の色の帯と四隅。保存 → 再起動で、起動の絵・文字の画面 (120 桁)・GUI が 2 倍。GUI から全画面の子 (gxfull) を 2 回起動して戻る。640x400 は文字の画面 (80 桁) と GUI が 3 倍で余白なし |
| 800x600 | `gfxmode list` が 2 行。640x400 が中央、周りが黒。再起動の後の起動の絵・文字の画面 (80 桁 25 行)・GUI のスタートメニューと設定の画面 |

960x600 で起動した後: 文字の画面から `gfxmode test 1920x1200`、GUI の Settings → Screen から 1920x1200 と 640x400 の Test、答えないと 10 秒で戻る、GUI → 文字の画面、`gfxmode set default` → 再起動で 1920x1200。

確かめていない事: G4 の実機 (見え方と速さ)。文字の画面へ戻った後のマウスの届く範囲 (シェルの画面には矢印が出ないので、画面では見ていない)。カーネルの例外の行の拡大。1280x1024 と 640x480。

残した軽い点 (どれも余白の出る大きさの時だけ): 例外の行は余白に出て、次の切り替えまで残る。色の口の無い装置では、色を変えるたびに余白も塗り直す。
