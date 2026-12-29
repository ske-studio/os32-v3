# 仮想 VDP — 設計 (v4)

> 状態: **確定 (設計だけ、実装は v4)** (2026-12-29、DECISIONS U182。起草 fable → レビュー Opus・sol → 採否 Opus → 直し fable → PM)。ユーザーの決定は末尾の「l. ユーザーの決定」(本文では DECIDED と番号で引く)。世代 3 の数 (BG の枚数・解像度) は、測定 [VDP_MEASURE](VDP_MEASURE.md) (本文では MEASURE) の 1 回目が済むまで仮。装置の一覧は [DEVICE_LIST](../DEVICE_LIST.md)。
> 前提: 前景 1 本・協調切替・攻撃者なし・装置の故障の手当てなし・前の版との互換は考えない (POLICY_DEV §10)。足りない機能のための別の道は作らない。
> 略号: 3d = docs/decisions/gui/GFX3D_DESIGN.md、3g = GFX3D_GEFORCE.md、3l = GFX3D_LIB.md、PB = PAL_BLIT_DESIGN.md、SP = SURFACE_PLACEMENT.md、AV = docs/decisions/sound/AV_HAL_DESIGN.md、IO = docs/decisions/IO_TIER_DESIGN.md。GF/ = sys/dev/video/geforce、V/ = sys/hal/gfx/v2、L/ = userland/lib/g3d、U/ = userland/lib/gfx/v2。ソースはファイルと関数の名で指す。

## a. 結論と、アプリの作者から見える物

1. **足すのはユーザーランドの静的なライブラリ 1 つ `libos32vdp`。** カーネルに新しい HAL も KAPI の関数も足さない。カーネルの側の変更は、能力の欄 2 つを世代に付け替える事だけ (b)。今あるライブラリには 2 か所足す: libos32g3d に `g3d_upload_rect` の 1 本 (f-2)、libos32gfx2 の `gfx2_draw_copy_sid` に拡大 (e)。
2. **アプリは `vdp_caps` を 1 回呼べば、世代・使える機能・上限が分かる。** 同じアプリが、世代 3 では全機能、世代 0〜2 では CPU の絞った版で動く。絞った版に無い機能は、呼んでもエラーにせず、決めた形で絵を減らす (c-1)。
3. **世代 3 は小数の面に頼らない。** タイル・地図・色の表は 8 bit の整数の面 (L8・ARGB8888) に置き、fragment のプログラムが 地図 → 模様 → 色 の順に 3 回引く (引いた値で次を引く「たどる読み」は 2 段)。ラインスクロール・カラムスクロール・アフィンは表にせず、**スクロールが同じ行の帯ごとに四角を 1 枚**描く (d-2)。
4. **アプリの口は 7 関数。** 1 フレームぶんは構造体 `VDP_Frame` にまとめて `vdp_frame` に渡す。
5. **世代 3 はエミュレータで試せない** (仮想カードは自作のプログラムを受けない)。世代 3 の受入は Ra266 の実機だけ。CPU の版は NP21/W・QEMU・両方の実機で同じ手順。

アプリから見える物: `#include <os32/os32_vdp.h>`、`libos32vdp.a`・`libos32g3d.a`・`libos32gfx2.a` を結ぶ。画面は今までどおり `gfx2_draw_enter` で開いた `GX` を渡す。

```
 アプリ (ゲーム)
   │ vdp_caps / vdp_open / vdp_tiles / vdp_map / vdp_palette / vdp_frame / vdp_close
 ┌─┴ libos32vdp (新、静的、両機種で同じソース。userland/lib/vdp) ─────────────┐
 │ vdp.c      公開の 7 関数。CPU の版か世代 3 の版へ振り分ける                 │
 │ vdp_cpu.c  CPU の版 (世代 0〜2 と 256 色の画面。256 色の 1 枚を主記憶で作る) │
 │ vdp_gpu.c  世代 3 の版 (表を送り、帯とスプライトの四角を並べる)              │
 │ vdp_calc.c 中の 4 関数 (g3d を開く・プログラムを組む・四角を描く。f-2)       │
 └──┬─────────────────────────────┬─────────────────────────────────────────┘
    │ (CPU の版)                   │ (世代 3 の版)
 libos32gfx2 (今ある: 面・色の表・拡大・出す)   libos32g3d (今ある: 束・texture・g3d_asm。足す口は g3d_upload_rect)
 ═══╪═════════════════════════════╪═══ KAPI (関数は足さない) ═══════════════
 表示の HAL v2: 2D の命令、拡張の記録 (束 43・3D 32〜42・PAL_BLIT 11)、出す
 ドライバ: pc98・pegc・cirrus・trident・geforce・hal_emu / of_fb・rage128
```

層の決まり: VDP は装置の名前を見ない。見るのは世代と画面の色数だけ。装置ごとの差 (面の並び・命令の語) はドライバと libos32g3d の中 (DECIDED 2・3)。

## b. 世代の番号をアプリへ見せる口

**置き場**: `GFX2_Caps` (sdk/include/os32/os32_gfx2.h) の今の欄 `tier3d_now`・`tier3d_hw` を、`gen_now`・`gen_hw` に名前を替え、値を世代 0〜3 にする。構造体の大きさ (264 B) と欄の位置 (12・16) は変わらない。取る口は今の `gfx2_caps(a, &caps, sizeof caps)` のまま。同じ意味の数を 2 つ持たない。欄の意味を変えるので、KAPI の版と ABI の世代を上げる ([ABI]、KAPI_SPEC §3-4)。

| 世代 | 約束 | 決める所 | 今のドライバ |
|---|---|---|---|
| 0 | 画面に出す (描くのは CPU) | 中核: 下のどれでもない | pc98・pegc・of_fb |
| 1 | 塗り・写しをカードがする | 中核: `caps2d_hw` に FILL と COPY の両方がある | cirrus・trident |
| 2 | 固定機能の 3D | ドライバが `gen_hw = 2` と書く | rage128・hal_emu |
| 3 | fragment のプログラム | ドライバが `gen_hw = 3` と書く | geforce |

- **ドライバが書くのは 2・3 だけ。** `gen_hw` は装置の世代。`gen_now` は、3D が今動く時だけ `gen_hw` と同じ値にし、動かない時は 0 のままにする。条件は今 `tier3d_now` を立てている所と同じ: GeForce は `gf3d_fragment_caps` (3 を書く)、Rage 128 は `r128_3d_caps` (`r128_send_kind() >= 2` の時に 2)、hal_emu は両方 2。GF/gf_v2_ops.c の `caps` の `if (o->tier3d_now)` (形式を足す条件) は、名前だけ替えれば今と同じ意味で残る。
- **0・1 は `gfx2_caps` だけが決める** (V/caps.c。アプリへ返す写しにだけ書き、`a->caps` は変えない)。`base` = provider の `native_hw` を足した後の `caps2d_hw` に FILL と COPY の両方があれば 1、無ければ 0。`gen_hw` < 2 なら `gen_hw = base`。`gen_now` < 2 か、`arch_cpu_3d_ok()` が 0 (U162) なら `gen_now = base`。
- **中核の 3D の関門**は `a->caps` を見るので、「`tier3d_now` ≠ 0」を「`gen_now` ≥ 2」に替える: V/extended.c の `gfx2_mpeg_caps` と `gfx2_ext_caps_for` (43 と 3D の面の照会。`hw` は `gen_hw` ≥ 2、`now_hw` は `gen_now` ≥ 2)、V/ext_list.c の `gfx2_ext_list_prepare`。L/g3d_list.c の `prepare` の CPU の道が `tier3d_now = 1` と上書きしている代入は消す (世代はカーネルの答えのまま)。
- 動画の重ね合わせは世代に入れない (今は世代 1 の Trident も持つ)。動画は今までどおり拡張の番号ごとに `gfx2_ext_caps` で聞く。
- 利用者の入口: `ver` の GFX の行の末尾に `gen=N` (`gen_now`) を足す (両機種で同じ形)。

## c. VDP の範囲

### c-1. 機能の表 (アプリは `vdp_caps` の `features` と上限で 1 回で分かる)

