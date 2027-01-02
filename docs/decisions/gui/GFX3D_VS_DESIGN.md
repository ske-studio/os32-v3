> 状態: **現行 (2027-01-02)** — 実装は枝、Ra266 での確かめ待ち

# 設計 最終稿: 3D の頂点の変換と照明を GeForce 6200 の頂点シェーダへ

基準: 枝 wt/g3d-fast の HEAD (97888443f)。略号: L = userland/lib/g3d、G = sys/dev/video/geforce、H = sys/hal/gfx/v2、M = Mesa nv30 (MIT)。
`G3D_ROUTE_FIXED` の `g3d_draw` を、GeForce では頂点 (44 B) のまま送り、変換・照明・切り落としをカードに任せる。KAPI・SDK のヘッダ・共有の表の版は変えない。
カーネルと部品は index の読み方だけを変える。画素が CPU の結果と丸めと縁で少し違う事は受け入れる。欠落・表裏逆・深度の破綻は不可。

## 1. データの流れ
V = 頂点の数、I = index の数、n = 光の数。

| 所 | 1 回の量 | 単位 | 回数 |
|---|---|---|---|
| アプリ → 頂点の面 (GART 256 KiB × 4)、index つき | V×44 + I×2 B | 頂点の memcpy、index の memcpy | `g3d_draw` 1 回に 1 回 (I ≤ 65,535) |
| 同、index 無し | 頂点の数 × 44 B (5,957 個まで) | memcpy (先頭の 1 個 + 残り) | 塊に 1 回 |
| 同、index つきで §2 の条件から外れた時 | I×44 B | 頂点 1 個 44 B ずつ (今の形) | 塊に 1 回 |
| 束の 34・32 (頂点の並びと描画) | 136 B + 40 B | 記録 | 塊に 1 組 |
| 束の 36 (プログラム) | 40 + 4 × 語 B。語 = n ? 88 + 76n : 44 (光 1 個 696 B) | 片ごとの memcpy | 束に 1 回 + TLV の後 + n が変わった時 |
| 束の 37 (行列 c[0..6]) | 128 B | 行列ごとの memcpy | `g3d_matrix` の後の最初の描画、束の先頭 |
| 束の 37 (光と材質 c[7..8+3n]) | 48 + 48n B | 定数の組 | `g3d_lights` の後の最初の描画、束の先頭 |
| HAL の index の検査 | I×2 B | 頁の続きごとに 32 bit ずつ | 32 に 1 回 |
| ドライバ → カード | プログラム 2 + 5 × 命令 語、定数 1 本 6 語、index 2 個 1 語 | 既存の口 | 36 の記録ごと / 37 ごと / 32 ごと |
| カード | n = 0: 11 命令、n ≥ 1: 22 + 19n 命令 (8 個で 174) | 頂点 | index つきは頂点の控えに当たれば減る (回数は保証しない) |

## 2. 頂点段を使う条件
判定は L/g3d_tl.c の g3d_e_draw の 1 か所。次の全部が成り立つ時だけ。1 つでも外れたら今の CPU の道。

| 条件 | 外れる時 |
|---|---|
| `route == G3D_ROUTE_FIXED` | PROGRAM (アプリのプログラムは TLV を受ける約束)、CPU |
| `caps.vs_version == 1` | Rage 128 (0) は CPU。hal_emu (2) は今の lang 2 の道と条件のまま |
| `vb_n != 0` | 頂点の面が無い |
| 33 に `GFX2_RS_DEPTH_CLAMP` が無い | CPU の道は clamp でも z で切る。絵を揃える |

- FLAT、texture 2 枚、viewport の指定 (`vw` ≠ 0)、scissor、texture への描画、点・線・帯・扇、光 0〜8 個 (平行・点・range) は全部この道。viewport の外は `gfx2_3d_rect` が scissor で切る。
- index つきのまま送る条件: `index && caps.gart_bytes && V ≤ VB_BYTES/44 && V×44 + I×2 + 4 ≤ VB_BYTES && V×44 + I×2 < I×44`。I は端数を落とした後の数。

