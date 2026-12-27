# 表示の HAL の口と 3D (1 冊目: HAL の形・土台・段)

> 状態: **確定 (2026-12-27)**。起草 fable、レビュー Opus・sol、採否 Opus、確定 PM。G0 のほかは組んでも動かしてもいない。行数は見込み。
2 冊目は [GFX3D_RECORDS.md](GFX3D_RECORDS.md) (以下「3d」): 公開のヘッダの全文、記録の意味、GeForce 6200 と Rage 128 Pro への訳、ライブラリの範囲。
対象の木は段 G0 が入った物。**組んでいない、動かしていない。** 決定の元: U86・U151・U152・U155・U156・U161・U162。
略号: V = sys/hal/gfx/v2、GF/ = sys/dev/video/geforce、R/ = sys/dev/video/rage128、GAP = GeForce の足りない物 31 件の番号。OS32 のソースはファイルと関数の名で指す。

## 1. 結論

1. hook は `layout` の 1 本だけ足す (任意)。3D・MPEG・合成・動画・装置の値は、今の `check`・`emit`・`readback` に `struct gfx2_exec` の欄 `ext` を 1 つ足して運ぶ。KAPI は `gfx2_surface_create_ex` の 1 本だけ足す (v120 → v121)。`GFX2_Caps` と `GFX2_VideoOverlaySet` が大きくなるので、ABI の世代を 7 → 8 に上げる。
2. 3D は**束 (拡張 43) でまとめて渡す**。中核が束を 1 回だけ写し、sid を参照の表に直し、後端の `check` と `emit` を**束につき 1 回ずつ**呼ぶ。束の頭と終わりの hook は無い。
3. **途中で断らない。** 断りは全部 `check` で出る。`emit` が返すのは 0 か IO (LOST) だけ。
4. 土台は「変換済みの頂点 + 固定の状態」(D3D7 の TLVERTEX と同じ並び)。Rage 128 はこれしか受けない。GeForce は決まった頂点・fragment プログラムで同じ絵を出し、その上にプログラム・16 枚の texture・4 枚の描き先・MSAA・query を載せる。
5. 座標変換・照明・切り落とし・CPU の描き手は、ライブラリ libos32g3d (両機種で同じソース)。カーネルは整数だけ。
6. 3D は MMX Pentium 以上と PowerPC だけ。HAL が確かめる (`arch_cpu_3d_ok`)。
7. 消す: `tiled_surface_hw`・`reserved_3d_hw`・V/reserved_caps.*、GeForce の届かない 3 種と呼び手の無い関数。診断だけが使う物は残す。
8. G0 (画面の裏を VRAM に置く、面の作成と lock の小さい直し、文字の色の書式) は**済み**。

**PM の決め** (反映済み): PLL の関門を外す / 全画面は画面の裏があっても flip を通す / 面の中身は LE / Rage の 3D は 4 段 / 消す範囲は上の 7。

## 2. 設計の決まり

- **語の並び**: 面の中身 (画素・頂点・index・プログラム) は全機種で LE。記録の中の語は CPU の並び。入れ替えるのは送る所の 1 か所で、二重に入れ替えない (3d §2.2)。
- **束の外に状態を持たない。** 残るのは query の結果 (持ち主 1 語つき) と装置の値 (終了で書き戻す) だけ。
- **能力は実際の道から答える。** `gfx2_ext_caps` の `hw` = 石にある、`now_hw` = 今の adapter で通る形がある、`now_sw` = SW で同じ事ができる。実際に通るかは束の `check` = 1 か `gfx2_check_actual`。`gfx2_check_op` は形だけの目安で、選ぶ判断に使わない。
- **CAPS は段ごとに点ける。** 機能の段が入るまで、その欄は 0 のまま。
- 並行・悪意・番号の一周・装置の故障に備えない (POLICY_DEV §10)。検査は足さない (U156)。消した物を見ていた検査は外し、期待が変わる物だけ直す。

## 3. HAL の中の形 (段 C1 が宣言を全部置く)

### 3.1 sys/hal/gfx/gfx_hal2.h
```c
struct gfx2_surf_layout;
/* GfxBackendV2 の末尾に足す。ほかの hook と違い NULL を許す (= 線形、中核の今の式)。注記もそう直す */
    int (*layout)(void *, const struct gfx2_surf *, struct gfx2_surf_layout *);  /* 副作用なし。0・INVAL・NOSYS */
    u32 gart_pfn_limit;                   /* GART の頁の物理の上限 (頁の番号)。0 = 制限なし */
    u32 vram_map_attr;                    /* VRAM を利用者へ写す時の PTE_PCD・PTE_PWT。0 = カーネルの写像から写す */
#define GFX_HAL2_ABI 2
/* emit の注記: ext の時は 0 か IO だけを返す。fence_wait の注記: 未 kick の命令は後端がこの中で送り出す */
```
`heap_range` の形は変えない。

### 3.2 V/gfx2_int.h
```c
#define GFX2_REF_CPU 4u                   /* access の bit。中核が emit の前に CPU で読める所まで待つ */
struct gfx2_surf_layout {                 /* 公開の GFX2_SurfaceLayout + align */
    u32 bytes, face_bytes, levels, flags; GFX2_SurfaceLevel level[13]; u32 align; };
/* struct gfx2_surf に足す (usage の隣)。作成の時だけ書く。古い作成は d = levels = samples = 1、shape = 0 */
    u16 d; u8 shape, levels, samples, raw;
/* struct gfx2_adapter に足す */
    u32 query_owner[32]; u32 prop_owner, prop_dirty; i32 prop_saved[9]; u32 prop_head;
struct gfx2_ext_ref { struct gfx2_surf *s; u32 access; /* GFX2_CPU_R | GFX2_CPU_W | GFX2_REF_CPU */
    const u8 *kva; const u32 *pfn; };     /* GFX2_REF_CPU の時だけ、どちらか片方 */
int  gfx2_surf_new_ex(struct gfx2_adapter *, const GFX2_SurfaceSpec *, u32 owner, struct gfx2_surf **, struct gfx2_surf_layout *);
int  gfx2_surf_layout(struct gfx2_adapter *, const struct gfx2_surf *, struct gfx2_surf_layout *);
int  gfx2_fence_commit_refs(struct gfx2_adapter *, u32 f, const struct gfx2_ext_ref *, u32 n);
void gfx2_fence_commit_fail_refs(struct gfx2_adapter *, u32 f, const struct gfx2_ext_ref *, u32 n, int rc);
void gfx2_ext_owner_exit(u32 owner);      /* query の返却と装置の値の書き戻し */
```

