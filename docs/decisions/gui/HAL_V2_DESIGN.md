> 状態: **現行 (2026-12-23)** — 表示 HAL v2 (形式 u32×2・32bpp、DX9c 程度の能力、2D の口、fence、面、GPU から見える RAM、adapter/head の列挙、CPU 直描きの同期層) の確定設計。段の状態は票 `docs/tasks/gui/TASK_HAL_V2.md`。
> 畳み: 2026-12-23 に本文と追記 12 本を今のコードに合わせて 1 つにした。畳む前の版は `git show 6d4f96856:docs/decisions/gui/HAL_V2_DESIGN.md`。

# 表示 HAL v2 の詳細設計 (確定)

前提: シングルタスク・協調切替、9801 互換は見ない、カーネルは整数だけ。3D の口とオーバーレイは範囲外 (能力の欄だけ)。ユーザー決定の原文は票 TASK_HAL_V2 §0 と §14。

**この文書と後の設計の分担**: DRAW の面・GX・合成・session・fmt 0 (PLANAR4) の結び・拡張命令は [GFX_LIB2](GFX_LIB2_DESIGN.md) とその詳細 D1〜D8 が持つ。ここは面・fence・写像・列挙・表示・同期層・GeForce の結びの土台を持つ。

**宣言の正はヘッダ** (§11)。関数の署名・C のコードはここに写さず、意味・持ち主・順・失敗だけを書く。

## 1. 読む所

| 触る物 | 節 | 試験 |
|---|---|---|
| 形式・色・画素の式 | §3 | §13-1-2・§13-1-3 |
| 能力・HW か SW かの判定 | §4 | §13-1-4 |
| 2D の命令・束 | §5 | §13-1-3・§13-1-4 |
| fence・CPU のアクセス・装置の喪失 | §6 | §13-1-5 |
| v1 の別名の面・橋 | §6-4・§6-5 | §13-1-9 |
| 面・解放・写像・staging・heap | §7 | §13-1-6・§13-1-7 |
| GPU から見える RAM (GART) | §8、GeForce の頁表は §11-6-2 | §13-1-6・§13-1-12 |
| 列挙・mode_set・flip・パレット・カーソル | §9 | §13-1-10 |
| CPU 直描きの同期層・Trident・PEGC | §10 | §13-1-11 と §10 |
| GeForce の backend | §11-6 | §13-1-12 |
| adapter の登録・shim・module | §11-7 | §13-1-8 |

- ソースの註の「C4」「G5」などの記号は §12 の表で引く。

## 2. 層の図

```
アプリ (素のアプリ / Win32・DirectDraw・D3D9 互換層 [L1] はユーザーランド)
   │  libos32gfx2 (GX)・os32gfx2u: ARGB → 生値、lock の決まり
═══ KAPI (gfx2_*) ═══════════════════════════════════════════════════════════
HAL v2 中核 (sys/hal/gfx/v2/): 形式・能力・check・面の表と状態・heap・GART・fence・submit・列挙・表示
   │   ├ CPU の 2D (sw_*.c)               └ v1 の橋 (v1_bridge.c): v1 の全入口の同期
   ├─ GPU の backend (GfxBackendV2 の表): GeForce・ATI (将来、同じ表)
   └─ CPU 直描きの同期層 (sys/hal/gfx/sync/、/etc/gfx/sync.cfg): PEGC・Trident・PowerMac の of_fb
v1 (GfxBackend の口・gfx_hw_submit の INDEX8) は意味を変えずに並ぶ
```

## 3. 形式と色

### 3-1. 色
```c
typedef struct { u32 v; u32 x; } GFX2_Color;   /* 8B。v = 値、x = 透過色などの余地 */
```
| 使う所 | v | x |
|---|---|---|
| 前景 (`fg`)・線・塗り | 書き先の形式の生値 (INDEX8 は index) | ALPHA の op だけ: 下位 8 bit = 定数 α、他の op は 0 (0 以外は INVAL) |
| 背景 (`bg`、mono・mono パターンの 0) | 同上 | bit0 `GFX2_CX_TRANSPARENT` で透過、他は 0 |
| src の鍵 (`skey`)・dst の鍵 (`dkey`) | 範囲の下端 (src / dst の形式の生値) | 範囲の上端。`x == v` で 1 色 |
- 生値にする理由: 命令の色 (fg・bg・鍵) をカーネルと backend は変換しない。ARGB → 生値は libos32gfx の `gfx2_color_pack`。

### 3-2. 形式
| 番号 | GFX2_FMT_ | bpp | 必須 | 備考 |
|---|---|---|---|---|
| 0 | PLANAR4 | 4 | v1 だけ | create の面には使わない (DRAW の 4 面は GFX_LIB2_D1) |
| 1 | INDEX8 | 8 | ○ | D3DFMT_P8 |
| 2・3 | RGB565・XRGB8888 | 16・32 | ○ | 走査面 (GF・ATI・Trident) |
| 4 | ARGB8888 | 32 | ○ (面) | カーソル・α の元 |
| 5・6 | XRGB1555・ARGB1555 | 16 | 能力 | |
| 7・8 | A8・L8 | 8 | 能力 | |
| 9・10 | YUY2・UYVY | 16 | 能力 | 拡大縮小の元だけ |
| 0x40〜0x7F | 3D の段 | — | 欄だけ | 3D の別設計 |
- 24bpp の packed は持たない。RGB → INDEX8 は、その session のパレットの最近色 (RGB の差の 2 乗の和が最小、同点は小さい番号) で変換する。
- ARGB1555 の α は 0→0・1→255。A8 は (a,0,0,0)、L8 は (255,l,l,l)。YUY2・UYVY は STRETCH の元だけで、`gfx2_to_argb` を通さず 4 バイトの組から `gfx2_yuv_argb` で変換する。ARGB から INDEX8・YUV への `gfx2_from_argb` は NOSYS。形式の番号が 1〜10 の外は INVAL。
- 画素のバイト順は CPU に依らずリトルエンディアン。`format.c` は libc を使わず、カーネルとユーザーランドの両方で同じファイルを組む。

### 3-3. 参照の式 (sw・host の正解・HW の比べの基準。sys/hal/gfx/v2/format.c と sw_*.c)
| 物 | 式 (整数) | HW に許す差 |
|---|---|---|
| 拡げ・縮め | 5→8 `x<<3\|x>>2`、6→8 `x<<2\|x>>4`、縮めは上位を採る。α の無い形式から読むと α=255、X の欄は 255 を書く | 0 |
| INDEX8 → RGB | 中核のパレットの写し `gfx2_pal[256]` (§9-2) | 0 |
| YUV → RGB (BT.601、16〜235) | C=Y−16、D=U−128、E=V−128、R=clamp((298C+409E+128)>>8)、G=clamp((298C−100D−208E+128)>>8)、B=clamp((298C+516D+128)>>8)。YUY2 の 2 画素は U・V を共有 | 各成分 ±2 |
| 最近点 | `sx = sr.x + ((2·i+1)·sr.w) / (2·dr.w)` (i は書き先の列、行も同じ) | 0 |
| 双線形 | 中心合わせ `fx = ((2·i+1)·sr.w·65536)/(2·dr.w) − 32768` (負は 0)、`w = (fx>>8)&255`、成分ごとに `(a·(256−w)+b·w+128)>>8` を横 → 縦、端は元の矩形の端で複製。YUV は RGB にしてから補間 | 各成分 ±1 |
| α (premultiplied) | `div255(t) = (t + 128 + ((t+128)>>8)) >> 8`。定数 α: `s' = div255(s·ca)` を成分と α に。合成: `d = s' + div255(d·(255−s'_a))` | 各成分 ±1 |
| クリップ | 元の座標は**クリップ前**の dst→src の対応で決め、クリップは書く画素を減らすだけ | 0 |
| 重なり | どの op も重なってよい (方向は中核が選ぶ。向きで解けない STRETCH・ALPHA・形式の変換は元を先に退避する。作業の RAM が取れなければ NOSPC) | — |
| 線 | Bresenham、主軸は `\|dx\|>=\|dy\|` で x、誤差の初期値 `2·dmin−dmax`、`e > 0` で副軸へ、**終点は描かない** (GDI の LineTo) | 0 |
- 差を許す操作は caps の `exact` の bit を 0 にする。試験は exact な操作は画素一致、他は画素ごとの最大差で見る (§13)。

## 4. 能力

### 4-1. GFX2_Caps (256B、u32 だけ、`gfx2_caps(adapter, out, size)`、`size` の前方だけ埋める)
| offset | 欄 |
|---|---|
| 0 | `size, adapter, backend_kind, tier3d_now, tier3d_hw, overlay_max_w, overlay_hw, overlay_fmt` (tier3d_now は今は 0、overlay_max_w は重ね合わせが受ける元の絵の最大の幅で 0 は上限なし、hw は装置の世代 = GF T3・RV280 T2・RV515 T3・overlay_hw は RV が 1) |
| 32 | `caps2d_hw, caps2d_sw, exact` (op ごとに 1 bit: `GFX2_CAP2D(op) = 1u << op` (§11-1)、op は §5-2 の番号 1〜10、bit0 と 11 以上は 0。hw/sw は「どれかの形式・pool で使える」の要約だけで、形式・pool・flags ごとの可否は `gfx2_check_op`) |
| 44 | `fmt_surface, fmt_render2d, fmt_scanout, fmt_src_stretch` |
| 60 | `max_w, max_h, max_pitch, pitch_align, offset_align, scanout_align, stretch_min_q16, stretch_max_q16, max_cmds` |
| 96 | `vram_bytes, vram_cpu_bytes, gart_bytes, gart_page, fence_hw, async` |
| 120 | `heads, connectors, palette_entries, gamma_bits, cursor_w, cursor_h, cursor_fmt, flip_vblank, vblank_irq, thermal` |
| 160 | `cpu_direct, sync_mode` + `char sync_profile[16]` |
| 184 | 3D の段 (`vs_version` は 0 = 無し、1 = NV40 の語、2 = 固定の変換と照明 (36 の lang 2)): `vs_version, ps_version, max_tex_w, max_tex_h, max_tex_aspect, max_tex_stages, max_streams, max_prim, max_index, max_rt, tex_caps, raster_caps, zcmp_caps, blend_caps` |
| 240 | `reserved[4]` (0) |

- `size` は 4 以上 (未満は INVAL)、`min(size, 256)` バイトだけ書く。失敗では何も書かない。
- 中核が照会のたびに埋める欄: `cpu_direct`・`sync_mode`・`sync_profile` (head 0 の `gfx2_sync_get`。同期層の面でなければ 0・0・"")、`cursor_*` は全 adapter で 64×64 ARGB (HW に無ければ中核のカーソルの層が合成する)、`fmt_surface`・`fmt_render2d`・`fmt_src_stretch` には SYSMEM で使える 1〜8 を足す。
- 残りは backend の `caps` が返す。`gfx2_caps_refresh` は `be->caps` が 0 の時だけ `a->caps` を入れ直す。v2 の表の無い backend は `gfx2_caps_from_v1` が今の `GfxMode` から作り、HW の描画能力は広告しない。

| 欄 | GeForce 6200 | PEGC | shim (Trident・Cirrus・PC-98 内蔵) |
|---|---|---|---|
| caps2d_hw | FILL・COPY・STRETCH・MONO・HOSTDATA・READBACK (形式ごとの可否は §11-6-1) | 0 | 0 |
| caps2d_sw / exact | op 1〜10 / STRETCH・ALPHA 以外 | 同 | 同 |
| fmt_scanout | INDEX8・565・X888 | INDEX8 | provider の `shim_scanout_formats` (Trident は INDEX8・565・X888、ほかは 0) |
| max_w/max_h・pitch_align | 4096/4096・64 (offset_align 256、scanout_align 4096、max_pitch 0xffff) | 640/480・4 | 今の mode の大きさ・4 |
| fence_hw / async・heads | 1 / 1・2 | 0 / 0・1 | 0 / 0・1 |
| vram_bytes・gart_bytes | 装置の値・128 MiB | 0・0 | 0・0 |

### 4-2. 操作ごとの可否
- 判定の本体は `gfx2_check_exec` (check_op.c) の 1 つで、公開の `gfx2_check_op` (形だけ) と submit の走査 1 (実の面) が同じ関数を通る。判定と実行を食い違わせない。
- 順: (1) op・形式の番号の範囲外は INVAL。PLANAR4、書き先が YUV、STRETCH 以外の元が YUV は NOSUPPORT。(2) adapter が LOST・LOST_HELD なら backend を呼ばず (5) へ。(3) 書き先が SHADOW の別名 (§6-4) なら SW。(4) backend の `check` が 0 なら HW、NOSYS なら (5) へ、ほかの rc はそのまま返す。(5) 関わる面が全部 CPU から見えれば SW、見えない面があれば NOSUPPORT。
- 「CPU から見える」: 実の面は `gfx2_cpu_visible` (`kva` があるか、写像した AS の CR3 で走っている)。形だけの照会は AS を知らないので SYSMEM・GART は見える、VRAM は `vram_cpu_bytes != 0` の時だけ見えると読む (GeForce は 0)。
- `gfx2_check_op` は sid・data・pitch・矩形の位置を見ない (大きさは見る)。PAT は仮のパターン (PAT_COLOR なら kind 2、ほかは 1) で判定する。
- DRAW の面・帯で写す道・拡張命令の判定は `plan_actual.c` が上に重ねる (GFX_LIB2_D2)。

