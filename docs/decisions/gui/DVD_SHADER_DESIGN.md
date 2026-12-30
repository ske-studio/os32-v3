# DVD (MPEG-2) の復号をプログラマブルシェーダーで助ける

> 状態: **確定・実装済み** (DECISIONS U183)。Ra266 + GeForce 6200 で合格 (2026-12-30、§9)。
> 略号: GF = sys/dev/video/geforce、U = userland/lib/gfx/v2、V = sys/hal/gfx/v2、DG = docs/decisions/gui。
> ユーザーの指示: 「プログラマブルシェーダーでDVDのデコード支援出来る機能をドライバレベルとHALで用意する事です」「ドライバレベルでは小さく細い部品で作り、処理手順をまとめたドライバの口とHALをつなぐイメージです」「専用は専用で残す」。
> 前提: 前景 1 本・協調切替、攻撃者なし、装置の故障の手当てなし、前の版との互換は考えない (U152)。U161・U172・U173・U176 に従う。登録検査は増やさない。
> 範囲外: DVD の読み取り・音・字幕・暗号。別の票の候補: 交互走査のこまを場 1 つずつ出す表示 (bob)。

## 0. 結論

1. **境目**: 可変長符号はアプリ、逆量子化と IDCT はライブラリ (CPU)。シェーダーは、動き補償・2 方向の平均・残差の足し込み・0〜255 への切り詰めをする。
2. **シェーダーの道は全部の種類の絵を解く** (こまの絵・場の絵、intra・こまの予測・場の予測・16x8・dual prime、場の DCT)。専用回路を切っても、シェーダーだけで 1 本の動画を通せる。
3. **道の順**: 専用回路 (記録 6) → シェーダー (新しい記録 12) → CPU。`gfx2_mpeg_route` で道を選べる。こまの面の形 (NV12・VRAM) は 3 つの道で同じ。
4. **送る物**: 絵 1 枚につき、残差の面 2 枚と動きの地図 1 枚。描くのは四角 4 枚 (場の絵は 2 枚)。面は 1 組から始め、待ちが問題になったら 2 組にする (測ってから)。
5. **ドライバ**: 1 つの事だけをする部品 (§3) と、順に呼ぶ口 1 本 `gf_vdec_picture` (§4)。専用回路の gf_mpeg.c は変えない。HAL から見た口は、どちらも今の束の `check` → `emit`。
6. **画素**: シェーダーの式は CPU の道と同じ値になる (§3-3)。専用回路の IDCT は装置の物なので ±1 の差がありうる。1 本の動画で道が混ざると差は次の I の絵まで残るが、許す (手当てしない)。
7. **KAPI**: 関数は足さない。公開の型を 1 つ足すので版を v127 にする。今ある型の並びは変えないので ABI の世代は 10 のまま。
8. 前の形の Ra266 での実測は、シェーダーの道で、予測だけの絵が 1 枚 23.0 ms、全 block に係数がある絵が 151.7 ms (§8)。今の形は未測定。

## 1. IDCT を最初の版では CPU でする理由

- いちばん多いこまの絵は、専用回路が IDCT までする。シェーダーが既定で受け持つのは、専用回路が断る絵 (場の絵・16x8・2032 を超える絵) だけ。
- 装置の IDCT は、**係数 → 残差の面の段**として、§4 の手順の前に後から足せる。記録 12 と残差の面の形は変わらない (係数を 2 成分に分ければ ARGB8888 の描き先に書ける見込み。未確認)。
- CPU でするなら今の `mpeg_idct` と同じ残差を送れるので、CPU の道と同じ画素になる。

**CPU の重さ** (720×480・30 枚/秒・6 block とも符号化 = 243,000 block/秒。266 MHz の全部を使って 1 block 1,095 clk。clk は概算で未計測。残差を書く時間は含まない)

| IDCT | 1 block | CPU に占める割合 |
|---|---|---|
| 今の C (1,024 回の積和、半分は 64 bit) | 約 5,000〜6,000 clk | 約 460〜550 % |
| 32 bit だけの C (§6-3) | 約 2,000 clk | 約 180 % |
| MMX (§6-3)、係数が詰まった block | 約 1,100 clk | 約 100 % |

全部の block が符号化された絵を、シェーダーの道だけで 30 枚/秒は出せない見込み。実際の動画は符号化されない block と 0 の係数が多いので軽くなるが、どこまで軽いかは測る (§8)。だから専用回路を既定で先にする。

## 2. 面と形式

**こまの面**: `gfx2_video_create(…, GFX2_VIDEO_FMT_NV12, w, h, GFX2_POOL_VRAM, …)` の 2 枚。Y = INDEX8 の w×h、CbCr = RGB565 の (w/2)×(h/2)。w・h は 16 の倍数 (場の絵は h が 32 の倍数)。大きさは専用回路が 2032 まで、シェーダーが 4096 まで。

**ライブラリが持つ面** (アプリは見ない。`gfx2_surface_create`、VRAM、`GFX2_USE_TEXTURE`)

| 面 | 形式・大きさ | 中身 |
|---|---|---|
| RESY | RGB565 (2 B の入れ物)、w×h | 輝度の残差 + 256 を LE の 16 bit で。こまの行の位置に置く |
| RESC | ARGB8888、(w/2)×(h/2) | 下 16 bit = Cb の残差 + 256、上 16 bit = Cr の残差 + 256 |
| MAP | ARGB8888、(w/16)×h | (h/16) 行の帯が 16 本。帯の番号 = 成分 × 8 + 描く場 × 4 + 口 × 2 + 語 (成分 0 = Y・1 = C、場 0 = 上・1 = 下、口 0・1、語 0 = a・1 = b) |