### 3.3 V/gfx2_sw.h と新しい V/gfx2_3d.h
```c
/* struct gfx2_exec に 1 欄。非 NULL の時 op は NULL で、後端は op より先にこれを見る */
    const struct gfx2_ext *ext;
struct gfx2_ext {
    const GFX2_ExtHeader *rec;            /* カーネルに写した記録。43 の時は束の全体 */
    u32 bytes;
    const struct gfx2_ext_ref *ref; u32 nref;
};
/* 写した記録の中の sid の欄は「ref の番号 + 1」に書き換えてある。0 = 無し */
```
```c
/* V/gfx2_3d.h: 全部 static inline (部品の import を増やさない) */
struct gfx2_3d_state {                    /* NULL は既定 (全部 0 の記録と同じ意味) */
    const GFX2_3dTarget *target; const GFX2_3dRaster *raster; const GFX2_3dVertex *vertex;
    const GFX2_3dTexture *tex[16]; const GFX2_3dProgram *program[2];
    const GFX2_3dDepthStencil *depth; const GFX2_3dBlend *blend; };
static inline const GFX2_ExtHeader *gfx2_ext_next(const struct gfx2_ext *x, const GFX2_ExtHeader *p);   /* p = NULL で最初。無ければ NULL */
static inline void gfx2_3d_apply(struct gfx2_3d_state *, const GFX2_ExtHeader *);   /* 33〜36・38 (op 0)・40・41 を差し替える */
static inline struct gfx2_surf *gfx2_ext_surf(const struct gfx2_ext *x, u32 index) { return index ? x->ref[index - 1].s : 0; }
static inline u32 gfx2_ext_index(const struct gfx2_ext_ref *r, u32 off, u32 bits);  /* LE の 16・32 bit。kva か、頁ごとに P2V(pfn) */
```
中核の検査と 2 つの後端が、同じ `gfx2_3d_state` を自分で 1 つ持って束をなめる。

描く範囲の inline 2 本 (本体は C3a が書き、G2・R8a が使う):
```c
static inline void gfx2_3d_ref_size(const struct gfx2_ext *x, const GFX2_3dRef *r, u32 *w, u32 *h);   /* その段の画素の大きさ。max(s->w >> level, 1)・max(s->h >> level, 1) */
static inline int gfx2_3d_rect(const struct gfx2_ext *x, const struct gfx2_3d_state *st, int clear, struct gfx2_rect *out);   /* 32・39 が描く範囲。1 = out に入れた、0 = 空 */
```
- `gfx2_3d_rect`: 描き先の大きさ W・H は `ncolor ? color[0] : depth` の `gfx2_3d_ref_size`。`x0 = y0 = 0、x1 = W、y1 = H` から始め、`clear` = 0 で `vw` ≠ 0 なら viewport、`GFX2_RS_SCISSOR` なら scissor の順に `x0 = max(x0, px); x1 = min(x1, (i64)px + pw)` (y も同じ) で狭める。計算は符号つき 64 bit。`x1 > x0 && y1 > y0` の時だけ 1。`st->raster` が NULL なら全体。`vw` ≠ 0 で `vh` = 0 は空。
- 写しの 33 は書き換えない。**描く範囲は viewport ∩ scissor ∩ 描き先、CLEAR は scissor ∩ 描き先**。後端は 32・39 を積む所で毎回これを呼び、0 ならその記録を飛ばす (断らない)。
- `gfx2_3d_apply`: 35 は `sid` = 0 なら `tex[unit]` を NULL に戻す。ほかは記録へのポインタを入れるだけ。38 は op 0 だけ。

### 3.4 そのほか
| 置き場 | 物 |
|---|---|
| sys/arch/x86/arch_cpu.h | `static inline int arch_cpu_3d_ok(void)` = `arch_cpu_pentium_or_later() && arch_cpu_has_mmx()`、`static inline void arch_dma_flush(void *va, u32 bytes, int to_device) {}` |
| sys/arch/ppc/arch_cpu.h・dma_cache.c | `arch_cpu_3d_ok` = 1、`void arch_dma_flush(void *, u32, int)` = `ppc_dma_sync(va, bytes, to_device ? DMA_PREWRITE : DMA_PREREAD)` |
| V/layer_private.h | `layer_video_params` に `u32 key_mode, key`、`layer_candidate` に `struct gfx2_surf *frame[3]` (借りた面。`video` と片方だけ) |
| V/surface.c | `gfx2_surface_create_ex` の仮の実体 (NOSYS)。C2 が本物に替える。`gfx2_ext_owner_exit` の実体は、呼び手と一緒に C3b が置く (C1 は宣言だけ)。`gfx2_owner_release` の頭で呼び、全部の adapter の `query_owner[]` のうち持ち主が同じ物を 0 に戻す。装置の値の書き戻しは C5a が足す。V/a0_weak.c は試験だけの物なので足さない |

## 4. 中核の動き

### 4.1 束 (V/ext_list.c、新。C3a = 1〜4、C3b = 5〜8)
`int gfx2_ext_list(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *cmd);` を `gfx2_extended_for` から呼ぶ。`command_bytes` の一致の検査は 43 だけ外し、頭の長さ (12 〜 65536、4 の倍数) を見る。
1. `arch_cpu_3d_ok()` が 0、または `caps.tier3d_now` が 0 → `check` = 1 なら HOW_NOSUPPORT、ほかは NOSYS。
2. **1 回だけ取る**: `kmalloc(bytes + 128 × sizeof(struct gfx2_ext_ref))`。取れなければ NOSPC。束を写し、頭を見直す。以後ユーザーの番地に触るのは query の `out` だけ。
3. 記録をなめる: 長さ・番号・列挙・範囲 (3d §2.2)、面を引く (`gfx2_surf_get`)、同じ面は同じ番号、access を足す、写しの sid を番号 + 1 に替える。別々の面が 128 を超えたら INVAL。access: texture・頂点・fragment・COPY の元 = R、描き先・COPY の先・6 の dst = W、index と「CPU で並べ替える COPY の元」= R | REF_CPU。
4. REF_CPU の面が同じ束で W なら INVAL (束を分ける)。`gfx2_cpu_begin(R)` で待ち、`kva` か `pfn` を埋め、index の最大の番号を出して頂点の範囲を確かめる。
5. `be->check(ctx, &ex)` を 1 回。0 でなければそのまま返す (`check` = 1 なら NOSYS → HOW_NOSUPPORT、0 → HOW_HW)。
6. op 2 (結果) だけの束: `wait` なら `gfx2_fence_wait_k(issued)`。記録ごとに 12 byte を `be->readback(ctx, &ex, buf)` がまとめて書き、中核が `out` へ写す。ここで終わり。
7. `gfx2_fence_reserve` → `be->emit` 1 回 → 0 なら `gfx2_fence_commit_refs`、違えば `commit_fail_refs` で IO → `be->kick`。**W の面は last_write、R の面は last_read に、この 1 つの番号を付ける** (失敗の時も付ける)。lock・free・終了は今の待ちのままで正しくなる。
8. 解放。query を始めた id の持ち主を書く。描き先が画面の裏の後ろの面である事は無い (TARGET は別に作る)。