## 5. 2D の口

### 5-1. GFX2_Op (80B、offset は固定)
| offset | 欄 |
|---|---|
| 0 | `u16 op, rop` (rop は ROP3 の下位 8 bit、ROP4 は下位 8 bit = 前景・上位 8 bit = 背景) |
| 4・8・12 | `u32 flags, dst, src` (面の sid、無しは 0) |
| 16・24 | `i16 dx, dy; u16 dw, dh`・`i16 sx, sy; u16 sw, sh` |
| 32・40・48・56 | `GFX2_Color fg, bg, skey, dkey` |
| 64・68 | `u32 data, pitch` (CPU 側の元/先、ユーザーの VA) |
| 72 | `i16 cx, cy; u16 cw, ch` (flags の CLIP) |

### 5-2. op ごとの欄 (使わない欄は 0、0 でなければ INVAL)
| op | 番号 | 使う欄 | 決まり |
|---|---|---|---|
| FILL | 1 | dst・d*・fg・rop・PAT | 普通の塗りは rop 0xF0。S を使う ROP3 (`((rop >> 2) ^ rop) & 0x33` が非 0) は INVAL |
| COPY | 2 | dst・src・d*・s*・rop・skey/dkey・fg・PAT | sw・sh は dw・dh と同じ。普通の写しは rop 0xCC。鍵は rop 0xCC の時だけ |
| STRETCH | 3 | COPY + FILTER (形式の変換もここ) | rop は 0xCC だけ |
| MONO | 4 | dst・d*・fg・bg・data・pitch (1bpp、MSB が左) | bg.x の TRANSPARENT で 0 の画素を書かない |
| HOSTDATA | 5 | dst・d*・data・pitch (dst の形式の画素)・skey | 鍵は SRCKEY がある時だけ |
| READBACK | 6 | src・s*・data・pitch | (sx, sy) が data の先頭、行は pitch の間隔。CLIP は INVAL |
| ROP4 | 7 | COPY (鍵なし) + data・pitch (1bpp の mask) + PAT | mask の 1 = 前景の ROP。クリップ前の dx の列がその行の byte 0 の bit7 |
| ALPHA | 8 | dst・src・d*・s*・fg.x (定数 α、0〜255)・ALPHA_PIXEL | ALPHA_PIXEL が無ければ元の α は 255。大きさが違えば最近点、FILTER は INVAL |
| LINE | 9 | dst・(dx,dy)→(sx,sy)・fg・rop | dw/dh/sw/sh は 0。rop は FILL と同じ制限 |
| SET_PATTERN | 10 | data・fg・bg・PAT_COLOR | mono: 8B (1 行 1B、MSB が左、1=fg)。色: 64 個の u32 の生値で、使う命令の書き先の形式の下位の bit を採る。束の中の以後の命令だけに効く |
- LINE 以外は幅・高さ 0 が INVAL。CLIP は READBACK・SET_PATTERN 以外で使える。src と dst は同じ adapter の面 (違えば INVAL)。
- 鍵は範囲 (`v`〜`x`、`v > x` は INVAL)。DSTKEY は書き先が範囲の中の画素だけ書く (DirectDraw の DDBLT_KEYDEST)。両方あれば両方の条件の論理積。
- DSTKEY の COPY は先に装置に聞く。断られたら中核が元→作業面、先→作業面（先の鍵を SRCKEY にする）、作業面→先（元の SRCKEY を適用）の順に写す。条件が合わない時や作業面が取れない時は CPU で同じ絵を描く。装置を足す時は VRAM 間の COPY と 1 色の SRCKEY つき COPY を `check`・`emit` で受ければ、1 色の DSTKEY にも対応できる。
- XRGB8888 の X は色に数えない。鍵と画素の X はともに 0xff に揃える。
- PAT の無い時の P は fg の単色。パターンの原点は書き先の面の (0,0) (画素 (x,y) は `(x & 7, y & 7)`)。SET_PATTERN より前の PAT は走査 1 で INVAL。
- 元の矩形は元の面に全部収まること (外れは INVAL)。クリップは書き先だけに掛かる: 書き先の矩形 ∩ 面 ∩ CLIP (LINE は 面 ∩ CLIP)。

### 5-3. 束の口と寿命 (sys/hal/gfx/v2/submit.c)
`gfx2_submit(adapter, ops, n, gen, *done, *fence)` の順:

1. `done`・`fence` が書けなければ INVAL (何もしない)。adapter が無ければ INVAL、ACTIVE でなければ NOSYS、`gen` が違えば STALE、`n > 64` か ops が読めなければ INVAL。
2. ops をカーネルの static の写し (64 × 80B) へ写す。**以後 ops は読まない**。`n == 0` は 0・done=0・fence=発行済みの最新。
3. 走査 1: 全命令の欄・面・範囲・可否を確かめ、道を決める。1 つでも誤りなら**何も実行しない**。NOSUPPORT を含む束は `OS32_ERR_NOSYS`、欄・範囲の誤りは INVAL。要る作業の RAM もここで取り、無ければ NOSPC。
4. 走査 2: 順に実行し、成功ごとに done を進める。HW の命令が 1 つ以上あり adapter が稼働中なら `be->kick`。
5. `*done`・`*fence` は最後に書く (READBACK の先と重なってもこの値が残る)。

- 走査 2 の rc は装置の失敗 (IO)、何も積まなかった検査の食い違い (INVAL・NOSYS)、失われた依存 (STALE)。`ops[done]` は途中まで行ったかもしれず、再送しない。装置の失敗は adapter を LOST にする (§6-3)。
- 走査 1 の面の検査: sid の世代 (STALE)、持ち主 (違えば BUSY)、状態 (LOCKED_RW と、書きの LOCKED_RO は BUSY、ほかの非 IDLE は STALE)。
- data の中身 (MONO・HOSTDATA・mask・パターン) は走査 2 で命令の順に読む。同じ束の前の READBACK が書いた値は書いた後の値で読む。
- **CPU の入出力は戻る前に終わる**: MONO・HOSTDATA・SET_PATTERN・mask は走査 2 で読み切り、READBACK は完了を待って写してから戻る。アプリは戻った後に data を自由に使ってよい。非同期で残るのは面と面の命令だけで、`*fence` を待てば全部終わっている。
- 写し・実行の表・パターンは static。シングルタスクで入れ子が無いので入れ子の旗は持たない (ユーザー判断 2026-11-10)。
- sw の振り分けは `gfx2_sw_select`: 鍵付きの COPY は sw_ckey、rop が既定でないか PAT のある FILL・COPY は sw_rop、ほかは `gfx2_sw_table`。同期の面は S* が 1 行ずつ `gfxsync_read_rows`/`write_rows` を呼び、読んで書き戻す行の作業は `gfx2_sw_rowbuf` (16KB × 2) の 1 か所。

## 6. fence と CPU のアクセス

### 6-1. 番号
- adapter ごとの u32 の通し番号。**0 は「待つ物が無い」**で発行しない (折り返しで 0 を飛ばす)。`done(f) = f == 0 || (i32)(completed − f) >= 0`。
- 面は `last_write`・`last_read` を持つ。submit は書き先に `last_write = f`、元に `last_read = f`。
- **書く前の待ちは max を取らず、`wait(last_write)` → `wait(last_read)` の順**に待つ (どちらも終わっていれば何もしない)。
- **番号を取る順**: HW の命令ごとに `gfx2_fence_reserve` (番号を決めるだけ、`issued` は進めない) → `be->emit` (描画だけ) → `gfx2_fence_commit` (描画の**後**に `be->fence_emit` で印を出し、`issued` と面の番号を記録)。印は必ずその命令の描画より後ろに積まれる。emit が INVAL・NOSYS (何も積んでいない決まり) なら `gfx2_fence_abandon` で番号を捨て、ほかの失敗は途中まで積んだかもしれないので `gfx2_fence_commit_fail` で f を失敗に記録し書き先を LOST にする。
- commit は成否に関わらず面に f を記録する (失敗でも LOST の対象になる)。reserve は commit 前なら同じ値を返し、失敗区間の番号は再利用しない。LOST の間は 0。
- 混在の束 (hw・sw・hw) では sw の命令の `gfx2_cpu_begin` が前の番号を待つので、CPU が描画の前に触らない。
- 完了を見た時に済んだ番号を 0 に戻す。発行の番号が 2^30 の倍数を越えるたびに全部の面を掃除し、残る値と completed の距離を < 2^31 に保つ。

### 6-2. CPU が触る前
- 1 か所 `gfx2_cpu_begin(surf, access, 期限)`: 読む → `wait(last_write)`。書く → `wait(last_write)`・`wait(last_read)`。失敗 (TIMEOUT・STALE・IO) では面を変えない。access は `GFX2_CPU_R 1`・`GFX2_CPU_W 2` の bit。`gfx2_cpu_end` は書いた時だけ、面の種類で 1 つを行う:

| 面 | cpu_end の書きの後 |
|---|---|
| 同期層の DIRECT の別名 (`gfx2_sync_get` が DIRECT) | `gfxsync_flush(ctx)` を 1 回。rc は返さない (cpu_end は void、書きは済んでいる) |
| 同期層の SHADOW の別名 | `gfx2_dirty_add` (転送は C13 の present) |
| それ以外の VRAM の面 (GF の VRAM の面と VRAM の別名) | `arch_cpu_serialize()` (§10 の arch の口) で WC の書きを吐き出す。nouveau は CPU の書きを GPU に渡す前に `mb()` を置く (drm/nouveau/nouveau_dma.h:82-85 の `WRITE_PUT`)、その `mb()` に当たる。失敗は無い |
| SYSMEM・GART | 何もしない (WB、bus master は snoop。nouveau_bo.c:693 の `nouveau_bo_sync_for_device` も x86 の cached の頁では何もしない) |
- 通る入口: `gfx2_lock`/`unlock`、sw の 2D、cursor_image、v1 の橋 (§6-5)。
- 待ちの期限 (EMIT・REBIND・RELEASE・MODESET・lock・submit) は各ファイルの定数で全部 1 秒。FIFO の空き待ちなので短くしない (GF の既存の 1000µs の上限で実機が次々に -1 になった)。hook の `dl_us` は相対 µs で、backend が自分の時計で絶対に直す。

### 6-3. 失敗の完了と装置の喪失
- v2 の番号は GF の `gf2_fence.seq` と独立に中核が振る。GF は「v2 の番号 → `{epoch, seq}`」を輪 (256 件、`struct gf_v2_ring`) に記録し、`completed` と `failed_upto` を返す。
- 輪が満杯なら kick → 最古の項目を待つ → 外して記録。**未完了の項目は上書きしない**。待ちの失敗は発行せず装置の失敗。
- 完了の照会は待たない `gf2_fence_poll` (手本 nouveau_fence.c の `nouveau_fence_done`)。輪に無い番号の wait は完了 (0)。GF の層の rc は GF2 の値のまま返し、hook が `gf_v2_rc` で直す。
- `fence_state` は失敗を返す時も、同じ走査中に確認した分を含む `completed` を返す。中核は完了位置を採用してから、その後から `failed_upto` までを失敗として記録し、未完了だった書き先を LOST にする。
- 中核が保持する失敗区間は直近 2 組 (それより古い区間は捨てる)。区間に入る番号の `fence_wait` は更新前に STALE、新しい故障を観測した wait・query は IO、後続の query は保持中の値を返す。個別の番号の結果は wait で確かめる。
- **正常な停止**は channel を止める前に輪を idle にする (nouveau の `nouveau_channel_idle` → del の順)。`geforce_stop_common` が `stop_device` の前に `gf_v2_idle` → `gf_v2_fence_idle` を呼ぶ: 輪が空でなく channel が RUN で epoch が同じなら kick と最新の印の待ち、通れば completed = 最新にして輪を空にする。罠: これを省くと、次の `gf_v2_start` が HW では終わっていた項目まで `failed_upto` に入れ、再起動まで fence-completed が FAIL し続けた (実機 2026-11-12)。
- GF の epoch が変わった時に輪に残りがあれば `gf_v2_fence_reset` が輪の最新までを `failed_upto` にする。
- 装置の失敗・期限切れで `gfx2_adapter_lost`: adapter を LOST・`gen` +1、失敗区間の書き先を LOST、`be->stop`、最後に `gfx_policy_reeval()`。stop が失敗 (資源を保持) なら LOST_HELD で、VRAM・GART の頁を一切返さない。
- **LOST の後は自動の回復をしない** (ユーザー判断 2026-11-10)。v1 は `geforce_direct_ok` が `gf_v2_inst.lost` で偽になり SHADOW へ移る。v2 は HW の口を呼ばず、CPU から見える面 (SYSMEM・持ち主の AS の GART) だけ SW で描ける。LOST の面は free と desc だけ。`gen` が違う submit は STALE。
- 戻る道は次の mode_set (§9-3) か gfx_init のやり直しの再登録 (§11-7) が装置の開始に成功した時の `gfx2_adapter_recovered` (隔離の面も返す)。**柔らかい LOST** (期限切れだが drain は通った、ほかの道の recover で epoch が変わった) はこれで戻る。**固い LOST** (drain も通らない) は表示を止めて PC-98 に切り替わり、GF は再起動まで戻らない (ユーザー決定 2026-11-11「固い LOST は再起動で戻す」)。