- 残差は −256〜255 (`mpeg_idct` の出口の範囲) なので、置く値は 0〜511。
- **MAP の 1 マス** = 横 16 画素 (色差 8) × 描く場の 8 行 (色差 4)。こまの絵のマクロブロックは各場に 1 マス (行 = `mby`)、場の絵のマクロブロックは 2 マス (行 = 2 × `mby`・2 × `mby` + 1。16x8 は上下で違う値、ほかは同じ値)。
- **語 a** = `(C + 4096) << 16 | (ix + 4096)`、**語 b** = `rf << 24 | wt << 16 | D << 8 | hx`。どちらも LE。

| 値 | 意味 | こまの予測 | 場の予測・16x8・dual prime |
|---|---|---|---|
| ix・hx | 横の整数の動きと半画素 | ⌊dx/2⌋・dx & 1 | 同じ |
| C | 参照のこまの行の足し | p + ⌊dy/2⌋ | 2 × ⌊dy/2⌋ + `parity` |
| D | 縦の 2 点目までの行数 | dy & 1 | 2 × (dy & 1) |
| wt | 重み × 2 | 1 方向 2、2 方向 1、使わない口 0 | 同じ |
| rf | 残差あり (`cbp` ≠ 0)。口 0 の語 b だけに書く | 0・1 | 同じ |

  - p = 描く場 (上 0・下 1)。⌊ ⌋ は負の数でも下への切り捨て。dx・dy は成分の半画素: 輝度は `tap` のまま、色差は先に `dx / 2`・`dy / 2` (C の割り算 = 0 の向き) にしてから表に入れる (DG/GFX3D_RECORDS.md §6)。
  - どの `tap[k]` を使うかは `mpeg_predict` と同じ: 16x8 は k = 上半分 0・下半分 1、こまの絵の場の予測と dual prime は k = p、ほかは k = 0。
  - 値の幅: w・h ≤ 4096 で ix・C は −4096 より大きく 4095 以下。足して 13 bit に収まる。
- **口と `src`**: 記録 12 の `src[0..refs-1]` は口の順に詰める (記録 6 の `src` の順とは限らない)。絵の全部の記録を見て決める。
  1. 2 本の tap が同じ `ref` = r を指す記録が 1 つでもあれば (こまの絵と 1 枚目の場の dual prime)、`refs` = 2、`src[0]` = `src[1]` = その面、口 = tap の番号。同じ絵に r でない `ref` があれば口に割り当てられないので、CPU の道へ。
  2. `ref` 1・2 の両方が出るなら `refs` = 2、口 = `ref` − 1。後方だけの記録は、口 0 の wt = 0・口 1 の wt = 2 になる。
  3. 1 種類だけなら `refs` = 1、口 0。全部 intra なら `refs` = 0。
  - 使わない口のマスは ix = hx = D = wt = 0、C = 1 − p を書く。読む場所は絵の中の反対の場の行で (dst と同じ面でも、描いている行は読まない)、重み 0 で消える。
- **残差**: `cbp` = 0 のマクロブロックは面を書かず rf = 0。`cbp` ≠ 0 なら 6 block とも書き、立っていない block は 0x0100 (= 0) で埋める。係数は `cbp` の順に詰まっている。行は `restore` (U/mpeg_block.c) と同じ: 場の絵 y = 2 × 行 + p、こまの絵で場の DCT の輝度 y = 16 × `mby` + 2j + b/2、ほかはこまの行。

**見立て** (同じメモリを別の形で結ぶ。ドライバの中だけ)
- **描き先**: Y も CbCr も ARGB8888 の幅 w/4 として結ぶ。メモリの byte の順は B・G・R・A。Y は 1 fragment = 画素 0・1・2・3、CbCr は Cb0・Cr0・Cb1・Cr1。
- **場**: 先頭を p × pitch ずらし、pitch を 2 倍、高さを半分にする。描き先・RESY・RESC に使う。参照のこまは分けず、C・D で行を選ぶ。pitch は 2 倍でも 16,384 まで (欄は 16 bit)。
- **MAP の帯**: 先頭を 帯の番号 × (h/16) × pitch ずらし、高さ h/16。pitch が 64 の倍数なので、どの先頭も 64 の倍数。

## 3. 部品 (GeForce)

### 3-1. 一覧

新しいファイルは gf_vdec.c・gf_vdec_fp.c・gf_vdec.h の 3 つ。どの関数も戻り値は 0 か負の番号。

```c
struct gf3d_view { u32 pos, pitch, w, h; };   /* gf3d.h。VRAM の番地と byte、w・h は texel */
```

