# 設計の前の測定 — `gfxdiag calc` (Ra266、v3 のうちに)

> 状態: **済み** (2026-12-30、DECISIONS U182・U188)。DECIDED 8・11・16。設計は [VDP_DESIGN](VDP_DESIGN.md) (本文では DESIGN)。略号は DESIGN と同じ。前提: 前景 1 本・攻撃者なし・装置の故障の手当てなし。

## 1. 結論

- **測定は 1 回で終わり。** 2 回目をしない事と、音の作り方は DESIGN の DECIDED 16。
  - 測った物: BG 4 枚の合成・4 KB の読み戻し・CPU の 64 音。**ドライバ・HAL・KAPI・libos32g3d は変えない。** 足したのは診断 `gfxdiag` の項目 `calc` だけ。
  - **Ra266 (GeForce 6200) の結果** (2026-12-29、版 01b42c6、20 回の中央): 違った画素は 16・32 bit の両方で 0。たどる読み 2 段は実機で正しく動く。

    | 項目 | 16 bit | 32 bit |
    |---|---|---|
    | 1 番 BG 4 回 (`one`) | 11.6 ms | 11.6 ms |
    | 1 番 5 回・全行違い (`line`) | 33.0 ms | 33.0 ms |
    | 2 番 4 KB の読み戻し | — | lock 1.3 ms、readback 1.8 ms |
    | 3 番 CPU の 64 音 | — | 6.6 ms |
  - BG の枚数と解像度の上限は、この数を見てユーザーが決める (§4)。まだ決まっていない。
- 時間は `sys_time_now` (µs) でユーザーランドが測る (`gfxdiag stretch8` と同じ)。ドライバ・HAL・カーネルに測る処理を入れない (U103)。
- 3 項目を続けて回し、全部で 1 分以内。入力を待たない。項目の番号の引数は作らない。登録検査は足さない。
- NP21/W (hal-emu) と PowerMac でも同じ手順。1 番は NOSYS と出る。2 番は VRAM の面が作れる装置では数、作れなければ NOSYS。3 番は数が出る。

## 2. 測る物と測り方

### 2-0. 共通

- **置き場**: 本体は userland/system/gfxdiag_calc.h (`gfxdiag_mpeg.h` と同じ形で gfxdiag.c が読む)。gfxdiag.c の側は 3 か所: `run` の振り分け (`calc` なら `calc_run(g, a, session.adapter_gen)`)、`main` の引数の確かめと Usage の文、`main` の終わりの結果の行の表示。
- **読む節**: DESIGN の c-3 (画素の決まり)・d-1 (面)・d-2 (帯の四角)・d-3 (BG の文と `g3d_asm` の決まり)。手本は gfxdiag.c の `volume_program` (文を組んで結ぶ)・`pal_format` (直の KAPI、空の submit で待つ)・`stretch_submit`。
- **順**: 1 番 → 2 番 → 3 番。前の項目が NOSYS・FAIL でも次へ進む。
- **時間の 1 回**: 始めと終わりに `api->sys_time_now(&lo, &hi)` を呼び、`lo` の差を µs とする。出すのは n 回の**最小**と**中央** (小さい順に並べた n / 2 番目、0 から数える)。回数は 20 (見込みの数で、根拠のある数ではない)。
- **1 分以内**: `calc_run` の始めの時刻から 50 秒を期限にし、**反復の 1 回ごと** (照合の場面ごと・時間の 1 回ごと) の前に見る。過ぎていたら、その項目はそこまでの回数 n で行を出し、残りの項目は回さず、`detail` に `gfxdiag calc timeout` を入れて終わる。fence の待ちは 1 回 1000 ミリ秒 (今の診断と同じ)。待ちが失敗を返したら、その項目を FAIL にして次へ進む (後始末のための手当ては足さない)。`-t` は使わない。
- **終わり**: 作った面・プログラム・`malloc` を全部返す。描くのは画面に出ない面だけで、画面は元のまま。
- **出す行** (1 行 96 字まで。静的な置き場に作り、`gfx2_draw_close` の後に `main` が出す。今の `stretch_lines` と同じ):