### 6-4. 正本と SHADOW
| 面 | 正本 | HW の操作 | CPU の書き |
|---|---|---|---|
| v2 の VRAM・GART の面 | 自分 (影は持たない) | 可 | lock の間に直接 |
| 同期層の SHADOW の表示面 (PEGC・Trident・of_fb) | RAM の CLIENT (sw の `view.base` = RAM の正本、`view.sync = NULL`) | **しない** (`check` の前に SW を返す) | 影に書き dirty に足す。`gfx2_present` が VRAM へ写す |
| 同期層の DIRECT の表示面 | VRAM | 可 | lock は RAM の写し (staging、§7-5) を渡す。生の VRAM の VA は渡さない |
| v1 の GeForce の DISPLAY (v1 の DIRECT) | VRAM | v1 の INDEX8 の口だけ | v1 の規則 |
- 同期の対象は別名の面だけ。通常の面 (create の面) は同期層の ctx を拾わない。別名がどの行かは `gfx2_sync_get(a, head, &ctx, &mode)` の 1 口だけで決め (NOTFOUND = 1 行目、SHADOW = 2 行目、DIRECT = 3 行目)、使う側は ctx を写して持たず毎回引く。

### 6-5. v1 との境目 (sys/hal/gfx/v2/v1_bridge.c)
- v1 の DISPLAY と CLIENT を v2 の表に**別名の面** (`owner = GFX2_OWNER_SCREEN` 0xFFFFFFFF、`usage = SCANOUT|V1`、backing は借りるだけ、free は INVAL) として載せる。元は ledger の surface。SHADOW の adapter の DISPLAY の別名は RAM の CLIENT を指す。
- 呼んだ者の識別は `gfx2_caller_get` の 1 口で、`caller_access_get_user` の 1 回の値から `{app_id, as, owner}` を作る。面の持ち主は `owner`、画面の持ち主は `app_id == gfx_screen_owner()` で照らし、2 つを混ぜない。カーネルの中の合成器は `gfx2_wm_enter` の間 gshell (as 無し) として扱う。
- 別名の面を引けるのは画面の持ち主だけ。sid は `gfx2_screen_surface(adapter, head, role)` で取る (持ち主でなければ BUSY)。
- 作り直し `v1_bridge_rebind`: v1 の mode の変更・`ledger_surface_regen`・v1 の方式の切り替え・ACTIVE の付け替えの後に走る。役ごとに `gfx2_surf_quiesce` (TIMEOUT なら旧のまま) → `gfx2_lock_revoke` → `gfx2_surf_alias_update` (gen+1、旧 sid は STALE。v1 に面が無ければ形無し w=h=0)。
  - lock 中の staging は書き戻さない (中身は前の形と方式の物。DirectDraw の mode の変更で面が失われるのと同じ)。旧 sid の unlock は STALE。
  - 別名が別の AS に写像されていれば、カーネルの CR3 に替えて外す。外せなければ別名を公開から外して (role 0・KEEP) IO。
  - 停止が確かめられず走査中の旧面 (LOST_HELD) は残し、新しい枠に別名を作る。枠が無ければ NOSPC。
- v1 の入口 (present・fill・blit・gfx_hw_submit・gfx_hw_get・osri の表示・画面の写し・DISPLAY の lease の開始と終わり) は `v1_bridge_begin(role, access)`/`end` を通し、CPU も v1 の HW も触る前に §6-2 の待ちをする。begin の rc は記録だけで v1 の入口は進む。lease 中に断るのは v1 の橋の記録と DRAW の結び (BUSY) で、v2 の束は断らない (束を出せるのは画面の持ち主だけなので、相手は自分自身)。v1 の GF の HW は同期なので `end` の fence は常に 0。
- v1 の hook は呼ぶたびに `a->v1->` から読む (v1 の方式の切り替えが `g_backend` の hook を書き換えるので、関数ポインタを写して持たない)。

## 7. 面

どの面をカードに置き、いつ手放すかは [SURFACE_PLACEMENT](SURFACE_PLACEMENT.md) が正典。ここでは確保・解放・写像の手順を扱う。

### 7-1. 状態と許可

窓の面だけは、子への引き継ぎで IDLE かつ未写像の時に pool を VRAM から SYSMEM へ差し替える。
```c
typedef struct { u32 sid, gen; u16 w, h; u8 fmt, pool, usage, tiling; u32 pitch, bytes, gpu_off, state; } GFX2_SurfaceDesc; /* 32B */
```
| 状態 | lock | unlock | submit (書く / 読む) | free | 次 |
|---|---|---|---|---|---|
| IDLE | 可 → LOCKED_RO/RW | INVAL | 可 / 可 | 可 → (scan_ref か未完了 fence があれば CLOSING、無ければ空) | |
| LOCKED_RO | BUSY | 可 → IDLE | BUSY / 可 | BUSY | |
| LOCKED_RW | BUSY | 可 → IDLE (dirty・吐き出し) | BUSY / BUSY | BUSY | |
| CLOSING | STALE | INVAL | STALE | INVAL | 条件が揃うと空 (§7-3) |
| LOST | STALE | 可 (LOCKED のまま失われた時) | STALE | 可 | |
- LOST の面の free は CLOSING を経てもよい。QUAR (隔離) へは IDLE〜LOST から移る。表に無い遷移は `gfx2_surf_state_set` が INVAL。
- sid: 下位 10 bit = 表の位置 (1,024 面)、上位 22 bit = 世代 (解放で +1、0 は飛ばす)。世代の違いは STALE、呼んだ者の owner と面の持ち主の違いは INVAL (束の投入では BUSY)。
- lock の flags は READONLY・DISCARD・DONOTWAIT だけ (ほかの bit は INVAL)。**DISCARD でも待ちは同じ**で、効果は「中身を読まない」だけ。READONLY の unlock は書き戻さない (DISCARD を併用しても元の画素は変わらない)。DONOTWAIT で未完了なら BUSY。
- lock の番地は最初の画素を指す。INDEX8 は各行の幅 w B だけを書き、装置が使う行頭と余白には書かない。
- lock できる別名は同期層の DIRECT の別名だけ (§7-5)。DRAW の面は NOSYS。as の無い呼び手 (gshell) は `kva` のある面だけ lock でき、kernel の番地を受け取る。走査中の面を層が合成している時の lock は GFX_LIB2_D5。
- ユーザー決定 (2026-11-11、別名の lock): 「directx9cの段階でそういう仕様であればそれで」。DirectDraw 7 の primary surface の Lock と D3D9 の lockable な back buffer に合わせて許す。

### 7-2. 確保と GF の予約
- pool: VRAM・GART・SYSMEM。usage: RENDER2D・SCANOUT・CURSOR・STAGING・TEXTURE (欄だけ)。未定義の bit は INVAL。
- 大きさ: w・h は 1〜caps の max (SYSMEM には caps の max_w・max_h・max_pitch を掛けない)。`pitch = (w·cpp + pitch_align − 1) & ~(pitch_align − 1)`、`bytes = pitch·h` のあふれと `pitch > max_pitch` は INVAL。形式は SYSMEM なら 1〜8、VRAM・GART なら caps の `fmt_surface`、外れは NOSYS。
- 作る順は backing (heap・GART・SYSMEM) → `be->alloc` → `be->kva` (VRAM) → 持ち主の AS への写像 (GART)。途中の失敗は逆順に戻して **NOSPC** (表の満杯も NOSPC)、戻せなければ KEEP の面として残す。SYSMEM の面は backend を呼ばない。
- VRAM の heap (§7-6) が置き場を決め、`be->alloc` が装置の予約を作る。SCANOUT の面は `scanout_align`、ほかは `offset_align` で、どちらも最低 1 頁で整列する。GF は `gf_vram_reserve` の予約の id・世代を面の `priv` に持ち、層 3 の `gf3_surface_check` がそのまま通る。**GF の VRAM の面に kernel の写像は無い** (`kva` は NULL)。
- SYSMEM の面 (sys/hal/gfx/v2/sysmem.c):

| 項目 | 決め |
|---|---|
| 取り方 | 物理で**連続**の n 頁を持ち主の owner から `pgalloc_alloc_n_owner` で取り 0 で埋める。dma_pool は使わず pin しない。自前の上限は無い |
| 写像 | kernel は `kva = P2V`(WB)。ユーザーは lock の時に `gfx2_map` (§7-4) |
| 解放 | 写像を外して返す。AS の回収より前に返すので二重に返さない。写像を外せない時は KEEP で、頁は持ち主のまま |
- GART の面の CPU から: 頁が連続でないので `kva` は NULL。作成の時に持ち主の AS へ連続の VA で張り、sw は `map_va` で見る。使えるのは CR3 がその AS の時だけで、ほかでは NOSUPPORT。

### 7-3. 走査面の解放
- 面は `scan_ref` を持つ: head の今の走査面で +1、保留中の flip の先で +1。flip の反映か head の停止で −1。
- 走査番地の書込み後に反映が未確定なら flip は AGAIN を返し、新面を保留として参照する。新面の反映か head の停止を確かめるまで両面を保つ。
- GF から切り替える時は、停止の成功の後に旧 head を切り離す。停止に失敗したら走査中・保留中の両面の参照を保ち、再起動まで返せなくてもよい。別名は §6-5。
- `free` は `scan_ref > 0` か fence が未完了なら CLOSING にして戻る。submit・fence_query・vblank_wait の見回り (`gfx2_closing_sweep`) が両方 0 を見て返す。
- 返す順はこの 1 つだけ (TTM の `ttm_bo_release` と同じ順):

| 順 | 何を | 誰が |
|---|---|---|
| 0 | fence の完了 | 呼び手 (見回り・下の `gfx2_owner_release`) |
| 1 | `gfx2_unmap` | surface.c → lock.c |
| 2 | `be->release` (SYSMEM は呼ばない) | surface.c → backend |
| 3 | `gfx2_heap_free` / `gfx2_gart_free` (中で unbind → unpin → 解放) / `gfx2_sysmem_free` | surface.c |
| 4 | 表を空き (gen+1) | surface.c |
- どの段の失敗も同じ道: `GFX2_SF_KEEP` を立てて BUSY、backing は返さない。unmap が IO の時は `map_as` を残し、AS の終了がもう一度試す。
- AS の終了 `gfx2_owner_release(as)` (sys/hal/gfx/v2/owner_release.c。呼ぶのは exec の終了、lease の取り消しの後・私物の解放の前):
  1. as が持つか写像した面ごとに、写像を外す → staging を返す → lock を外す。外せない物・LOST_HELD で GPU が終わらない GART の面は KEEP・QUAR にして `held_as` に記録する。
  2. as の面を走査中の head は `gfx2_head_restore_v1` で v1 へ戻す (失敗なら参照を保つ)。
  3. 残りは待って destroy、返せない物は `gfx2_surf_quarantine` (GART の頁の持ち主を隔離の owner へ移し、面の owner を `gfx2_quar_owner`・状態を QUAR に)。
  4. 全部切り離せたら VA の枠を空けて 0。残りがあれば `OS32_ERR_IO`。
- IO の時 exec は as を捨てず `held_exits` に残し、カーネルの CR3 に戻った後の片付けのたびに `gfx2_owner_release` をやり直す。私物・頁表・`struct addrspace` は 0 になるまで返さない (gfx2 の表が as を指したままになり得るため)。
- 隔離の面は fence の完了・adapter の回復・見回りで `gfx2_quarantine_drain` が返す。KEEP の面は飛ばし、頁数を `gfx2_leak_pages` に数える。

### 7-4. ユーザーへの写像
- 帯: lease の帯の上の方 `MEM_GFX2_MAP_BASE`〜`MEM_GFX2_MAP_END` (F8000000〜FE000000、96MB、値は sys/include/memmap.h だけ)。lease の確保の上限は `MEM_LEASE_ALLOC_END` = 帯の始まり。
- PT は AS の `lease_pt_phys[]` を共用し、無ければ as の owner で取る。AS の破棄が今どおり返す。
- 張るのは `gfx2_map` → `paging_gfx2_map` (sys/kern/mm/paging_gfx2.inc) を連続の区間ごとに。区間の途中で失敗したら張った分を外して全部か無し (外せなければ KEEP で IO)。VRAM の属性は GeForce と Rage 128 が vram_map_attr で PTE_PCD を指定し、指定のない場合は supervisor の写像から取る、SYSMEM・GART は WB。TLB は `invlpg` を使わず CR3 の読み直し (i386 互換)。
- `paging_gfx2_map` の契約:

| 項目 | 決め |
|---|---|
| 文脈 | `lease_context(as)` (paging_lease.inc) が偽なら −1 |
| va・npages | va は `MEM_GFX2_MAP_BASE` 以上 `MEM_GFX2_MAP_END` 未満で頁境界、`npages >= 1`、`npages <= (MEM_GFX2_MAP_END − va) / PAGE_SIZE`。外れは −1 |
| pa | 頁境界。`npages > (0xFFFFFFFF − pa) / PAGE_SIZE + 1` (u32 のあふれ込み) は −1。VRAM の BAR は物理の上の方にあるので `PHYSMEM_MAX_PFN` では縛らない |
| pte_flags | 受け付けるのは `PTE_PRESENT・PTE_USER・PTE_RW・PTE_PCD・PTE_PWT` だけで、`PTE_PRESENT | PTE_USER` は必須 (paging_lease.inc と同じ)。ほかの bit があれば −1 |
| 既存の PTE | 範囲の中に present の PTE が 1 つでもあれば −1 (上書きしない) |
| PT | 無い PDE の PT は先に全部取って 0 で埋め、取れなければ取った分を返して −2。検査が全部通ってから irq_save の中で PDE と PTE を書く |
| 失敗の後 | −1・−2 とも PDE・PTE は 1 つも書いていない、取った PT は返した。`gfx2_map` は −1 を INVAL、−2 を NOSPC にする |
| TLB | CR3 がその AS なら `paging_load_cr3` |
- 外すのは `paging_lease_unmap` (帯の中なら ledger に縛られず、頁を返さない。空の PT は返すことがある)。通るのは CR3 が kernel かその AS の時だけ。VA は AS ごとの bitmap (4 本、lock.c) が配る。枠・VA の不足は NOSPC。
- 写像は lock をまたいで残すが、触ってよいのは lock の間だけ (シングルタスクなので PTE の付け外しで縛らない)。staging だけは lock の間だけ張る。
- 監査との共存: `lease_check` は lease の帯だけを照らし、gfx2 の帯は `gfx2_map_audit` (sys/hal/gfx/v2/map_audit.c、診断の像 `GFX_MEASURE_DIAG` だけ) が面の表と 1 頁ずつ照らす (番地・属性・present の数)。

### 7-5. DIRECT の別名の staging
アプリに渡す staging は頁単位で取り、kmalloc の領域は渡さない (手本は Linux の fbdev の影、drivers/gpu/drm/drm_fbdev_ttm.c:200)。

| 項目 | 決め |
|---|---|
| 対象 | 同期層の DIRECT の別名の lock (と、層が合成している走査面の lock、GFX_LIB2_D5) |
| 取り方 | lock の時に呼び手の owner から物理で連続の頁を取り、全部 0 で埋める (前の持ち主の中身と頁の尻を見せない)。DISCARD でなければ `gfxsync_read_rows` で面の全体を読む |
| 寿命 | lock から unlock まで。別名は画面の持ち主が替わるので AS をまたいで持ち越さない |
| unlock の順 | 書込み可の時だけ `gfxsync_write_rows` (面の全体) → `gfx2_cpu_end` → `gfx2_unmap` → 頁を返す → IDLE |
| 失敗 | lock: 頁が無い → NOSPC、写像の失敗 → その rc、読みの失敗 → IO。どれも状態は IDLE のまま、頁は返す。unlock: 書きが失敗しても順を最後まで進めて IO。**unmap の IO は staging と写像を面に残し** (KEEP、別名は公開から外す)、AS の終了がやり直す |

### 7-6. VRAM の heap (sys/hal/gfx/v2/vram_heap.c)
手本は nouveau の `nvkm_mm` (drm/nouveau/nvkm/core/mm.c) の head 側。`blk[0..n)` は offset の順に [base, base+size) を隙間なく覆う区間の並び (使用中と空き)。

| 項目 | 決め |
|---|---|
| init | `size == 0` は空の heap (`n = 0`、alloc は全部 NOSPC。shim の `heap_range` が 0 を返す時)。`base + size` が u32 であふれる → INVAL。ほかは空きの 1 区間 |
| alloc の選び方 | first-fit: offset の小さい空きの区間から順に `s = (off + align − 1) & ~(align − 1)` を取り、`s + bytes <= off + len` なら採る (mm.c:121-139)。`s` や `s + bytes` の計算があふれた区間は飛ばす |
| 分割 | 頭の端数 (`s − off`) と尻の残りをそれぞれ空きの区間にする (mm.c:142-146 の `region_head`)。足りる空きが無ければ NOSPC |
| align | 1 以上の 2 の冪。それ以外 (0 を含む) は INVAL。整列するのは返す offset (VRAM の中の位置) だけで、bytes は丸めない (丸めは C4 が pitch で済ませる) |
| bytes | 0 は INVAL |
| 区間の上限 | 分割で `n` が `GFX2_HEAP_BLOCKS` を越えるなら NOSPC で何も変えない (先に要る数を数える。mm.c:143-148 の -ENOMEM と同じ扱いで、途中の分割も残さない) |
| free | `off` が使用中の区間の先頭と一致しなければ INVAL で何も変えない (二重の free も INVAL)。空きにして前後の空きと結合する (mm.c:56-69) |
| 戻り値 | 0/NOSPC/INVAL。失敗では `heap` を変えない |
- 登録の時に `be->heap_range` か init が失敗したら空の heap にして登録は続け (VRAM の面が NOSPC になるだけ)、次の登録でもう一度試す。GF の `heap_range` は push buffer より下の、予約の無い最大の隙間を返す。

## 8. GPU から見える RAM

| 項目 | 決め |
|---|---|
| 取り方 | 必要な時に 4KB 頁ごと (連続でなくてよい)、後端の `gart_pfn_limit` より下から (0 なら物理メモリの上端側から)、面の AS の owner で。dma_pool は使わない |
| 上限 | 装置ごとの `gart_bytes` (GeForce は 128 MiB、Rage 128 は輪の時だけ 8192 − 17 頁、[GFX3D_DESIGN](GFX3D_DESIGN.md) §5.3)。system.cfg の設定は持たない。予約はしない。越えれば NOSPC |
| 作成の順と失敗 | pfn の表 (装置ごと、枠数は `gart_bytes` ÷ 4096) に連続の n 本を first-fit → 頁を取る → pin → `be->gart_bind`。失敗は逆に戻してその rc で、表・頁・pin は元のまま。pfn の表の n 本は unbind までの間、場所も中身も変えない (backend が借りて持ち、再初期化の時に頁表を書き直す) |
| pin | 頁ごとの数 (pgalloc_owner.inc)。`pgalloc_free_n_owner`・`ledger_transfer`・`ledger_reclaim_owner` は pin の頁を拒む。動かせるのは `ledger_transfer_pinned` だけ |
| bind・unbind | backend の `gart_bind` は全部か無し (途中の失敗は backend が自分で消す)。`gart_unbind` の 0 以外は、範囲の誤りか、GPU が止まったと確かめられない時 |
| 解放 | `gart_unbind` → unpin → 頁の解放 → 表の枠。LOST_HELD の間は何もせず BUSY。unbind の失敗は unpin も解放もせず IO → KEEP (§7-3) |
| cache | WB (bus master は snoop) |
| 隔離 | 全部の頁の持ち主と pin を先に確かめ、通ったら 1 頁ずつ `gfx2_quar_owner` へ移す (移せた数は `gart_moved`)。確かめで落ちれば 1 頁も移さず IO |
| 隔離の owner | 最初の登録で `ledger_owner_new(LEDGER_KIND_MODULE, …)`。DEVICE は RAM を持てないので MODULE。取れなくても登録は続け、次の登録でもう一度取る。0 の間の隔離は IO で、頁は pin のまま as の owner に残る |
| GF の staging | `pci_dma` と 1 頁の staging は GF の中に残す |

## 9. 列挙と表示

### 9-1. 列挙 (構造体の大きさと offset は固定)
| 構造体 | 欄 (順に) |
|---|---|
| AdapterInfo | `u16 vendor, device; u32 subsys; u8 revision, bus, dev, fn; char name[64], driver[32]; u32 driver_ver, vram_bytes, gart_bytes; u8 heads, connectors, backend_kind, flags; u32 reserved` (flags: ACTIVE・ONBOARD) |
| HeadInfo | `u32 head, attached, connector_mask; i16 x, y; u16 w, h; u32 rotation (0), mode_id, scanout_sid, fmt_scanout; u16 max_w, max_h; u32 reserved[6]` (= 64B) |
| ConnectorInfo | `u32 id, type, possible_heads, clone_mask, status, edid_blocks; char monitor_name[16]; u16 mm_w, mm_h; u32 preferred_mode_id, reserved[4]` (type: VGA・DVI_I・DVI_D・TV_COMPOSITE・TV_SVIDEO・PC98_ANALOG) |
| ModeInfo | `u32 id; u16 w, h; u32 fmt, refresh_mhz, pixclk_khz; u16 htotal, vtotal; u32 hsync_khz10, flags; u8 source, scaling; u16 pad; u32 reserved` |

- 列挙は登録された全部の adapter。画面を出すのは 1 adapter (flags の ACTIVE)、その 2 heads は使える。ACTIVE でない adapter の head 系の口・`gfx2_surface_create`・submit は `OS32_ERR_NOSYS`。口は adapter・head の番号を持つ (同時出力へ広げても ABI は変えない)。ユーザー決定「AとC」の A。C (ACTIVE でない側の TVRAM にコンソールを出し続ける) は [CONSOLE_DUAL](CONSOLE_DUAL_DESIGN.md)。
- 範囲: head は `a->heads` (最大 2) 未満、conn は caps の `connectors` 未満、mode の i は件数未満、EDID の block は 255 以下で `edid_blocks` 未満。外は INVAL で `*o` を書かない。EDID の無い装置は NOSYS。`gfx2_mode_count` は backend が INVAL を返すまで数える。
- mode の形式は 1〜10。0 (PLANAR4) は `native_ops` を持つ backend だけが列挙する (GFX_LIB2_D1)。v1 から作る列挙の id は `GfxMode.hw_mode`、0 なら `index + 1`。`reserved` は走査面を置く pool (0 = 固定の走査面で、mode_set の sid は DISPLAY の別名だけ)。
- AdapterInfo: name は v1 の name、driver は provider の `driver`、PCI の欄は 0。ONBOARD は登録の flags。
- HeadInfo: `be->enum_head` の後に中核の mode_id・scan_sid を入れ、conn_mask は中核が 0 でない時だけ上書きする (v1 で始めた画面では backend の値を残す)。
- `flags` の bit は `GFX2_MODE_NHSYNC・NVSYNC・INTERLACE・DBLSCAN`、接続の type と status は `GFX2_CONN_*` (os32_gfx2.h)。v1 から作る列挙は head 0・conn 1 本で状態は ON。

### 9-2. 表示の口
| gfx2_* | 決まり | shim が呼ぶ v1 の hook |
|---|---|---|
| `mode_set` | §9-3 | `set_mode(id)` (head 0 だけ) |
| `flip(a, head, sid, flags, 期限)` | その head の mode_set の後だけ (前は INVAL)。保留中の 2 回目・DRAW の結びがある head・兄弟の head が走査中の面は BUSY。面を待ってから `be->flip`。0 と AGAIN は新面を保留にする | `page_flip` |
| `vblank_wait` | 前後で保留の flip を確かめ、CLOSING を見回る | `vsync` |
| `palette`・`palette_get` | 下 | `set_palette` (上位 4 bit に縮める) |
| `gamma`・`dpms` | head ごと | `gamma`・`dpms` |
| `cursor_image`・`cursor_move`・`cursor_show` | 面は ARGB8888 で 64×64 以内。**呼んだ時に画素を写し切り**、面の参照を持たない (後で free してよい) | `cursor_*` |
| `extended` の拡張 10 | ABI 3 の任意 hook `decode` で同期復号。NULL なら NOSYS | なし |
| `extended` の拡張 11 | `GFX2_EXT_PAL_BLIT` は INDEX8 と色の表を RGB565・XRGB8888 へ展開・拡大。装置が受けなければ NOSYS。描画ライブラリは帯で処理する | なし |
| `present(a, head, rect)` | DISPLAY の別名の、rect と dirty の交わりを VRAM へ写す。同期層でない面と DIRECT は 0 で何もしない。写しの失敗は dirty を残す (次でまた送る)。送った分が外接矩形を縮められない形なら dirty は残る (再送を許す) | — |
- hook が無い (NULL) 物は NOSYS。
- 保留の flip の確かめ `gfx2_flip_poll` は `be->flip_done` を呼び、0 で旧面の sid を返せば反映済み、BUSY はまだ、NOSYS (shim) は同期で済んだとして差し替える。
- 表示を変える口 (mode_set・flip・palette・gamma・cursor・dpms) は画面の持ち主だけ (他は BUSY)。adapter が LOST の間は mode_set 以外 IO。
- パレット: 中核の `gfx2_pal[256]` (XRGB8888) が INDEX8 の色の正。書くのは (1) `gfx2_palette` (範囲は `count >= 1`・`count <= 256 − first`、失敗では変えない)、(2) v1 の set_palette の経路 (0〜15 の成分を ×17)、(3) gfx_init と子の結び直しの `gfx2_pal_reset16` (先頭 16 色を既定に、残りは 0)、(4) backend の init・enter が、reset の後に装置へ書いた 256 色 (gf_v2_display.c・backend_pegc.c・backend_trident.c・backend_cirrus.c・backend_of_fb.c。0 のまま残さない)、(5) 親の画面へ戻る時の保存した色 (gfx_core.c)。session の色の数と貸し出しは GFX_LIB2_D8。

