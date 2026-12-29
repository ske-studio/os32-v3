# 256 色の絵に色の表をつけて展開・拡大する口 (pal-blit)

> 状態: **確定 (2026-12-29)、実装は段 1 から**。起草 fable、レビュー Opus・sol、採否 Opus。行番号は書かず、関数の名前で指す。

## 0. 要約

INDEX8 の絵を、256 個の色の表をつけて RGB565・XRGB8888 の面へ展開し、同時に拡大する。
口は拡張の記録 1 つ `GFX2_EXT_PAL_BLIT` (11)。KAPI v126、関数は足さない。カーネルは装置が受ける時だけ実行し、受けなければ NOSYS。カーネルに CPU の道は足さず、ライブラリの今の帯の道に落ちる。
受けるのは GeForce 6200 だけで、縦横とも等倍か 2〜10 倍の整数倍。hal-emu・Rage 128・Trident は今と同じ道・同じ速さ。
アプリの呼び方は変わらない (`gfx2_draw_palette` の後の `gfx2_draw_stretch`・鍵なしの `gfx2_draw_copy`)。zsnes は画面を結ぶ時に能力を 1 回照会し、使える時だけ拡大の元を INDEX8 にする。

## 1. 口

`os32_gfx2.h` に `#define GFX2_EXT_PAL_BLIT 11u`、`os32_gfx2_ext2d.h` に:

```c
typedef struct {
    GFX2_ExtHeader h;        /* code = 11、bytes = sizeof */
    GFX2_Op op;              /* op = GFX2_OP_STRETCH、rop = 0xCC、flags は GFX2_F_CLIP だけ */
    unsigned long pal[256];  /* 0x00RRGGBB。番号 i の色 */
} GFX2_PalBlit;              /* 1112 B */
```

- 等倍の写しは `sw == dw`・`sh == dh` の STRETCH。元の四角と先の四角は切る前のまま渡し、切り抜きは書く画素を減らすだけ。
- 色: 番号 → 表 → 先の形式 (565 は各色の上の bit、8888 の X は 255)。位置は `sx = sr.x + ((2*i+1)*sr.w)/(2*dr.w)`。
- INVAL: `op` が STRETCH でない、`flags` に CLIP 以外、元が INDEX8 でないか描画面、先が RGB565・XRGB8888 でない。NOSYS: 装置が受けない。
- 使うのは直接の `gfx2_extended` か、ライブラリの自動の選択。`gfx2_draw_extended` は受けない (INVAL)。ヘッダに 1 行書く。
- `gfx2_ext_caps(a, gen, 11)`: 先を RGB565 と XRGB8888 の 2 回、64×64 の試しの面で `gfx2_ext_single(check = 1)`。両方受けたら `hw = now_hw = exact = 1`、違えば全部 0。`now_sw` は 0。
- 照会と実行は、同じドライバの判定 1 か所を通す。照会が 1 で実行が NOSYS になるのは、倍率が条件の外・面が大きすぎる・元が主記憶に落ちた時だけで、どれもライブラリの帯の道で正しい絵が出る。

## 2. カーネル

- `extended.c`: `command_bytes` に 1 行。`gfx2_extended_for` の範囲の検査の前に、番号 11 で大きさが合えば `gfx2_ext_2d` へ渡す行。`gfx2_ext_caps_for` に `else if` の枝 1 つ。範囲の検査の行と caps の番号の行は変異の目印なので書き換えない。
- `extended_2d.c`: `gfx2_ext_2d` で見出しを写した次に `if (header.code == GFX2_EXT_PAL_BLIT) return pal_blit(caller, a, cmd);`。
- `static int pal_blit` (約 35 行) の順: 記録を `static` の 1 個へ写し、番号と大きさを照合 → `op` と `flags` の検査 → `gfx2_prepare_actual` → 元の role と両方の形式の検査 (先は `gfx2_surface_format`) → 切り抜きが空なら 0 → 先が描画面なら `binding.backing` に替える (無ければ NOSYS) → `op.dst = 1`・`op.src = 2`、`ref = {先 W, 元 R}` → `gfx2_ext_single(check = 0)` → 成功して先が描画面なら `gfx2_dirty_mark`。
- `gfx2_plan_ext`・`run_sw`・`run_bands`・`sw_stretch.c` は触らない。

## 3. ライブラリ

- `transfer.c` に `static int palette_blit(GXSurface *d, const GFX2_Op *op)` (約 20 行)。`op->op` が ALPHA、`op->flags` が 0 でない、先の転送形式が RGB565・XRGB8888 でない、のどれかなら NOSYS。
- 違えば `gfx2_draw_flush` → 記録を組む (`op` は STRETCH に替える。COPY は端を直した後の両方の四角を使う。`pal` は `index_rgb` の写し。`static` 1 個) → `GX_CALL(extended)` → 成功したら番号を拾う。
- `blit` の「色の表を持つ直接色の画面」の枝の中で先に呼び、NOSYS の時だけ `wide` へ行く。ほかの値はそのまま返す。その条件の行は変異 `gx_skip_wide` の目印なので書き換えない。
- 番号を拾う: `queue.c` の今ある `submit(g, q, NULL, 0, &done)` を呼ぶ 1 関数。空の `submit` は最後に出した fence を返す。これで `gfx2_draw_flip`・`gx_sync`・`gfx2_draw_palette` が描き終わりを待つ。