```
gfxdiag calc screen 16bpp
gfxdiag calc bg4 one pixel_errors=0 n=20 min=…us med=…us
gfxdiag calc bg4 line pixel_errors=0 n=20 min=…us med=…us
gfxdiag calc screen 32bpp
(bg4 の 2 行をもう 1 組)
gfxdiag calc read4k lock n=20 min=…us med=…us
gfxdiag calc read4k readback n=20 min=…us med=…us
gfxdiag calc mix64 cpu n=20 min=…us med=…us
gfxdiag calc OK
```

  - 項目が使えない時は `gfxdiag calc bg4 NOSYS`・`gfxdiag calc read4k NOSYS` の 1 行 (失敗に数えない)。
  - 照合が外れた場面は `pixel_errors=N` だけの行 (時間なし) にし、`detail` に最初の 1 画素を入れる: `gfxdiag calc bg4 FAIL line (x,y) got=RRGGBB want=RRGGBB`。2 番は `gfxdiag calc read4k FAIL lock byte=N` (か `readback`)。呼び出しの失敗は `gfxdiag calc <項目> FAIL <段> rc=N`。`detail` に入れるのは最初の 1 件。
  - `calc_run` の戻り値: 全部通れば 0 (`main` が `gfxdiag calc OK` を出す)。照合の外れ・FAIL・timeout は 0 以外 (`main` が `detail` を出して 1 で終わる)。NOSYS の行だけなら 0。

### 2-1. 1 番: BG 4 枚 320×240

世代 3 の BG の形 (DESIGN d-2・d-3) を、今の libos32g3d の口だけで描く。**たどる読み 2 段・KIL・FRC・FLR・固定の頂点から来る tex1・書き換えた表が次の束で見えるか・速さ**を、初めて実機で確かめる。文は DESIGN d-3 の BG の文そのまま (タイル 8×8・地図 64 角、`p` = {0.001953125, 64, 8, 0}。`#` の説明は文に入れない)。4 枚とも同じ 1 本。

**面** (`g3d_texture` で作る。`GFX2_SurfaceSpec` は `.w`・`.h`・`.fmt` を下の表のとおり、`.d = 1, .usage = GFX2_USE_TEXTURE, .levels = 1, .samples = 1`、ほかの欄は 0。中身は `g3d_upload(d, id, 0, 0, 0, 画素, pitch)` で全体を送る。ARGB8888 は CPU の語 0xAARRGGBB で渡す)

| 面 | 形式・大きさ | pitch | 中身 |
|---|---|---|---|
| PAT | L8、1024×16 (タイル 256 種。横 128 枚 × 2 段) | 1024 | タイル n の画素 (i, j) を (n mod 128 × 8 + i, n div 128 × 8 + j) に置く。値 = 1 + (7n + 3i + 5j) mod 255。ただし n < 128 で (i + 2j + n) & 3 が 0 でない画素は 0 (抜き)。n ≥ 128 は全部不透明 |
| MAP0〜3 | ARGB8888、64×64 | 256 | BG b のマス (cx, cy): h = 7cx + 13cy + 29b。タイル n = (b が 3 なら 128、ほかは 0) + ((5cx + 3cy + 17b) & 127)、左右反転 = h & 1、上下反転 = (h >> 1) & 1、前 = ((h >> 2) & 3) が 0、色の足し = (37h) & 255。語は A = 前なら 255 (ほかは 0)、R = (n & 127) + 128 × 左右反転、G = (n >> 7) + 128 × 上下反転、B = 色の足し |
| PAL | ARGB8888、256×256 | 1024 | 行 r・列 c の色は R = (5c + 3r) & 255、G = (255 − c) ^ (7r & 255)、B = (73c + 29r) & 255。**表 1** = この rgb、**表 2** = rgb ^ 0xffffff。面に入れる値: XRGB8888 の画面は `0xff000000 \| rgb`。RGB565 の画面は、各成分を 5・6・5 bit に切り (R >> 3、G >> 2、B >> 3)、その値 k が 0 なら 0、ほかは min(255, 255 × k / M + 1) (M は 31、緑は 63。整数の割り算) に広げて、A = 255 と合わせる (PB §4) |