- 1 の前に頭の 12 byte を写し、`check` > 1 は INVAL。`check` = 1 でも INVAL・STALE・BUSY・NOSPC はその番号で返す。HOW に直すのは NOSYS (→ HOW_NOSUPPORT、中核の NOSYS も) と 0 (→ HOW_HW) だけ。
- C5b まで、束の中の 6 は「ほかの番号」で INVAL (単独の 6 は今の NOSYS のまま)。6 の可変長・`dst` = W・`GFX2_VideoFrame` の sid の付け替えは C5b が ext_list.c に足す。
- なめるのは 2 回。1 回目 = 記録ごとの検査・面を引く・sid の付け替え・access。2 回目 (4 の待ちの後) = 影を `gfx2_3d_apply` で進めながら、32・39 の所で記録どうしの関係を確かめる。最初に当たった記録の番号を返す。記録が 0 個・状態だけの束も同じ道を通る。
- 面の検査の順: `gfx2_surf_get` の番号のまま → 別の adapter・別名 (`GFX2_SF_ALIAS`) は INVAL → `display_busy`・`layer_raw_busy`・LOCKED は BUSY → IDLE でなければ STALE。同じ面が R と W の両方なら access は R | W で、fence は両方に付ける。
- REF_CPU を付けるのは、index の面と「元が GART で先が RAW の COPY」の元。待ちは `gfx2_cpu_begin(s, GFX2_CPU_R, 1000000)` で、失敗はその番号のまま。SYSMEM は `kva`、GART は `gfx2_gart_pfns`。
- 6 の結果の束: 42 は 32 個まで (越えたら INVAL)。`readback` の `buf` は参照の表の場所を使う。`out` は 1 回目に `check_caller_write_range` で見て、`copy_to_caller` で書く。`wait` が 1 つでも 1 なら 1 回待つ。`check` = 1 の束は待ち・`readback`・持ち主の書きをしない。
- 7: `gfx2_fence_reserve` が 0 なら STALE。`kick` の失敗は submit.c と同じく `gfx2_fence_commit_fail` で IO。
- 能力 (C3b、extended.c): `gfx2_ext_caps(43)` は `hw` = `caps.tier3d_hw` ≠ 0、`now_hw` = `tier3d_now` ≠ 0 かつ `arch_cpu_3d_ok()`、`now_sw` = `arch_cpu_3d_ok()`、`exact` = 0。code 8 と 32〜42 は INVAL。`GFX2_3D_CAP(use, fmt)`: `use` は BUFFER・V1 を除く用途の bit で 0 でない、`fmt` は 1〜10 か 0x40〜0x4a (違えば INVAL)。VRAM・2D・64×64・d = levels = samples = 1 の仮の面で `gfx2_surf_layout` が 0 なら `hw`・`now_hw` は 43 と同じ値、NOSYS なら全部 0 で 0 を返す。`now_sw`・`exact` は 0。

`gfx2_emit_hw` の今の道 (2D) は変えない。拡張 2・7・9 も `ext` で渡すが、束でなく単独で、参照の表は 6 個までをスタックに置く (C5a)。