| # | 部品 | する事 | 置き場 |
|---|---|---|---|
| 1 | `static bool vd_plane(const struct gfx2_surf *s)` | VRAM・`raw` = 0・1 標本・`tiling` = 0・`gpu_off` と pitch が 64 の倍数・w と h が 4096 以下 | gf_vdec.c |
| 2 | `static struct gf3d_view vd_whole(const struct gfx2_surf *s)` | 面のそのままの見立て | gf_vdec.c |
| 3 | `static struct gf3d_view vd_field(struct gf3d_view v, u32 p)` | 場 p の見立て (pos += p × pitch、pitch × 2、h / 2) | gf_vdec.c |
| 4 | `static struct gf3d_view vd_band(const struct gfx2_surf *map, u32 band)` | MAP の帯の見立て | gf_vdec.c |
| 5 | `int gf3d_target_view(struct gf_v2 *, const struct gf3d_view *, u32 dl)` | ARGB8888・線形の描き先 1 枚と、変換なしの viewport、全面の scissor を積む | gf3d_target.c |
| 6 | `static int vd_tex(struct gf_v2 *, u32 unit, const struct gf3d_view *, enum vd_kind, u32 dl)` | texture を結ぶ (texel の座標・最近傍・端で止める) | gf_vdec.c |
| 7 | `static u32 *fp_slot(u32 *w, u32 comp, u32 u)` | 口 u の予測 P と重みの足し込みの語 | gf_vdec_fp.c |
| 8 | `static u32 *fp_mix(u32 *w)` | 2 口の和の丸めの語 (`refs` = 2 だけ) | gf_vdec_fp.c |
| 9 | `static u32 *fp_resid(u32 *w, u32 comp, u32 refs)` | 残差を読んで戻し、rf を掛けて足す語 | gf_vdec_fp.c |
| 10 | `static u32 *fp_out(u32 *w)` | 切り詰めて byte の順に出す語と終わりの印 | gf_vdec_fp.c |
| 11 | `int gf_vdec_program(struct gf_v2 *, u32 comp, u32 refs, u32 dl)` | 7〜10 を並べて固定の枠へ 1 回だけ置き、結ぶ | gf_vdec_fp.c |
| 12 | `static int vd_quad(struct gf_v2 *, u32 comp, u32 w, u32 h, u32 dl)` | 描き先の全面の四角 1 枚 | gf_vdec.c |

- **5**: `gf3d_target` が積む語のうち、0x1da4・0x0200 (w・h・形式)・0x02b8・0x022c・0x020c・0x0220・0x1d88・0x0a20 (変換なし)・0x0394・0x0a00・0x08c0 が要る。`gf3d_target` の描き先 1 枚ぶんの後半を同じファイルの static に切り出し、両方から呼ぶ。形式の語は 0x148 (ARGB8888・Z24S8・線形)、奥行きは色と同じ番地と pitch。
- **6**: 積む語の形は gf3d_quad.c の `video_texture` と同じ (0x1a00 + 32 × unit から 8 語、0x1840 + 4 × unit に `0x00100000 | pitch`)。wrap 0x00030303、有効 0x80000000、filter 0x01013fd6。

| `vd_kind` | 使う面 | 形式の語 | 成分の並び | `.x .y .z .w` で読める物 |
|---|---|---|---|---|
| `VD_Y` | 参照の Y | 0x0001e129 | 0xaaff | `.x` = 値 |
| `VD_PAIR` | 参照の CbCr、RESY | 0x0001eb29 | 0xaa1b | `.y` = 1 つ目の byte、`.z` = 2 つ目の byte |
| `VD_WORD` | RESC、MAP | 0x0001e529 | 0xaae4 | `.z .y .x .w` = byte 0・1・2・3 |

  RESY は RGB565 の色としてではなく、`VD_PAIR` (2 byte) として読む。
- **unit の割り当て**: 0・1 = `src[0]`・`src[1]` の平面、2 = 残差 (場の見立て)、3・4 = 口 0 の語 a・b、5・6 = 口 1 の語 a・b。
- **11**: 固定の枠は 1002〜1019。1 本 3 枠 (768 語) で、先頭の番号 = `GF3D_FRAG_SLOTS` (1002) + 3 × (成分 × 3 + `refs`)。`struct gf3d` の `u8 vdec_fp` に置いた物の bit を立てる (`gf3d_init` が epoch ごとに 0 に戻す)。置くのは `gf3d_slot_upload`、結ぶのは `bind_fragment` (control = 使う r の数 << 24)。
- **12**: 頂点は gf3d_quad.c の `vertices` と同じ属性の並び (40 B × 4、prim 6)。並びの表は共用の関数に切り出す。`gf3d_vertex_fixed` → `gf3d_vertex` → `gf3d_draw` で積む。

| 成分 | 描き先の大きさ (位置) | tex0 = 画素の座標 (s, t) | tex1 = マスの座標 |
|---|---|---|---|
| Y | (w/4)×(h/2) | 0〜w、0〜h/2 | 0〜w/16、0〜h/16 |
| C | (w/4)×(h/4) | 0〜w/2、0〜h/4 | 0〜w/16、0〜h/16 |

### 3-2. プログラムの式

fragment の中心では Y が s = 4f + 2、C が s = 2f + 1、t = r + 0.5 (f・r は描き先の列・行、r は場の行)。n 画素 (Y 4・C 2) を並べて計算する。j = 0〜n−1、e = Y 1.5・C 0.5。

1. **地図** (口ごと): 語 a・b を tex1 で読み、成分ごとに `FLR(c × 255 + 0.5)` で byte に戻す。`ix = a.z + 256 × a.y − 4096`、`C = a.x + 256 × a.w − 4096`、`hx = b.z`、`D = b.y`、`wt = b.x`、`rf = b.w` (口 0 だけ)。
2. **参照の座標**: `X = s − e + j + ix`、`Y = 2t − 0.5 + C`。2t − 0.5 = 2r + 0.5 なので、こまの行 2r + C の中心を指す。こまの予測の C は p を含むので、下の場でも 2r + 1 + ⌊dy/2⌋ になる。
3. **4 点**: (X, Y)・(X + hx, Y)・(X, Y + D)・(X + hx, Y + D) を最近傍で読む。`P = FLR(4 点の和 × 63.75 + 0.5625)`。hx = D = 0 なら元の値、片方なら (a + b + 1) >> 1、両方なら (a + b + c + d + 2) >> 2。bilinear の filter は使わない (MPEG の丸めにならない)。
4. **合わせ**: `pred = Σ P × wt / 2`。`refs` = 2 では、その和に 0.5625 を足して FLR ((p + q + 1) >> 1)。口ごとに丸めてから平均する。先に全部を平均すると 1 低くなる組がある。
5. **残差**: 位置は (s − e + j, t) を場の見立てで読む。`r = 低い byte × 255 + 高い byte × 65280 − 256`。`v = pred + rf × r`。`refs` = 0 は地図を読まず `v = r` (intra は `cbp` = 63 と決まっているので rf が要らない)。
6. **出力**: `(MIN(MAX(v, 0), 255) + 0.25) / 255` を、並び `.zyxw` で o.color へ (画素 0 → B)。0.25 は、8 bit への丸めが切り捨てでも四捨五入でも同じ値にするため。