| 機能 | bit・上限の欄 | 世代 3 (16・32 bit の画面) | CPU の版 | CPU の版での減らし方 | 「ある」と言い始める段 (世代 3 / CPU) |
|---|---|---|---|---|---|
| 仮想の画面 | `max_w`・`max_h` | 256×192〜640×480 (仮) | 256×192〜320×240 | `vdp_open` が大きい画面を INVAL | V5 / V2 |
| BG の枚数 | `bgs` | 4 (仮) | 2 (仮) | BG 2・3 は描かない | V6 (V5 は 0) / V2 |
| タイル 8×8・16×16 (BG ごと) | — | ○ | ○ | — | V6 / V2 |
| タイルの数 | `tiles` | 16384 (8×8 で数えて) | 4096 | 範囲の外は INVAL | V5 / V2 |
| 地図の 1 辺 (BG ごと、2 の累乗) | `map_max` | 32〜128 タイル | 32〜64 | `vdp_open` が INVAL | V5 / V2 |
| 色 | `colors`・`pal_rows` | 256 色 × 256 行 | 画面の色数 (256、PC-98 標準は 16) × 1 行 | 行 1 以上への `vdp_palette` は捨てる | V5 / V2 |
| タイルごとの色の足し・左右上下の反転・「前」 | — | ○ | ○ | — | V6 / V2 |
| BG 全体のスクロール | — | ○ | ○ | — | V6 / V2 |
| ラインスクロール (行ごとの横・縦の足し) | `VDP_F_LINE` | ○ | ○ | — | V6 / V2 |
| カラムスクロール (16 画素の列ごとの縦の足し) | `VDP_F_COLUMN` | ○ | × | 足しを 0 として描く | V6 / — |
| ラスターパレット (行ごとに色の行を選ぶ) | `VDP_F_RASTER` | ○ | × | 全部の行が行 0 | V6 / — |
| アフィンの BG (回転・拡大縮小・行ごとの係数) | `VDP_F_AFFINE` | ○ (4 枚のどれでも) | × | 変換なしの BG として描く | V6 / — |
| スプライトの数 | `sprites` | 1024 | 128 | 後ろの番号から描かない | V7 (それまで 0) / V3 (V2 は 0) |
| スプライトの大きさ・反転 | — | 8〜64 画素 (8 刻み) | 同じ | — | V7 / V3 |
| スプライトの回転・拡大縮小 | `VDP_F_SPRITE_ROT` | ○ | × | 等倍・回転なしで描く | V7 / — |
| 優先順位 (c-3) | — | ○ | ○ | — | V6 / V2 |
| 半透明・加算・減算 (層ごと) | `VDP_F_BLEND` | ○ | × | 不透明で描く | V7 / — |
| 窓 (層ごとの四角、中だけ描く) | — | ○ | ○ | — | BG は V6、スプライトは V7 / V2・V3 |

- 「世代 3 の全機能」は、世代 3 の装置で画面が 16・32 bit の時。256 色の画面では世代 3 の装置でも CPU の版になる (3D の絵を 256 色へ直す道が CPU の読み戻しで遅い、3l §7.1 F)。全機能が要るアプリは、先に今ある `gfx2_draw_mode_pick`・`gfx2_draw_mode` で 16 bit 以上の画面にする。
- CPU の版は世代 0・1・2 で同じ絵。違うのは出す速さだけ。非力な機械での形 (半透明は不透明、回転・拡大なし、背景 2 枚) は DECIDED 14。
- **CPU の版と世代 3 の版は、両方にある機能では同じ画素を出す。** 決まりは c-3。受入の `vdpdemo check` が完全一致で比べる。
- **能力は、その機能を書く段が終わるまで「ある」と言わない。** 右端の列の段が、`vdp_gpu_caps`・`vdp_cpu_caps` に bit と上限を足す。`vdpdemo` は caps を見て場面を選ぶ。
- アフィンの BG の外側は、地図の折り返し (同じ絵の繰り返し)。

**最初の版から外した物** (DECIDED 13。使い手が出たら足す): 32・64 画素のタイル、直接色のタイル、モザイク、四角でない窓 (行ごとに形の変わる窓・窓の外だけ描く形)、外側が透明なアフィンの BG。シャドウ・ハイライトは減算・加算の半透明で、4 bit の専用の形式は 8 bit の番号 + タイルごとの色の足しで代える。

### c-2. 上限の根拠

**世代 3** (1 枚 = 320×240 = 76,800 画素で数える)

| 上限 | 値 | 根拠 |
|---|---|---|
| スプライト | 1024 | 頂点 4 つ × 40 B = 160 B/個 (`G3D_TLV`)。1024 個 = 163,840 B で、頂点の面 1 枚 (262,144 B) に収まる |
| タイル | 16384 | 模様の面 = L8 の 1024×1024 = 1 MiB。地図の 1 マスが列・行を 7 bit ずつ持つ (d-1) ので 128 × 128 枚 |
| 地図の 1 辺 | 128 | 1 マス 4 B × 128 × 128 = 64 KiB/枚、4 枚で 256 KiB。折り返しを誤差なしにするため 2 の累乗だけ |
| 色 | 256 行 | 256 × 256 × 4 B = 256 KiB |
| BG・解像度 | 4 枚 (仮) | 描く量 = 画素 × 命令 × **描く回数**。BG を 1 回描く = 76,800 × 31 命令 (d-3) = 約 2.4 M 命令。描く回数は、FRONT の立った BG を 2 回と数える (c-3)。4 枚で 4〜8 回 = 約 10〜19 M 命令/枚。**装置が 1 秒に回せる命令の数は分からない**ので、MEASURE の 1 番 (4 回と 5 回を測る) の後に決める。640×480 は画素が 4 倍 |

1 枚で送る byte (320×240、BG 4 枚、スプライト 128 個、色の行 1 つと地図 2 列の書き換え):

| 物 | 式 | 帯が 1 つずつ | 4 枚とも全行が違う |
|---|---|---|---|
| BG の帯の頂点 (GART) | 帯の数 × 160 B × 4 枚 | 640 | 153,600 |
| 下地の頂点 | 色の行の帯の数 × 160 B (ここでは 1) | 160 | 160 |
| スプライトの頂点 | 128 × 160 B | 20,480 | 20,480 |
| 色の表 | 256 × 4 B | 1,024 | 1,024 |
| 地図 | 2 × 64 × 4 B | 512 | 512 |
| 束 (記録) | 束の頭の状態 約 800 B + 描き 6 回 × 約 300 B (36・35・34・32) | 約 2,600 | 約 2,600 |
| 合計 | | 約 25 KB | 約 178 KB |

- 60 枚/秒で約 1.5 MB/秒と約 10.7 MB/秒。640×480・16 bit の全面転送 36,864,000 B/秒の約 1/24 と約 1/3.4。
- いちばん重い形: BG 1 枚でカラムスクロールと全行違いを同時に使うと、240 行 × 21 列 × 160 B = 806,400 B/枚。**遅い。禁じない。**
- 1 回の `g3d_draw_tlv` は 6000 頂点 = 四角 1500 枚まで (それより多い四角は切られずに NOSYS。L/g3d_list.c の `draw_chunks`) なので、**1500 枚ごとに分けて呼ぶ** (`calc_run` の中)。
- 高さ 1 の四角が遅いかは分からない。MEASURE の 1 番で「帯 1 つ」と「全行違い」を並べて測る。走査線の表の形は作らない。全行違いが遅ければ、その数をユーザーに見せる。

**CPU の版** (Pentium II 266 MHz。1 枚 1/60 秒 = 約 4.4 M クロック。どれも見積もりで、測っていない)