### 4.2 面 (V/surface.c、C2)
- `gfx2_surf_new` は spec を作って `gfx2_surf_new_ex` を呼ぶ 1 行になる。検査: 形・段・標本・用途・置き場の組、`TARGET` は VRAM だけ、`BUFFER` は fmt・w・h・d が 0 で bytes ≥ 1、`zero[]` は 0。
- **形式 0x40 以降と、2D でない・段 2 以上・多標本・tiling・TARGET・BUFFER は `layout` で決める** (`fmt_surface` を見ない)。`layout` が NULL の後端では、BUFFER と SYSMEM の線形だけ通し、ほかは NOSYS。今までの形は今の線形の式のまま。
- 中核は `layout` の答えの各段と全体の積・和を 64 bit で確かめ (`off + slice_bytes × 枚 ≤ bytes`)、`align` と頁の大きい方で heap から取る。`raw` を控える。`level[]` は控えず、要る時に `gfx2_surf_layout` で計算し直す (副作用が無いので同じ答え)。
- 失敗は**最初の番号のまま**返す (map・alloc・kva を NOSPC に潰さない)。解放の失敗は今の KEEP の道。sid と layout の 2 つの出力は、書ける事を先に見てからまとめて書く。
- 面の番号が尽きた時も、VRAM と同じく `gfx2_fence_query` を 1 回だけ呼んで探し直す。
- `raw` の面: `gfx2_lock`・2D の全部の op・flip・mode の設定は NOSYS (`gfx2_prepare_actual`・`gfx2_lock`・`gfx2_flip`・`gfx2_mode_set` の頭)。2D の形式の表に無い形式 (0x40〜) の op も今までどおり INVAL。
- **中核の線形の式**を使う面は 2 つ: `layout` が NULL の後端の BUFFER (置き場は 3 つとも) と、**SYSMEM の面の全部** (後端に `layout` があっても呼ばない)。SYSMEM の多標本・`tiling` = 1・YUY2・UYVY は NOSYS。
- BUFFER: `levels = 1`、`level[0] = {off 0, pitch = bytes, slice_bytes = bytes}`、`bytes = spec.bytes`、`face_bytes = flags = 0`。丸めない。`s->pitch` = bytes、`s->w・h・d・fmt` は 0 (lock の pitch は bytes、2D の op は clip が空で何もしない)。大きさの上限は無く、取れなければ NOSPC。後端の `layout` が BUFFER に答えた時は `bytes` (spec.bytes 以上) と `align` だけを採り、`level[0]` は中核が同じ形に埋める。
- ほかの形。`A = caps.pitch_align`、`bw` = 圧縮なら 4・ほかは 1、`B` = 1 画素 (圧縮は 1 block) の byte:
```c
for (i = 0, T = 0; i < levels; i++) {
    wi = max(w >> i, 1); hi = max(h >> i, 1); di = shape == VOLUME ? max(d >> i, 1) : 1;
    P = align_up((wi + bw - 1) / bw * B, A);       /* 段ごとに、縮めた幅から。圧縮は block の行 */
    level[i] = {off = T, pitch = P, slice_bytes = P * ((hi + bw - 1) / bw)};  T += slice_bytes * di; }
face_bytes = shape == CUBE ? T : 0;  bytes = shape == CUBE ? 6 * T : T;  flags = 0;
```
- 段と段・面と面の間は詰める。2D・1 段は今の式と同じ値。`B` は 1〜8 が今の cpp、0x40 以降は surface.c の中の表 (Z16 2、Z24S8 4、ARGB4444 2、AL88 2、DXT1 8、DXT3・DXT5 16、RGBA16F 8、RGBA32F 16、R32F 4、GR16 4)。`gfx2_fmt_info` には足さない。
- `s->pitch` = `level[0].pitch`、`s->bytes` = `bytes`。lock は面の全体を写し、pitch は段 0。2D の op が見るのは段 0 (面 0・枚 0)。`level[]` の使わない所は 0。`gfx2_surf_layout` は、別名と今までの形の面には 1 段 (`{0, s->pitch, s->pitch × s->h}`) を答える。
- 溢れ: 積と和を 64 bit で持ち、`bytes` が 32 bit を越えたら INVAL。後端の答えの確かめは、段 i が `off + slice_bytes × di ≤ (CUBE なら face_bytes、ほかは bytes)`、CUBE は `face_bytes × 6 ≤ bytes`。`max_w`・`max_h`・`max_pitch` を見るのは今までの形の VRAM・GART だけ。中核の式の VRAM の align は今の式。
- 引数の形 (INVAL): shape 0〜3、pool 1〜3、usage は定義のある bit だけ (V1 は不可)、samples は 1・2・4、tiling は 0・1、levels は 1〜13 で `max(w, h, VOLUME ? d : 1) >> (levels − 1) ≥ 1`、2D・CUBE は d = 1、CUBE は w = h。BUFFER は shape と usage が両方 BUFFER (usage はそれだけ) で levels = samples = 1・tiling = 0。BUFFER でなければ w・h・d ≥ 1、fmt は 1〜10 か 0x40〜0x4a、bytes は見ない。
- 検査の順: 呼び手 → `a`・`spec`・`sid`・`layout` が NULL (INVAL) → ACTIVE でない (NOSYS) → 引数の形 (INVAL) → この後端で作れない (NOSYS) → 並びの溢れ (INVAL) → GART の呼び手 (INVAL) → 番号 (NOSPC) → 確保。並びは番号を取る前に、スタックの仮の `struct gfx2_surf` で出す。
- `GFX2_3D_CAP(use, fmt)` は、64×64・1 段の仮の面で `layout` を呼んだ答え。

### 4.3 GART の掃き (H3)
写像は cache の効くまま。掃くのは 2 か所だけ:
- `gfx2_cpu_end`: GART で W → 全部の頁を `arch_dma_flush(P2V(頁), 4096, 1)`。早い return の前に置く。
- `gfx2_cpu_begin`: fence を待った後、GART なら (W だけでも) `arch_dma_flush(…, 0)`。
lock 中の面は束に渡せない (BUSY) ので、装置が読む前に必ず前者が、CPU が読む前に必ず後者が走る。束の検査と 2D の `run_one` には足さない。

### 4.4 重ね合わせ (C4a・C4b)
アプリの口は今の OVERLAY_SET・OFF。見え方は道に依らず同じ: 箱の中に動画、カーソルはその上、`key_mode` = 1 なら画面の裏の画素が `key` の所だけ動画。

| 道 | 選ぶ条件 | 動き |
|---|---|---|
| 装置の層 | `layer_io.check` が HW (Rage の OV0) | 面を `frame[]` で借りて番地を渡す |
| 描いて写す | 後端の `check` が `ext` = OVERLAY_SET の記録で 0 (GF: G9b) | 画面の裏を front に写した後に、動画を front へ `emit` |
| CPU | ほか | 今のまま (写しを取り、帯ごとに重ねる) |

- 選ぶ関数は 1 つ: `int overlay_route(struct layer_head *, const GFX2_VideoOverlaySet *, const struct video_plan *, u32 *how)`。SET・`check` = 1・caps・下の描き直しが同じ物を呼ぶ。後端に渡す参照は 0〜2 = 平面、3 = front (W)、4 = 画面の裏の後ろの面 (R、鍵を読む)。**鍵は裏から読む**ので、front を読みながら書かない。
- 借りる: 平面ごとに `gfx2_scan_ref_get`。借りている面への upload・lock は BUSY、free は CLOSING で待つ (今の scan_ref の決まりのまま)。
- 戻る時: SET が 0 で返ったら、前の面はもう使っていない。装置の層は後端の `display` が反映を待ってから返し、描いて写す道は写しの fence を面に付けるので lock が待つ。アプリは 2 枚を交互に使える。候補が失敗したら前の面と表示はそのまま。
- 番地だけの更新: 箱・元の矩形・filter・鍵・形式・pitch・大きさが前と同じで、道が同じ時だけ。止める・下を塗り直す・全部の fence を待つ、を飛ばして `display` だけ呼ぶ。
- SW に落ちる時 (SW のカーソルと重なる等): 落とす前に、平面を READBACK の帯で `video_snapshot` へ写す。取れなければ SET を断り、前の表示を残す。
- park・unpark・持ち主の終了は、今の `overlay_drop` の中で借りた面を返す。

### 4.5 flip (H4)
**今の作りを残す**: `gfx2_surf_quiesce` で描き終わりを待ってから `be->flip`。発行を後回しにすると、次の呼び出しが無いアプリの最後の 1 枚が出ない。変えるのは次の 3 つ:
- 画面の裏があっても、`gfx_fullscreen_owner()` が真なら通す。WM の下は BUSY のまま。SW の層か動画が見えている時は BUSY。
- 切り替えが済んだら (`gfx2_flip_poll`)、裏の全体を dirty にする。次の present が新しい front へ全部を写す。切り替え待ちの間の present は BUSY。
- head 1 の戻し: v1 の別名が無い head は `be->mode_set(ctx, head, 0, NULL, NULL)` で消し、0 なら走査の参照を外す。GF の `gf_v2_mode_set` は「head 1・mask 0・NULL」をその head だけ止める物として受ける。