- BG3 (いちばん下) は不透明で全面を覆う。BG0〜2 は 4 画素に 3 つが抜きで、2 つの場面とも 4 枚の全部が絵に出る (机の上で数えた)。色は、列が 1 ずれても行が 1 ずれても 565 の値が変わり、表 1 と表 2 はどの色も違う。
- 模様の面は製品 (1024×1024) より低いが、座標は texel なので文は同じ。

**場面**

| | A (`one`): 帯 1 つ | B (`line`): 全行違い |
|---|---|---|
| BG b のスクロール | (sx, sy) = (0, 0)・(5, 3)・(−7, 250)・(100, −9) (b = 0〜3) | 行 y で sx = −3 − (b + 1) × y、sy = −17b + (y & 1) |
| 色の行 | 全部の行が 0 | 行 y で (3y) & 255 |
| FRONT | 無し | BG2 だけ |
| prio | 全部 0 | 全部 0 |
| 色の表 | 表 1 | 表 2 (A の照合の後に `g3d_upload` で差し替える) |
| 描く順 (BG, 描く側) | (3, 0.5) (2, 0.5) (1, 0.5) (0, 0.5) | (3, 0.5) (2, 0) (1, 0.5) (0, 0.5) (2, 1) |
| 描く回数・四角 | 4 回・4 枚 | 5 回・1,200 枚 (1 回 240 枚) |

B は 負のスクロール・左右上下の反転・「前」・色の足しの桁上がり (n + 足し > 255)・色の表の差し替え を含む。描く順は DESIGN c-3 の順をこの場面に当てた物。

**頂点** (帯 1 つ = `G3D_TLV` 4 つ。左上・右上・右下・左下の順。行 y0〜y1 の帯、BG b)

- `x` = 0 か 320、`y` = y0 か y1 + 1、`z` = 0、`rhw` = 1、`color` = 0xffffffff、`spec` = 0。端は整数で、0.5 を足さない。
- `s`・`t` (tex0) = (us + x, vs + (y − y0))。us = sx を 512 で正に折り返した値、vs = (y0 + sy) を 512 で正に折り返した値 (整数で折り返してから float にする)。
- `s2`・`t2` (tex1) = (色の行 + 0.5, 描く側)。
- 頂点の置き場は 1 回の描きの最大 = 240 枚ぶん (960 個、38,400 B)。

**呼ぶ順**

1. `gfx2_session_info` の `transfer_fmt` が RGB565 でも XRGB8888 でもなければ `bg4 NOSYS`。
2. `g3d_open(g, 320, 240, G3D_ROUTE_PROGRAM, &d)`。NOSYS なら `bg4 NOSYS`、ほかの失敗は FAIL。
3. 面 6 枚を作り、送る (PAL は表 1)。
4. `g3d_asm(0, 文, &head, code, 512, consts, &n)` (`code` は 512 語、`consts` は 32 件で、呼ぶ前に `n` = 32。BG の文は 184 語・14 件になる) → `g3d_program(d, &head, code, consts, n, &id)` → `head.h.bytes = offsetof(GFX2_3dProgram, code)`、`head.sid = id` にして `g3d_state(d, &head.h)`。
5. 記録 35 (`GFX2_3dTexture`。`.h = {GFX2_EXT_3D_TEXTURE, sizeof}`、`.sid` は `g3d_texture` が返した番号) を `g3d_state` で: unit 1 = PAT、unit 2 = PAL。どの unit も `flags = GFX2_TX_UNNORMALIZED`、`wrap_s`・`wrap_t`・`wrap_r` = 2、ほかの欄は 0。ほかの状態 (33・40・41) は既定のままで、出さない。
6. **1 枚を描く** = 場面の描く順の各組で、記録 35 (unit 0 = MAP b) → `g3d_draw_tlv(d, 8, 頂点, 4 × 帯の数, NULL, 0)`。
7. 照合 A: 1 枚を描く → `g3d_read(d, 0, 0, 320, 240, buf)` (`buf` は 76,800 語 = 307,200 B を `malloc`) → 下の期待と全画素を比べる。
8. PAL を表 2 に差し替え、照合 B を同じ形で。
9. A・B とも誤りが 0 の時だけ時間を測る: A を 20 回、B を 20 回 (表は表 2 のまま)。外れたら最初の 1 画素を出して 2 番へ進む。
10. `g3d_close(d)`。