| 上限 | 値 | 根拠 |
|---|---|---|
| 解像度 | 320×240 | 76,800 画素/枚。640×480 は合成も出す量も 4 倍 |
| BG | 2 (DECIDED 14) | 1 画素あたりのクロック数は `vdpdemo check` (V3) の 1 枚の時間で出る。それをユーザーに見せて 2 を確かめるか変える |
| スプライト | 128 | 128 個 × 16×16 = 32,768 画素 = BG 0.43 枚ぶん |
| 出す量 | 合成した 76,800 B を出す面へ写し、拡大する (e) | GeForce の 16・32 bit の画面では、色の展開と拡大は装置 (PB §0・§4、等倍か 2〜10 倍の整数倍)。ほかは CPU: 640×480 へ 2 倍なら 256 色 307,200 B、16 bit 614,400 B、32 bit 1,228,800 B |

### c-3. 画素の決まり (CPU の版と世代 3 の版の両方が従う)

**描く順** (後に描いた物が上)

```
下地 (その行の色の行の、番号 0 の色)
q = 0..7:
  b = 3,2,1,0:  bg[b].prio*2 == q なら BG b を描く (FRONT が立っていれば「前」でないタイルだけ、無ければ全部)
                bg[b].prio*2+1 == q かつ FRONT なら BG b の「前」のタイルだけを描く
  スプライト: prio == q の物を、番号の大きい方から
```

- 同じ q では スプライト > BG0 > BG1 > BG2 > BG3、スプライトどうしは番号の小さい方が上。
- `VDP_BG_FRONT` が無い BG は、タイルの「前」の bit を無視して 1 回で描く。FRONT のある BG は 2 回描き、2 回は互いに排除する (同じ画素を両方が描かないので、半透明が二重にかからない)。

**抜きと色の足し**

1. 模様の番号 n (0〜255) を引く。**n = 0 なら抜き** (色の足しを足す前に見る)。
2. 色の番号 = (n + 色の足し) mod 256。結果が 0 でも描く。
3. 16 色の画面の CPU の版は、2 の下位 4 bit を画面の色の番号にする。抜きは 1 だけで決まる (番号 16 は下位 4 bit が 0 でも描く)。

**タイル**

- 番号はいつも 8×8 の 1 枚が単位。シートは**横 128 枚**で固定、番号 n = 段 × 128 + 列。`vdp_tiles` の 1 枚 = 64 B、左上から行の順。
- 16×16 の BG の 1 マスは、左上の番号 n で n・n+1・n+128・n+129 の 4 枚。列も段も偶数に切る (奇数の bit は落とす)。反転は 16×16 の全体に掛ける。
- スプライト w8×h8 のマス (i, j) は n + j × 128 + i。シートの右端か下端を越える物は `vdp_frame` が INVAL (折り返さない)。
- `caps.tiles` 以上の番号は `vdp_tiles`・`vdp_map`・`vdp_frame` (スプライト) とも INVAL。CPU の版は 4096 = シートの上の 32 段。両方で使う素材はそこに置く。

**座標**

- BG の画面の画素 (x, y) が引く地図の画素は、u = x + sx + その行の `line.sx`、v = y + sy + その行の `line.sy` + その列の `column` を、周期 (タイルの画素 × 地図の 1 辺) で正に折り返した値。負のスクロールも同じ式。
- スプライトの回転・拡大が無い時、左上は (x, y) で、端は画素の境に合う。
- 窓は左上 (wx, wy)、幅 ww、高さ wh の四角の中の画素だけ描く (右と下の端は含まない)。

## d. 世代 3 の描き方

### d-1. 面 (全部 VRAM、整数の形式、用途は TEXTURE だけ、1 段・2D)

| 面 | 形式・大きさ | unit | 中身 | 書く時 |
|---|---|---|---|---|
| 模様 PAT | L8、1024×1024 | 1 (開いた時に結び、外さない) | 8×8 のタイルを横 128 枚 × 縦 128 段。画素 = 色の番号 | `vdp_tiles` (シートの同じ段に並ぶ分ごとに 1 つの四角) |
| 地図 MAP0〜3 | ARGB8888、BG ごとに 32〜128 角 | 0 (BG を描く時に替える) | 1 マス = 語 0xAARRGGBB。R = 列 + 左右反転 × 128、G = 段 + 上下反転 × 128、B = 色の足し、A = 「前」なら 255 (ほかは 0)。列・段はシートの中の 8×8 の位置 (0〜127) | `vdp_map` (渡された四角だけ) |
| 色 PAL | ARGB8888、256×256 | 2 (外さない) | 行 r・列 c = 色。XRGB8888 の画面は `0xff000000 \| rgb`、RGB565 の画面は PB §4 の式で広げた値 | `vdp_palette` (渡された範囲だけ) |
| 行 ROW | L8、512×1 | 0 (スプライトを描く時) | 列 y = 画面の行 y の色の行 | `VDP_Line.pal_row` の並びが前のフレームと違う時だけ (512 B)。引くのはスプライトだけ |
| 描き先 T | 画面と同じ形式 (RGB565 か XRGB8888)、仮想の画面の大きさ | — | 1 枚の絵 | 装置が描く (`g3d_open` が作る) |

- どの表も GeForce では線形に置かれ (GF/gf3d_layout.c の `simple`: 2D・1 段・TARGET なし・`fmt` < 0x40)、lock で書ける。HAL にもドライバにも足す物は無い。
- 面は `g3d_texture` で作り、全体は `g3d_upload`、一部は `g3d_upload_rect` (f-2) で書く。画素は CPU の語 (ARGB8888 は 0xAARRGGBB) で渡し、ライブラリが面の LE に直す。
- 結び方 (記録 35) はどの unit も `GFX2_TX_UNNORMALIZED` (座標は texel)、`min`・`mag`・`mip` = 0 (最近傍)、`wrap_s`・`wrap_t`・`wrap_r` = 2 (端で止める)。
- 頂点が `tex1` を運ぶ (幅 40 B) のは、unit 1 に texture が結ばれている時だけ (`g3d_draw_tlv`)。だから PAT を unit 1 に置いて外さない。
- `vdp_open` は PAL の全行を黒、MAP を全部 0 で埋める (`g3d_upload`)。送っていないタイルの絵は決めない (アプリが使う前に `vdp_tiles` で送る)。

### d-2. 四角と描く順

描く順は c-3 のとおりに CPU が並べ、深度の面は使わない。四角は `G3D_TLV` の 4 頂点 (prim 8)、`rhw` = 1、`z` = 0。**頂点の端は整数の画素の境に置き、0.5 を足さない** (画素の中心の値は補間で出る)。

- **帯** = 「その BG の横の足し・縦の足し・色の行 (`pal_row`) が前の行と同じ」が続く行。**帯 1 つ = 四角 1 枚**。`line` が NULL なら帯は 1 つ。
  - 位置: 左上 (0, y0)、右下 (w, y1 + 1)。
  - `tex0` = 4 隅の (u, v) (c-3 の座標の式に、隅の x・y を入れた値)。**sx・sy と足しは、整数のまま周期に縮めてから float にする** (大きい値を float にすると下の桁が落ちる)。
  - `tex1` = (色の行 + 0.5、描く側)。描く側は 0 = 「前」でないタイルだけ、1 = 「前」だけ、0.5 = 「前」を見ない (FRONT の無い BG)。
  - `color` = α << 24 | 0xffffff (混ぜない層は α = 255)。
- **カラムスクロール**は、帯を画面の 16 画素の列 (x = 16k 〜 16k + 15) でさらに割り、列ごとに `column` の足しを v に入れる。プログラムは同じ。ラインスクロールと同時でもよい。
- **アフィン**も同じプログラム。四角の 4 隅に u = a x + b y + c、v = d x + e y + f を入れる (画素の中心では u = a(x+½) + b(y+½) + c になる)。行ごとの係数 (`affine`) は 1 行 1 枚で、左端に (u0, v0)、右端に (u0 + a w, v0 + d w) を入れる。c・f・u0・v0 は 16.16 のまま周期に縮めてから float にする。AFFINE の BG は m と `affine` だけで決まり、sx・sy・`line`・`column` は足さない。帯の割り方 (色の行) は同じ。
- **下地**: 色の行が同じ行の帯ごとに四角 1 枚、プログラム P0。`tex1` = (色の行 + 0.5、0)。
- **スプライト** 1 個 = 四角 1 枚。`tex0` = 模様の面の画素の座標 (反転は 4 隅の座標の入れ替え)、`tex1` = (色の足し / 256、その頂点の画面の y)、`color` = α << 24 | 0xffffff。回転・拡大縮小は CPU が 4 隅の位置を計算する (プログラムは同じ。`tex1` の y は回した後の頂点の y)。
- **混ぜ** (記録 41) と**窓** (記録 33 の SCISSOR) は、描く順を保ったまま、**続く同じ状態の四角だけ**を 1 回の描きにまとめる。状態が前の描きと違う時だけ記録を出す。窓のある層を描き終えたら SCISSOR を外す。混ぜは `flags` = 2 で、半透明 = (元の α、1 − 元の α)、加算 = (元の α、1)、減算 = 加算と同じ係数で式を「先 − 元」。
- 束はふつう 1 枚 1 束。65536 B を超えると libos32g3d が切って続ける (`room`)。頂点の面 4 枚を使い切った時も同じ。
- 終わりに T を画面へ (e)。