## 5. 土台の段 H1〜H3 (この節だけで書ける)

### 5.1 H1 — 道と答えを揃える
1. **画面外の VRAM の面に帯の道** (V/plan_actual.c `gfx2_plan_route`)。画面の裏でない面で (a) mask を後端が受けず CPU でも触れない時 (b) `gfx2_check_exec` の答えが NOSUPPORT の時、次が真なら `route = ROUTE_BAND; how = GFX2_HOW_SW; return 0;`:
```c
static bool band_surface(const struct gfx2_exec *e)   /* どちらかが VRAM で、両方が 2D の形式 */
{
    return ((e->dst && e->dst->pool == GFX2_POOL_VRAM) || (e->src && e->src->pool == GFX2_POOL_VRAM)) &&
           (!e->dst || (e->dv.fmt >= GFX2_FMT_INDEX8 && e->dv.fmt <= GFX2_FMT_L8)) &&
           (!e->src || (e->sv.fmt >= GFX2_FMT_INDEX8 && e->sv.fmt <= GFX2_FMT_L8));
}
```
   先は今ある `gfx2_plan_band` が転送を確かめ、できなければ NOSUPPORT に戻す。`run_one` の ROUTE_BAND は画面の裏でない面も受けるので直さない。これで HW に無い命令が 1 つ混ざっても束の全部が出る。
2. **抜けのある描画を行ごとに送らない** (`gfx2_plan_band`)。先が VRAM (画面の裏なら `binding.backing` がある) で、`p->dense` が 0、`p->get[2]` が 0、op が LINE でない時、`p->get[2] = surface_edge(e->dst, 0); p->dense = 1;`。先を帯で読み、重ねて、帯で書く。鍵つき COPY・背景が透明な MONO がこれに入る。
   DRAW への LINE・ROP4・透明 MONO は帯に回す前に `gfx2_plan_draw_hw` でカードに聞き、受けた時は clip 全体を dirty にする。鍵つき HOSTDATA は `gfx2_plan_route` の ROUTE_SYNC の枝で、SRCKEY があり `binding->backing` がある時だけ ROUTE_BAND にする。裏が RAM の時は今のまま。
3. **重なる行をまとめる** (V/layer_present.c `layer_present`)。SW の層が当たる行は 1 行ずつでなく、続けて当たる行を `h->row_bytes / (r->w × h->cpp)` 行まで 1 回の `rows` で読み、行ごとに重ねて `front_row`。`repaint` と同じ形。`h->row` は 16 KiB 以上あるので大きさは変えない。
4. **cirrus・trident の答え**: sys/include/display_provider.h に `u32 native_hw;` (GFX2_CAP2D の bit)。sys/platform/pc98/gfx_selector.c で cirrus = FILL・COPY、trident = FILL・COPY・LINE。V/caps.c の `gfx2_caps` で `c.caps2d_hw |= a->provider ? a->provider->native_hw : 0;`。
5. **of_fb の色数**: `shim_caps` の `palette_entries = 0` の行を消す (`gfx2_caps_from_v1` の 256 が残る)。
6. **heap を作り直さない** (V/backend_reg.c `adapter_heap_init`): その adapter の、別名でない VRAM の面が FREE 以外で残っていれば何もせず返る。
7. カーソルの大きさの答えは変えない (SW でも 64×64 を受けるので正しい)。`gfx2_check_op` も変えない (§2)。

検査: gfx2_plan_actual・gfx2_how (NOSUPPORT の期待のうち VRAM の面)、gfx2_cursor_layer・gfx2_video_caps は回して見る。受入: 今の `gfxdiag` と、GeForce で鍵つきの絵を出すアプリ 1 本。

### 5.2 H2 — VRAM の番地と写像
- 機種のヘッダ `platform_vram.h` を 1 本ずつ新しく: `static inline void *platform_vram_va(u32 phys)`。PC-98 = `P2V_IO(phys)`、PowerMac = 供給が写した窓の中なら VA、外は NULL。V/v1_bridge.c・V/lock.c・gfx_core_surface.inc・gfx_core_framebuffer.inc (2 つ) の `P2V_IO` を替える。NULL は NOSYS。
- `gfx2_surf_page`: `be->vram_map_attr` が 0 でなければそれを、0 なら今の式。
- sync_write.c `gfxsync_row_write` の 2・4 byte の書きを LE の口 (x86 は素の書き、ppc は `stwbrx`・`sthbrx`) に。v1 の `cursor_image` の型の注記を「LE の語」に。

### 5.3 H3 — GART
- V/gart.c: 固定の 2 つの配列を adapter ごとの表に替える。
```c
struct gart_table { struct layer_pages mem; u32 n; u32 *pfns, *owners; };
static struct gart_table gart[GFX2_MAX_ADAPTERS];
```
  最初の確保の時に `caps.gart_bytes / 4096` 個ぶんを `pages_alloc` で取る。後端が替わっても、GART の面が 1 枚でも残る間は表を動かさない (貸した PFN の番地が移らない)。0 枚で大きさが違う時だけ取り直す。
- 頁は `pgalloc_alloc_n_owner` の上限に `be->gart_pfn_limit` (0 = 物理の上端)。GF = 0、Rage = 16 MiB の頁の番号。
- GF の `gart_bytes` を表の実際の大きさ (128 MiB) に。Rage は輪と表の 17 頁を除いた数を答え、`gart_bind` の中でずらす。
- §4.3 の掃き。

## 6. 2D のドライバの段