- 語の形は libos32g3d の `emit` (userland/lib/g3d/g3d_asm_fp.c) と同じ。座標と計算は fp32 (語 0 の精度の欄 = 0)。定数は 1 命令に 4 個まで、`gf3d_f32(n, d)` で作る。カーネルで浮動小数点の命令は使わない。使う命令は TEX・ADD・MUL・MAD・DP3・FLR・MIN・MAX・MOV。
- r0 は o.color と同じ場所なので、仮の置き場は r2 から。
- 大きさ (生成語): `refs` = 2 の Y は 121 命令 + 定数 43 組 = 656 語、TEX 40 回 (参照 32・地図 4・残差 4)。C は 77 命令 + 定数 29 組 = 424 語、TEX 22 回 (16・4・2)。`refs` = 2 の 1 本の長さは Ra266 の D6 で確認済み。
- 描く時の状態 (混ぜない・ディザなし・4 成分とも書く・奥行きなし・cull なし) は、`gf3d_emit` が束の頭で呼ぶ `gf3d_defaults` のまま。

### 3-3. 机の上の検算

`mpeg_predict` と `restore` の C の式と 3-2 の式を、乱数の入力 (こまの絵・場の絵の上と下、5 種の予測、1・2 方向、負と奇数の動き、輝度と色差) で 19 万画素比べ、全部一致した。texture の値を fp32 で読んだ場合と fp16 に丸めた場合、出力の丸めが切り捨てと四捨五入の場合の全部で合う。**シェーダーの実際の丸めは参照 2 口まで変更前の NV12 の 11 場面で一致。**

| 場面 | 計算 | 答え |
|---|---|---|
| 整数・横半画素・縦横半画素 | 10×4、10・11 を 2 回ずつ、10・11・12・13 | 10・11・12 |
| 2 方向 | 4 点和 41・42 → 10・11 → ⌊10.5 + 0.5625⌋ = 11、残差 −3 | 8 |
| こまの奇数行 11、dy = 0 | r = 5、p = 1、C = 1 → 2 × 5 + 1 | 行 11 |
| 場の絵の下、こまの行 19 (r = 9)、dual prime | 同じ場 `parity` 1・dy −1 → C = −1・D = 2 → 行 17・19。反対の場 `parity` 0・dy 1 → C = 0・D = 2 → 行 18・20 | (20,21 → 21)・(40,42 → 41) → 31 |
| 16x8、`mby` = 0 | 場の行 7 → 上のマス、8 → 下のマス。色差は 3 → 上、4 → 下 | k = 0・1 |
| 色差、輝度の dx = −3・dy = 3・`parity` 1 | −1・+1 → ix = −1・hx = 1・C = 1・D = 2。x = 8・場の行 4 → (7,9)(8,9)(7,11)(8,11) | 2,3,4,5 → 4 |
| 場の DCT、`mby` = 1、j = 3 | 輝度の block 0・2 は行 22・23、色差は 11。場の絵の下なら輝度 39・55、色差 23 | — |

## 4. 手順をまとめたドライバの口

```c
int gf_vdec_picture_check(struct gf_v2 *, const struct gfx2_ext *, const GFX2_MpegPicture *, struct gf3d_need *);
int gf_vdec_picture(struct gf_v2 *, const struct gfx2_ext *, const GFX2_MpegPicture *, u32 dl);
```

`gf3d_walk` は記録 12 で `gf_vdec_picture` を呼び、記録 6 で `gf_mpeg_run_check` または `gf_mpeg_run_emit` を呼ぶ。

- **check**: `refs` = 0〜2 を受ける。記録の面の全部 (dst・`src`・RESY・RESC・MAP) が `vd_plane` を満たさなければ NOSYS。大きさ・形式・`refs` は中核が見ている。専用回路の条件 (PMPEG の準備・2032 以下・全部同じ pitch) は要らない。`need->words` に 1,200 を足す (予約の見積り。足りなくても正しく積める、DG/GFX3D_GEFORCE.md §4)。
- **emit の順**: 成分 c = Y・C について
  1. `gf_vdec_program(c, refs)` (初めての時の置き込みは、状態を積む前に済む)。
  2. i < `refs` の `vd_tex(i, vd_whole(src[i] の平面 c))`。
  3. 描く場 p (こまの絵は 0・1、場の絵は `picture` − 1 だけ) ごとに: `vd_tex(2, vd_field(残差の面, p))` → i < `refs` の `vd_tex(3 + 2i, …)`・`vd_tex(4 + 2i, …)` (MAP の帯) → `gf3d_target_view(vd_field(dst の平面 c、幅 w/4、p))` → 0x0110 = 0 と texture の cache を掃く語 (`flush_texture`。static を外す) → `vd_quad`。