### 9-3. mode_set の境目 (sys/hal/gfx/v2/modeset.c)
1. 排他・ACTIVE・画面の持ち主を確かめる (BUSY・NOSYS)。
2. `conn_mask` の全部のビットが列挙した接続で `possible_heads` に head があること (INVAL)。2 本以上は互いの `clone_mask` にあること (無ければ NOSYS)。
3. mode を id で探す (無ければ INVAL)。面は同じ adapter・SCANOUT・形式と**大きさが mode と一致**・`scanout_align`・`pitch_align`。固定の走査面の mode は DISPLAY の別名だけ。兄弟の head が走査中の面は BUSY。
4. 面を quiesce する。TIMEOUT・STALE なら表示・scan_ref・世代は無変更。LOST_HELD なら `be->stop` が通るまで STALE。
5. `be->mode_set`。INVAL・NOSYS・BUSY・NOSPC の失敗は無変更で、backend が退避した状態へ戻す。**ほかの失敗は adapter を LOST にする** (装置の状態が分からないため)。
6. 成功: LOST なら回復 (§6-3)、旧 head を切り離して scan_ref を差し替え、mode_id・conn_mask を記録し、`gfx_policy_scan_changed()` を呼ぶ (走査の変化の通知はこの 1 口だけ、module の側も同じ)。全画面のアプリなら `restore_on_leave` を立てる。shim の adapter は v1 の面を結び直す。

- `restore_on_leave` は v1 の DISPLAY の lease の終わりが読み、全 head を `gfx2_head_restore_v1` で v1 の今の mode と DISPLAY の別名へ戻す。
- DRAW の結びがある head の mode_set は、新しい結びを先に用意してから切り替え、失敗なら捨てる (GFX_LIB2_D1・D5)。

## 10. CPU 直描きの同期バックエンド層

ユーザー決定 (2026-11-09): 「PEGCは現状のバックバッファを維持します。」同期の数字は装置固有なので設定ファイルに分ける。

**設定** `/etc/gfx/sync.cfg` (定数 `SYS_GFXSYNC_CFG`)。中身の正は `assets/gfx/sync.cfg`、配備は build/core.yaml の tag `gui`。起動 FD には入らず、無ければ既定で動く。hsync・make deploy は上書きし、値を変えるのは commit。カーネルは system.cfg の旧鍵 `TRI_WRITE_GAP` を読まない。

| 項目 | 値 | 意味 |
|---|---|---|
| mode | SHADOW・DIRECT | 正本が RAM の影か VRAM か |
| unit | 1・2・4 | 1 回の書きの幅 (バイト) |
| method | PLAIN・GAP・SYNC_READ・WAIT_PORT | unit の書きのあとごとの待ち |
| gap_ns | 0〜100000 | GAP の間隔。`cpu_loops_per_tick()` で回数に直す。端数は切り上げ (最小の待ちを守る)、上限で飽和 |
| flush | NONE・READBACK・SERIALIZE | WC の吐き出し方 (UC の読み、または `arch_cpu_serialize()`) |
| read_ns・read | 整数・SHADOW/DIRECT | 読み出しの遅さと読む元 |
- 書式: `[鍵]` の区画、`名=値` を空白で区切って 1 行に複数、`;` から行末は注釈、大文字小文字を区別しない、4KB まで。未知の項目・範囲外の値はその区画を捨てて既定。鍵は 15 文字まで (`pegc`・`of_fb` などの機種名か PCI)。
- 鍵の照合: PCI は `pci:VVVV:DDDD` → `pci:VVVV:*` の順、機種名は完全一致。無ければ NOTFOUND と組み込みの既定 (SHADOW・unit=1・PLAIN・flush=NONE)。
- I/O 番地は設定に書かない。SYNC_READ・WAIT_PORT・READBACK・DIRECT の読みの実体は backend が `GfxSyncTarget` の hook で渡す。

| 組み合わせ (bind の時) | 扱い |
|---|---|
| method・flush の要る hook が NULL | その区画を捨てて既定 + kprintf |
| mode=DIRECT で read=SHADOW か `read32` が NULL | 同上 |
| mode=SHADOW・read=DIRECT で `read32` が NULL | read=SHADOW に |

**口** (sys/include/gfx_sync.h。内部は sys/hal/gfx/sync/sync_int.h)
- `gfxsync_bind(key, target, &ctx)`: ctx は 4 本 (足りなければ FULL)。`va`・`bytes`・`pitch` が 0 は INVAL。失敗では ctx を取らない。
- `gfxsync_write_rows`・`read_rows`: x・w は画素、cpp は target の fmt。範囲外・あふれは INVAL で **1 バイトも書かない**。未整列の頭と尻は 1 バイトずつ。`read_rows` は read=DIRECT の時だけ。hook の失敗は IO。
- `gfxsync_mode` は bind の後の実効の mode (NULL は 0)、`gfxsync_profile` は当たった区画の名前 (既定は "")。
- `gfxsync_override(ctx, method, unit, gap)` は診断のための一時の変更 (検査は bind と同じ、失敗では変えない)、`_clear` は bind の時の値へ戻す。
- backend は head ごとに bind → `gfx2_sync_publish(kind, head, ctx)`。結び直しは **NULL を publish → unbind → bind → publish** の順 (v1 の mode の変更の中で行うので、別名の作り直しより前に終わる)。

**使い手**
- PEGC (backend_pegc.c): 鍵 `pegc`。SHADOW 以外の設定は bind を取り消して INVAL。v2 の表 `pegc_backend_v2` は SW だけで、flip・mode_set は v1 の hook を呼ぶ。
- Trident (trident/present.c): 鍵 `pci:1023:<device>`。装置の世代 (`res->generation`) が変わった時に結び直す。境界の検査をしてから `gfxsync_write_rows`。GE の後は `tri_sync` が先。表示中は 82441FX の BWCE を切るので (sys/platform/pc98/ra266_bwce.c)、書きの間隔は要らず既定は PLAIN・unit 4。
- PowerMac の Open Firmware の framebuffer: 鍵 `of_fb` (sys/platform/powermac/display_provider.c)。`gfx2_present` は `DISPLAY_V2_SHADOW_PUSH` を先に試す。
- bind の失敗は v1 の init の失敗で、表示は控えの backend に落ちる。
- 新しい行のコピーに asm を書かない。`#ifdef` で CPU を分けず arch の口 (`arch_cpu_serialize`・`arch_cpu_has_mmx`) を使う。

## 11. 今の版との関係と A0 (宣言だけを先に置く段)

v1 の INDEX8 の口・`GFX_ScreenInfo`・`GFX_CAP_*` は変えない。weak の仮の実体 (`a0_weak.c`・`gf_v2_weak.c`) は、部品だけを組む host 試験のためのもので、配布の像では全部が強い実体に解決する (gfx2_final_i1〜i3 が最終の ELF と map で見る)。`gf_v2_weak.c` は `tests/support/fixtures/gfx2/` に置く。

### 11-1. 公開 (sdk/include/os32/os32_gfx2.h)
- C89、u32 だけで組む (u64 は使わない。ppc の整列 8 と offset を両立させる)。大きさは Color 8・Op 80・Caps 256・SurfaceDesc 32・AdapterInfo 128・HeadInfo 64・ConnectorInfo 64・ModeInfo 40 で、offset は §4-1・§5-1・§7-1・§9-1 の表。
- 誤りは `OS32_ERR_*` (INVAL・NOSYS・STALE・BUSY・FULL・TIMEOUT・IO・NOSPC・AGAIN)。
- KAPI の入出力ポインタは全部 sdk/kapi.json で大きさを宣言し、生成の検査に通す。
- ユーザーランドの `gfx2_color_pack(fmt, argb, pal256, *out)` (userland/lib/gfx/v2/color.c): INDEX8 は渡された 256 色から最近色 (§3-2)。`format.c` をカーネルと共有する。

### 11-2. 中核の共有の型 (sys/hal/gfx/v2/gfx2_int.h) と持ち主

窓の面だけは gfx2_windows_to_ram が pool と格納先の情報を差し替える。番号・世代・寸法・pitch は保つ。
欄ごとの持ち主はヘッダの註にある。書く所を 1 つに保つ欄:

| 欄 | 書くファイル |
|---|---|
| `gfx2_adapters[]` の index・v1・be・ctx・kind・flags・vram_phys | backend_reg.c |
| `gen`・`state` | fence.c (喪失・回復)、backend_reg.c (ACTIVE を外す時)、modeset.c (LOST 中の mode_set の失敗) |
| `fence`・面の `last_write`/`last_read` | fence.c |
| `caps` | caps.c |
| `heap` | vram_heap.c |
| `head[]`・`restore_on_leave` | modeset.c・display.c・enum.c (v1 で始めた時の mode_id・conn_mask) |
| 面の sid・gen・owner・state・形状・`scan_ref`・`dirty` | surface.c (state は `gfx2_surf_state_set` を通す) |
| `map_*`・`staging*` | lock.c |
| `gart_*` / `sys_*` | gart.c / sysmem.c |
| `priv[4]` | backend (GF: 予約の id・世代・node の番号) |
| `gfx2_pal[256]` | palette_state.c (session の色は session_palette.c) |
- 同期層の ctx は adapter に持たない (§6-4)。`kind` は provider の番号で `LEDGER_SF_*` と同じ値。
- 隔離・別名の owner: `GFX2_QUAR_OWNER` は変数 `gfx2_quar_owner`、`GFX2_OWNER_SCREEN` は ledger の番号と重ならない 0xFFFFFFFF。

### 11-3. 形式と sw (sys/hal/gfx/v2/gfx2_fmt.h・gfx2_sw.h)
- `gfx2_fmt.h` は types.h と os32_gfx2.h だけを include し、ユーザーランドでも組む。
- `struct gfx2_exec` は走査 1 が作り、走査 2・check・emit が同じ物を見る (クリップ後の矩形・パターン・CPU 側の元・道 `plan`・how)。
- `struct gfx2_view`: `sync` が非 NULL なら行の書き読みは `gfxsync_*` で、`base` は使わない (DIRECT の別名だけ)。`pal` は session のパレット。
- S* の戻り値は 0/INVAL/IO。クリップの後が空なら 0 で何も書かない。`touched` は書いた外接矩形。
- 元・書き先の矩形が重なる時の向きと退避は plan が決め、S* は従うだけ。

### 11-4. mm と exec
- `pgalloc_pin/unpin/pinned`・`ledger_transfer_pinned` (pgalloc.h): irq_save の中で全件か無し。pin は頁ごとに 255 まで (越えるか、pin が 0 の頁の unpin を含めば 0 で不変)。移す先は RAM を持てる owner だけ。
- `paging_gfx2_map` は §7-4、`gfx2_owner_release` は §7-3。

### 11-5. 同期層の内部
§10 と `sys/hal/gfx/sync/sync_int.h`。

### 11-6. GeForce (sys/dev/video/geforce/gf_v2.h と accel.h)
層 1〜4 の契約は `docs/design/drivers/video/geforce/layers.md`。v2 の結びは MMIO を 1 つも書かず、層の口を呼ぶ。X = xf86-video-nouveau の src/、N = nouveau c03c1a1 の drivers/gpu/drm/nouveau/、N6 = 同 v6.1、E = envytools (どれも `~/os32-tmp/refs/geforce6200/`、MIT)。

#### 11-6-1. check と emit (gf_v2_ops.c・gf_v2_preflight.c)
- `check` と `emit` は同じ `gf_v2_plan` を通る。`lost` の間は全部 NOSYS。層 3 の幾何の検査に落ちる物 (範囲・形式) は NOSYS で SW へ回す。
- HW にする物:

| op | 条件 |
|---|---|
| FILL・COPY (VRAM どうし) | 単色の塗り (0xF0)・写し (0xCC) は INDEX8・565・X888・ARGB。ほかの ROP3 とパターンは INDEX8・565 だけ (透過のパターンは NOSYS) |
| COPY (GART ↔ VRAM) | rop 0xCC・PAT/FILTER 無し・同じ形式。**M2MF で写す** |
| MONO | INDEX8・565、bg が透過でなく、クリップで欠けない時 |
| HOSTDATA・READBACK | VRAM の面だけ |
| STRETCH | 等倍・同じ形式・VRAM どうしで、`gf_v2_scale_registered` に登録した形式だけ (今は 1 つも無いので SW) |
| 色鍵の COPY | RGB565・XRGB8888 の 1 色の SRCKEY は 3D の四角で描く。DSTKEY は §5-2 |
| ALPHA・ROP4・LINE | 3D の条件に従う ([GeForce](GFX3D_GEFORCE.md)) |
- **SF2D に GART を結ばない** (罠、実機 2026-11-11): GART の面へ 2D の COPY をすると、fence は進み failed も 0 のまま 4 頁目が書かれなかった。手本 (X/nv04_exa.c:121-127・193-200、mesa nv30_transfer.c:413-416) も SF2D は VRAM だけで、GART と VRAM の間は M2MF で写す。GART を GPU が読む手本はもう 1 つ、SIFM の元 (X/nv04_xv_blit.c:110-113、mesa nv30_transfer.c:487-488) があり層 3 は通すが、今の `check` は使わない。層 3 は SF2D に結ぶ GART の面を EUNSUPPORTED で拒み、0x0184 の 2 語は常に VRAM_DMA。`gf3_m2mf` は GART の handle の範囲を `range_q` で確かめる (未設定は EINVAL)。
- 別名の面 (v1 の記憶を借りる) は priv を持たないので、使うたびに予約を引き直し、写して持たない。
- **ROP3・パターン**: 設定 `gf3_rop3_set` と描画 `*_emit(GF3_ALU_KEEP)` を分ける (X/nv04_exa.c:31-85・141-160 と同じ)。描画の後は成否に関わらず既定 (`0xcc`・MONO・全 1) へ戻してから返す。v1 の `gf3_rop_set` はパターンの種類を送らないので、戻さないと v1 の描画が前の命令のパターンを使う。戻しの失敗は装置の失敗。
- 設定の順 (`gf3_rop3_set`、accel_rop3.c):