**時間の 1 回** = `sys_time_now` → 頂点を作る → 1 枚を描く → `g3d_flush(d)` → `gfx2_submit(a, NULL, 0, gen, &done, &fence)` → `fence` が 0 でなければ `gfx2_fence_wait(a, fence, 1000)` → `sys_time_now`。頂点を作って束を出す時間も込み。`g3d_read` は写しを含むので照合だけに使う。

**期待** (CPU の素直な 1 画素ずつの式。画素 (x, y) ごと)

```
描く順の各 (b, 側) について、順に:
  u = (x + sx) を 512 で正に折り返す、v = (y + sy) を 512 で正に折り返す   (sx・sy はその行の値)
  マス = MAP b の (u >> 3, v >> 3)、i = u & 7、j = v & 7。左右反転なら i = 7 − i、上下反転なら j = 7 − j
  n = PAT のタイルの画素 (i, j)。n == 0 なら飛ばす
  側 0 でマスが「前」なら飛ばす。側 1 で「前」でなければ飛ばす
  c = (n + 色の足し) & 255 を採る (後の組が上書きする)
rgb = 今の表の 行 (その行の色の行)・列 c の色
XRGB8888 の画面: 期待 = 0xff000000 | rgb
RGB565 の画面: r5 = R >> 3、g6 = G >> 2、b5 = B >> 3 に切り、g3d_read と同じ式で戻す:
               期待 = 0xff000000 | (r5 × 8 + (r5 >> 2)) << 16 | (g6 × 4 + (g6 >> 4)) << 8 | (b5 × 8 + (b5 >> 2))
```

`g3d_read` の語と期待が 32 bit の全部で同じなら一致。**違った画素が 0 で合格** (許す差は無い)。

### 2-2. 2 番: 4 KB の読み戻し

1. 面: `gfx2_surface_create(a, 1024, 1, GFX2_FMT_XRGB8888, GFX2_POOL_VRAM, GFX2_USE_RENDER2D, &sid)`。作れなければ `read4k NOSYS` で 3 番へ。
2. 中身: 1,024 語 w[i] = 0x01000193 × (i + 1) (32 bit で回す)。`GFX2_Op put = {.op = GFX2_OP_HOSTDATA, .dst = sid, .data = w の番地, .pitch = 4096, .dw = 1024, .dh = 1}` を `gfx2_submit` で出し、fence を待つ (`stretch_submit` と同じ)。**書き終わりを待ってから**読む。 比べるのは下位 24 bit だけ (X の 8 bit は決まった値でない。2026-12-29 の Ra266 で X が違って落ちた見立て)。
3. (a) lock: `gfx2_lock(sid, GFX2_LOCK_READONLY, &va, &pitch)` → 4,096 B を主記憶へ写す → `gfx2_unlock(sid)`。
4. (b) READBACK: `GFX2_Op get = {.op = GFX2_OP_READBACK, .src = sid, .data = 受ける番地, .pitch = 4096, .sw = 1024, .sh = 1}` を `gfx2_submit` で出し、fence を待つ。
5. 先に (a)・(b) を 1 回ずつして、4,096 B の全部が w と同じかを見る (HOSTDATA・lock・READBACK はどれも byte を並べ替えないので、そのまま比べる)。違えば FAIL で、その道は測らない。
6. 時間: (a) を 20 回、(b) を 20 回。1 回 = 3 か 4 の全部の前後の `sys_time_now`。
7. `gfx2_surface_free(sid)`。

### 2-3. 3 番: 64 音 × 1024 標本 (CPU)

C の整数だけ (浮動小数点も MMX も使わない)。照合はしない (比べる相手は無い)。