- **待ち**: 専用回路の終わりは、`gf3d_walk` が 6 以外の記録の前に呼ぶ `gf_v2_mpeg_wait` が待つ (`emit` は LIST の時に待たないので、この 1 か所)。シェーダーの後の専用回路は、`gf_mpeg_run_emit` の頭の `barrier_wait` が待つ。新しい待ち・タイマー・割り込みは足さない (U172)。
- **失敗**: check の NOSYS は何も描いていない。emit は 0 か IO。

## 5. HAL の口

記録 6 は専用回路用の `GFX2_MpegRun`。シェーダー用の記録 12 は sdk/include/os32/os32_gfx2_mpeg.h で定める。

```c
#define GFX2_EXT_MPEG_PICTURE 12u
typedef struct {
    GFX2_ExtHeader h;                 /* bytes = 148 */
    GFX2_VideoFrame dst, src[2];      /* src は口の順 */
    unsigned long picture, refs;      /* GFX2_MPEG_PICTURE_*、0〜2 */
    GFX2_VideoRef res_y, res_c, map;
} GFX2_MpegPicture;                   /* 絵 1 枚。場の絵は場 1 枚 */
```

- **束の決まり**: 束の中だけで使え、束にはこの記録 1 件だけ。`bytes` ≠ 148、または束の長さ ≠ `sizeof(GFX2_ExtList)` + 148 なら INVAL (ほかの記録との混載もこの 1 つの式で落ちる)。束の外は `gfx2_extended_for` の番号の範囲で今も INVAL。
- **中核の検査** (`static int gfx2_ext_list_picture(struct list_scan *l, GFX2_ExtHeader *rec)`、V/ext_list.c の `gfx2_ext_list_run` の隣):
  1. `picture` > 2・`refs` > 2・dst が NV12 でない・w と h が 0 か 16 の倍数でない・場の絵で h が 32 の倍数でない → INVAL。
  2. i < `refs` の `src[i]` の `fmt`・w・h が dst と違う、i ≥ `refs` の `src[i].fmt` ≠ 0 → INVAL。
  3. 面を結ぶ (dst は書き、ほかは読み)。形式と大きさが §2 と違えば INVAL、`gen` が違えば STALE。こまの平面を結ぶ部分 (`bind_mpeg_frames`) は `gfx2_ext_list_run` と両方で使う。
  4. `src[i]` が dst と面を共有してよいのは、場の絵で 2 平面とも同じ時だけ (1 枚目の場を読む 2 枚目の場)。ほかは INVAL。RESY・RESC・MAP が dst と同じ sid → INVAL。
  - 地図と残差の中身は見ない (外れても絵が崩れるだけ)。
- **能力**: 記録 12 の能力は作らない。`gfx2_mpeg_caps` (V/extended.c) の記録 6 の `hw` = `now_hw` を「仮の記録 6 か、仮の記録 12 (64×64、`refs` = 0) のどちらかが後端の check を通る」に広げる。アプリはこれでこまの置き場 (VRAM か主記憶) を選ぶ。
- **ほかの装置**: Rage 128 の `walk` (sys/dev/video/rage128/r128_3d.c) は、知らない記録を状態として読み飛ばすので、NOSYS を返す番号の並びに 12 を足す。

| 装置 | 記録 12 | 記録 6 |
|---|---|---|
| GeForce 6200 (両機種で同じドライバ、U180) | シェーダー (参照 0〜2 口) | 専用回路 |
| hal-emu (NP21/W) | NOSYS (プログラムが無い。hal_emu_3d.c の `supported` の既定で落ちる) | 今のまま |
| Rage 128 Pro | NOSYS (上の 1 行) | NOSYS |
| Cirrus・Trident・PEGC・of_fb など | NOSYS (3D の束が無い) | NOSYS |

利用者から見た操作と絵は全機種で同じで、速さだけが違う。

## 6. ライブラリ

### 6-1. 道の選び方 (U/mpeg_block.c の `gfx2_mpeg_items`)

`void gfx2_mpeg_route(unsigned long allow)` は bit 0 = 専用回路、bit 1 = シェーダー、既定 3。CPU はいつも可。プロセスで 1 つ。

1. bit 0 が立っていれば `mpeg_run` が記録 6 (136 B、count = 0) でこまを照会する。受ける時だけ主記憶の面に項目と逆量子化済みの語を詰め、512 KiB に収まる分ずつ出す。NOSYS なら未提出の時は 2 へ進み、一部を提出済みなら残りだけ CPU で復元する。
2. bit 1 が立ち、`mpeg_full` が真なら `mpeg_planes`。0 なら `GFX2_HOW_HW`、NOSYS なら 3 へ、ほかの番号は返す。
3. `execute` が CPU で復元する。

- `mpeg_full` は dst が NV12 で、こままたは場の全項目がラスタ順に並ぶ時だけ真になる。

### 6-2. 地図と残差 (U/mpeg_planes.c)

`mpeg_planes(g, head, item, n, level)` は絵の頭、項目の配列とその個数、レベルの語を使う。成功は 0、描く前の断りは NOSYS、ほかは失敗の番号。