## 3. 頂点プログラム
入力: in.pos (slot 0、w = 1)・normal (2)・col0 (3)・tex0 (8)・tex1 (9)。`in_mask` = n ? 0x30d : 0x309、`out_mask` = 0xc003。
並べ方: n = 0 は H + T、n ≥ 1 は H + E + L × n + T。j 番目の L は、定数を読む 4 命令 (20・26・37・38 番) の 2 語目に `3j << 12` を足す (L の頭から語 1・25・69・73)。終わりの印は 40 番の最後の語に入れてある。
語は `g3d_asm.c` の `emit_vp` の式を写した計算で出し、ドライバの固定の表の 4 命令と一致する事を確かめた。実装時に `g3d_asm` で下の文を組み、光 0・1・8 個で全語の一致を確認した (40 番の終わりの印も含む)。

```c
static const u32 vs_code[41][4] = {
    /* H */
    {0x401f9c6c, 0x01c0000d, 0x8106c0c3, 0x60411f80}, /*  0 DP4 o.pos.x, in.pos, c[0] */
    {0x401f9c6c, 0x01c0100d, 0x8106c0c3, 0x60409f80}, /*  1 DP4 o.pos.y, in.pos, c[1] */
    {0x401f9c6c, 0x01c0200d, 0x8106c0c3, 0x60405f80}, /*  2 DP4 o.pos.z, in.pos, c[2] */
    {0x401f9c6c, 0x01c0300d, 0x8106c0c3, 0x60403f80}, /*  3 DP4 o.pos.w, in.pos, c[3] */
    {0x401f9c6c, 0x0040080d, 0x8106c083, 0x6041ff9c}, /*  4 MOV o.tex0, in.tex0 */
    {0x401f9c6c, 0x0040090d, 0x8106c083, 0x6041ffa0}, /*  5 MOV o.tex1, in.tex1 */
    {0x00041c6c, 0x0040800d, 0x8186c083, 0x6041effc}, /*  6 MOV r8, c[8] */
    {0x00039c6c, 0x00400000, 0x9086c083, 0x6041effc}, /*  7 MOV r7, r8.xxxy         鏡面の和 (0,0,0,1) */
    {0x00031c6c, 0x0040700d, 0x8186c083, 0x6041effc}, /*  8 MOV r6, c[7]            色の和の初め */
    /* E: 視点の空間の位置 r0 と法線 r1 */
    {0x00001c6c, 0x01c0400d, 0x8106c0c3, 0x60410ffc}, /*  9 DP4 r0.x, in.pos, c[4] */
    {0x00001c6c, 0x01c0500d, 0x8106c0c3, 0x60408ffc}, /* 10 DP4 r0.y, in.pos, c[5] */
    {0x00001c6c, 0x01c0600d, 0x8106c0c3, 0x60404ffc}, /* 11 DP4 r0.z, in.pos, c[6] */
    {0x00009c6c, 0x0140420d, 0x8106c0c3, 0x60410ffc}, /* 12 DP3 r1.x, in.normal, c[4] */
    {0x00009c6c, 0x0140520d, 0x8106c0c3, 0x60408ffc}, /* 13 DP3 r1.y, in.normal, c[5] */
    {0x00009c6c, 0x0140620d, 0x8106c0c3, 0x60404ffc}, /* 14 DP3 r1.z, in.normal, c[6] */
    {0x00009c6c, 0x0140000d, 0x8286c143, 0x60402ffc}, /* 15 DP3 r1.w, r1, r1 */
    {0x00009c6c, 0x0280007f, 0x82aa8843, 0x60402ffc}, /* 16 MAX r1.w, r1.w, r8.z */
    {0x001f9c6c, 0x2000000d, 0x8106c09f, 0xe0a200fc}, /* 17 RSQ r1.w, r1.w */
    {0x00009c6c, 0x0080000d, 0x82bfc143, 0x6041cffc}, /* 18 MUL r1.xyz, r1, r1.w */
    {0x00021c6c, 0x0040007f, 0x9086c083, 0x60402ffc}, /* 19 MOV r4.w, r8.w          LIT の指数 */
    /* L: 光 1 個 */
    {0x00011c6c, 0x0100908d, 0x80bfc0c3, 0x6061cffc}, /* 20 MAD r2.xyz, -r0, c[9].w, c[9]   pos − kind × 位置 */
    {0x00011c6c, 0x0140000d, 0x8486c243, 0x60402ffc}, /* 21 DP3 r2.w, r2, r2 */
    {0x00019c6c, 0x0280007f, 0x84aa8843, 0x60402ffc}, /* 22 MAX r3.w, r2.w, r8.z */
    {0x001f9c6c, 0x2000000d, 0x8106c09f, 0xe1a201fc}, /* 23 RSQ r3.w, r3.w */
    {0x00011c6c, 0x0080000d, 0x84bfc343, 0x6041cffc}, /* 24 MUL r2.xyz, r2, r3.w    L */
    {0x00011c6c, 0x0080007f, 0x84bfc343, 0x60402ffc}, /* 25 MUL r2.w, r2.w, r3.w    距離 */
    {0x00011c6c, 0x0100a07f, 0x84bfc0ca, 0xa4202ffc}, /* 26 MAD r2.w, r2.w, c[10].w, r8.y   1 − 距離 / range */
    {0x00011c6c, 0x0280007f, 0x84800843, 0x60402ffc}, /* 27 MAX r2.w, r2.w, r8.x    減衰 */
    {0x00021c6c, 0x0140000d, 0x8286c243, 0x60410ffc}, /* 28 DP3 r4.x, r1, r2        N·L */
    {0x00019c6c, 0x00c0000d, 0x8486c080, 0xa421cffc}, /* 29 ADD r3.xyz, r2, r8.xxyy L + (0,0,1) */
    {0x00019c6c, 0x0140000d, 0x8686c343, 0x60402ffc}, /* 30 DP3 r3.w, r3, r3 */
    {0x00019c6c, 0x0280007f, 0x86aa8843, 0x60402ffc}, /* 31 MAX r3.w, r3.w, r8.z */
    {0x001f9c6c, 0x2000000d, 0x8106c09f, 0xe1a201fc}, /* 32 RSQ r3.w, r3.w */
    {0x00019c6c, 0x0080000d, 0x86bfc343, 0x6041cffc}, /* 33 MUL r3.xyz, r3, r3.w    H */
    {0x00021c6c, 0x0140000d, 0x8286c343, 0x60408ffc}, /* 34 DP3 r4.y, r1, r3        N·H */
    {0x001f9c6c, 0x3800000d, 0x8106c083, 0x622c02fc}, /* 35 LIT r5.yz, r4 */
    {0x00029c6c, 0x0080000d, 0x8abfc243, 0x6040cffc}, /* 36 MUL r5.yz, r5, r2.w */
    {0x00031c6c, 0x0100a02a, 0x8a86c0c3, 0x6321cffc}, /* 37 MAD r6.xyz, r5.y, c[10], r6 */
    {0x00039c6c, 0x0100b055, 0x0a86c0c3, 0x63a1cffc}, /* 38 MAD r7.xyz, r5.z, c[11], r7 */
    /* T */
    {0x441f9c6c, 0x0080030d, 0x8106c643, 0x6041ff84}, /* 39 MUL.sat o.col0, in.col0, r6 */
    {0x441f9c6c, 0x0040000d, 0x8e86c083, 0x6041ff89}, /* 40 MOV.sat o.col1, r7      終わり */
};
```