- 波形: `short wave[64][1024]` (音ごとに 1 本、131,072 B を `malloc`)。wave[v][i] = ((i × (v + 3) × 37) & 1023) × 64 − 32768。時間の外で作る。
- 重み: `short w[256][4]` (1.14 の固定小数点、Catmull-Rom の 4 点)。k = 0〜255 で w[k][0] = (−k³ + 512k² − 65536k) / 2048、w[k][1] = (3k³ − 1280k² + 33554432) / 2048、w[k][2] = (−3k³ + 1024k² + 65536k) / 2048、w[k][3] = (k³ − 256k²) / 2048。時間の外で作る。
- 音 v (0〜63): 位相は 16.16、始め 0x10000、1 標本ごとに 0x8000 + 0x100 × v を足す (読む位置は 0〜766 で、波形の中に収まる)。音量は左 256 − 4v、右 4v + 4。
- 合成: `long acc[1024][2]` を 0 にし、音ごとに 1024 標本 (i = 0〜1023): p = 位相 >> 16、k = (位相 >> 8) & 255、s = (w[k][0] × wave[v][p − 1] + w[k][1] × wave[v][p] + w[k][2] × wave[v][p + 1] + w[k][3] × wave[v][p + 2]) >> 14、acc[i][0] += s × 左、acc[i][1] += s × 右。最後に各 acc を >> 10 して −32768〜32767 に止め、`short out[1024][2]` (4,096 B) に入れる。どの積と和も 32 bit に収まる。
- 時間の 1 回 = acc を 0 にする所から out を書き終わるまで。20 回。

## 3. 測り直す時の手順

1. Ra266 を、この診断の入った版に更新する (実機の操作は個別の承認)。
2. CUI で `gfxdiag calc` を 1 回。16 bit と 32 bit の画面 (今と同じ大きさ) を自分で順に開き、`gfxdiag calc screen 16bpp`・`32bpp` の見出しの後に 1 番の行を出す。その深さの画面が無い装置では、その回を飛ばす (両方無ければ `bg4 NOSYS`)。2 番・3 番は 1 回だけ。出た行を写す。
3. NP21/W でも同じコマンドを 1 回 (`bg4 NOSYS` が出て、3 番の数が出て、1 分以内に終わる事)。

## 4. 結果で決まる事

| 結果 | 決まる事 |
|---|---|
| 1 番: 2 つの場面とも違った画素が 0 (16・32 bit) | 世代 3 の VDP を作る (DESIGN の V4〜V7)。0 でなければ、最初の 1 画素から原因を見る (全部違う → 文か面の結び方。列や行が 1 ずれる → 座標。565 の下の bit だけ → 縮め方。B だけ違う → 表の差し替えか「前」)。原因がたどる読み 2 段そのものなら、世代 3 の版を止めて CPU の版だけにする |
| 1 番: `one` の時間 (BG 4 回) | BG の枚数と解像度の上限 (DESIGN c-2。描く回数で数える) |
| 1 番: `line` の時間 (5 回・1,200 枚) | 高さ 1 の四角が遅いか。遅ければ、その数をユーザーに見せる (走査線の表の形は作らない) |
| 2 番 | 決める物は無い (数だけ) |
| 3 番 | CPU だけで 64 音が間に合うか |

数は出たままユーザーに見せ、足りるかどうかはユーザーが決める。CPU の版の BG の時間は、この測定でなく DESIGN の `vdpdemo check` (V3) が出す。表の形との比べ・VRAM へ書く速さ・RGBA16F は測らない。

## 5. 確かめていない事・注意

- 固定の頂点とプログラムの fragment の組を使うのは、この診断が初めて (`g3ddemo -p` は頂点もプログラム)。1 番が全部違う絵になったら、まずここを疑う。
- 2 の累乗でない面 (320×240 の描き先、1024×16 の模様) は線形に置かれる (3g §4.4・§4.8)。
- 2 番は、書き終わった面を読むだけの時間。描いた直後に読む時の待ちは含まない。
- 深度の試験・混ぜ・dither・cull は、記録を出さなければ切 (ドライバは束の頭で全部 0 の状態から始める。GF/gf3d_list.c の `gf3d_defaults`。GF/ = sys/dev/video/geforce)。
- 追加の面で VRAM が足りなければ、その項目は FAIL (rc = NOSPC) の行を出して次へ進む。
- palblit (たどる読み 1 段) と stretch8 は Ra266 の GeForce 6200 で合格している (PM が確認)。この測定が新しく確かめるのは 2 段より先。