### d-3. プログラム (fragment、`g3d_asm` の文。頂点は固定のまま)

| | 何 | texture を引く回数 | 命令の数 (`KIL 源` は 2) | 本数 |
|---|---|---|---|---|
| P0 | 下地 | 1 (色) | 4 | 1 |
| BG | タイルの BG (アフィンも同じ) | 3 (地図 → 模様 → 色。たどるのは 2 段) | 31 | BG ごとに 1 本 = 4 |
| P3 | スプライト | 3 (模様 → 色、と ROW → 色) | 15 | 1 |

- 計 6 本。面 7 枚と合わせて libos32g3d の物は 13 個 (上限 64、`G3D_MAX_OBJECTS`)。変種の表は持たない。
- **BG のプログラムは `vdp_open` が BG ごとに 1 本組む。** タイルの画素 (8 か 16) と地図の 1 辺を、文の定数 `p` に書く。1/周期 は 4 通り (周期 256・512・1024・2048) の文字列から選ぶ。
- 層ごとに変わる値は頂点で渡す (`tex1`・`color` の α)。fragment の定数は書き換えない (`g3d_fp_constant` は書き換えのたびにプログラムを次の枠へ写す、3l §7.3)。
- `g3d_asm` の決まり (3l §7.3): 1 つの命令に、入力は 1 種類、定数は 1 つ。同じ命令で 2 つの値を使う定数は名前つきにして成分で分ける。r0・r1 は使わない。1 本は全部で 16384 語まで。名前つきの定数は使った命令ごとに `consts` に 1 件入る (BG で 14 件)。
- **各行の右の `#` からの説明は読む人のための物で、文には入れない** (`g3d_asm` は注釈の中でも ASCII でない字を INVAL にする)。
- 下の 3 本は、説明を外した形でホストで `g3d_asm` の組み立てを通した (BG 184 語・P3 84 語・P0 24 語)。式は、単精度と、引いた値を半精度に丸めた場合の両方で、c-3 の整数の式と全部の組が一致する事を机の上の計算 (ホストのスクリプト) で確かめた。実機では動かしていない (d-4)。

BG (下は タイル 8×8・地図 64 角の時。`p` = {1/周期、地図の 1 辺、タイルの画素、0}):

```
!p = {0.001953125, 64, 8, 0}
!b = {255, 0.5, 128, 8}
!c = {0.99609375, 0.001953125, 0.00390625, 256}
!f = {2, 1, 0.75, 0}
MUL r2.xy, in.tex0, p.x          # (u, v) / 周期
FRC r2.xy, r2                    # 折り返す (負も正になる)
MUL r2.xy, r2, p.y               # マスの座標 0〜地図の 1 辺
FLR r3.xy, r2                    # マス
ADD r3.xy, r3, b.y               # マスの中心
TEX r4, r3, tex2D 0              # 地図: R G B A
FRC r2.xy, r2                    # マスの中の位置 0〜1
MAD r5, r4, b.x, b.y             # byte × 255 + 0.5
FLR r5, r5                       # R G B の整数
ADD r6.x, r4.w, -in.tex1.y       # 「前」(0 か 1) − 描く側
ADD r6.x, -|r6.x|, f.z           # 0.75 − |差|
KIL r6.x                         # 描く側でないタイルを捨てる
SGE r6.xy, r5, b.z               # 反転 h = (R・G が 128 以上)
MAD r5.xy, r6, -b.z, r5          # 列・段 = R・G − 128 h
MAD r7.xy, r6, -f.x, f.y         # 1 − 2h
MAD r2.xy, r2, r7, r6            # 反転なら 1 − 位置
MUL r2.xy, r2, p.z               # マスの中の画素
MAD r2.xy, r5, b.w, r2           # 模様の座標 = 列・段 × 8 + マスの中の画素
TEX r8, r2, tex2D 1              # 模様: 番号 n / 255
MAD r6.x, r8.x, b.x, -b.y        # n − 0.5
KIL r6.x                         # 番号 0 は抜き
MAD r9.x, r8.x, c.x, c.y         # n / 256 + 1/512
MAD r9.x, r5.z, c.z, r9.x        # + 色の足し / 256
FRC r9.x, r9.x                   # 256 で回す
MUL r9.x, r9.x, c.w              # 色の列 + 0.5
MOV r9.y, in.tex1.x              # 色の行 + 0.5
TEX r4, r9, tex2D 2              # 色
MOV r4.w, in.col0.w              # α
MOV o.color, r4
```

P3 (スプライト):

```
!b = {255, 0.5, 0, 0}
!c = {0.99609375, 0.001953125, 256, 0}
TEX r2, in.tex0, tex2D 1         # 模様: 番号 n / 255
MAD r3.x, r2.x, b.x, -b.y        # n − 0.5
KIL r3.x                         # 番号 0 は抜き
MAD r3.x, r2.x, c.x, c.y         # n / 256 + 1/512
ADD r3.x, r3.x, in.tex1.x        # + 色の足し / 256
FRC r3.x, r3.x                   # 256 で回す
MUL r3.x, r3.x, c.z              # 色の列 + 0.5
MOV r4.x, in.tex1.y              # 画面の y (画素の中心)
MOV r4.y, b.y
TEX r5, r4, tex2D 0              # ROW: 色の行 / 255
MAD r3.y, r5.x, b.x, b.y         # 色の行 + 0.5
TEX r6, r3, tex2D 2              # 色
MOV r6.w, in.col0.w              # α
MOV o.color, r6
```

P0 (下地):

```
!h = {0.5, 0, 0, 0}
MOV r2.x, h.x                    # 色の列 0 の中心
MOV r2.y, in.tex1.x              # 色の行 + 0.5
TEX r3, r2, tex2D 2
MOV o.color, r3
```

式の決まり (c-3 を世代 3 で書いた形):
- 抜きは「n × 255 − 0.5」を 1 成分に作り、`KIL r.x` で 4 成分に広げて負なら捨てる。
- 色の列は `FRC((n + 色の足し) × 255/256 + 1/512) × 256`。PB §4 と同じ中心の取り方で、FRC の境目から 0.5/256 離れる。
- 地図の byte は `FLR(c × 255 + 0.5)` で整数に戻す (引いた値が半精度でも崩れない)。
- texture を引く座標は、いつも texel の境から離れた所に置く (地図はマスの中心、模様と色は画素の中心)。
- 定数の 10 進は `g3d_asm` が float の足し算で読むので、末尾の桁に誤差が出る。どの式も境から 0.5 画素 (色は 0.5/256) 離してあるので効かない。

### d-4. GeForce 6200 (NV44A) の条件 — 分かる物と分からない物