| 定数 | 中身 (CPU が作る) | 組 |
|---|---|---|
| c[0]・c[1]・c[3] | `mvp.m` の行 0・1・3 | 行列 |
| c[2] | 2 × 行 2 − 行 3 (深さ 0〜w を、カードが切る −w〜w へ) | 行列 |
| c[4..6] | `mv.m` の行 0〜2 | 行列 |
| c[7] | n ≥ 1: (材質 ambient × Σ 光の ambient の RGB、材質 diffuse[3])。n = 0: (1,1,1,1) | 光 |
| c[8] | (0、1、1e−20、指数)。指数 = L/g3d_tl.c の prepare_lights と同じ式の整数 0〜128 | 光 |
| c[9+3j] | (光 j の `pos`、kind が 0 でなければ 1) | 光 |
| c[10+3j] | (材質 diffuse × 光の color、点光で range > 0 なら −1/range、ほかは 0) | 光 |
| c[11+3j] | (材質 specular × 光の color、0) | 光 |

文をそのまま計算する台と CPU の式を乱数 2 万組で比べ、色の差は最大 0.009/255 (光 0〜8 個、法線 0、指数 0〜200、range の内外)。カードの RSQ・LIT の精度は含まない。

## 4. 状態を積む順と再送の規則
**33 の変換**: 束へ写した 33 に毎回入れる。影 `d->rs` は書き換えない。(x, y, w, h) は新設 `g3d_viewport` の値。
scale = (w/2, −h/2, 0.5, 0)、translate = (x + w/2, y + h/2, 0.5, 0)、znear = 0、zfar = 1 (M の `nv30_validate_viewport` と同じ形)。`scale[0]` ≠ 0 なのでドライバが 0x1e94 = 0x11 を選ぶ。頂点が lang 0 の時、ドライバは読まない。
入れるのは FIXED で vs_version 1 の時だけ。PROGRAM の 33 はアプリの値のまま。表の向き (`FRONT_CCW`) は変えない。