## 4. GeForce 6200

**受ける条件** (`gf3d_quad.c` の `setup` の枝、COMPOSITE の次): `dw % sw == 0`・`dh % sh == 0`、商がどちらも 1〜10、元が主記憶でも別名でもなく先と別の面、幅と高さが 4096 以下。先は `quad_plan` の今の条件に「ARGB8888 でない」を足す。ほかは NOSYS。
整数の k 倍では、読む位置が画素の境から 1/(2k) 以上離れる (10 倍で 0.05 画素)。端数の倍率は境の真上に来る事があるので受けない。

**置き場**: 色の表は固定枠 1020 (`gf3d.h` の `GF3D_FRAG_PAL`、1 枠 1024 B = 256 色)。枠の割り当ては [GFX3D_GEFORCE](GFX3D_GEFORCE.md) §4.2 の置き場の表。今の状態に `u8 pal` を足す (3D の作り直しで 0 に戻る)。`gf_v2_ops.c` の `case` 2 か所に番号 11 を足す。

**texture**: `issue_quad` の動画の行の隣で直に積む。元は面全体の番地・pitch・大きさで結び、四角の原点は頂点の座標にだけ入れる。予約の語は動画と同じ +22。
- 単位 1 = 番号: `0x1a20` に `{元の番地, 0x0001e128 | (VRAM 1 / GART 2), 0x00030303, 0x80000000, 0x0000aaff, 0x01013fd6, 元.w << 16 | 元.h, 0}`、`0x1844 = 0x00100000 | 元.pitch`。NV12 の Y の面と同じ語。
- 単位 0 = 表: `0x1a00` に `{枠 1020 の番地, 0x00018519, 0x00030303, 0x80000000, 0x0000aae4, 0x01013fd6, 0x01000001, 0}`、`0x1840 = 0x00100000`。bicubic の表から、幅 256・最近点・横を端で止める、の 3 つを替えた物。

**fragment**: `gf3d_fragment_put(g, 列, 20, 0x04000000, dl)`。

```
17028200 1c9dc801 0001c800 3fe1c800   texr r0.x, a[tex0], t[1]       番号 i を i/255 で読む
04000200 1c9c0000 00000002 0000aa02   madr r0.x, r0.x, imm.x, imm.y  × 255/256 + 1/512
3f7f0000 3b000000 00000000 00000000   定数
17001e00 1c9c0000 0001c800 0001c800   texr r0, r0.x, t[0]            表を引く
01401e81 1c9dc800 0001c800 0001c800   mov r0, r0 + 終わり
```

表の座標は (i + 0.5)/256 = 画素 i の真ん中。浮動小数点の演算はカーネルに足さない (定数は語、頂点は `gf3d_f32`)。

**表の中身**: XRGB8888 は `0xff000000 | rgb`。RGB565 は各色を 5・6・5 bit に切り、n が 0 なら 0、ほかは `min(255, 255*n/M + 1)` (M は 31、緑は 63) に広げる。今の `rgb()` は使わない。
この式は、上の bit を採る・切り捨て・四捨五入 (単精度と半精度) の 5 通りの縮め方のどれでも、全部の n が元に戻る。bit の複製と切り上げの割り算は、戻らない値がある。装置がどれで縮めるかは手本から言えないので、実機の照合 (§7) を受入の条件にする。565 だけ外れたら、受ける先の形式から RGB565 を外す。

**順**: 前の描画 → 同じ FIFO の IFC で表を書く → IFC の終わりを待つ → texture の cache を掃く (`0x1fd8` = 2・1) → 次の描画 → `0x0110`。前の描画が古い表を読み終えてから書かれる。`pal_now[256]` と `gf3d.pal` は上げが成功した後に書く。表が同じなら上げない。

## 5. ほかの装置

- GeForce のほかは、番号 11 に NOSYS を返す。今と同じ道。
- Rage 128: 手本にあるのは CI8 = 2 と `LOAD_PALETTE` (`0xC0002C00`)・`SCALE_3D_CNTL` の bit 11 の名前だけで、表を送る手順も使う所も無い。Mesa は CI8 の描画を全部断る。診断も設定も作らない。

## 6. zsnes (別リポジトリ、段 2)