| 事 | 分かっている事 | 出所 |
|---|---|---|
| fragment の命令の数 | 1 本 4〜16384 語 (1 命令 4 語、定数を使う命令は + 4 語) | 3l §7.3 |
| 使える命令 | MOV MUL ADD MAD DP3 DP4 MIN MAX SLT SGE … FRC FLR KIL TEX RCP、IF・ELSE・REP | 3l §7.3 |
| texture の枚数 | 16 (プログラムの道)。VDP は 3 | 3g §4.1、`gf3d_program_caps` |
| プログラムと texture 1 枚の読み | Ra266 の 6200 で動いた (`g3ddemo -p`) | 3g の状態の行 |
| **たどる読み 1 段** (番号 → 色) と、表を差し替えた直後の描画 | **Ra266 の 6200 で全画素が一致** (`gfxdiag palblit`: RGB565・XRGB8888、等倍〜10 倍、表の差し替え)。256 色の拡大 `gfxdiag stretch8` も合格。PM が実機の記録で確認 | PB §7 |
| 565 への縮め方 | PB §4 の式で広げた表は、565 の全部の値が元に戻る (上の palblit の合格) | PB §4 |
| 固定の頂点とプログラムの fragment の組 | コードはこの組を受け、固定の頂点は tex0・tex1・色を写す (GF/gf3d_draw.c の `gf3d_vertex_fixed`) | 3g §4.5 |
| 2 の累乗でない面 | 線形に置かれ、描き先にも texture にもなる | 3g §4.4・§4.8 |
| texel の座標 | 2D・mip なし・端で止める時だけ | 3g §4.7、`gf3d_texture_check` |

| 分からない事 (実機で確かめていない) | 影響 | 確かめる所 |
|---|---|---|
| たどる読み 2 段 (地図 → 模様 → 色) | 世代 3 の BG の全部。だめなら世代 3 の版は作れない | MEASURE の 1 番 |
| KIL・FRC・FLR・SGE を使った列 | 抜き・折り返し・反転・「前」 | MEASURE の 1 番の全画素の照合 |
| lock で書き換えた直後の texture が、次の束で見えるか (palblit の表は装置の中の別の道で書く) | 毎フレームの表 | MEASURE の 1 番の「色の表の差し替え」 |
| 固定の頂点から来た tex1 と色を、プログラムの fragment が読めるか | 色の行・描く側・α | MEASURE の 1 番 |
| 1 秒に回せる fragment の命令の数、高さ 1 の四角の速さ | BG の枚数・解像度、ラインスクロールの重さ | MEASURE の 1 番 |
| 565 の画面で T を整数倍に拡大した時の全画素の一致 (`stretch8` は 256 色だけ) | 世代 3 の出す道 | V5 の `vdpdemo check` (画面を読む) |
| 小数の面へ描けるか・読めるか、32 bit の出力の bit | 次の音源だけ | MEASURE の 2 回目 |

## e. 画面へ出す道と時間

**世代 3**: T (仮想の大きさ) → `g3d_frame` (今ある。T から出す面へ等倍の写し、装置がする。sid を返す) → `gfx2_draw_copy_sid(画面, 拡大した四角, sid, 元の四角)` → `gfx2_draw_present`。
- `gfx2_draw_copy_sid` (U/transfer.c) に 1 つ足す: 先と元の四角の大きさが違えば、今の `gfx2_draw_stretch` と同じ 2D の STRETCH (最近傍) へ回す。GeForce は装置がする。
- **`gfx2_draw_present` は描き終わりを待つ** (`gx_sync`)。`vdp_frame` から戻った時、装置の描画は終わっている。
- 置く場所は画面の中央。余白は VDP は塗らない。出すのは全画面だけ (窓の中へは出さない)。

**CPU の版**: 合成の先は**ただの主記憶の配列** (w × h B) → `gfx2_draw_put` で出す面 S (`GX_USAGE_REUSE` の INDEX8、仮想の大きさ) へ → `gfx2_draw_stretch(画面, 拡大した四角, S, 全体, 0)` → `gfx2_draw_present`。色は `vdp_palette` の時に `gfx2_draw_palette`。
- zsnes と同じ道。16・32 bit の画面では今のライブラリが色の展開をする (GeForce は装置、ほかは CPU。PB §3)。
- 主記憶の面 (`GX_USAGE_CPU`) から直に拡大すると、GeForce は装置の展開を断って CPU の帯の道になる (絵は正しいが遅い)。だから VRAM に置ける面へ 1 回写す。VRAM の面が作れない装置では `gfx2_draw_create` が主記憶に落とし、写しが 76,800 B 増えるだけで絵は同じ。**VDP は道を選ばず、分岐を書かない。**

**1 枚の時間 (式。右辺の速さは Ra266 で測っていない)**

- 世代 3: T = T_頂点 + B_表 ÷ R_書き + (Σ 描く回数ごとの 画素 × 命令) ÷ R_命令 + T_写し + T_拡大
  - T_頂点 = CPU が帯とスプライトの頂点を作って置く時間。B_表 = そのフレームで書き換えた表の byte (c-2)。表を書く lock は、その面を指す前の束の終わりを待つ。
  - MEASURE の 1 番が、頂点を作る所から描き終わるまで (T_頂点 + 描画) を、帯 1 つと全行違いで出す。R_書き (VRAM へ書く速さ) は 1 回目では測らない。
  - 描き終わりを待つので、装置が描く間に CPU が次のフレームを進める形にはならない。
- CPU の版: T = (Σ 層の画素 × 1 画素のクロック) ÷ 266 M + T_出す。`vdpdemo check` (V3) が 1 枚の時間を出す。
- 今ある実測は別の台の物だけ: 256 色の 256×224 → 2 倍の CPU の拡大がホストで 0.17 ミリ秒、NP21/W (hal-emu) で渡す・出すの合計 3.01 ミリ秒 (int-1229i・1229j のコミット)。実機の数ではない。
- **60 枚/秒は約束しない。** 測ってから、ユーザーが足りるかを決める (POLICY_DEV §10「完了と量はユーザーの言葉で」)。

## f. API

**KAPI は増やさない。** 静的なライブラリで、アプリに結ぶ。

### f-1. sdk/include/os32/os32_vdp.h (C89)

```c
#include "os32_gfx2_draw.h"
typedef struct VDP VDP;
#define VDP_F_LINE 1u        /* 2 COLUMN、4 RASTER、8 AFFINE、16 SPRITE_ROT、32 BLEND */
typedef struct { unsigned long gen /* caps.gen_now */, full /* 1 = 世代 3 の版 */, features,
    max_w, max_h, bgs, sprites, tiles, colors, pal_rows, map_max; } VDP_Caps;            /* 44 B */
typedef struct { unsigned short w, h;          /* 仮想の画面 */
    unsigned char scale;                       /* 画面への倍率。0 = 入る最大の整数倍 */
    unsigned char tile16;                      /* bit b = BG b のタイルは 16×16 */
    unsigned char map_log2[4];                 /* BG b の地図の 1 辺。5〜7 (32〜128 タイル) */
    unsigned char cpu /* 1 = CPU の版で開く */, zero; } VDP_Mode;                         /* 12 B */
typedef struct { unsigned long flags;          /* VDP_BG_SHOW 1、FRONT 2、COLUMN 4、AFFINE 8、WINDOW 16 */
    long sx, sy;                               /* スクロール (画素) */
    unsigned char prio /* 0〜3 */, blend /* 0 無し 1 半透明 2 加算 3 減算 */, alpha /* 0〜255 */, zero;
    long m[6];                                 /* AFFINE: 16.16 の a b c d e f。画素 (x, y) は
                                                  u = a(x+½) + b(y+½) + c、v = d(x+½) + e(y+½) + f を引く */
    short wx, wy; unsigned short ww, wh; } VDP_Bg;                                       /* 48 B。窓の四角 */
typedef struct { short x, y;                   /* 左上 (回転・拡大の時は中心) */
    unsigned short tile;                       /* 左上のタイル (8×8 で数えた番号) */
    unsigned char w8, h8;                      /* 大きさ。タイル 1〜8 個 */
    unsigned char pal_add, prio /* 0〜7 */, flags /* 1 左右 2 上下 4 窓 8 回転あり、bit 4〜5 = blend */, alpha;
    unsigned short angle /* 65536 = 1 周 */, scale /* 8.8。0 = 等倍 */; } VDP_Sprite;      /* 16 B */
typedef struct { short sx[4], sy[4];           /* BG ごとの足し (VDP_Bg の sx・sy に足す) */
    unsigned char pal_row, zero[3]; } VDP_Line;                                          /* 20 B */
typedef struct { long a, u0, d, v0; } VDP_AffLine;   /* 16.16。その行は u = a(x+½) + u0、v = d(x+½) + v0 */
typedef struct { VDP_Bg bg[4];
    const VDP_Sprite *sprite; unsigned long nsprite;
    const VDP_Line *line;                      /* NULL か h 行ぶん */
    const short *column;                       /* NULL か (w / 16 + 1) × 4 個。[列 × 4 + BG] の縦の足し */
    const VDP_AffLine *affine; unsigned long affine_bg;   /* NULL か h 行ぶん。当てる BG は 1 枚 */
    short wx, wy; unsigned short ww, wh;       /* スプライトの窓 */
    } VDP_Frame;                               /* 224 B。垂直帰線を待つなら、先に今の gfx2_draw_vblank */

int vdp_caps(GX *g, int cpu, VDP_Caps *out);   /* 今の画面での答え。cpu = 1 なら CPU の版で開く時の答え。vdp_open の前に呼べる */
int vdp_open(GX *g, const VDP_Mode *mode, VDP **out);
int vdp_close(VDP *v);                         /* gfx2_draw_close より前 */
int vdp_tiles(VDP *v, unsigned long first, unsigned long count, const unsigned char *pixels /* 1 タイル 64 B */);
int vdp_map(VDP *v, unsigned long bg, int x, int y, int w, int h, const unsigned long *cells);
int vdp_palette(VDP *v, unsigned long row, unsigned long first, unsigned long count, const unsigned long *xrgb);
int vdp_frame(VDP *v, const VDP_Frame *f);     /* 1 枚を描いて画面へ出す。戻った時は描き終わっている */
```