| 出来事 | 積む物 | 控え |
|---|---|---|
| 束の先頭 (`begin`) | 今の順 (38・33・40・41・36・35・37) | `tl_on = 0`、`tl_dirty = 3` |
| `g3d_state` の 33 | 33 (変換入り) | — |
| `g3d_state` の 38 | 38、続けて影の 33 (新しい大きさで計算) | 空きは 2 つ分を見る |
| `g3d_matrix` / `g3d_lights` | 何も積まない | `tl_dirty \|= 1` / `\|= 2` |
| 頂点段の塊 | `tl_on != 1 + n` なら 36 (lang 1)、bit 0 なら 37 (first 0、7 本)、bit 1 なら 37 (first 7、2 + 3n 本)、34、32 | `tl_on = 1 + n`、`tl_dirty = 0` |
| TLV の塊 | `tl_on != 0` なら 36 (lang 0)、34、32。33・37 は積み直さない | `tl_on = 0` |

- 選ぶのは `vertex_space` の後 (束を出し直す事があるため。今の L/g3d_list.c の draw_chunk の位置)。見込む量は、頂点段の塊でいつも最大の 3,384 B (36: 2,824、37: 128 + 432)。
- `tl_on` は既存の欄。hal_emu の 0/1 はそのまま。G3D に欄を足さない。
- TLV と混ぜると、戻るたびに 36 の再送とカードへの上げ直し (光 1 個で 207 語) がある。文書に「同じ口の描画はまとめると速い」と 1 行書く。約束にはしない。

## 5. 変更の一覧
| ファイル | 変更 | 行 (見込み) |
|---|---|---|
| L/g3d_vs.c (新設) | §3 の表、`g3d_vs_emit`、`g3d_vs_raster` | 約 120 |
| L/g3d_tl.c | `project` の頭を `g3d_viewport` に出す。g3d_e_matrix を `\|= 1`、g3d_e_lights を `\|= 2`。g3d_e_draw の条件に vs_version 1 を足す | +8、直し 5 |
| L/g3d_list.c | `emit`: 33 で `g3d_vs_raster`。`begin`: `tl_dirty = 3`。`g3d_e_state`: 38 の後の 33。`attr_count`・`vertex_attrs`: `d` を受け、44 B で vs_version 1 なら slot 9 (F32×2、36 B 目) を足して 5 個。`draw_chunk`・`draw_chunks`・`g3d_e_draw_model`: 下 | +35、−10 |
| L/g3d_int.h | 宣言 3 つと `G3D_VS_BYTES` (3384) | +5 |
| build/shlib.mk の SHLIB_g3d_SRCS | `g3d_vs.c` を足す | 直し 1 |
| H/gfx2_3d.h | `gfx2_ext_run` (新設) | +9 |
| H/ext_list.c | `index_max16` (新設)、`draw_valid` は 16 bit で再開なしの時に使う | +18 |
| G/gf3d_draw.c | gf3d_draw: 16 bit で `off` が 4 の倍数なら `gfx2_ext_run` で 32 bit ずつ詰める。ほかは今の道 | +9 |
| 文書 | GFX3D_LIB §7.1・§7.1a (条件、切る上限、33 の変換)・§7.6、GFX3D_GEFORCE §4.5 (index の読み方)・§4.13 | 約 +30 |