1. `gfx2_caps` の `ps_version` が 0 なら NOSYS (シェーダーの無い装置で面を作らない)。
2. 口を決め (§2)、全部の tap が絵の中かを見る。外れたら NOSYS。式は gf_mpeg.c の `inside` と同じで、**区画ごと**に当てる: 横 (16 × `mbx`, 16, w)、縦はこまの予測 (16 × `mby`, 16, h)、こまの絵の場の予測 (8 × `mby`, 8, h/2)、場の絵 (16 × `mby`, 16, h/2)、16x8 (16 × `mby` + 8k, 8, h/2)。輝度が収まれば色差も収まる (大きさも起点も半分、動きは 0 の向きに半分) ので、色差は見ない。
3. 面の組を用意する。`static struct { u32 a, ag, w, h; GFX2_VideoRef ref[3]; u8 no; }`。`no` は断られた `refs` の印 (bit = 1 << `refs`)。`a`・`ag`・w・h のどれかが違えば、古い組を `gfx2_surface_free_ref` で返し、`no` を 0 にして新しい値を覚える。`no` に今の `refs` の bit が立っていれば、面を作らずに NOSYS。組が無ければ作る。途中で作れなければ、作った分を返し、`no` = 7 にして NOSYS。
4. 記録 12 の束を `check` = 1 で出す。`GFX2_HOW_NOSUPPORT` なら、組を返し、`no` に今の `refs` の bit を立てて NOSYS (こまが主記憶にある時など。残差を作る前に分かる)。
   - 断られた組は持ち続けない。作って返すのは `refs` の種類ごとに 1 回まで (I・P・B が混ざっても 3 回) で、その後は面に触らない。通る `refs` が別にあれば、次のその絵で 1 回作り直し、その後は持つ。
   - 試し直すのは `a`・`ag`・w・h が変わった時だけ。`gfx2_mpeg_route` では消さない (mpeg_block.c に手を入れない)。こまの置き場は使い手が始めに能力で 1 回決める (§5) ので、同じ大きさで置き場だけが変わる場合は見ない。印が古くても CPU が解くので絵は同じ。
   - 通った組は `a`・`ag`・w・h が変わるまで持つ。終了の時に残っている組は、カーネルが返す (V/owner_release.c の `gfx2_owner_release`)。
5. MAP → RESY → RESC の順に lock (`GFX2_LOCK_DISCARD`。前の絵の描画が読み終わるまで待つ)。ラスタの順にマスと残差を書く。符号化した block は mpeg_iq_words で逆量子化し IDCT を行う。面へは 32 bit ずつ LE で書く (RESY は横 2 画素、RESC は Cb・Cr の 1 組。U173)。lock の途中の失敗は、取った分を返してその番号。
6. unlock し、`check` = 0 で出す。

### 6-3. IDCT

`mpeg_residual` は頭の行列と直流の精度、項目の scale と n[b] を使って逆量子化し、係数を位置ごとに展開して整数 IDCT に渡す。

- **32 bit だけの式** (今と同じ答え): 1 回目 (横) は今の和のまま。2 回目 (縦) は、1 回目の値 q を `H = (q + 16384) >> 15`、`L = q − (H << 15)` に分け、`SH = Σ H × T`、`SL = Σ L × T` として `(SH + (SL >> 15) + 16384) >> 15` を −256〜255 に切る。T の 1 行の絶対値の和は 86,567 なので、係数が −2048〜2047 なら SL は 1.42×10⁹、SH は 4.7×10⁸ 以下で 32 bit に収まる。極端な値と乱数で今の 64 bit の式と一致する事を机の上で確かめた。
- **C** (U/mpeg_idct.c、両機種): 上の式にし、左右・上下の対称で積を半分にする。0 だけの行を飛ばす。
- **MMX** (U/x86/mpeg_idct_fast.c): `int mpeg_idct_fast(const short in[64], short out[64])`。H と L は 16 bit に収まるので `pmaddwd` で積和できる。CPUID で MMX が無ければ 0 を返し C の式を使う。終わりに `emms`。
  横の段で行の前後 8 byte が両方とも 0 なら、H と L の対応する列に 0 を書いて積和を飛ばす。
- **PowerMac** (U/ppc/mpeg_idct_fast.c): 0 を返すだけ。速くした C を使う。

## 7. 確かめる道具 (`gfxdiag mpeg`)