ヘッダの注釈に入れる決まり:
- **使う順**: 画面を決める → `vdp_caps` → `vdp_open` → `vdp_tiles`・`vdp_map`・`vdp_palette` → `vdp_frame` を繰り返す → `vdp_close`。画面を切り替える時は、**先に `vdp_close`** し、切り替えた後に `vdp_caps` から開き直して表を送り直す。どれかが STALE を返した時も、閉じて開き直す。
- **地図の 1 マス** (`cells` の 1 語): bit 0〜13 タイルの番号、16〜23 色の足し、24 左右反転、25 上下反転、26 前。16×16 の BG は番号の列・段の奇数の bit を落とす。
- **抜き・色の足し・タイルの並び・描く順**: c-3 の全部。
- **`vdp_caps`**: `cpu` = 0 は、世代 3 の版が使える画面 (`gen_now` = 3 で 16・32 bit) なら世代 3 の版の答え (`full` = 1)、ほかは CPU の版の答え。`cpu` = 1 はいつも CPU の版の答え。`colors` は CPU の版では画面の色数 (16 か 256)。
- **`vdp_open`**: `mode->cpu` = 0 で世代 3 の版が使える画面なら世代 3 の版、ほかは CPU の版を開く。世代 3 の版で面が足りない時は **NOSPC を返す** (黙って CPU の版に落とさない。アプリが `cpu` = 1 で開き直す)。拡大した大きさが画面を超える `scale` は INVAL。`scale` = 0 で等倍も入らなければ INVAL。失敗した時は取った物を全部返し、`*out` に触らない。
- **引数の誤り (INVAL)**: NULL、番号の範囲 (BG 0〜3、タイル `caps.tiles` 未満、色 `first + count` ≤ `caps.colors`、行 < 256、地図の四角が地図の中、`prio`、`w8`・`h8` 1〜8)、`count`・`w`・`h` が 0、`mode->zero`。桁あふれの網羅はしない (攻撃者なし)。
- 絞った版に無い機能はエラーにしない (c-1 の「減らし方」)。`pixels`・`cells`・`xrgb`・`VDP_Frame` の指す物は、呼んでいる間だけ借りる。

### f-2. 中の関数 4 本と、libos32g3d に足す 1 本

演算の層は、今は **userland/lib/vdp/vdp_calc.c の 1 ファイル**で、公開のヘッダは無い (DECIDED 12。使い手が VDP だけなので。外から使える形にするのは音源を作る時)。DECIDED 3 の「新しい HAL を作らず、薄い層を 1 つ」は守る。宣言は中のヘッダ userland/lib/vdp/vdp_int.h。

```c
typedef struct { G3D *d; int w, h; } CALC;     /* vdp_gpu.c は c->d で g3d_texture・g3d_upload・g3d_upload_rect・g3d_frame を直に呼ぶ */
int calc_open(GX *g, int w, int h, CALC **out);                      /* g3d_open(g, w, h, G3D_ROUTE_PROGRAM)。その戻り値 (NOSYS・NOSPC) をそのまま返す */
int calc_close(CALC *c);                                             /* g3d_close */
int calc_program(CALC *c, const char *text, unsigned long *id);      /* g3d_asm (fragment) → g3d_program。文の誤りは INVAL */
int calc_run(CALC *c, unsigned long program, const GFX2_3dRaster *raster, const GFX2_3dBlend *blend,
             const GFX2_3dTexture *tex, unsigned long ntex, const G3D_TLV *v, unsigned long nquad);
```

- `calc_run` は、記録 33 (`raster`)・41 (`blend`)・35 (`tex` の `ntex` 個) を**そのまま** `g3d_state` に渡し (NULL と 0 個は「前のまま」)、36 で `program` を結び、四角を **1500 枚ごとに分けて** `g3d_draw_tlv` (prim 8) に出す。状態をまとめるのは呼ぶ側 (d-2)。
- **libos32g3d に足す口は 1 本**:
  `int g3d_upload_rect(G3D *d, unsigned long id, int x, int y, int w, int h, const void *pixels, unsigned long pitch);`
  - 今の `g3d_upload` は段の全体を書くので、タイル 1 枚の更新が 1 MiB、色 1 行が 256 KiB になる。それで四角だけ書く口を足す。
  - 受けるのは 2D・段 0・線形 (`GFX2_LAYOUT_RAW` でない)・圧縮でない面だけ。ほかと CPU の道は NOSYS。四角が面の外・`pixels` が NULL・`pitch` が 1 行に足りないのは INVAL。
  - 中は `g3d_e_upload` と同じ: `g3d_flush` → lock → 行ごとに `transfer` (面の LE に直す) → unlock。面の sid は外に出さない。
  - 口の表の版 (`G3D_SHLIB_VERSION`) が 1 つ上がる。
- 表の読み戻しの口と小数の形式は、音の設計で足す (h)。

## g. CPU の版の作り

- 置き場は userland/lib/vdp/vdp_cpu.c の 1 本。両機種で同じ C のソース。整数だけ (浮動小数点も MMX も使わない)。カーネルには何も足さない。
- 持つ物 (主記憶): タイル 4096 × 64 B = 256 KiB と不透明の印、地図 64 × 64 × 4 B × 2 枚 = 32 KiB、色 256 個、**合成の先の配列** (w × h B)。出す面 S は e。
- 合成は c-3 の順のまま。FRONT のある BG は 2 回走査する (前でないタイル・前のタイル)。
- BG は行ごとに、その行のタイルの行を 8 画素ずつ描く。**早い道** (32 bit の写し 2 回) は「反転なし・色の足し 0・不透明のタイル (読み込みの時に調べた印)・8 画素が全部、行と窓の中」の時だけ。**ほかは 1 画素ずつ**、c-3 の式のまま (抜きは足す前の番号で見る)。
- ラインスクロールは行ごとの足し、窓は行と列の範囲。スプライトも 1 画素ずつ同じ式。
- 色: `vdp_palette` の行 0 を `gfx2_draw_palette` に渡す。16 色の画面では c-3 の 3。
- 最初の版に MMX は入れない。足りるかは `vdpdemo check` (V3) の時間をユーザーに見せて決める。
- 今ある `libos32tilemap` (16 色・16×16・x86 のアセンブラ、userland/lib/tilemap) とは別に作る。使い手は凍結中の game/ のゲームなので、消すのは game の作業を再開して移し替えた時 (DECIDED 15)。