**新しい関数**
- `void g3d_viewport(const G3D *d, float v[4])` (L/g3d_tl.c): 今の `project` の冒頭の計算を移す。(x, y, w, h)。
- `void g3d_vs_raster(const G3D *d, GFX2_3dRaster *r)`: §4 の値を `r` に入れる。
- `u32 g3d_vs_emit(G3D *d, void *dst)`: 36 と 37 を `dst` に書き、積んだ byte を返す。36 は頭 40 B (`offsetof(GFX2_3dProgram, code)`)、`vs_code[0]` から n ? 320 : 144 B、`vs_code[20]` から 304 B × n (4 語に `3j << 12` を足す)、`vs_code[39]` から 32 B。行列は `mvp.m` 64 B → c[2] だけ計算し直す → `mv.m` 48 B。
- `static inline const u8 *gfx2_ext_run(const struct gfx2_ext_ref *r, u32 off, u32 *bytes)`: `off` の番地を返し、`kva` が無ければ `*bytes` を頁の終わりまでに縮める。
- `static u32 index_max16(const struct gfx2_ext_ref *r, u32 off, u32 count)`: 続きごとに、残りが 4 の倍数でなければ先頭の 1 個を `le16_rd`、あとは `le32_rd` で 2 個ずつ。最大を返す。
- `static void copy_le32(void *dst, const void *src, u32 bytes)` (L/g3d_list.c): LE は memcpy、BE は 1 語ずつ `g3d_le32` (PowerMac に GeForce を挿した時。今の 44 B の道は並べ替えない)。

**`draw_chunk` の形** (44 B の時)
```c
if (s->stride == 44 && d->caps.vs_version == 1) d->used += g3d_vs_emit(d, d->list + d->used);
else emit_transform(d, s->stride == 44);      /* 0 の時は tl_on が立っていれば lang 0 へ戻す */
...
if (s->stride == 44 && (s->indexed || !s->index)) {
    const G3D_Vertex *m = s->v;
    u32 from = s->indexed ? 0 : start;
    copy_le32(dst, m + (s->prim == GFX2_PRIM_TRIFAN ? 0 : from), 44);      /* 扇の中心は元の先頭 */
    copy_le32(dst + 44, m + from + 1, (n - 1) * 44);
} else /* 今の輪。44 B の 1 個ずつも copy_le32 にする */
```
- index の置き場は `off + bytes + (count & 1) * 2`。ドライバは個数が奇数の時に最初の 1 個を別に送るので、残りが 4 の倍数の番地から始まる。`total` の丸めの中に収まり、量は増えない。
- index の写し: 44 B で LE なら `memcpy(idx, s->index + start, count * 2)`、扇は続けて `idx[0] = s->index[0]`。ほかは今の輪。
- `draw_chunks`: `caps.vs_version` が 0 でなければ `PROGRAM_BYTES` を足す。44 B は vs_version 1 なら `G3D_VS_BYTES`、2 なら今の式。44 B の indexed の上限は `min(max_prim, max_index)`、ほかは今のまま。
- `g3d_e_draw` の index の範囲の検査 は残す。

## 6. 段
- **S1**: §5 の全部。1 本の枝で作り、コミットは 2 つに分ける: (1) H・G の index の読み方、(2) L と文書。main に入れる前に Ra266 で §8 を 1 回。実機の承認はその時に 1 回。
- **S2 は今は作らない。** 測って線を超えた時だけの候補: 同じプログラムの上げ直しを省く (G)、5,957 頂点を超える index つきの網、平行光の向きと半角を定数にする。

## 7. 既存の検査と変異
- L と G の 3D に登録検査は無い。変異で L・H/ext_list.c・H/gfx2_3d.h・G/gf3d_* を置き換える行も 0 件 (tests/registry.toml)。**新しい検査も変異も足さない。**
- H/ext_list.c と gfx2_3d.h は gfx2 の登録検査の多くが入力に持つ。触った検査はスキル os32-touched-checks で選んで回す。
- `gf3d_draw` は動画 (G/gf_vdec.c の vd_quad) と四角 (G/gf3d_quad.c の issue_quad) も呼ぶ。index 無しの道は変えない。