| 順 | method (subc) | 値 | nouveau・資料 |
|---|---|---|---|
| 0 | — | 書き先の形式の cpp が 4 なら何も積まずに `GF3_EUNSUPPORTED` (32bpp の ROP は nouveau も断る) | X/nv04_exa.c:52-56、今の accel_rop.c:61-63 |
| 1 | 0x0000 (MISC) | `GF3_HANDLE_PATTERN` | X/nv04_exa.c:36-37 |
| 2 | 0x0300 COLOR_FORMAT (MISC) | `gf3_format_get(fmt).pat` (INDEX8 は 3 = A8R8G8B8、565 は 1 = A16R5G6B5) | X/hwdefs/nv01_2d.xml.h:118-121、今の accel_rop.c |
| 3 | 0x030c PATTERN_SELECT (MISC) | NULL・kind 0・kind 1 は 1 (MONO)、kind 2 は 2 (COLOR) | X/hwdefs/nv01_2d.xml.h:132-134、X/nv_accel_common.c:330-335 (初期化は MONO) |
| 4a | 0x0310 から 4 語 (MISC): MONOCHROME_COLOR(0)・(1)・MONOCHROME_PATTERN(0)・(1) | NULL・kind 0: `~0, ~0, ~0, ~0`。kind 1: `bg | hi, fg | hi, mono[0], mono[1]` (hi = cpp 1 は 0xffffff00、cpp 2 は 0xffff0000。nouveau の planemask と同じ上位の 1) | X/nv04_exa.c:38-42・52-53・69、envytools docs/hw/graph/2d/pattern.rst:270-300 (0 の bit = COLOR(0)、i=0 が bits 0-31) |
| 4b | kind 2: INDEX8 は 0x0400 から 16 語 (1 語に 4 画素、画素 4i が bits 0-7)、565 は 0x0500 から 32 語 (1 語に 2 画素、画素 2i が bits 0-15) | `color[]` の下位 8 / 16 bit を詰める | X/hwdefs/nv01_2d.xml.h:144-168、pattern.rst:303-334。nouveau の EXA は色パターンを使わない (実機で確かめる、§13-3) |
| 5 | 0x0000 (MISC) | `GF3_HANDLE_ROP` | X/nv04_exa.c:60-61・70-71 |
| 6 | 0x0300 ROP (MISC) | `rop3` (bit の添字は `(P<<2)|(S<<1)|D`、S3 と同じ) | X/nv04_exa.c:62-63・72-73 (`NVROP[alu].copy` は ROP3 の値、X/nv_rop.h:303-318) |
| 7 | 0x02fc OPERATION (`subc` = GDI か BLIT) | 1 (ROP_AND) | X/nv04_exa.c:77-78 |
- mono の bit の順: 層 3 の初期化が MONOCHROME_FORMAT を CGA6 にしているので、各バイトは MSB が左の画素。`mono[i]` は行 4i〜4i+3 を下位のバイトから詰める。パターンの座標は書き先の面の絶対座標で §5-2 の原点と同じ。
- 引数の誤りは何も積まずに返す。途中の emit の失敗は `last_rc` に残し、装置の失敗として扱う。
- **色鍵の COPY** は 3D の四角で 1 色の SRCKEY を比べる。DSTKEY は中核が 3 つの写しに分ける (§5-2)。

#### 11-6-2. GART (gf_v2_gart.c)
NV44A の GART は nouveau の nv04 の経路 (N/nvkm/engine/device/base.c:677-688 の `.mmu = nv04_mmu_new`)。nv44 の専用 GART の設定 (0x1008xx) はせず、0x100800・0x100850 は層 1 の `gf2_fb_init` のまま。書くのは instmem の頁表と RAMHT だけ。

| 項目 | 決め | nouveau (drivers/gpu/drm/nouveau/) |
|---|---|---|
| 方式 | 頁表は instmem の 1 つの物で、先頭 8 バイトが DMA の物の見出し、続けて 4 バイトの PTE が `GF_V2_GART_PAGES` (32,768) 本 = 128MB。GART の ctxdma は頁表の物そのもの (16B の別の DMA の物を作らない。`gf2_dma_new` は使わない) | nvkm/subdev/mmu/nv04.c:29-35 (`.vmm` の global)、nvkm/engine/dma/usernv04.c:51-55・97-101 (TARGET_VM は clone、start 0 は頁表を wrap) |
| 確保・配置・容量 | `gf_inst_alloc(f, GF_V2_GART_PT_BYTES, 0x1000, true, &gart.obj.inst)` (0x20008 バイト、整列 0x1000、0 で埋める)。instmem の予約 `GF_INSTMEM_BYTES` の `GF_RESERVE_BASE_BYTES 0x100000` (頁表 512KB + 物 512KB、sys/dev/video/geforce/vram_layout.h) の中。取れなければ `GF2_ENOSPC` | nvkm/subdev/mmu/vmmnv04.c:73-77 (bits 15・4 バイト・整列 0x1000)、vmm.c:1158-1159 (pd_header 8 + 4×2^15、0 で埋める)、mmu/base.c:207 (INST に置く)、instmem/nv40.c:175 (頁表の 512KB) |
| 見出し | +0 に `0x0002103d` (IN_MEMORY・PCI・RW・頁表あり・線形でない)、+4 に `0x07ffffff` (limit − 1、limit = 1 << 27) | vmmnv04.c:135-139、vmm.c:1206-1207 (size 0 で limit = 1 << bits) |
| PTE | 頁 i は +8+4i に `pfn << 12` と 3 (PRESENT・RW) の OR。外すときは 0 | vmmnv04.c:45-57 (dma)・59-64 (unmap) |
| 書きの吐き出し・flush | 見出しと PTE は `gf_inst_write32` (書いた後に読み返す、sys/dev/video/geforce/instmem.c) で書き、それ以上の待ちと TLB の flush はしない (手本に無い。写像の控えは下の「番地の割り当て」で避ける) | instmem/nv40.c:68-71 (release は wmb だけ)、vmmnv04.c:92-99 (nv04 の vmm に `.flush` が無い)、vmm.c:127-135 (flush は hook がある時だけ) |
| DMA の物の登録 | `gf2_ramht_add(ch, GF3_HANDLE_GART_DMA, GF2_RAMHT_ENGINE_DMA, gart.obj.inst.off, &gart.obj.cookie)`、`gart.obj.handle = GF3_HANDLE_GART_DMA`・`class_id = GF2_DMA_IN_MEMORY`。登録は drain と FIFO の pause の間だけ (sys/dev/video/geforce/command.h) | nouveau_chan.c:420-432 (AGP でない時の GART の ctxdma は TARGET_VM・start 0・limit = vmm の limit − 1) |
| 番地の割り当て | `gart.next` (前の割り当ての直後の頁) から後ろへ、n 頁が入る最初の隙間。無ければ先頭から探し直す。外した番地をすぐに使い回さないのは、装置が読んだ頁の写像を控えていて、PTE を書き換えても前の頁を読むため (Ra266 の 6200 で 2026-12-28 に確認。番地を 1 頁ずらすと正しく読む)。`*gpu_off = first << 12` | 順送りは OS32 の実測から。手本は最小の空き: vmm.c:1773-1786 (大きさ順の空きの木で最小の空き)、nouveau_ttm.c:126-154 (GART の資源を取る時に `nvif_vmm_get`)、nouveau_sgdma.c:30-55 (bind で写像) |
| 停止の時の解放 | G5 は自分で頁表の物を消さない。F2 の停止 (`gf2_stop` → `command_stop` の `release_instances`、sys/dev/video/geforce/command.c) が drain・FIFO の停止・engine の停止の後に RAMHT の全項目と可変の inst を全部消し、頁表もそこで消える。nouveau では GART の ctxdma は channel と一緒に消え、頁表は装置の破棄まで残る。OS32 は instmem を F1 の停止で手放すので、頁表を channel より長く持たない | nouveau_chan.c:109 (chan->gart の dtor)、mmu/base.c:378-383・402 (頁表は oneinit で 1 度作り dtor で破棄) |
- 「生きている」は `gart.epoch` が 0 でなく channel の epoch と同じで channel が RUN。`bind[]` の記録 `{first, n, pfn}` は epoch と無関係に unbind か reset まで残る。
- `gf_v2_gart_start`: 生きていれば 0。drain → FIFO の pause → 確保 → 見出し → 記録のある頁の PTE を全部書き直す → RAMHT に登録 → resume。登録までの失敗は inst を返して resume。**登録の後の resume の失敗は物を手放さず、F2 の停止まで start と unbind を拒む** (IO)。書き直す理由: F2 の recover で頁表は消えるが、LOST にならなかった GART の面は回復の後も HW で描く。
- bind: `pfn == NULL`・`n == 0` は INVAL、生きていなければ IO、頁数・隙間・記録の枠の不足は NOSPC、PTE の書きの失敗は書いた分を 0 に戻して IO。FIFO は止めない。
- unbind: 記録の 1 件と完全に一致する時だけ (違えば INVAL)。channel が RUN でも OFF でもない (同じ epoch の故障) 時と PTE の書きの失敗は、記録を保って IO。epoch が違うか OFF なら PTE を書かずに外す。
- `gf_v2_gart_range`: handle が GART_DMA でなければ EINVAL、1 つの記録の中に収まらなければ (あふれ込み) ERANGE。
- `gf_v2_gart_reset`: F2 の停止が OFF を確かめた後だけ (`gf_v2_stopped`)。捨てないと、再利用された pfn の枠を次の start が張ってしまう。

#### 11-6-3. 開始と停止 (gf_v2_life.c)
- `gf_v2_start(g, 期限)`: 層 4 の窓口 (`gf_v2_disp()`) が開き、層 3 が同じ epoch で ready の時だけ。epoch が変わっていれば輪を捨て (§6-3)、`g3`・`ch` を結び直し、`gf3_range_query_set` → `gf_v2_gart_start`。失敗は `lost = 1` のまま (v2 は SW、v1 は SHADOW)。呼ぶのは v1 の起動が通るたび (`geforce_init`) と、LOST の間の mode_set の最初。層 3・4 を作り直すのは持ち主 (`gf3_service`・`gf4_service_*`) だけ。
- `gf_v2_stop`: channel が OFF か epoch が違えば 0。fault が無く、輪の idle と新しい fence の待ちが通れば 0。通らなければ層 4 の `links->failed` へ渡し (v1 の drain の失敗と同じ道)、OFF になれば 0、ならなければ IO (中核が LOST_HELD)。
- 停止を確かめられなかった装置は `lost = GF_V2_STOP_UNCONFIRMED` で、再起動まで start・stop とも IO。
- 層 4 の窓口は呼ぶたびに引く (change・recovery・失敗の間は閉じる)。閉じていれば IO。

| GF の rc (`gf_v2_rc` が唯一の写し) | OS32 |
|---|---|
| 0 | 0 |
| GF2_ETIME・GF4_ETIME | TIMEOUT |
| GF2_ENOSPC・GF4_ENOSPC | NOSPC |
| GF2_EINVAL・GF3_EINVAL・GF3_ERANGE・GF3_EFORMAT・GF4_EINVAL・GF4_ERANGE・GF4_EFORMAT | INVAL |
| GF3_EUNSUPPORTED・GF4_EUNSUPPORTED・GF4_ENODEV | NOSYS |
| GF3_EBUSY・GF4_EBUSY | BUSY |
| ほか (GF4_ESTATE を含む) | IO (backend_geforce.c と同じ) |

#### 11-6-4. 表示の hook (gf_v2_display.c)
**v2 の面は v1 に渡さない**: 層 4 の走査の確定は head 0 なら v1 の `selected_front` を書き換えるので、`gf_hook_scan_changed` は `gf_v2_owns(front)` (v2 の予約) なら何もしない。渡すと v1 の present が全画面アプリの走査面に描き、抜けた時の戻り先も失う。v2 が走査している間、v1 は自分の front に描き続ける (見えない。D3D9 の排他の全画面と同じ形)。