## h. 次の音源と演算のために、塞がない点 (口は今は作らない)

1. 演算の層を外から使える形にする事、表の読み戻しの口、小数の形式 (RGBA32F・R32F) と GR16 の表は、**音の設計で足す**。今の `calc_*` は GeForce の fragment の文をそのまま受ける形で、それを塞ぐ物は無い。
2. 1 つのアプリが G3D を 2 つ開ける (VDP 用と音用)。束は 1 つずつ完結し、束の外に状態を持たない (3d §2)。
3. 音はカーネルに何も足さない。合成した PCM は今の `sndl_voice_submit`・`sndl_pump` (AV §7-1・7-2) に渡す。鳴るのは前景のアプリが pump を呼んでいる間だけ (DECIDED 6、IO §2 の案 B)。
4. 小数の面では混ぜられない (ドライバが断る) ので、64 音を足すのは加算の混ぜでなく、足し合わせるプログラムになる。波形の補間も装置はしない (小数は最近傍だけ) ので、4 点の補間は命令で書く。
5. 外部 DSP・USB・AC-3 のための物は置かない (DECIDED 7)。
6. 音だけのアプリが画面 (GX) を持たずに開けるか (今の `g3d_open` は GX が要る) は、音の設計で決める。

**同じカードを音と描画が使う時**: 装置は積まれた順に実行し、途中で割り込めない。音の合成は、前に積まれた描画が全部終わるまで始まらない。だから

  音の前に積まれた束の全部の描画の時間 ≤ 音の先読みの長さ − 合成の時間 − 読み戻しの時間 − 余裕

を守る。先読みは `sndl_open` の `lead` (例: 1024 標本 = 23.2 ミリ秒の 2 塊)。VDP はふつう 1 枚を 1 束で出す。65536 B を超えたら束は切れるが、切れた束も続けて積まれるので、式の左辺は 1 枚ぶんの全部。束を小分けにして順番を譲る仕組みは作らない。式に入る上限 (解像度 × 描く回数) は、MEASURE の数の後に `vdp_caps` の上限へ入れる。

## i. 段・ファイル・関数の一覧・受入

### i-1. 段 (1 段 = 半日〜1 日。V0 が最初で、スタブを全部置く。U163)

| 段 | する事 | この段が読む節 | 触るファイル | 完了の条件 |
|---|---|---|---|---|
| V0 | **スタブを全部置く。** i-2 の関数を全部、宣言と「まだ無い」(NOSYS) を返す本体で置き、行に `/* STUB(V<n>): <する事> */` を付ける。能力の答えも「無い」のまま。`g3d_upload_rect` は宣言・表・包み・本体 (NOSYS) まで置く。ライブラリと `vdpdemo` をビルドと配備の一覧に足す | f-1・f-2・i-2、POLICY_DEV §1 | sdk/include/os32/os32_vdp.h・os32_g3d.h・os32_g3d_table.h (`G3D_ENTRIES` と版)、sdk/g3d/stub.c、L/g3d_int.h・g3d_list.c、userland/lib/vdp/vdp.c・vdp_cpu.c・vdp_gpu.c・vdp_calc.c・vdp_int.h・vdp_text.h、userland/cmds/vdpdemo.c、build/libs.mk・apps.mk、userland/deploy.yaml (L/g3d_table.c は `G3D_ENTRIES` から並ぶので触らない) | 両機種で `make all` が通る (リンクまで)。`vdpdemo` は「vdpdemo NOSYS」。一覧と設計を突き合わせ、書く段の無い関数・2 つの段が書く関数・呼び手の無い関数が 0 |
| V1 | 世代の番号 | b、i-3 の `ver` の行、KAPI_SPEC §3-1・§3-4 | os32_gfx2.h と Rust の写し (sdk/rust/os32api/src/gfx2.rs)、sdk/kapi.json (版と ABI の世代)、tools/hwdev_layout.json と生成物、V/caps.c・extended.c (3 か所)・ext_list.c、GF/gf_v2_ops.c・gf3d_fragment.c、sys/dev/video/rage128/r128_3d_tex.c、sys/platform/pc98/video/hal_emu_v2.c、L/g3d_list.c、`ver` (sys/kern/ver_info.h・ver_collect.c・ver_format.c と `gfx_ver_state`)、試験の台 tests/support/fixtures/gfx2 の gfx2_abi.c・gfx2_reserved_status.c、文書 | 両機種で `ver` に gen が出る |
| V2 | 公開の 7 関数と、CPU の版の BG・出す | c-1・c-3・e (CPU の版)・f-1・g | vdp.c・vdp_cpu.c、vdpdemo.c (場面) | NP21/W と QEMU で `vdpdemo` の BG の場面 |
| V3 | CPU の版のスプライト、`vdpdemo check` | c-3・g・i-3 | vdp_cpu.c、vdpdemo.c | 同じ台で `vdpdemo check` が誤り 0 |
| V4 | 中の 4 本、`g3d_upload_rect` の中身、`gfx2_draw_copy_sid` の拡大 | f-2・e (世代 3)、3l §7.1 | vdp_calc.c、L/g3d_list.c、U/transfer.c | 両機種で `make all`。NP21/W で `vdpdemo` が今までどおり。動きは V5 の実機で見る |
| V5 | 世代 3: 開く・表・下地・出す | c-3・d-1・d-2 (下地)・d-3 (P0)・d-4・e・f-2 | vdp_gpu.c、vdp_text.h | Ra266 で下地の色と色の行の切り替えが出る。`vdpdemo check` の下地だけの場面で、拡大した画面が全画素一致 (16・32 bit) |
| V6 | 世代 3: BG (帯・カラム・前・アフィン・BG の窓) | c-3・d-2・d-3 (BG) | vdp_gpu.c、vdp_text.h、vdpdemo.c | Ra266 で `vdpdemo check` の BG が誤り 0。アフィンは `vdpdemo` の場面を目で見る |
| V7 | 世代 3: スプライト (回転・窓)・半透明 | c-3・d-2・d-3 (P3) | vdp_gpu.c、vdp_text.h、vdpdemo.c | 同じくスプライトまで誤り 0。半透明・回転は場面を目で見る |
| V9 | 全部の台の受入、文書 (この設計を docs/design へ、SDK の README、標準の装置の一覧の世代の欄) | i-3 | 文書 | i-3 |

- 後の段は、自分の印 (`git grep -n 'STUB(V<n>)' -- sys userland sdk`) が 0 行になったら終わり。V2・V3 は V4〜V7 と並べて進められる。V5 より後は MEASURE の 1 番が合格してから。
- **照合の場面は、その機能を書く段が `vdpdemo check` に足す** (V3 が CPU の版の場面と比べる仕組み、V6 が BG、V7 がスプライト)。`check` は完全一致で、許す差は無い。半透明・アフィン・回転は CPU の版に無いので、目で見る場面だけ。
- 番号 V8 は欠番 (アフィンは V6 に入れた)。

### i-2. 新しい関数の一覧 (全部 V0 がスタブで置く。答えは NOSYS)