## 8. 受入
**手元** (実装者)
1. PC-98 と PowerMac の `make all`、触った検査、文書の検査。
2. §3 の全語の照合 (`g3d_asm` で組んだ語と表)。n = 0・1・8 の連結も。登録しない。
3. NP21/W の hal_emu で g3ddemo が前と同じ絵 (lang 2 の道)。GeForce の道は手元では通らない。

**Ra266** (PM、1 回)。試しのアプリ 1 本を作業用ディレクトリに置き、リポジトリには入れない。同じ場面を `G3D_ROUTE_FIXED` (頂点段) と `G3D_ROUTE_PROGRAM` (fragment も頂点も固定のまま = CPU の道) で描き、`g3d_read` の絵を並べる。

| 見る物 | 通る線 |
|---|---|
| 絵の基本: 赤と青の違う頂点色、半透明、表裏と cull 1・2、FLAT の帯と扇、texture 2 枚、点・線 | 目で同じ。欠け・裏返り・色の入れ替わりが無い |
| 照明: 光 0・1・8 個、点光の range の内外、range が正の平行光、指数 0・0.4・16・128、鏡面 | 同上。鏡面の山の小差は可 |
| 切り落とし: 近い面・遠い面・左右上下を 1 面ずつまたぐ、視点の後ろへ抜ける三角形、画面の何倍も横へはみ出す三角形、狭い scissor、`vw` の指定 | 欠落・はみ出し・模様の折れが無い |
| 深度: 交わる 2 つの物、同じ 1 枚に TLV の面と頂点段の面 | 前後が CPU の道と同じ。同じ面を 2 つの道で重ねた時のちらつきは可 |
| 状態: TLV → 頂点段 → TLV → 頂点段、光 0 → 8 → 0、描き先 A → B → A (大きさの違う texture)、途中で 33 の変更、束と頂点の面の折り返し | 全部出る |
| 差の記録: 各場面で差のある画素の数と最大の差 | 記録だけ。合否にしない |
| 速さ: 立方体の追加 1 個 (64×48、0・1・16 個) | CPU の道より 40 µs 以上短い |
| 速さ: 1,000 頂点・index 3,000 の網 (64×48) | 1 枚の時間が CPU の道の半分以下 |
| 速さ: 光 8 個の同じ網、扇と index 無しの 5,000 頂点 | CPU の道より遅くならない |

速さは画面に出さない 1 枚の µs を各 3 回。絵の線に落ちたら main に入れない。特定の状態だけが落ちた時は、その状態を §2 の条件に足して CPU の道へ回すかを PM が決める。
実機で初めて通る物: 0x1e94 = 0x11 での切り落とし、LIT・RSQ・MAX・`.sat`、slot 2 の F32×3。

## 9. 大きさと効き目
- 像 (見込み): libos32g3d.shlib +約 4.1 KB (両機種で実測) (語の表 656 B を含む)、カーネルと geforce.mod は各 +約 0.2 KB。G3D の欄は増えない。FIXED の GeForce では、変換の作業域 ((V + 192) × 40 B) を取らなくなる。
- KAPI v132・ABI の世代 13 は変わらない。カーネル・部品・ライブラリは同じビルドで入れる。

| 場面 | 今【計数】 | 設計【見込み】 |
|---|---|---|
| 立方体の 1 個目 (24 頂点・index 36)、0 個との差 | 38,414 − 10,003 = 約 2.8 万命令 | 約 1.1 万 (プログラムの上げ直しを含む) |
| 立方体の 2〜16 個目、1 個あたり | (369,506 − 38,414) ÷ 15 = 約 2.2 万命令 | 約 0.8 万。減りは 266 MHz・1〜1.5 クロック/命令で約 53〜79 µs |
| 1,000 頂点・index 3,000 | 約 85〜100 万命令【見込み】 | 約 5 万 (写し 50 KB、index 1 個 約 10 命令) |

カードの頂点の速さは未計測。塗りの時間は変わらないので、小さい物を大きく描く場面では効きが小さい。

## 10. 未決
ユーザーに聞く事は無い。実機の操作の承認は §8 の時に 1 回。