- 戻り先 `home`: head 0 で v1 の走査の上に v2 の面を mode_set した時だけ、層 4 の front・mode id・接続・palette を写す。mode_set が失敗したら写さない。
- 別名の面の mode_set は「戻り先へ戻す」と読み、引数の mode でなく `home` で層 4 を呼ぶ。palette は `pal_set` なら v2 の色、ほかは home の色。`home` が無ければ、今の front が別名と同じ番地の時だけ 0。head 1 の別名は INVAL。

| hook | 手本 | 決め |
|---|---|---|
| mode_set | N/dispnv04/crtc.c:609-751 | conn_mask は 1 bit、接続の `head_mask` に head があること。INDEX8 で `pal_set` なら `pal` を一緒に渡す。層 4 が recover に落ちた失敗は IO |
| flip | N/dispnv04/crtc.c:1136-1217 | 別名と mode_set 前は INVAL、保留中は BUSY、head が無効・DPMS で消えていれば NOSYS。書込み後の未確定は AGAIN で保留 |
| flip_done | 同 :1074-1087 | 保留が無ければ旧 sid を 1 度だけ返す。vblank の数が発行の時のままか、確かめに失敗したか、確定した front が新面でなければ BUSY (両面を保つ) |
| palette | 同 :777-799 | 有効な INDEX8 の head 全部へ送る。1 つでも失敗すれば IO で `pal` を変えない。INDEX8 の head が無ければ NOSYS (session の色の入口は `pal` に残して 0) |
| gamma・vblank_wait・cursor_*・dpms | 同 :175-233・816-836・938-1037 | 層 4 の同名の口。cursor の面は `kva` のある ARGB8888 |

#### 11-6-5. 列挙 (gf_v2_enum.c)
- 接続 = 層 4 の route の番号 (DCB の出力 1 本)。head が有効なら attached 1・connector_mask = `1 << route`・今の mode の大きさと id。fmt_scanout は INDEX8・565・X888、max は 4096。
- caps の `connectors` は route の数 (画面モードの口の段 M3 から。その前の版は 2 固定で、3 本目以降が列挙に出ない)。
- type は N6/nouveau_connector.c:1327-1350 と同じ: 同じ connector に ANALOG と TMDS があれば両方 DVI_I、TMDS だけは DVI_D、ANALOG だけは VGA。TV は SVIDEO か COMPOSITE。clone_mask は 0。
- status: TV は sense の値 (無効なら UNKNOWN)。ほかは DDC の block 0 の頭と checksum が正しければ、DVI_I の相方がいる時は byte 20 の bit7 (digital) で ON・OFF を分け、相方が無ければ ON。DDC が無応答なら UNKNOWN。`edid_blocks` は最後に読めた値を覚える。preferred_mode_id はその接続の最初の mode。
- mode は形式と、接続の `head_mask` に head がある物だけ。refresh_mhz は u64 を使わず商と余りで計算する (640×480 の 25175kHz・800×525 で 59940)。edid は TV で NOSYS。
- 実機でしか分からない事: Ra266 は GeForce の出力が本体のアナログ入力を経るので DDC は届かない見込み。