| 関数 | 置くファイル | 書く段 | 呼び手 (書く段) |
|---|---|---|---|
| `vdp_caps`・`vdp_open`・`vdp_close`・`vdp_tiles`・`vdp_map`・`vdp_palette`・`vdp_frame` | vdp.c | V2 | アプリ、`vdpdemo` (V2) |
| `vdp_cpu_caps`・`vdp_cpu_open`・`vdp_cpu_close`・`vdp_cpu_tiles`・`vdp_cpu_map`・`vdp_cpu_palette`・`vdp_cpu_frame` | vdp_cpu.c | V2 | vdp.c の同じ名の口 (V2) |
| `vdp_cpu_bg`・`vdp_cpu_show` | vdp_cpu.c | V2 | `vdp_cpu_frame` (V2) |
| `vdp_cpu_sprites` | vdp_cpu.c | V3 | `vdp_cpu_frame` (V2。スプライトが 1 個以上の時だけ呼ぶ) |
| `vdp_gpu_caps`・`vdp_gpu_open`・`vdp_gpu_close`・`vdp_gpu_tiles`・`vdp_gpu_map`・`vdp_gpu_palette`・`vdp_gpu_frame` | vdp_gpu.c | V5 | vdp.c の同じ名の口 (V2。`vdp_gpu_caps` が NOSYS なら CPU の版の答え) |
| `vdp_gpu_backdrop`・`vdp_gpu_show` | vdp_gpu.c | V5 | `vdp_gpu_frame` (V5) |
| `vdp_gpu_program`・`vdp_gpu_bg` | vdp_gpu.c | V6 | `vdp_gpu_open` → `vdp_gpu_program` (呼ぶ行は V6 が足す)、`vdp_gpu_frame` → `vdp_gpu_bg` (V5。SHOW の BG がある時だけ) |
| `vdp_gpu_sprites` | vdp_gpu.c | V7 | `vdp_gpu_frame` (V5。1 個以上の時だけ) |
| `calc_open`・`calc_close`・`calc_program`・`calc_run` | vdp_calc.c | V4 | `vdp_gpu_*` (V5〜V7) |
| `g3d_upload_rect` (本体は `g3d_e_upload_rect`) | sdk/g3d/stub.c、L/g3d_list.c | V4 | `vdp_gpu_tiles`・`vdp_gpu_map`・`vdp_gpu_palette` (V5)、`vdp_gpu_sprites` (V7、ROW) |
| `demo_scene` / `demo_check` | vdpdemo.c | V2 / V3 | `main` (V0 が引数の振り分けまで書く) |

- 36 本。1 関数 = 1 段。呼び手は条件を見てから呼ぶので、スタブは条件を見ずに NOSYS を返すだけで正しい。
- **前の段が書いた関数に後の段が足す所は、前の段が印を残す**: V2 が `vdp_cpu_caps` に `STUB(V3)` (`sprites` を 128 に)。V5 が `vdp_gpu_open` に `STUB(V6)` (BG のプログラムを組む)・`STUB(V7)` (P3 を組む)、`vdp_gpu_caps` に `STUB(V6)`・`STUB(V7)` (c-1 の bit と `bgs`・`sprites`)。
- 今ある関数に足す中身 (V0 が関数の上に印を置く): `gfx2_caps` (V1、世代 0・1 を決める)、`ver` の GFX の行を作る `ver_gfx_value` (V1)、`gfx2_draw_copy_sid` (V4、大きさが違えば拡大)。
- 世代の欄の名前替え (V1) は関数を足さない。プログラムの文 (vdp_text.h) は文字列で、関数ではない。
- 音源・小数の面・表の読み戻しの口はスタブを置かない (h に書いただけ)。

### i-3. 受入 (利用者の入口から、両機種で同じ手順。登録検査は足さない、U156)

| 手順 | 期待 |
|---|---|
| `ver` | GFX の行に `gen=N`。NP21/W (hal_emu) 2、Ra266 (geforce) 3、QEMU・G4 は of_fb 0 か rage128 2 |
| `vdpdemo` | caps にある機能の場面が順に出て、入力が無ければ時間切れで終わり、元の画面に戻る (診断の時間切れの決まり、POLICY_DEV §10)。絞った版では c-1 の「減らし方」どおりの絵 |
| `vdpdemo check` | CPU の版で 1 枚描いて画面を読み (`gfx2_draw_get`)、c-3 の式を 1 画素ずつそのまま書いた絵と比べる: `vdpdemo check route=cpu pixel_errors=0 frame=…us`。世代 3 の版が使える画面では、続けて同じ場面を世代 3 の版で描き、CPU の版の絵と比べる: `route=gpu pixel_errors=0 frame=…us`。色は画面の形式の値で比べる |

台: NP21/W・QEMU (CPU の版)、G4 (CPU の版)、Ra266 (16 bit と 32 bit の画面で世代 3、256 色の画面で CPU の版)。実機の操作は個別の承認。触る今ある検査 (欄の名前・KAPI の版・g3d の口の表) は、実装の時に os32-touched-checks で引く。

## j. 決まった事

ユーザーの承認 (2026-12-29、DECIDED 11〜15): 測定は 2 回に分ける。演算の層は今は VDP の中。最初の版から外す物 (c-1)。非力な機械での形 (半透明は不透明、回転・拡大なし、背景 2 枚。枚数は作って測ってから見せる)。libos32tilemap は game の作業を再開する時に消す。

PM が決めた事 (レビュー 2 本とも賛成): 世代の欄を `gen_now`・`gen_hw` に付け替える。動画の重ね合わせを世代の約束から外す。GeForce を G4 で動かす段 (DECIDED 9) は別の票にする (今は GeForce のドライバは PC-98 でしか組めない。入るまで G4 の受入は CPU の版だけ)。

## k. 確かめていない事

- d-4 の「分からない事」の全部。特に、たどる読み 2 段が実機で動くか。だめなら世代 3 の版は成り立たない。
- 引いた値が半精度か単精度か (d-3 の式はどちらでも合うように取った)。
- d-3 の 3 本は組み立てを通しただけで、装置では動かしていない。BG の文は MEASURE の 1 番が初めて動かす。P0・P3 は V5・V7 が初めて動かす。
- 帯・命令・束の量は机の上の数え。
- CPU の版の 1 画素のクロック数。
- Rage 128 は実機でまだ動かしていない (RAGE128_DRV_DESIGN)。G4 の世代 2 は紙の上。
- palblit・stretch8 の合格は PM の確認による (この稿では実機の記録を開いていない)。

## l. ユーザーの決定 (2026-12-29)

1. 実装は v4。設計は fable が起草する。
2. 「標準の装置の一覧」を作り、画面は世代 0〜3 の 4 段 。アプリへの約束は世代、細かい差はドライバの中。世代の番号は画面だけ。LAN・USB は装置の名前の一覧、音は「PCM が出る」「FM 音源がある」。v3 では表を文書に 1 枚置く。世代をアプリに見せる口は v4。
3. 新しい HAL (Shader HAL・Compute HAL) は作らない。今の画面の HAL (GFX2 の拡張、3D、シェーダーの登録) の上に薄い演算ライブラリを 1 つ置く。
4. 最初に作る物は仮想 VDP。次が SoundFont の音源。
5. VDP は世代 3 で全機能、それより下は CPU で動く機能を絞った版。アプリは世代を見る。
6. 音が鳴るのは前景のアプリが動いている間だけ。カーネルにミキサは置かない (前からの決定)。
7. 外部 DSP・USB の演算装置・AC-3 は最初の設計から外す。口だけ塞がない。
8. 設計の前提の測定を Ra266 で 1 本 (小数の面への描画、4 KB の読み戻し、64 音の合成の時間)。v3 のうちに済ませる。
9. PCI などの拡張の装置は、基本的にアーキテクチャをまたいで用意する (GeForce を G4 に挿せば世代 3 になる)。
10. スタブを先に全部置く (U163)。設計に新しい関数の一覧と「スタブを置く段」を入れる。ユーザー 12-29「スタブで用意する話は通っているか？」。
11. 測定は 2 回に分ける (8 の形を替える)。1 回目は、画面の合成・4 KB の読み戻し・CPU だけで 64 音を作る時間。今の OS に手を入れずに測る。2 回目は、小数の面とカードで音を作る方で、OS の変更が要るので 1 回目の数を見てからにする。どちらも v3 のうち。
12. 計算用の小さいライブラリは、今は仮想 VDP の中に置く (3 の「薄い層を 1 つ」は守る)。外から使える形にするのは、音源を作る時。
13. 最初の版で外す物: 大きいタイル (32・64 画素)、1 枚ごとに直接色を持つタイル、モザイク、四角でない窓、回転する背景の外側を透明にする形 (外側は同じ絵の繰り返しになる)。
14. カードが非力な機械での見え方: 半透明は不透明に、回転と拡大は無しに、背景は 2 枚に減らして動かす。枚数は実際に作って測ってから見せる。
15. 今ある 16 色用のタイルの部品 (libos32tilemap) は、game の作業を再開して移し替える時に消す。それまで残す。