- **道の指定**: `gfxdiag mpeg [auto|hw|shader|cpu|time] [-t seconds]` (既定 auto)。`gfx2_mpeg_route` に auto・hw・shader・cpu の順に 3・1・2・0 を渡す。13 場面と下の 11 場面で、装置が解いた時は shader 指定なら `mpeg=shader`、ほかは `mpeg=hw`。auto の `mpeg=hw` は、専用回路とシェーダーを区別しない。
- **全画面の場面** (NV12・絵の全部のマクロブロックを埋める・32×64 以上): intra (こま・場)、こまの半画素 2 方向、後方だけの混ざる B、こまの絵の場の予測 + 場の DCT、場の絵の場の予測、16x8、dual prime (こまの絵、場の絵の 1 枚目と 2 枚目)、2 枚目の場が 1 枚目を読む予測。奇数と負の動き、一部だけ立つ `cbp` を含める。
- `second` と `dual-bottom` は、各回の道で同じ描き先に上の場を intra で描き、間に lock や待ちを挟まず下の場から読む。どちらかの場が CPU に落ちれば、その場面を SKIP とする。専用回路は場の絵を受けないので、この順は shader と auto で見る (`hw` では必ず SKIP)。
- **期待の作り方**: 参照は決まった式の模様。同じ入力を CPU だけの道と指定した道で別のこまに復元し、全部の byte を比べる。行の例は `mpeg nv12-intra: PASS mpeg=shader diff=0`。`shader` は差 0 だけが PASS、`hw` と `auto` は差の最大が 1 まで PASS。auto・hw・shader で CPU が解いた NV12 全画面の場面は `SKIP mpeg=sw` と出る (合格に数えない)。`hw`・`shader` は SKIP があれば終了コード 1。
- **時間**: `gfxdiag mpeg time` は 720×480 NV12 のこまの縦横半画素・2 方向。全 block に DC と AC 計 8 個を入れる coded と予測だけの pred (cbp = 0) を各 hw・shader・cpu の順に測る。参照は先に書く。各行の初回は dst の両平面を読みの lock で待って除き、装置指定で CPU が解けば SKIP。
  - 続く最大 20 枚 (合計 10 秒以上で打ち切り) は復元から両平面の lock・unlock までを `sys_time_now` の下位 32 bit の差 (µs) で測る。画素は読まない。昇順の先頭と添字 n / 2 を 0.01 ms 単位で切り捨てる。測る処理は gfxdiag だけ (U103)。
  - キーを待たず画面を閉じて合計時間 6 行・内訳 7 行と集計を出す。表示例は `mpeg time shader coded: n=20 min=12.34ms med=12.56ms`。使えない道は数値の代わりに `SKIP` (終了コードに影響しない)、失敗した行は `FAIL rc=<番号>`。最後は `mpegdiag: time OK` (終了コード 0) か `mpegdiag: time FAIL` (1)。
  - 内訳の初めの 4 行は hw coded・shader coded・hw pred・shader pred の順。例は `mpeg part hw coded: call=12.34ms wait=12.34ms`。同じ回の `gfx2_mpeg_items` の呼び出しから戻るまでが call、その後の Y・UV の lock・unlock が wait。別々に中央を取るので和が合計の中央と一致するとは限らない。使えない道は SKIP、失敗は FAIL (番号は合計時間の行)。
    - 専用回路の call には CPU の逆量子化 (coded)、面への書き込みと中核での項目の検査、主記憶への命令と係数の書き込み、前の束の完了待ちと実行指示が入る。wait に残るのは最後の束の分だけで、それより前の束の待ちは、あれば call に入る。どれだけ待ったかはこの行からは分からないので、wait が小さくても装置が速いとは言えず、call が大きくても装置が遅いとは言えない。
    - シェーダーの call には CPU の逆量子化と IDCT (coded)、VRAM への地図と残差 (残差は coded のみ) の書き込み、描画命令の発行が入る。作業面の lock や未完了の専用回路の処理で待てばその時間も含む。
  - 残りは初回を除く各 20 回の中央。`mpeg part iq: med=12.34ms` は coded の 8,100 block の逆量子化、`mpeg part iq+idct: med=12.34ms` は IDCT まで。`mpeg part write: 1036800 bytes med=12.34ms` は主記憶から dst の Y 面 (VRAM または主記憶) に 32 bit ずつ 3 回写す時間で、lock・unlock を除く。
  - 準備で失敗すると 13 行は出ず、`mpegdiag: time FAIL rc=<番号>` だけ。画面を開けない時は `mpegdiag: FAIL gfx2_draw_enter rc=<番号>` だけ。どちらも終了コード 1。

## 8. 見積もりと、前の形の実測 (720×480 の 1 枚)

実機での速さは未測定 (設計の見込み)。1,350 項目で予測だけなら 129,600 B。各 block に 8 語、端数合わせでさらに 1 語としても 421,200 B で、主記憶の面 512 KiB に入る。GeForce の連続 160 ページ (命令 128 KiB と係数 512 KiB) にも収まり、専用回路の実行は 1 回の見込み。

Ra266 で §7 の coded と pred の call + wait が各 33 ms を下回るかを見る。超えた時は iq、書き込み、待ちの内訳を比べる。SimpleMPEG は同じ動画 (640×480、899 枚) の再生時間と枚数/秒を比べる。面をまたぐ絵の分割はこの 2 場面では確認できない。

### 前の形 (マクロブロック 1 個ずつの記録) の実測

今の形と比べる元の値。今の形の値ではない。

実測 (`gfxdiag mpeg time`、2026-12-30、Ra266 + GeForce 6200、中央の値。2 方向の P・B に当たる絵で、完了を 1 枚ずつ待つ):

| 道 | 全 block に係数 8 個 | 予測だけ |
|---|---|---|
| 専用回路 | 101.31 ms | 27.73 ms |
| シェーダー | 151.66 ms | 23.02 ms |
| CPU (面は VRAM) | 4,838.62 ms | 4,727.03 ms |

30 枚/秒の 1 枚は 33.3 ms。予測だけなら両方の道が収まり、全 block に係数がある絵はどちらも収まらない。実際の DVD の絵はこの 2 つの間に入る。

係数がある絵の内訳 (同じ機械・同じ回。語の意味は §7):

| 物 | 時間 |
|---|---|
| 専用回路 | call 100.84 ms・wait 0.47 ms (予測だけは 27.42・0.30) |
| シェーダー | call 136.99 ms・wait 14.68 ms (予測だけは 8.30・14.71) |
| 逆量子化 | 28.83 ms |
| 逆量子化 + IDCT | 108.30 ms (差の IDCT は約 79 ms) |
| VRAM へ 1,036,800 B を書く | 11.60 ms (約 89 MB/秒) |

シェーダーの call 136.99 ms は、逆量子化 + IDCT の 108 ms、残差の書き込みの約 12 ms、残りの約 17 ms に分かれる。VRAM の書き込みは、まとめ書き (MTRR の WC) を BAR1 の全域に広げて 40.05 ms から 11.60 ms になった ([GF_ACCEL_DESIGN](../realhw/GF_ACCEL_DESIGN.md) §3)。専用回路の call の残りの約 72 ms は、写し・検査・前の束の待ちに分けられていない。