### 11-7. 表の組み立て・登録・module・build
- `GfxBackendV2` (sys/hal/gfx/gfx_hal2.h) は **`layout`・`decode` のほかの hook が必須** (使わない物は NOSYS を返す関数)。`a->be` は常に非 NULL。必須の hook は NULL を検べずに呼び、任意の 2 つは中核が NULL を検べる。`emit` は印を積まず、INVAL・NOSYS は何も積まなかった時だけ返す。`caps` は副作用なし。`release` は GPU の使用と写像が終わった後だけ。
- 登録 `gfx2_adapter_register(provider, flags)` は冪等 (同じ provider は同じ adapter)。拒む検査は全部、共有の状態を変える前に済ませる: abi、hook の非 NULL、module の表なら全 hook が module の .text の中 (組込みの表は検べない。kernel の .text の境界の記号は持たない — ユーザー判断 2026-11-10)、生きた adapter の表の差し替え。枠が無ければ FULL。
- 呼ぶのは provider の `display_provider_register_selected` (gfx_init のたび)。最初の 1 回だけ、選ばれていない Cirrus・PEGC・PC-98 も flags=0 で登録する。明示の指定だけの Trident・GeForce は、選ばれた時だけ。
- ACTIVE の付け替え `gfx2_adapter_activate`: 旧の ACTIVE を外し、装置を止めて (provider の `stop_before_detach`) head を切り離し、`gen` +1、別名を移す。停止の失敗は LOST_HELD で参照を保つ。別名を移せなければ付け替えを戻す。旧 adapter の面は残り、free・desc・lock は通る。
- LOST の adapter の再登録は、LOST_HELD なら `be->stop` が通った時だけ回復する。
- v2 の表の無い backend は provider の `software_ops` = `gfx2_v1_shim` (v1_shim.c): VRAM の面は NOSPC、check は NOSYS、fence は常に完了、表示の口は v1 の hook (§9-2)、EDID は NOSYS。
- `gfx2_adapter_unregister` (module の停止の道): adapter を LOST にし、表を `gfx2_lost_be` に替える (全 hook が STALE。kick・stop・release・gart_unbind は 0 で、解放の道を KEEP にしない。`fence_state` は未完了を全部失敗と報告)。停止を確かめられなければ IO を返す。
- 表示部品の V2 表は `gfx_module.c` が部品の RO 内にあることを、`gfx2_backend_check` が ABI と各 hook の text 内所属を確かめる。登録参照で表を保持し、`v2_mod` に部品の記録を設定する。
- module の大きさの上限は [容量の台帳](../../08_build.md#起動時に読む部品の大きさの上限と由来)。

## 12. 段の記号とファイル

I1 = 面の道、I2 = 描画の道、I3 = 表示の道。最終の像で強い実体に解決すべき記号の名簿は `tests/support/fixtures/gfx2_final/providers.txt`。

| 記号 | ファイル (sys/hal/gfx/v2/) | 記号 | ファイル |
|---|---|---|---|
| C1 | backend_reg.c | S1〜S11 | sw_fill・copy・rop・rop4・mono・hostdata・readback・stretch・ckey・alpha・line |
| C2 | format.c | M1・M2・M3 | sys/kern/mm/pgalloc_owner.inc・paging_gfx2.inc・sys/kern/exec/lease.c |
| C3 | fence.c | X1 | sys/kern/exec/exec_finish.inc |
| C4 | surface.c | Y1〜Y4 | sys/hal/gfx/sync/sync_cfg・gap・write・bind |
| C5・C6 | vram_heap.c・gart.c | T1・P1 | trident/present.c・pegc_v2.c と backend_pegc.c |
| C7 | lock.c | G1 | geforce/gf_v2_ops.c・gf_v2_preflight.c |
| C8 | check_op.c | G2・G10 | geforce/gf_v2_display.c・gf_v2_enum.c |
| C9 | submit.c・sw_table.c (今の前処理は plan_actual.c) | G4 | geforce/gf_v2_fence.c と accel_* の `*_emit` |
| C10・C11 | caps.c・enum.c | G5 | geforce/gf_v2_gart.c |
| C12・C13 | modeset.c・display.c と palette_state.c | G7・G8 | geforce/accel_rop3.c・accel_surface.c |
| C14 | v1_bridge.c | G9・G11 | geforce/gf_v2_alloc.c・gf_v2_life.c |
| C15 | owner_release.c | U1 | userland/lib/gfx/v2/color.c |
| C16・C17・C18 | v1_shim.c・map_audit.c・sysmem.c | D1 | assets/gfx/sync.cfg |

- 色鍵・α の GF の段 (G3・G6) は廃止 (§11-6-1)。
- 共通の TU (gfx/v2・gfx/sync・lease.c・paging・pgalloc) は PowerPC でも組む。pc98・x86 のヘッダと asm を増やさない (層の検査 `include_layers` が止める)。

### 12-1. 失敗と後の状態の共通の決まり
どの関数も「失敗では共有の状態を変えない (全部か無し)」が既定で、出力の引数も書かない。例外は各節に書いた次の物だけ:

- 装置や写像の後始末が失敗した物は KEEP と隔離の 1 つの道へ寄せる (§7-3)。
- unlock・lock の取り消しは、途中が失敗しても順を最後まで進めて IO。
- mode_set の装置の失敗は LOST (§9-3)、present の失敗は dirty を残す (§9-2)、`gfxsync_write_rows` の hook の失敗は書いた行が残る。
- 登録で隔離の owner・heap が取れなくても登録は成り立つ (§7-6・§8)。

## 13. 受入 → 試験

### 13-1. host の試験
libc 無しで各ファイルを直に組む。変異は製品の 1 行を変えて RED になること (変異の一覧の正は `tests/registry.toml` の `mutations`)。登録の spec は下の小見出しを指す。実 DMA・走査・割り込みの時刻は §13-3。

#### 13-1-1. 公開の型と KAPI
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_abi | 全公開の構造体の sizeof・offsetof が §4-1・§5-1・§7-1・§9-1 と一致 |
| gfx2_kapi_guard | 生成 wrapper の各ポインタに必要な長さぴったり・1B 不足・NULL を与え、不足では本体を呼ばない (gamma・palette・op の配列の長さを含む) |

#### 13-1-2. 形式と色
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_format | 565・1555・8888 の全値の往復、YUV (16,128,128)→黒・(235,128,128)→白・(81,90,240)→赤 ±2 |
| gfx2_format_id | fmt 0・11・0x40 → INVAL |
| gfx2_user_color | INDEX8 の最近色 (RGB の 2 乗の距離)、同じ距離は小さい番号 |

#### 13-1-3. sw の op
期待の画素は §3-3 の式から手で出した値。

| 検査 | 入力 | 期待 |
|---|---|---|
| gfx2_sw_fill | 4×4 INDEX8 全 0、(1,1,2,2) に 7 | 内側 4 画素だけ 7 |
| gfx2_sw_copy | 1 行 [0..7]、(0)→(2) 幅 6 | [0,1,0,1,2,3,4,5] |
| gfx2_sw_rop | ROP3 0x66 (S^D)、D=0x0F・S=0xFF / 0x5A (P^D)、mono P=0xAA の行 | 0xF0 / 交互に反転 |
| gfx2_sw_rop4 | mask 0xF0、前景 ROP 0xCC・背景 0x00 | 左 4 画素 = S、右 4 = 0 |
| gfx2_sw_mono | 0xA0・幅 3・fg=1・bg 透過 | [1,_,1] |
| gfx2_sw_hostdata | 2×2 の元、key=3 | key の画素だけ書かない |
| gfx2_sw_readback | 2×2 の面 | 同じ 4 画素・pitch どおり |
| gfx2_sw_stretch | 最近点 [10,20] 2→4 / 双線形 [10,20] 2→4 | [10,10,20,20] / [10,13,18,20] |
| gfx2_sw_ckey | src [1,2,1]・key 1、dst [9,9,9] | [9,2,9] |
| gfx2_sw_alpha | src 0x80404040 (premult)・dst 0xFF000000 | 0xFF404040 |
| gfx2_sw_line | (0,0)→(2,1) | (0,0)・(1,0) だけ |

#### 13-1-4. 能力と束の投入
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_caps_size | size 8 → 8 バイトだけ書く、size 3 → INVAL、size 300 → 256 バイト |
| gfx2_how | 全 op × 形式 × pool で、形だけの照会と実行の how が同じ |
| gfx2_batch_snapshot | ops[0] = READBACK で data を &ops[1] に向ける → ops[1] は元の内容で実行、done・fence は最後に書いた値 |
| gfx2_submit_scan | n=0 → 0・done=0、fence の出力が書けない → INVAL、走査 1 の 3 本目が INVAL → 何も実行しない、走査 2 の 3 本目で装置の失敗 → done=2 |
| gfx2_pattern | SET_PATTERN の前の PAT → INVAL。色パターン 0x12345678 を INDEX8 に → 0x78、565 に → 0x5678 |
| gfx2_unsupported | CPU から見えない面への SW を含む束 → NOSYS・done=0・何も実行しない。欄の誤りは INVAL |
| gfx2_backing_submit | 公開の FILL/READBACK の往復、別の AS は拒否、unregister の後は STALE |

#### 13-1-5. fence と喪失
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_fence_wrap | last_write=0xFFFFFFF0・last_read=0x10・completed=0xFFFFFFF8 → 書く前の待ちが 0x10 を待つ。0 は発行しない |
| gfx2_fence_failure | epoch の変化 → 未完了の書き先が LOST・lock が STALE・gen +1。保持した 2 つの失敗区間の番号の wait は STALE |
| gfx2_fence_order | `emit(f)` → `fence_emit(f)` の順、`issued` は成功の後だけ f。続く SW が f を待つ。emit が IO → `failed_upto = f`・書き先が LOST・`issued` 不変 |
| gfx2_cpu_end | VRAM の面の W で serialize 1・R で 0、DIRECT の別名の W で flush 1、SHADOW の別名の W で dirty が足され flush 0、SYSMEM・GART で 0 |
| gfx2_lost | LOST で backend の check を呼ばず、見える面は SW。固い LOST は mode_set で解けない |

#### 13-1-6. 面・heap・GART・写像
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_surface_state | §7-1 の表の全セル |
| gfx2_alloc_rollback | `be->alloc` が NOSPC → heap・表の空きが元のまま。pitch のあふれ → INVAL |
| gfx2_free_order | GART の free が unmap → `be->release` → unbind → unpin → 頁の解放の順。LOST_HELD では BUSY で何も呼ばない |
| gfx2_heap | init(0x1000, 0x10000) → alloc(0x1000, 0x1000) = 0x1000、alloc(0x100, 0x4000) = 0x4000 (頭の端数が空き)、全部 free → 1 区間。align 0・3、bytes 0、二重の free → INVAL。2047→2048 区間は成功、2049 は NOSPC で不変 |
| gfx2_gart_rollback | 3 頁目で頁が無い → 2 頁が返り NOSPC。bind の失敗 → pin・頁・表が元のまま |
| gfx2_gart_keep | unbind の失敗 → `gfx2_gart_free` が IO・pin と頁は不変、destroy が KEEP で BUSY、隔離の後も返さない |
| gfx2_gart_visible | 飛び飛びの 3 頁へ `map_va` 経由で正しく書く。別の AS の文脈では実の面の判定が NOSUPPORT (形だけの照会は AS に依らない) |
| gfx2_sysmem | 64×64 X888 → 連続の頁・中身 0・書いた値が READBACK で同じ・free で頁数が元へ。空きなし → NOSPC。回収で unmap が IO → KEEP |
| gfx2_map_rollback | 3 区間の 2 つ目で失敗 → 1 つ目も外れ、頁の持ち主は不変 |
| gfx2_discard | 未完了の FILL の後の DISCARD の lock が last_write を待つ |
| gfx2_staging_failure | 頁なし → NOSPC・IDLE。DISCARD の staging が全部 0。正常の unlock で頁数が元へ。unmap の IO → IO で頁を残す |
| gfx2_audit | lease と gfx2 の写像 → 両方の監査が 0。帯の PTE の書き換え・余分な PTE → gfx2 の監査だけ −1。lease の base が gfx2 の帯 → lease の監査が INVAL |
| gfx2_pin | pin の頁で free・transfer・reclaim が拒否、`ledger_transfer_pinned` だけ通る |
| gfx2_pin_limit | 255 回まで、256 回目は 0。pin 0 の頁を含む unpin、DEVICE の owner への移しは 0 で不変 |
| gfx2_paging_map | §7-4 の表の各 −1。2 つ目の PDE の PT が取れない → −2 で全部不変・取った PT は返る。unmap が空の PT をその場で返す場合も許し、破棄の後の owner と空き頁を照らす |

#### 13-1-7. AS の終了と隔離
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_owner_release | GPU が終わらない → GART の頁が隔離の owner へ移り 0。外せない → IO で AS を保つ。shell の面は fence の完了まで CLOSING |
| gfx2_detach_failure | unmap が失敗 → 写像と backing を残し IO。as を 0xCC で埋めても見回り・drain が読まない |
| gfx2_staging_release | DIRECT の別名を lock したまま終わる → staging の頁が返り、別名は IDLE で KEEP が無い |
| gfx2_quarantine_owner | 隔離の owner が取れない → 登録は 0・隔離は IO・頁は pin のまま。2 回目の登録で取り直す |

#### 13-1-8. 登録・module・shim
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_register_twice | 2 回の登録で adapter は 1 つ・gen と面は不変。PC-98 への切り替えで GF の ACTIVE が外れ gen+1、停止の成功なら旧面を返せる、失敗なら走査中・保留の面の参照を保つ。面の表が満杯なら NOSPC で旧写像を保つ |
| gfx2_module_abi | abi の違う表を拒む。`v2 = NULL` は shim で動く |
| gfx2_module_text | module の表は 1 つでも .text の外なら INVAL。組込みの表は abi と非 NULL だけ |
| gfx2_shim | SYSMEM の束が SW で終わり kick・emit が 0 回、fence は常に完了。unregister の後は `gfx2_lost_be` |
| gfx2_final_i1・i2・i3 | 名簿の記号が配布の ELF で強い定義に解決し、map 上で仮の実体の区間の外。弱い版・人工の強い仮の実体を落とす。写像の監査は診断の像だけ |

#### 13-1-9. 別名の面と v1 の橋
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_alias_owner | 画面の持ち主は sid を得て使える、他の AS は INVAL |
| gfx2_alias_update | gen+1・旧 sid が STALE・heap/GART/backend の呼び出しが 0 回。lock 中は BUSY で不変。free は INVAL |
| gfx2_rebind | lock した DIRECT の別名 → 旧 sid の unlock が STALE、staging の頁が持ち主へ返る。別の AS の写像もカーネルの CR3 で外す |
| gfx2_v1_direct | 古い表示の世代の発行を拒む (描画加速の設計 §8) |

#### 13-1-10. 表示 (flip・mode_set)
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_scan_release | mode_set 前の flip は INVAL で参照は不変。書込み前の拒否は不変、書込み後の未確定は両面を保持、反映の後に旧面だけ返る。復元の IO で参照を保つ |
| gfx2_quiesce | 待ちが TIMEOUT → mode_set は TIMEOUT、`be->mode_set` を呼ばず head・世代は不変 |
- 列挙の範囲・mode_set の途中の失敗・present の再送 (gfx2_enum_bounds・gfx2_modeset_failure・gfx2_present_retry) の期待は GFX_LIB2_D2。

#### 13-1-11. 同期層
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_sync_defaults | `assets/gfx/sync.cfg` を読ませる: `pegc` と Trident の行の全欄、`pci:10de:0221` → NOTFOUND と既定、ファイル無し、完全一致の優先、不正な区画 |
| gfx2_sync_package | 配布の像の `/etc/gfx/sync.cfg` の実バイトを読ませる |
| gfx2_sync_lock | DIRECT の別名の lock の va が gfx2 の帯の staging、書込み可の unlock で面の全体を書く。READONLY は (DISCARD を併用しても) 書き戻さない。SHADOW・VRAM の別名は INVAL |
| gfx2_sync_publish | DIRECT → SHADOW → NULL と publish し直すと、lock・判定・present が同じ答えに変わる |
| trident_sync | 世代の更新で NULL → unbind → bind → publish、失敗の後は ctx と世代を消す。override の不正値で旧値保持、clear で bind の値 |
- 間隔・bind・行の範囲・行の書き読み (gfx2_sync_gap・bind・bounds・rows) の期待は §10。

#### 13-1-12. GeForce
| 検査 | 入力 → 観測 |
|---|---|
| gfx2_gf_ring | 256 件未完了 → 257 件目で kick と最古の wait、上書きしない。wait が TIMEOUT → 束が失敗し LOST |
| gfx2_gf_page_table | §11-6-2: 見出し・PTE・RAMHT の値、pause と resume が 1 回ずつ。bind は 0・4・5・7 頁目、空いた所は小さい隙間から。3 頁目の書きの失敗 → 書いた分が 0・記録不変。range は 1 つの bind の中だけ。epoch の変化 → range が ERANGE・bind が IO、もう一度 start で PTE が全部戻る |
| gfx2_gf_range | `range_q` 未設定は EINVAL。bind 済みの [0,8KB) は 0、[4KB,12KB) とあふれは ERANGE。GART への FILL は HW にしない。VRAM の面は不変 |
| gfx2_gf_rop3 | mono の 565 → §11-6-1 の順と値。INDEX8 の色 → 0x0400 から 16 語 (color[0..3] が 1 語目の下位から)。32bpp → 何も積まず EUNSUPPORTED。mono 8B {0x80,0,0,0,0,0,0,0x01} → 0x80・0x01000000 |
| gfx2_gf_channel | v2 の色パターンの後の v1 の塗りで、パターンは MONO・全 1。emit の失敗でも戻しを積む |
| gfx2_gf_keep | `GF3_ALU_KEEP` は ROP・パターンを 1 つも積まず色と矩形だけ。0〜15 は不変 |
| gfx2_gf_readback | 別名の読み戻しが今の予約を毎回引く (解放の直後は IO・packet 0)。出力の余白は不変、期限切れは TIMEOUT |
| gfx2_gf_start | epoch の変化 → 輪が空・`failed_upto` が輪の最新・range → gart の順・`lost` 0。層 3 が ready でない → `lost` 1 で gart は 0 回 |
| gfx2_gf_stop | drain が通る → 0・`failed` は 0 回。輪 3 件 → idle → completed が最新・failed_upto 0、続く新しい epoch の start でも 0。drain の期限切れ → `failed` 1 回、OFF なら 0・でなければ IO |
| gfx2_gf_home | v1 の走査の上に v2 の mode_set → home に v1 の値。別名の mode_set → 層 4 に home の値。v2 の失敗 → 写さない |
| gfx2_gf_flip | 結びのある head は BUSY、mode_set 前は INVAL。書込み前の期限切れは未発行、書込み後の読み戻しの失敗は AGAIN。vblank の後に旧 sid を 1 度だけ返す |
| gfx2_gf_palette | 565 の間の公開の palette は NOSYS (session の色は残る)、INDEX8 の mode_set で入れ直す。両 head の LUT を照らす |
| gfx2_gf_scan | v2 の予約の front では v1 の `selected_front` と通知の回数が不変、v1 の予約なら更新 |
| gfx2_gf_connector | ANALOG・TMDS の組 → 両方 DVI_I、digital の bit で ON と OFF。無応答は UNKNOWN。TV は sense の値 |
| gfx2_gf_modes | head_mask に入る接続の mode だけ、形式で絞る。refresh_mhz は 640×480 で 59940 |

### 13-2. NP21/W (PEGC)
- ゲスト試験 `gfx2_i1` (確保 → 写像 → lock 中の監査 → 終了時の回収)・`gfx2_i2` (混在の描画・fence)・`gfx2_i3` (列挙・全画面の出入り)。手順は `tools/guest_tests.txt`。GX へ移した後の i2 の画素の照合は GFX_LIB2_D8 の M2c-6。
- 起動の自己検査 `gfx2_map_selftest` (kdebug): F8000000 に張り、アプリの文脈から読め、外した後に PTE が 0 (PT は返済み可)、AS の破棄の後の owner と空き頁数が戻ること。
- 監査との共存: v2 の面を lock して写像を持つ間に監査を回し、KDEBUG=1 で `audit_fail` が増えないこと。
- fence の判定は、その回に発行した番号が完了し失敗区間に入らないこと (`failed_upto` の絶対の 0 は見ない。累積の値なので)。
- ゲスト試験の CI への登録 (gfx2_guest_i1〜i3) は、エミュレータの試行を証拠として読む runner が無いので未登録 (§14)。

### 13-3. 実機 (Ra266、GeForce 6200・Trident)
- GF: `gfx2_rh` と i1〜i3。op ごとに hw と sw の READBACK を比べる (exact は一致、他は §3-3 の差)、GART ↔ VRAM の写しを 16 頁以上で、混在の束、走査中の面の free の後に表示が乱れないこと。
- GF の表示: v2 の面への mode_set (640×480・800×600 の INDEX8・565・X888)、全画面を抜けた後の gshell の画面と色、vblank の flip、565 の後の INDEX8 の palette、接続の状態。
- Trident: sync.cfg の既定で欠けが 0、sync.cfg が無くても動く。
- 結果は票 TASK_HAL_V2 §3 (2026-11-12 に i1〜i3・rh が GeForce・Trident とも PASS)。固い LOST は故障の注入が要るので未確認。

## 14. 決定と残り

ユーザー決定・判断 (色・能力・fence・列挙・PEGC・「AとC」の原文は票 TASK_HAL_V2 §0):

| 日付 | 決定 | 節 |
|---|---|---|
| 2026-11-10 | 「推奨で良い」: LOST の後は自動の回復をしない。組込みの表の kernel .text の検査と、束の入れ子の旗は持たない | §6-3・§11-7・§5-3 |
| 2026-11-11 | 「directx9cの段階でそういう仕様であればそれで」: DIRECT の別名の lock を許す | §7-1 |
| 2026-11-11 | GF の色鍵の COPY と α は今は sw、HW は後で 3D で | §11-6-1 |
| 2026-11-11 | 固い LOST は再起動で戻す | §6-3 |

残り:
- GF の色鍵・α・拡大の HW 化は 3D (curie 0x4497、X/nv40_exa.c が手本) の別設計。
- MONO・HOSTDATA の非同期化は後の最適化 (今は層 3 の同期の口で完了を待つ)。
- gfx2_guest_i1〜i3 の登録には、同じ SHA の媒体・起動・証拠を結ぶ runner が要る (観測: i1 = 自己検査 1 回と終了後の増分 0、i2 = 混在の画素、i3 = 列挙、v1 の DISPLAY の lease 中も同じ持ち主の束は通る、gshell の復元)。台本の全文は畳む前の版の「PEGC 台本と登録までの段」。
- 小さな不具合: GF の caps が HW の STRETCH を広告するが、`gf_v2_scale_registered` に登録した形式が無く実際は SW。登録が無い間は `caps2d_hw` から外す (gf_v2_ops.c の `caps`)。
- 同時出力へ広げる時に直す所: ACTIVE を 1 個にする決まり (§9-1) と `gfx2_adapter_activate`、head 系の口の NOSYS、同期層の表。