| 段 | 書く事 |
|---|---|
| Ga | GF の `caps`: STRETCH と倍率・`fmt_src_stretch` を外す (G9a で戻す)、`vblank_irq` = 1、`thermal` は `gf5_therm_read` が 0 を返す時だけ 1 |
| Gb | `check_shape` の `<= GFX2_FMT_RGB565` 3 か所を ARGB8888 まで。32 bpp の模様・ROP3 の色の形式を accel_rop.c に足す。背景が透明な MONO は GDI の色 1 つの方 (手本 XN の nv04_exa.c と nv01_2d の定義)。水平・垂直の LINE は塗りの矩形。ROP4 は上下の rop が同じ時だけ ROP3。planemask は `gf_v2_mask_registered` に 565・8888 の FILL・COPY |
| Gc | カーソル: 半透明の ARGB、INDEX8・565 の画面でも HW。`layer_cursor.c` の条件を「種類 1・32/64 角・点灯」だけに |
| Gd | `gf_v2_mode_set` の 1 bit だけの条件を、同じ種類で 1 つの head に付く端子の組まで広げる (別の線の速さが要る組は NOSYS)。外す時は mask の全部を同じ順の逆で。起動の時: つながっている端子を DVI → アナログ → TV の順で選ぶ (今はアナログ固定) |
| Ge | fence の割り込み: `gf_v2_fence_wait` の中で、M2MF の NOTIFY を「書いて割り込む」(0x0104 = 1) にして 0x0100 を積み、PGRAPH の NOTIFY の割り込みで起きる。起きなければ今の読みの間隔に戻る |
| Gp | `gf_pll` の ±0.5 % の関門を消し、一番近い値を使う (手本と同じ) |
| Gz | 消す: gf_v2_weak.c、v1 の表示の口のうち届かない 7 本、層 4 より前の表示の開始、呼び手の無い 20 関数。**先に** V/layer_head.c の `layer_head_adopt` を `a->v1->cursor_show` から `a->be->cursor_show` に替え、v1 の `cursor_show` も消す。診断だけの tile・性能の段・電圧・ファン・状態の保存は残す |
| G9a | `check_shape` の STRETCH を `gf3_scale_check` へ寄せ、等倍・FILTER・clip の条件を外す。元の形式と先の形式を別の表で見て YUY2・UYVY → 565・XRGB を通す (YUV は偶数の x・幅)。1024 角に割り、始点を 12.4 で継ぐ。元は VRAM・GART。先と元が重なる時は NOSYS。GART → GART の COPY は M2MF (重なりは NOSYS)。`caps` の STRETCH・倍率を同じ表から戻す |

## 7. 段の表

「足す/消す」はソースの見込みの行。検査の列は**期待を直す**物で、回す物は段ごとに os32-touched-checks で引く。どの段も半日〜1 日。