`apps/zsnes/os32/screen.c`。`static int indexed;` と `static u32 colors[VIDEO_COLORS];` を足す。
- `bind_screen`: 形式が RGB565・XRGB8888 で、`gfx2_ext_caps(…, GFX2_EXT_PAL_BLIT, &c)` が 0、`c.now_hw` が 1 なら `indexed = 1`、違えば 0。1 の時は最初に全色を送る (`dirty_first = 0`・`dirty_end = VIDEO_COLORS`)。`converted` の条件は変えない。
- `os32_screen_color`: `indexed` なら `expand6` で作った 0x00RRGGBB を `colors[]` に入れ、変わった時に範囲を広げる。その後、今の枝で `pixels[]` も作る (等倍の道が使う)。
- `flush_palette`: 送る元を `indexed ? colors : pixels` に。
- `draw_frame`: 拡大用の `source` を `indexed ? GFX2_FMT_INDEX8 : format` で作る。等倍の道は変えない。
- `put_frame`: `indexed && target == source` なら変換せず生の番号を送り、cpp は 1。
- 装置の名前での分岐は無い。256 色・16 色・1555 の画面は今のまま。

GUI の窓の中の 256 色のアプリは鍵つきの写しなので、この口では置き換わらない。

## 7. 診断 `gfxdiag palblit`

先は {XRGB8888, RGB565} の VRAM の面、元は INDEX8 の VRAM の面で、0〜255 の全部の番号を含む。形式ごとに:
1. `full`: 2 倍の全面 256×224 → 512×448。時間を測る。
2. `scale`: 小さい四角 (元の原点は奇数) を 1〜10 倍の全部で、奇数の切り抜きつき。
3. `table`: 表 A と表 B を、待たずに続けて別の領域へ描き、両方を照合する。

番兵も含めて READBACK で全画素を §1 の式と比べる (8888 は 32 bit 全部)。終わりは空の `gfx2_submit` の番号で待つ。
出力は 1 画面 (12 行) に収める。見出し `gfxdiag palblit: px/g = pixel_errors/guard_errors`、形式ごとに `<形式> full <時間>us px/g  table <時間>us px/g` の 1 行と、`scale 1-5`・`scale 6-10` の時間の行と px/g の行。誤りは最初の 1 画素の位置・読んだ値・期待を 1 行。NOSYS なら `gfxdiag palblit FAIL not HW`。

誤りの読み方: 全部違う → 組み替えた命令か表の texture の語。番号が 1 ずれる → 座標。565 の下の bit だけ → 縮め方。大きい倍率だけ → 補間の精度 (上限の 10 を下げる)。表 A の側だけ違う → 順。

## 8. 段

登録検査は足さない。変異の目印の行は書き換えず、行を足す。

| 段 | 触る所 | 受入 |
|---|---|---|
| 1 OS32 の側を全部 (約 250 行 + 文書)。読む節 §1〜§5・§7、[GFX3D_GEFORCE](GFX3D_GEFORCE.md)、[KAPI_SPEC](../../KAPI_SPEC.md) §3-1 | `os32_gfx2.h`・`os32_gfx2_ext2d.h`、Rust の `gfx2.rs`・`gfx2_ext2d.rs`、`kapi.json` (v126)、`extended.c`・`extended_2d.c`、`transfer.c`・`queue.c`、`gf3d.h`・`gf_v2_ops.c`・`gf3d_quad.c`、`gfxdiag.c`。文書 = KAPI_SPEC、HAL_V2_DESIGN の拡張の行、GFX3D_GEFORCE の枠の表と fragment の一覧、GeForce の layers.md | NP21/W の 16・32 bit で今の絵のまま、`palblit` は `not HW`。**実機 Ra266 で `palblit` の全行が誤り 0** |
| 2 zsnes (約 30 行)。読む節 §3・§6。段 1 の実機の後 | `screen.c` | 実機の 16・32 bit で、色が 256 色の画面と同じ (起動と画面の切り替えの直後も)、1 枚の時間と `hal_transfer` の前後、音の途切れとこま落ち、小さい画面が今と同じ。NP21/W では時間が今と変わらない |

段 1 の触る既存の検査: `gfx2_reserved_status`・`gfx2_ext2d_entry`・`gfx2_draw_abi`・`kapi_abi`・`kapi_sync`・`gfx2_draw_l0`・`gfx2_gx_band`・`gfx2_gx_queue`・`gfx2_gx_extended`・`gfx2_sdk_golden`・`gfx2_masked_rop`・`gfx2_composite`・`gfx2_submit_fault`・`gfx2_gf_route`・`gfx2_gf_transfer`・`gfx2_layer_issue`・`gfx2_gfxdiag_image`。`gfx2_gx_band` は拡張の呼び出しを数えるので、鍵なしの INDEX8 → 直接色が通る所があれば期待を合わせる。

## 9. 決めなかった事・未確認

- 使い手が出たら決める: 鍵、filter、先が ARGB8888・1555、端数の倍率、hal-emu の命令、表を GART に置いて待たずに替える形、Rage 128。
- 実機で未確認: 組み替えた fragment の 2・4 行目、表の texture の語、装置の色の縮め方、効き目の数字。