SimpleMPEG の実際の再生 (Ra266、画面 640×480、動画 720×480、899 枚): 98.7 秒 (約 9.1 枚/秒)。時間を足した版での 1 枚の平均は、圧縮データの読み解き 34.8 ms、復元の呼び出し 53.6 ms、画面への表示 2.3 ms、切り替え 2.4 ms。1 枚に、符号化された block は 2,804 個 (全体の 35 %)、0 でない係数は 27,554 個。

| 物 | シェーダーの道 | 専用回路の道 (前の形) |
|---|---|---|
| VRAM へ書く量 | 地図 86,400 B + 残差 768 B × `cbp` ≠ 0 のマクロブロック。全部なら 1,123,200 B (30 枚/秒で 33.7 MB/秒)。場の絵 1 枚はその半分 | 命令 最大 80 B × 1,350 + 係数 4 B × 0 でない個数 (主記憶から装置が読む) |
| 面の置き場 | 1,152,000 B (64 B そろえの pitch 1,472・1,472・192) | 112 KiB |
| 描画 | 四角 4 枚・頂点 640 B、プログラムの切り替え 2 回 | 実行 1 回 (束ごと) |
| 装置の仕事 (2 方向) | Y 86,400 fragment × 121 命令 + C 43,200 × 77 ≒ 1,380 万命令、うち TEX 86,400 × 40 + 43,200 × 22 = 4,406,400 回 | 専用回路 |
| CPU の仕事 | 逆量子化 + IDCT + 残差と地図の書き (§1) | 逆量子化 |

決めた事: 道の既定の順 (専用回路 → シェーダー → CPU) は変えない。係数の多い絵は専用回路が速く、予測だけの差は 5 ms。残りの測って決める事: (1) 面を 2 組にするか、(2) 残差を 8 bit とはみ出しに分けて送る量を減らすか。どれも今は作らない。

## 9. 入れた段と受入

全部実装済み。

| 段 | 入れた物 | 設計 |
|---|---|---|
| D0 | 型・番号・能力の宣言 (KAPI v127) | §3-1・§4・§5 |
| D1 | 道の選び方、`gfxdiag mpeg` の道の指定と NV12 の場面 | §6-1・§7 |
| D2・D3 | 地図と残差、32 bit の C と MMX の IDCT | §2・§6-2・§6-3 |
| D4 | 描き先と見立て、参照の無い絵 | §2・§3・§4 |
| D5・D6 | 参照 1 口・2 口 | §3-2 |
| D7 | `gfxdiag mpeg time`、shader 指定の表示 | §7・§8 |

受入の条件は、`gfxdiag mpeg shader` が 24/24 で NV12 の 11 場面が差 0、`auto` が 24/24。Ra266 + GeForce 6200 で合格 (2026-12-30。装置で上の場を描いた直後に下の場が読む順も、shader と auto で差 0)。この合格は NV12 の場面の非零係数が 2 個の版 (d5161a41d・4bd62e358)。6 個の版 (e2fc7f854) は、952b27a と専用回路の係数の順を変えた版とで全行が同じ (専用回路の順の確かめ)。シェーダーの 24 場面は段 S4 の後に確かめる。

**先に確かめる物**は Ra266 + 6200 で合格。ARGB8888 の byte 順、描き先と texture の pitch 2 倍、同じ面の反対の場の読みを D4・D5 の場面で確認した。

**実機でまだ確かめていない物**: `hw` の差の最大、専用回路の絵とシェーダーの絵を続けた時に参照が崩れない事、書き換えた残差と地図が次の束で見える事、係数の分の内訳の残り (§10)。

## 10. 確かめていない事

- §7 の全場面でも、`refs` = 2 の絵の中の intra と前方だけのマクロブロックは通らない。
- §9 の道の切り替えと面の書き換え、係数の分の内訳の残り (逆量子化・IDCT 込み・Y 面 3 回の写しは個別に測った。専用回路の call の残り約 72 ms の写し・検査・前の束の待ちは未分解、§8)、§1 の clk。§3-2 の命令・語の数は生成語で確認済み。
- 専用回路の画素が CPU と同じか、色差の動きの丸め (DG/GFX3D_GEFORCE.md)。
- PowerMac の GeForce は両機種のビルド (U180) と接続まで実装。配布はせず (U187)、実機は未確認。残差と地図の LE の書きも同じ。
- アプリの側で DVD に要る物 (B の絵の並べ替え・場の絵の読み取りなど) は、別のリポジトリの仕事。記録 6 の欄は足りている。

## 11. 手本と許諾 (コードは写していない)

| 物 | 許諾 | 使った所 |
|---|---|---|
| Mesa 22.3.0 の gallium/auxiliary/vl (vl_mc.c・vl_mpeg12_decoder.c・vl_idct.c・vl_vertex_buffers.c・vl_zscan.c) | MIT | 回の分け方、形式の候補、IDCT 無しの道。違える所: 半画素を filter に任せない、残差を 1 回で足す、場の絵・dual prime・16x8 を扱う |
| Mesa nv30 (nv30_format.c・nv30_screen.c)、nouveau_video.c | MIT | 描き先にできる形、命令の上限 |
| envytools の nv_3ddefs.xml・nv30-40_3d.xml | MIT | 描き先と texture の形式の番号 |
| xf86-video-nouveau の nv40_xv_tex.c | MIT | 今の NV12 の読み (既にコードにある) |