| 段 | 中身 | 触るファイル | 足す | 消す | 前 | 読む節 | 直す検査 |
|---|---|---|---|---|---|---|---|
| G0 | 済み | — | 0 | 0 | — | — | — |
| C1 | 型と口の宣言を全部、KAPI v121 | os32_gfx2_3d.h・gfx2_3d.rs (新)、os32_gfx2.h・os32_gfx2_video.h と Rust の写し、kapi.json・os32_kapi_shared.h と生成物、gfx_hal2.h、V/gfx2_int.h・gfx2_sw.h・gfx2_3d.h (新)・layer_private.h・surface.c、arch_cpu.h 2 本・dma_cache.c | 520 | 20 | G0 | §3、§8.1、3d §1 | gfx2_abi (264 B)、gfx2_overlay・gfx2_reserved_status (96 B)、gfx2_draw_abi |
| H1 | 道と答え、帯 | V/plan_actual.c・caps.c・backend_reg.c・layer_present.c、display_provider.h、gfx_selector.c、of_fb_v2.c | 75 | 15 | G0 | §5.1 | gfx2_plan_actual、gfx2_how |
| H2 | VRAM の番地と写像 | platform_vram.h 2 本 (新)、V/lock.c・v1_bridge.c、gfx_core_surface.inc・gfx_core_framebuffer.inc、sync_write.c | 60 | 15 | C1 | §5.2 | gfx2_sync_rows |
| H3 | GART の表・上限・掃き | V/gart.c・fence.c、GF/gf_v2_ops.c | 95 | 30 | C1 | §4.3、§5.3 | gfx2_gart_visible と GART の fixture |
| H4 | 全画面の flip、head 1 | V/display.c・draw_dirty.c、GF/gf_v2_display.c | 50 | 8 | G0 | §4.5 | gfx2_gf_flip、gfx2_gf_display |
| C2 | 面の形、`layout`、失敗の番号 | V/surface.c・lock.c・plan_actual.c・display.c・modeset.c | 240 | 50 | C1、H1、H2、H4 | §4.2、3d §1.1 | gfx2_video_alloc |
| C3a | 束の写し・参照・検査 | V/ext_list.c (新) | 380 | 0 | C1 | §4.1 の 1〜4、3d §2 | — |
| C3b | 束の実行・fence・query の持ち主・能力、予約を消す | V/ext_list.c・extended.c・fence.c・owner_release.c、V/reserved_caps.* を消す、display_provider.h、gfx_selector.c、gfxdiag.c の予約の期待 | 230 | 90 | C3a、C2 | §4.1 の 5〜8、§8.4 | gfx2_reserved_3d を消す、gfx2_reserved_status の場面を替える |
| C4a | 重ね合わせ: 鍵・借りた面・番地だけの更新 | V/overlay.c・overlay.h・layer_head.c・video_plan.c | 240 | 40 | C1、H1 | §4.4 | gfx2_overlay |
| C4b | 重ね合わせ: 描いて写す道、SW に落ちる時の写し | V/overlay.c・layer_present.c・layer_head.c・video_snapshot.c | 170 | 10 | C4a、C5a | §4.4 | gfx2_overlay |
| C5a | COMPOSITE・動画の写し・装置の値を `ext` で | V/extended.c・extended_2d.c・video_plan.c・video_caps.c・owner_release.c | 210 | 30 | C3b | §4.1 の終わり、3d §2.5 | gfx2_composite、gfx2_video_blit |
| C5b | MPEG の記録をマクロブロックに (公開の型の大きさが変わるので ABI の世代を 1 つ上げる)、ライブラリの入口 | os32_gfx2_mpeg.h と Rust の写し、V/ext_list.c、userland/lib/gfx/v2 の mpeg_*.c・video_frame.c、gfxdiag_mpeg.h | 230 | 120 | C3b | 3d §6 | gfx2_mpeg_sdk、gfx2_mpeg_export、gfx2_mpeg_prefix |
| Ga | GF の申告を合わせる | GF/gf_v2_ops.c | 15 | 6 | — | §6 | gfx2_video_caps、gfx2_gf_user_mode |
| Gb | 2D の受け口 (GAP 17・18) | GF/gf_v2_preflight.c・gf_v2_tables.c・accel_mono.c・accel_rop.c | 150 | 10 | G0 | §6 | gfx2_gf_preflight、gfx2_masked_rop |
| Gc | カーソル (GAP 23) | GF/layer_cursor.c | 40 | 10 | — | §6 | gfx2_gf_cursor_layer |
| Gd | clone・起動の時の端子 (GAP 25) | GF/gf_v2_display.c・display/service.c | 100 | 5 | H4 | §6 | gfx2_gf_display |
| Ge | fence の割り込み (GAP 29) | GF/gf_v2_fence.c・irq.c・fence.c | 80 | 0 | — | §6 | — |
| Gp | PLL の関門 (GAP 31) | GF/display/pll_program.c | 2 | 3 | — | §6 | gfx2_gf_pll |
| Gz | 届かないコードを消す | GF/gf_v2_weak.c ほか、V/layer_head.c、sys/conf/modules.mk | 5 | 650 | Gd、C4a | §6 | gf_v2_weak.c を使う fixture |
| G1a | 積む口 | GF/push.c・command.h | 60 | 0 | — | 3d §4.2 の 1 | gfx2_gf_channel |
| G1b | 3D の object・初期の語・`ext` の枝・caps の枠 | GF/gf3d.h・gf3d_objects.c・gf3d_list.c (新)、gf_v2_ops.c・accel_objects.c、modules.mk | 340 | 5 | C3b、G1a、Ga | 3d §4.1〜4.3 | gfx2_gf_user_mode |
| G2 | 描き先・消し・枠 | GF/gf3d_target.c (新) | 280 | 0 | G1b、C2 | 3d §4.4 | — |
| G3 | 頂点と図形、固定の頂点 | GF/gf3d_draw.c (新) | 330 | 0 | G2、H3 | 3d §3・§4.5 | — |
| G4 | 深度・stencil・混ぜ・塗り方 | GF/gf3d_state.c (新) | 230 | 0 | G2 | 3d §4.6 | — |
| G5a | texture の結び (線形) | GF/gf3d_texture.c (新) | 220 | 0 | G2 | 3d §4.7 の前半 | — |
| G5b | 固定の fragment。**ここで `tier3d_now` = 1 にする** | GF/gf3d_fragment.c (新)、gf_v2_ops.c | 320 | 0 | G3、G4、G5a、G7a | 3d §3・§4.3 の 1・§4.7 | — |
| G6 | プログラムと定数 | GF/gf3d_program.c (新) | 170 | 0 | G5b | 3d §4.5・§4.7 の終わり | — |
| G7a | `layout` (2 の累乗の 2D も線形で答える。swizzle は G7b で入れる) | GF/gf3d_layout.c (新)、gf_v2_ops.c | 230 | 0 | C2、G1b | 3d §4.8 の 1 つ目の表 | — |
| G7b | COPY (swizzle・割り・縮めて出す) | GF/gf3d_copy.c (新)、accel_objects.c・accel_scale.c | 330 | 0 | G7a、G5b、G9a | 3d §2.3・§4.8 の 2 つ目の表 | — |
| G7c | tile の面 (GAP 21) | GF/gf_v2_alloc.c・tile.c・gf3d_layout.c | 120 | 0 | G7a | 3d §4.8 | — |
| G8 | query・条件・MSAA・点と模様 | GF/gf3d_query.c (新)、gf3d_state.c | 230 | 0 | G4、G7b | 3d §2.4・§4.8 | — |
| G9a | 拡大・YUV・GART (GAP 13・16・19) | GF/gf_v2_preflight.c・gf_v2_tables.c・accel_scale.c・accel_surface.c・gf_v2_ops.c | 220 | 25 | Ga、Gb | §6 | gfx2_gf_preflight、gfx2_video_caps |
| G9b | 3D の四角 (GAP 14・15・16、斜めの線、ROP4、重ね合わせの写し) | GF/gf3d_quad.c (新)、gf_v2_preflight.c | 330 | 0 | G5b、G4、C5a | 3d §4.9、§4.4 | gfx2_composite |
| G10a | PMPEG の文脈と割り込み | GF/gf_mpeg.c (新)、irq.c | 230 | 0 | G1b | 3d §6 の 1 | — |
| G10b | PMPEG の命令 | GF/gf_mpeg.c | 350 | 0 | G10a、C5b、H3 | 3d §6 の 2・3 | — |
| G11 | 装置の値 (GAP 27・28) | GF/gf_prop.c (新) | 200 | 0 | C5a | 3d §2.5 | — |
| R8a | Rage: 土台・描き先 (その `layout`)・消し | R/r128_3d.c (新) | 300 | 0 | R4b、C3b、C2 | 3d §5 | — |
| R8b | Rage: 頂点と図形 | R/r128_3d_draw.c (新) | 250 | 0 | R8a (面の頂点は R4c) | 3d §3・§5 | — |
| R8c | Rage: texture とその `layout`。ここで `tier3d_now` = 1 | R/r128_3d_tex.c (新) | 350 | 0 | R8d | 3d §3・§5 | — |
| R8d | Rage: 深度・混ぜ・霧 | R/r128_3d_state.c (新) | 250 | 0 | R8b | 3d §5 | — |
| L1 | ライブラリ: 束・影・頂点の置き場・出す | os32_g3d.h (新)、userland/lib/g3d/ (新)、build/shlib.mk の 6 行 | 430 | 0 | C1 | 3d §2・§7.1 | — |
| L2 | 行列・変換・照明・切り落とし | userland/lib/g3d/ | 450 | 0 | L1 | 3d §3・§7.1 | — |
| L3a | CPU の描き手: 図形・深度・stencil | 同上 | 420 | 0 | L1 | 3d §7.2 | — |
| L3b | CPU の描き手: texture・mip | 同上 | 400 | 0 | L3a | 3d §3・§7.2 | — |
| L3c | CPU の描き手: env・霧・鍵・混ぜ・模様 | 同上 | 300 | 0 | L3b | 3d §3・§7.2 | — |
| L4a | NV40 の頂点の組立て | 同上 | 300 | 0 | L1 | 3d §7.3 | — |
| L4b | NV40 の fragment の組立てと定数 | 同上 | 380 | 0 | L4a | 3d §7.3、§4.7 | — |
| L5 | 見本 `g3ddemo`、`gfxdiag 3d`・`dev` | userland/cmds、gfxdiag.c | 280 | 0 | L2、L3c、C3b | §8 | — |
| L6 | gx: 2 つ目の画面・flip・帰線・gamma・DPMS、端子の欄 (GAP 24・26) | userland/lib/gfx/v2、gfxmodes.c・modekey.c | 200 | 0 | H4 | §4.5 | gfx2_gx_extended |

実機で見て決める段 (ソースは定数か 1 関数):

| 段 | 見る物 | 後 |
|---|---|---|
| X1a | 固定の頂点の画面座標の通り方、表の向き、消し、最初の三角形 | G5b |
| X1b | mip・cube・volume の並び、2D や同じ束で描いた直後の texture | G7b |
| X1c | FP16・FP32 の描き先、装置が index を VRAM から読む道 (通れば G3 の index の 1 関数を替える) | G7b |
| X1d | 裏から読む鍵、NV12・bicubic の四角、重ね合わせ | G9b・C4b |
| X1e | PMPEG の命令・割り込み、色差の丸めが SW と合うか | G10b |
| X2 | DVI・TV・2 画面・gamma・半透明カーソル・上の解像度。**モニタの直結が要る。その段でユーザーに声を掛ける** | Gc・Gd・Gp・L6 |

**並べ方**: 最初は **C1 と H1** (触るファイルが 1 つも重ならない)。Ga・Gc・Ge・Gp・G1a・H4 も互いに独立で、枠が空いた時に足せる。C1 の後: {H2, H3}・{C3a}・{L1 → L2・L3a → L3b → L3c}・{C4a}。C3b の後: G1b → {G2 → {G3, G4, G5a}, G7a → G7c} → G5b → {G6, G7b → G8, G9b}。`gf_v2_ops.c` は Ga → H3 → G1b → G7a → G5b → G9a の順、`display_provider.h` は H1 → C3b の順で 1 本ずつ。
**最初に絵が出る列**: C1 → L1 → L2 → L3a → L3b → L3c → L5 (CPU の道、両機種)。続いて C3a → C2 → C3b → G1b → G2・G7a → G3・G4・G5a → G5b (GeForce、絵は G5b から)、R8a → R8b → R8d → R8c (Rage)。

## 8. 受入 (利用者の入口から、両機種で同じ手順)

1. **C1 の時**: 新しい口 `gfx2_surface_create_ex` は仮の実体で NOSYS。両機種の `make clean` → `make all`、`kapi_sync`・`kapi_abi`、GUI が今までどおり起動する。
2. **`gfxdiag 3d`** (L5)。出る行は両機種で同じ形:
   `gfxdiag 3d driver=<名> route=<cpu|fixed|program> tex=<枚>x<大きさ>` → `gfxdiag 3d OK`。
   中身: 64×64 の XRGB と Z16/Z24S8 の描き先 → 0x00204060 で消す → 赤 0x00ff0000 の三角形 (8,8)(56,8)(8,56)、z = 0.5 → 同じ所に z = 0.75 の緑 (深度で消えるはず) → 線形の面へ COPY → 画素 (16,16) が赤、(60,60) が消した色。成分ごとの差は 8 まで。違えば `gfxdiag 3d FAIL <画素> want=<> got=<>` で 1。
3. **`g3ddemo`**: texture を貼った立方体が照明つきで回り、ESC で終わる。窓を動かしても崩れない。`-t` は 100 枚描いて所要を 1 行。道の期待: NP21/W・Trident・PEGC・of_fb = cpu、GeForce = fixed (`-p` で program)、Rage 128 = fixed。`-p` が使えない装置では `この装置では使えません`、CPU が足りなければ `この CPU では 3D は使えません` と出て 1 (文は全機種で同じ)。
4. **C3b の時** (3D の後端が無くても通る): `gfxdiag` の予約の行を、43 の `check` = 1 が NOSUPPORT を返す行に替える。gfx2_reserved_status は、3D を受ける仮の後端で「頂点の範囲が面を越える束は INVAL で、`emit` が 1 回も呼ばれない」に替える。新しい検査は足さない。
5. **`gfxdiag dev`** (GeForce): 温度・ファン・クロック・電圧・段を 1 行ずつ。無い物は `-`。
6. **重ね合わせ・MPEG**: 今の `gfxdiag mpeg` と動画の見本。使った道を `route=<layer|blit|cpu>`・`mpeg=<hw|sw>` で出す。

## 9. 残す違いと、できない物

**機種の間で残す違い**: プログラム・texture 3 枚目以降・cube/volume・異方性・複数の描き先・MSAA・query・tile・浮動小数点の形式・MPEG・装置の値は GeForce だけ (Rage は NOSYS と caps で答える、一覧は 3d §5)。プログラムの語は NV40 の言葉のまま。Rage の深度の面は RAW。GART の頁は Rage だけ 16 MiB より下。

**装置に無い・公開の手順が無い**: GeForce = 専用の重ね合わせ (§4.4 の「描いて写す」で同じ見え方にする)、頂点からの texture、zcull の設定、PVP1、MPEG の IQ、FP16 の混ぜと双線形、色と Z の圧縮、geometry 以降、texture の配列、色表つきの texture、10 bit の走査、描き先ごとの混ぜの式、GART への描画。Rage 128 = MPEG の補助、色表つきの texture、2 つ目の CRTC、頂点の変換。semaphore は輪が 1 本なので要らない。

## 10. 確かめていない事
- どの段も組んでいない・動かしていない。GeForce の 3D と PMPEG の命令は、この機械で 1 度も出していない。NP21/W に GeForce の 3D が無い、も前提のまま。
- 固定の頂点・fragment の語は、命令の列までを決めた。語そのものは書く人が手本の欄から作り、X1a・X1b で見る。
- H1 の 2 (先を読んでから帯で書く) が、裏を RAM に置くより速いかは測っていない。AGP の読み戻しが遅い時は、鍵の多いアプリで G9b が本命になる。
- Ge の「書いて割り込む」が NV44A の M2MF で効くか。
- Rage の全部 (HW2 の読みだけ)。霧の係数の向き、y の補正、2D と 3D のレジスタの重なり。
- UniNorth の AGP が cache を見に来ない事は推測 (掃いて害は無い)。
- GAP の行のうち、線・ROP4 を四角で描く形は手本が無い組み立て。
- 行数は見込み。文書 (HAL_V2_DESIGN・GFX_LIB2_* の「予約は NOSYS」の文など) は、その段で直す。

## 11. 決めた点 (PM、2026-12-27)
1. `gfx2_mpeg_block` を `gfx2_mpeg_macroblocks` に替える (C5b)。
2. 電圧・クロックの書きは、VBIOS の表にある値だけに限る (GFX3D_RECORDS §2.5)。
3. PLL の関門を外す。全画面は画面の裏があっても flip を通す。面の中身は LE。Rage の 3D は 4 段。
