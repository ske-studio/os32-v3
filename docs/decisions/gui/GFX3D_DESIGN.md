# 表示の HAL の口と 3D (1 冊目: HAL の形・土台・段)

> 状態: **実装済み** (2026-12-28、G0〜L6)。両機種で組めて検査を通った。GeForce は Ra266 の 6200 (2026-12-28) で `g3ddemo` と `gfxdiag 3d` が動いた。Rage 128 の側は、実機ではまだ動かしていない。本文の「後の段」「まだ無い」「仮の本体」は書いた時の順を示す記録で、行数は見込み。 GeForce は割り込みと定期の見回りを使わない形に変えた (2026-12-29)。本文の割り込みの説明 (`vblank_irq`、NOTIFY、`drain`) は書いた時の物で、今の形は [layers.md](../../design/drivers/video/geforce/layers.md) が正。
2 冊目は [GFX3D_RECORDS.md](GFX3D_RECORDS.md) (以下「3d」): 公開のヘッダの全文、記録の意味、Rage 128 Pro への訳、MPEG の記録と入口。
3 冊目は [GFX3D_GEFORCE.md](GFX3D_GEFORCE.md) (以下「3g」、§4): GeForce 6200 への訳。4 冊目は [GFX3D_LIB.md](GFX3D_LIB.md) (以下「3l」、§7): ライブラリ libos32g3d・見本・全画面の口。節の番号は 2〜4 冊目で通し。
対象の木は段 G0 が入った物。決定の元: U86・U151・U152・U155・U156・U161・U162。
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

**決めた点** (反映済み): PLL の関門を外す / 全画面は画面の裏があっても flip を通す / 面の中身は LE / Rage の 3D は 4 段 / 消す範囲は上の 7。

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
    u32 query_owner[32];
    u32 prop_owner;                       /* 装置の値を書いた持ち主 (caller_access の owner)。0 = 誰も書いていない */
    u32 prop_dirty[2];                    /* [head]。bit item = その値を控えてある。1〜5 は [0] だけ使う */
    i32 prop_saved[2][9];                 /* [head][item]。最初の書きの前の「書き戻す値」 */
struct gfx2_ext_ref { struct gfx2_surf *s; u32 access; /* GFX2_CPU_R | GFX2_CPU_W | GFX2_REF_CPU */
    const u8 *kva; const u32 *pfn; };     /* GFX2_REF_CPU の時だけ、どちらか片方 */
int  gfx2_surf_new_ex(struct gfx2_adapter *, const GFX2_SurfaceSpec *, u32 owner, struct gfx2_surf **, struct gfx2_surf_layout *);
int  gfx2_surf_layout(struct gfx2_adapter *, const struct gfx2_surf *, struct gfx2_surf_layout *);
int  gfx2_fence_commit_refs(struct gfx2_adapter *, u32 f, const struct gfx2_ext_ref *, u32 n);
void gfx2_fence_commit_fail_refs(struct gfx2_adapter *, u32 f, const struct gfx2_ext_ref *, u32 n, int rc);
void gfx2_ext_owner_exit(u32 owner);      /* query の返却と装置の値の書き戻し */
```

彩度・輪郭は head ごとに控えるので、`prop_head` は置かない (`prop_*` の形は C5a が直す)。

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
- スタブの段が `gfx2_ext_next`・`gfx2_3d_apply`・`gfx2_ext_index`・`gfx2_3d_ref_size`・`gfx2_3d_rect` に仮の本体 (NULL・何もしない・0・0・0) を置く。本体の無い `static inline` は include した所で警告になる。

### 3.4 そのほか
| 置き場 | 物 |
|---|---|
| sys/arch/x86/arch_cpu.h | `static inline int arch_cpu_3d_ok(void)` = `arch_cpu_pentium_or_later() && arch_cpu_has_mmx()`、`static inline void arch_dma_flush(void *va, u32 bytes, int to_device) {}` |
| sys/arch/ppc/arch_cpu.h・dma_cache.c | `arch_cpu_3d_ok` = 1、`void arch_dma_flush(void *, u32, int)` = `ppc_dma_sync(va, bytes, to_device ? DMA_PREWRITE : DMA_PREREAD)` |
| V/layer_private.h | `layer_video_params` に `u32 key_mode, key`、`layer_candidate` に `struct gfx2_surf *frame[3]` (借りた面。0 番が NULL なら借りていない) |
| V/surface.c | `gfx2_surface_create_ex` の仮の実体 (NOSYS)。C2 が本物に替える。`gfx2_ext_owner_exit` の実体は V/owner_release.c に、呼び手と一緒に C3b が置く (C1 は宣言だけ)。`gfx2_owner_release` の頭で呼び、全部の adapter の `query_owner[]` のうち持ち主が同じ物を 0 に戻す。装置の値の書き戻しは `gfx2_prop_owner_exit` (C5a) で、`gfx2_ext_owner_exit` が呼ぶ。V/a0_weak.c は試験だけの物なので足さない |

## 4. 中核の動き

### 4.1 束 (V/ext_list.c、新。C3a = 1〜4、C3b = 5〜8)

束は 3 本に分ける: `gfx2_ext_list_prepare` (C3a、手順 1〜4)、`gfx2_ext_list` (C3b、手順 5〜8)、`gfx2_ext_list_mpeg` (C5b、束の中の 6。それまで INVAL を返す)。単独の 2・7・9 と OVERLAY_SET は `gfx2_ext_single` (C5a) が後端へ渡す。新しい関数の全部は [GFX3D_STUBS](GFX3D_STUBS.md)。
`int gfx2_ext_list(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *cmd);` を `gfx2_extended_for` から呼ぶ。`command_bytes` の一致の検査は 43 だけ外し、頭の長さ (12 〜 65536、4 の倍数) を見る。
1. `arch_cpu_3d_ok()` が 0、または `caps.tier3d_now` が 0 → `check` = 1 なら HOW_NOSUPPORT、ほかは NOSYS。
2. **1 回だけ取る**: `bytes + 128 × sizeof(struct gfx2_ext_ref)` を頁で取る (layer_head.c の `pages_alloc` と同じ形、`LEDGER_OWNER_KERNEL`、17 頁まで。カーネルのヒープは 192 KiB しか無いので使わない)。取れなければ NOSPC。束を写し、頭を見直す。以後ユーザーの番地に触るのは query の `out` だけ。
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
- **頭の写し**: `gfx2_ext_list` が自分で 12 byte を写して `check` を読む (写せない・`check` > 1 は INVAL)。`gfx2_ext_list_prepare` も自分で頭を写し、全体を写した後に番号・長さ・`check` が同じ事を見直す。
- **確保と解放**: 続いた頁の先頭が `out->rec`、`out->ref` = 先頭 + `bytes`。prepare は 0 以外を返す時に自分で解放し、`out` に触らない。0 の時は `gfx2_ext_list` がどの道でも最後に解放する。`gfx2_cpu_begin` の R の後の `gfx2_cpu_end` は呼ばない (R では何もしない関数)。
- **計算の幅**: 欄から出す長さ・範囲 (34・37 の長さ、`first + count`、`index_off + count × 幅`、属性・fragment・COPY の範囲) は全部 64 bit。
- **参照の表**: 番号は初めて出た順、access は OR。面を引く持ち主は `caller->access.owner` (extended_2d.c と同じ)。
- **C3b が知る事は写しをなめ直して得る** (prepare から渡す欄は足さない): op 2 だけの束か、`wait` が 1 つでもあるか、この束で取った id。
- **手順 6**: `be->check` の後。待ちは `gfx2_fence_wait_k(a, a->fence.issued, 1000000)`。待ち・`readback` の失敗はその番号で返す。
- **手順 7 の番号**: `emit`・`gfx2_fence_commit_refs`・`kick` の 0 以外は全部 IO で返す。`gfx2_fence_commit_refs` は、参照に番号を付けてから `gfx2_fence_commit(a, f, NULL, NULL)` を呼ぶ。`_fail_refs` も同じ形で `gfx2_fence_commit_fail`。
- **query の持ち主**: `query_owner[id]` の値は `caller->access.owner`、0 = 空き。書くのは `emit` が 0 を返した束だけで、op 0・3 の id のうち空きだった物。`check` = 1 と結果の束は書かない。
- **能力の code の全部** (C3b の後):

| code | 答え |
|---|---|
| 1・2 | 今のまま (2 は C5a で、下の「能力の答え」に) |
| 3・7・0x10000〜0x11fff、4・5・0x10400〜0x104ff | 今のまま |
| 6 | 今のまま (全部 0 で 0)。C5b で 3d §6 の「能力」に |
| 8・9・32〜42 | INVAL (9 は C5a の後も。項目があるかは読んで分かる) |
| 43 | 本文のとおり |
| 0x20000〜0x2ffff | `use` = (code >> 8) & 0xff が 1〜0x3f、`fmt` が 1〜10 か 0x40〜0x4a。違えば INVAL。`gfx2_surf_layout` が 0 以外なら、番号に依らず全部 0 で 0 を返す |
| ほか | INVAL |

`gfx2_emit_hw` の今の道 (2D) は変えない。拡張 2・7・9 も `ext` で渡すが、束でなく単独で、参照の表は 6 個までをスタックに置く (C5a)。

**単独の記録を後端へ渡す (`gfx2_ext_single`、V/extended.c、C5a)**

```c
int gfx2_ext_single(struct gfx2_adapter *a, const GFX2_ExtHeader *rec,
                    const struct gfx2_ext_ref *ref, u32 nref,
                    const struct gfx2_rect *clip, int check, u32 *how);
void gfx2_probe_surf(const struct gfx2_adapter *a, u32 fmt, u32 w, u32 h, struct gfx2_surf *out);
```
- 今の extended.h の宣言と extended.c の仮の実体には `clip` が無い。C5a が宣言と実体を同じ差分でこの形に替える。
- 呼ぶ前に呼び手が済ませる事: 記録をカーネルに写す、面を引いて今の検査 (持ち主・gen・LOCKED・`display_busy`) を通す、写しの sid の欄を「`ref` の番号 + 1」に書き換える、`ref[i].access` に `GFX2_CPU_R` か `GFX2_CPU_W` を入れる (REF_CPU は使わない)。`nref` は 6 まで。`ref[i].s` に NULL を置かない。
- 中身: `struct gfx2_ext x = {rec, rec->bytes, ref, nref}`、`struct gfx2_exec ex = {.ext = &x}`、`clip` が NULL でなければ `ex.clip = *clip` (後端は、空でない `ex.clip` を描く範囲の上限として使う。意味は 2D の命令の `clip` と同じ「クリップ後の書き先」)。
- `rc = a->be->check(a->ctx, &ex)`。`a->state != GFX2_AD_OK` なら呼ばずに NOSYS と同じに扱う。NOSYS → `*how = GFX2_HOW_NOSUPPORT` で、`check` = 1 なら 0 (呼び手が SW へ回す)、`check` = 0 なら NOSYS を返す。0 でも NOSYS でもない番号はそのまま返す。0 → `*how = GFX2_HOW_HW`。`check` = 1 ならここで 0 を返す。**`check` = 0 で 0 が返るのは、装置へ積み終えた時だけ** (呼び手は `how` を見なくてよい)。
- 続き (`check` = 0) は `execute_list` (V/ext_list.c) と同じ順と番号: `f = gfx2_fence_reserve(a)` (0 なら STALE) → `a->be->emit(a->ctx, &ex, f)` → 0 でなければ `gfx2_fence_commit_fail_refs(a, f, ref, nref, rc)` で IO を返す → `gfx2_fence_commit_refs(a, f, ref, nref)` (0 でなければ IO) → `a->be->kick(a->ctx)` (失敗は `gfx2_fence_commit_fail(a, f, NULL, NULL, rc)` で IO)。**待たない**。W の面は last_write、R の面は last_read に `f` が付くので、後の lock・free・CPU の描画は今の待ちで正しくなる。
- 画面の裏 (DRAW の別名) は後端へ渡さない。呼び手が `a->head[s->head].binding.backing` に替えて `ref` に入れる (`gfx2_plan_draw_hw` と同じ替え方)。`backing` が NULL (裏が RAM) なら `gfx2_ext_single` を呼ばず、今の SW の道へ行く。先が DRAW の別名だった時は、`check` = 0 の呼び出しが 0 で返った後に呼び手が `gfx2_dirty_mark(&a->head[head].binding, &clip)` を呼ぶ。
- 先と元 (または mask) が同じ面になる時は、呼び手が `gfx2_ext_single` を呼ばない (SW の道が重なりを扱う)。比べるのは、**`backing` に替えた後の `ref[].s` どうし** (別の sid が同じ裏を指すため)。
- `gfx2_probe_surf` は能力を聞く時の仮の面を作る (スタックの面を 0 で埋めてから: `adapter` = a->index、`pool` = VRAM、`state` = IDLE、`shape` = 2D、`d = levels = samples = 1`、`fmt`・`w`・`h`、`pitch` = `w × gfx2_fmt_bytes(fmt)` を 64 に切り上げた値、`bytes` = pitch × 高さ)。COMPOSITE・動画・重ね合わせ・MPEG の能力の問いで使う仮の面は全部これで作る。

| 記録 | `ref` の並び (番号は 0 から) | 書き換える欄 | `clip` |
|---|---|---|---|
| 2 COMPOSITE | 0 = dst (W)、src があれば次 (R)、mask があればその次 (R) | `dst` = 1、`src`・`mask` = 並びの番号 + 1 (無ければ 0) | `prepare_composite` が出した `e->clip` |
| 7 動画の写し | 0〜n − 1 = 平面 (R)、n = dst (W)。n は `gfx2_video_planes` の数 | `f.p[i].sid` = i + 1、`dst.sid` = n + 1。`gen` は触らない | `video_plan.clip` (`GXRect`) の 4 つの欄を `struct gfx2_rect` に写した物 |
| 4 OVERLAY_SET | 0〜2 = 平面 (R)、3 = front (W)、4 = 画面の裏の後ろの面 (R)。**平面が 3 枚より少ない時、空きの番号には平面 0 と同じ面を R で入れる** (NULL を置かない)。`nref` はいつも 5 | `f.p[i].sid` = i + 1 (使う平面だけ。ほかは 0) | 出す矩形と箱の交わり (§4.4) を `struct gfx2_rect` に写した物 |

**COMPOSITE (V/extended_2d.c、C5a)**
- extended_2d.c に static の 1 本を置く: `static int composite_hw(struct gfx2_adapter *a, const GFX2_Composite *c, const struct gfx2_ext_exec *r, int check, u32 *how)`。上の表のとおりに記録の写しと `ref` (3 個まで) をスタックに作り、`gfx2_ext_single` を呼ぶ。dst・src・mask のどれかが「DRAW の別名で `backing` が無い」か、dst が src・mask と「同じ面」なら、呼ばずに `*how = GFX2_HOW_NOSUPPORT` で 0。
- `gfx2_plan_ext` の COMPOSITE の枝: `prepare_composite` が 0 で `clip` が空でない時、今の「全部 CPU から見える」の判定より前に `composite_hw(…, 1, &how)`。0 でない番号はそのまま返す。`how == GFX2_HOW_HW` なら `e->plan.route = ROUTE_HW`、`e->how = GFX2_HOW_HW` で 0 を返す。違えば今の道 (ROUTE_SW か ROUTE_BAND) へ進む。`rule` = DST でも同じ (後端が受ければ HW)。
- `gfx2_ext_2d`: 記録が COMPOSITE で `r.ex.plan.route == ROUTE_HW` の時は、`gfx2_work_reserve`・`gfx2_run_sync` を通さず `composite_hw(…, 0, &how)` を呼んでその番号を返す。**`gfx2_emit_hw`・`gfx2_emit_sync` には渡さない** (`ex->op` を読むので、`op` が NULL の記録は通せない)。先が DRAW の別名なら、0 で返った後に `gfx2_dirty_mark(&a->head[r.ex.dst->head].binding, &r.ex.clip)`。
- MASKED_ROP の枝は変えない。

**動画の写し 7 (V/video_plan.c・video_ext.c・video.h、C5a)**
- video_plan.c に `int video_blit_hw(const struct video_request *, const struct video_plan *, int check, u32 *how)` を置く (宣言は V/video.h)。上の表のとおりに `GFX2_VideoBlit` の写しと `ref` (4 個まで) を作って `gfx2_ext_single` を呼ぶ。先が DRAW の別名なら `p->binding->backing` に替え、無ければ `*how = GFX2_HOW_NOSUPPORT` で 0。
- `plan_blit` の終わり (`gfx2_session_colors` の前): `clip` が空でなければ `video_blit_hw(req, out, 1, &how)`。0 でない番号は返す。HW なら `out->how = GFX2_HOW_HW` (平面が CPU から見えなくて NOSUPPORT になっていても HW に上書きする)。
- video_ext.c の `video_run`: `plan.how == GFX2_HOW_HW` で `check` = 0 の時は `video_blit` でなく `video_blit_hw(req, &plan, 0, &how)`。先が DRAW の別名なら 0 の後に `gfx2_dirty_mark(plan.binding, &clip)`。`check` = 1 の答えは今のまま `plan.how`。`clip` が空なら 0 を返す今の行は、その前に残す。
- `op` = CONVERT も同じ記録で聞く。UPLOAD (3) は後端へ渡さない。

**能力の答え (V/video_caps.c・extended.c、C5a)**
- `gfx2_video_caps` の `add_caps`: op が CONVERT・BLIT の細かい code (`GFX2_VIDEO_CAP(op, f, k)` と `+ GFX2_VIDEO_CAP_CORRECT`) ごとに、`gfx2_probe_surf` の面で 1 回聞く (基本の code は今の輪が細かい code を全部回るので、答えは or でまとまる)。`ref` の並びと sid の欄は、平面の枚数も含めて上の表のとおり (本物の写しと同じ)。平面は `gfx2_video_planes(f, 64, 64, …)` の形式と大きさ、先は 64×64 の XRGB8888。記録は `src` = {0,0,64,64}、`target` = {0,0,64,64} (BLIT で k = BICUBIC の時だけ {0,0,128,128}、先の面も 128×128)、`filter` = k、`correct` = code に CORRECT が付く時 1 (行列は恒等 = 対角 256)。`gfx2_ext_single(…, NULL, 1, &how)` が HW なら `out->hw = out->now_hw = 1`。今の `video_hw->query` の答えは `hw` に or で残す。
- `gfx2_ext_caps(GFX2_EXT_COMPOSITE)`: `provider->ext2d_hw`・`ext2d_now` の bit 2 を見るのをやめ、`gfx2_probe_surf` の面 (64×64、XRGB8888 の先と元、mask なし、`rule` = OVER) で同じように聞く。HW なら `hw = now_hw = 1`。`now_sw = exact = 1` は今のまま。MASKED_ROP は今のまま。
- `gfx2_ext_caps(GFX2_EXT_PROP)` は INVAL のまま (項目があるかは、読んで NOSYS かどうかで分かる)。

**装置の値 PROP 9 (V/extended.c の `gfx2_ext_prop`、C5a)**
- `gfx2_extended_for` は、43 を渡す行の直後 (番号の上限 7 と長さの検査より前) で `header.code == GFX2_EXT_PROP` を見て `gfx2_ext_prop` へ渡す。長さは `gfx2_ext_prop` が見る (`command_bytes` には足さない)。束 (43) の中の 9 は INVAL (C3a の「ほかの番号」)。ライブラリの `gfx2_draw_extended` は 9 を通さないので、アプリは KAPI の `gfx2_extended(a, ag, &prop.h)` を直に呼ぶ。
- 欄の意味: `set` = 0 読む / 1 書く。読む時 `value` は 0、`out` は 4 byte (符号つき 32 bit) を受けるユーザーの番地。書く時 `out` は 0。
- 検査の順 (最初に当たった番号を返す): 記録の全体 (`sizeof(GFX2_Prop)` = 28 byte) を写す。写せない・写しの `h.code`・`h.bytes` が 9・28 でない → INVAL → `item` が 1〜8 でない・`set` > 1 → INVAL → `head` (item 6・7 は `head < a->heads` でなければ INVAL、ほかは `head` ≠ 0 が INVAL) → 読みで `value` ≠ 0 か `check_caller_write_range(out, 4)` が通らない・書きで `out` ≠ 0 → INVAL → 書きで item = 1 → INVAL → (`access` = `&caller->access`) 書きで `access->app_id != gfx_screen_owner()` → BUSY → 書きで `a->prop_owner` が 0 でなく `access->owner` と違う → BUSY → `a->be->check(a->ctx, &ex)` (0 でなければそのまま。NOSYS = その項目が無い、INVAL = 値が表に無い)。
- `ex` は `gfx2_ext_single` を通さずに作る (`ref` 無し、`nref` = 0)。**fence は取らない** (面を使わず、後端がレジスタを書き終えてから返る)。
- 読み: `i32 v[2]`、`a->be->readback(a->ctx, &ex, (u8 *)v)` → 0 なら `copy_to_caller(out, &v[0], 4)`。`v[0]` = 今の値、`v[1]` = 書き戻す時に `value` に入れる値 (ファンの自動などは `v[0]` と違う。3d §2.5)。
- 書き: 控えが無ければ先に控える → `a->be->emit(a->ctx, &ex, 0)`。番号はそのまま返す (IO でも adapter を LOST にしない。途中まで書けた値は、持ち主の終了の書き戻しが元に戻す)。
  - 控える物: item 8 (性能の段) を書く時は item 2・3・4・5 の 4 つ、ほかはその item。`prop_dirty[head]` の bit が 0 の物だけ、その item の読みの記録で `readback` を呼び、`v[1]` を手元の配列に取る。`readback` が NOSYS の物は飛ばす (その装置に無い)。ほかの番号ならその番号で書きを断る (`prop_*` は何も変えない)。item 8 そのものは控えない。
  - 全部読めてから、読めた物を `prop_saved[head][item]` に入れて bit を立て、1 つでもあれば `a->prop_owner = access->owner`。
- `check`・`emit` に渡す `gfx2_prop_record` の先頭は `out` = 0 にしたカーネルの写し。後ろに同じ head の控えへの参照と dirty bit、終了時の復元かどうかを入れる。`readback` は先頭の記録だけを見る。呼び手に渡すのは `v[0]` だけ。

**持ち主の終了 (V/owner_release.c の `gfx2_prop_owner_exit(owner)`、C5a。仮の実体の中身を入れるだけで、呼ぶ行は既にある)**
- 全部の adapter を回り、`prop_owner == owner` の物だけ扱う。`a->state == GFX2_AD_OK` なら、item 4 → 2 → 5 → 3 の順に head 0 を、続けて item 6・7 を head 0・1 の順に、`prop_dirty` の bit が立っている物だけ `set` = 1・`value` = `prop_saved[head][item]` の記録で `a->be->emit` を呼ぶ (`check` は呼ばない。答えは見ない)。後端が控えと現在値に従い、対になった 5・3 の装置への書き順を決める。控えた電圧が低ければコア → 電圧、高ければ電圧 → コア (3g §4.10)。
- 終わりに `prop_owner = 0`、`prop_dirty[0] = prop_dirty[1] = 0`。adapter が OK でない時も欄だけ 0 に戻す。
- `gfx2_owner_release` の頭で `gfx2_ext_owner_exit` から呼ぶ。先に表示を物理停止する時は `shutdown_display`・`finish_switch`・使用中の後端の交替・再起動の停止口で、停止前に `gfx2_prop_before_stop` がその adapter の `prop_owner` を渡す。0 なら呼ばない。先に戻した分は欄が消えているので、次の停止や持ち主の終了で重ねて書かない。GUI の子の論理停止だけなら持ち主の終了で戻す。

#### C3b で消す・直す所

**消す**
- sys/hal/gfx/v2/reserved_caps.c・.h
- extended.c の include と予約に答える枝
- sys/include/display_provider.h
- sys/platform/pc98/gfx_selector.c の 2 欄
- tests/gfx/gfx2_reserved_3d.py、tests/support/fixtures/gfx2/gfx2_reserved_3d.c
- tests/registry.toml の `gfx2_reserved_3d` の項 (変異 2 本を含む)
- tests/legacy_codes.toml、tests/infra/collection_contract.py の組

`GFX2_EXT_TILED_SURFACE` の定義 (os32_gfx2.h、gfx2.rs) は、設計の消す一覧に無いので残す。

**reserved_caps を並べから外す**
- tests/gfx/gfx2_draw_abi.py、gfx2_mpeg_prefix.py、gfx2_mpeg_wait.py、gfx2_overlay.py、gfx2_video_sdk.py
- tests/support/gfx2_ext2d.py
- tests/registry.toml の sources の約 80 行 (`git grep -n reserved_caps -- tests/registry.toml` で出る)

**gfx2_reserved_status を替える**
- tests/gfx/gfx2_reserved_status.py: reserved_caps.c、`--wrap=gfx2_reserved_caps`、観測 5 を外す。
- fixture の wrap と予約の場面 を、仮の後端の場面 (1 冊目 §8 の 4) に替える。
- registry.toml の sources と expect を直す。
- 変異: reserved_caps.c を書き換える 2 本 (`_bit0`・`_now`) と、呼び出しを書き換える `_texture_alias` は消す。
- 変異: extended.c の頭の検査を目印にする 5 本 (`_accept_tile`・`_bad_3d_length`・`gfx2_reserved_3d_issue`・`_allocate`・`_rejected_provider_call`) は、目印が変わるので合わせ直す。変異の行は端が切れた表示で読んだので、`old` の全文は実装者が見る。

**gfxdiag**
- userland/system/gfxdiag.c を「`gfx2_ext_caps(43)` が 0、`gfx2_extended(43、check = 1、記録なしの 12 B)` の戻りが `now_hw ? GFX2_HOW_HW : GFX2_HOW_NOSUPPORT`」に替える。now_hw で分けておけば G5b で直さずに済む。

**ext_list.c のリンク**
- tests/support/gfx2_host.py の `layer_sources()` の units に `ext_list` を足す。この関数は今も、extended.c のある検査に overlay ほか 4 本を自動で足している。
- PPC の道 (tests/support/gfx2_ext2d.py) は `layer_sources` を通らないので、units に直に足す。
- registry.toml は、sources に extended.c を持つ項へ ext_list.c・gfx2_3d.h を足す。今も自動で足した overlay.c などを項に並べている。

**スタブの共通の置き場: sys/hal/gfx/v2/a0_weak.c** (ownership.mk で役は host test fixture、カーネルには入らない)
- 既にある弱い定義: `gfx2_surf_get`・`gfx2_cpu_begin`・`gfx2_cpu_end`・`gfx2_fence_reserve`・`gfx2_fence_commit`・`gfx2_fence_commit_fail`・`gfx2_fence_wait_k`・`gfx2_gart_pfns`・`gfx2_adapter_get`。
- 足す弱い定義: `layer_raw_busy` (0)、`gfx2_fence_commit_refs` (0)、`gfx2_fence_commit_fail_refs`、`gfx2_surf_layout` (NOSYS)、`gfx2_fmt_bytes` (0)、`check_caller_write_range` (1)、写しの確保と解放。
- `layer_sources()` が、extended.c のある検査に a0_weak.c も足す。extended を使う検査のうち、今 a0_weak を並べているのは draw_abi・mpeg_wait・reserved_status・video_sdk の 4 本だけ。
- 推測 (組んでいない): a0_weak.c を足しても、今リンクが通っている検査の動きは変わらない。x86 の `arch_cpu_3d_ok` が呼ぶ `arch_cpu_signature`・`arch_cpu_has_feature` に弱い定義が要るかは見ていない。

### 4.2 面 (V/surface.c、C2)
- `gfx2_surf_new` は spec を作って `gfx2_surf_new_ex` を呼ぶ 1 行になる。検査: 形・段・標本・用途・置き場の組、`TARGET` は VRAM だけ、`BUFFER` は fmt・w・h・d が 0 で bytes ≥ 1、`zero[]` は 0。
- **形式 0x40 以降と、2D でない・段 2 以上・多標本・tiling・TARGET・BUFFER は `layout` で決める** (`fmt_surface` を見ない)。`layout` が NULL の後端では、BUFFER と SYSMEM の線形だけ通し、ほかは NOSYS。
- **今までの形** (2D・1 段・1 標本・`tiling` 0・形式 < 0x40・TARGET でない) は今の線形の式のまま。ただし**用途に TEXTURE があって SCANOUT が無い VRAM・GART の面**は、後端に `layout` があれば先に聞く (R8c が足す)。0 ならその答えを使い (段の確かめは下と同じ)、**NOSYS なら `l` を入れ直して今の線形の式に戻る**、ほかの番号はそのまま返す。Rage の texture は 1 行が幅ちょうどでないと読めないため (3d §5.1)。GF の `gf3d_layout` は今までの形に NOSYS を返す (3g §4.8) ので、GeForce の番号も pitch も変わらない。
- 中核は `layout` の答えの各段と全体の積・和を 64 bit で確かめ (`off + slice_bytes × 枚 ≤ bytes`)、`align` と頁の大きい方で heap から取る。`raw` を控える。`level[]` は控えず、要る時に `gfx2_surf_layout` で計算し直す (副作用が無いので同じ答え)。
- 失敗は**最初の番号のまま**返す (map・alloc・kva を NOSPC に潰さない)。解放の失敗は今の KEEP の道。sid と layout の 2 つの出力は、書ける事を先に見てからまとめて書く。
- 面の番号が尽きた時も、VRAM と同じく `gfx2_fence_query` を 1 回だけ呼んで探し直す。
- `raw` の面: `gfx2_lock`・2D の全部の op・flip・mode の設定は NOSYS (`gfx2_prepare_actual`・`gfx2_lock`・`gfx2_flip`・`gfx2_mode_set` の頭)。`gfx2_cpu_begin` (V/fence.c) の先頭にも `if (s->raw) return OS32_ERR_NOSYS;` を置く。置く段は G7a (済み。多標本の面がここから RAW になる)。同じ段で V/cursor_layer.c の `cursor_layer_image` は、`gfx2_cpu_begin` の NOSYS を IO に変えずにそのまま返す (ほかの負の番号は今までどおり IO)。束の REF_CPU の面は RAW にならないので当たらない。2D の形式の表に無い形式 (0x40〜) の op も今までどおり INVAL。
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
- WM の下の客 (`gfx2_draw_attach` の GX) も、自分の面への 43 の束・`gfx2_surface_create_ex`・lock を出せる (窓の `g3ddemo` が使う)。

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

- 選ぶ関数は 1 つ: `int overlay_route(struct layer_head *, const GFX2_VideoOverlaySet *, const struct video_plan *, u32 *how, u32 *blit)`。SET・`check` = 1・caps・下の描き直しが同じ物を呼ぶ (`blit` は C4b が足す)。後端に渡す参照は 0〜2 = 平面、3 = front (W)、4 = 画面の裏の後ろの面 (R、鍵を読む)。**鍵は裏から読む**ので、front を読みながら書かない。
- 借りる: 平面ごとに `gfx2_scan_ref_get`。借りている面への upload・lock は BUSY、free は CLOSING で待つ (今の scan_ref の決まりのまま)。
- 戻る時: SET が 0 で返ったら、前の面はもう使っていない。装置の層は後端の `display` が反映を待ってから返し、描いて写す道は写しの fence を面に付けるので lock が待つ。アプリは 2 枚を交互に使える。候補が失敗したら前の面と表示はそのまま。
- 番地だけの更新: 箱・元の矩形・filter・鍵・形式・pitch・大きさが前と同じで、道が同じ時だけ。止める・下を塗り直す・全部の fence を待つ、を飛ばして `display` だけ呼ぶ。
- SW に落ちる時 (SW のカーソルと重なる等): 落とす前に、平面を写しへ取る (`video_snapshot_frames`)。取れなければ SET を断り、前の表示を残す。
- park・unpark・持ち主の終了は、今の `overlay_drop` の中で借りた面を返す。

**描いて写す道の細かい決まり (C4b)**

- 印: `struct layer_candidate` に `u32 blit` (1 = 描いて写す道。その時 `how` は必ず HW)。`how` に印の bit は混ぜない。
- **`overlay_route` の形**: 頭で `*blit = 0`。(1) `s` が NULL (OFF) は今のまま。(2) 装置の層の `check` が HW なら HW。(3) 違えば、`p` があって `overlay_blit_check(h, s, p)` が 0 なら `*how = GFX2_HOW_HW`、`*blit = 1` (0 以外の番号は全部「この道では出せない」)。(4) ほかは今の CPU の道の答え。**カーソルとの重なりはここでは見ない** (今の重なりの判定は下の `set_video` へ移す)。
- **`set_video`**: `video_plan_input` の後、`p.how` が NOSUPPORT で `video_snapshot_check(&p)` が 0 なら `p.how = GFX2_HOW_SW`。`overlay_route` の答えが HW でも、`h->current[1].how == GFX2_HOW_SW` で `layer_clip(h, s->target)` と `h->current[1].box` が重なるなら `how = p.how`、`blit = 0` (2 つの道で同じ。SW のカーソルは front の中の画素なので、後から動画を写すと消える)。`check` = 1 はこの `how` を返す。
  続けて、**どの道でも** `next` (`overlay_state`) を先に 1 つ作り、`owner`、`image` = `{.fmt・.w・.h・.n・.live[] = p.plane[], .alloc_owner = LEDGER_OWNER_KERNEL}`、`blit` (今の SW の枝の `GFX2_VideoBlit`) を埋め、`c.video = &next->image`、`c.how`・`c.blit` を入れる。HW なら装置の層だけ平面の last_write を待つ。blit は同じ輪で順が守られるので待たない。どちらも面を借りて `c.frame[]`・`next->frame[]` に。SW なら `video_snapshot_frames(&next->image)` (今の `video_begin` の輪と `video_snapshot_fill` の呼び出しと、`how` が 0 なら NOSYS の行はこれに替わる。`how` が 0 なのは読めない平面がある時だけで、`video_snapshot_fill` が前の書きを待った後に NOSYS を返す。変異 `gfx2_overlay_early` の目印は消えるので、この呼び出しに合わせ直す)。最後は今の `replace`。借りた候補が後で SW に落ちても、`compose` が読む `image`・`blit` が必ず埋まっている。
- **`gfx2_overlay_caps`**: 今の仮の `video_plan` (`n` = 0) のまま。能力はカーソルの位置に依らない。
- `int overlay_blit_check(struct layer_head *h, const GFX2_VideoOverlaySet *s, const struct video_plan *p)`: 0 = この道で出せる、ほか = 出せない。
  1. `h->bind->backing` が NULL (裏が RAM) → NOSYS。
  2. front = `a->head[h->head].scan_sid ? &gfx2_surfs[scan_sid % GFX2_MAX_SURFACES] : gfx2_find_alias(a->index, h->head, GFX2_ROLE_DISPLAY)` (`layer_scan_head` と同じ引き方)。無ければ NOSYS。 DISPLAY の別名も `gfx2_surf_alias` で `d = levels = samples = 1` にし、1 段の線形の先として pitch を渡す。
  3. `s` の写しを作り、§4.1 の表のとおりに `ref[5]` = {平面 (空きは平面 0)、front (W)、`h->bind->backing` (R)} と sid の書き換え。平面は `p->plane[].s`。`p->n` = 0 (能力の問い) の時だけ、平面は 64×64 の `gfx2_video_planes(s->f.fmt, …)` の形で `gfx2_probe_surf` が作り、写しの `f.w = f.h` = 64、`src` = {0,0,64,64}、`target` = {0,0,128,128} にする。`check` の欄は 0、ほかは `s` のまま。
  4. `gfx2_ext_single(a, &rec.h, ref, 5, NULL, 1, &how)`。0 でない番号は返す。`how == GFX2_HOW_HW` なら 0、違えば NOSYS。
  - front を引いて `ref[5]` と写しを作る所は、下の `overlay_blit_emit` と同じ static の 1 本にする。
- `int overlay_blit_emit(struct layer_head *h, const struct layer_candidate *c, const GXRect *r)`: 候補 `c` だけを読む (`h->current`・`h->overlay` は読まない)。`clip` = `r` と `c->clip` の交わり。空なら 0。記録は、`f` = {`c->params.fmt`・`c->w`・`c->h`}、平面 = `c->frame[]`、`src`・`target`・`filter`・`key_mode`・`key` = `c->params`、`head` = `h->head`。`gfx2_ext_single(a, &rec.h, ref, 5, &clip, 0, &how)` の番号をそのまま返す。借りた面には R の fence が付くので、SET で面を替えた後の lock は写しの終わりを待つ。
- **`transition`** (V/layer_head.c)。上から順に:
  1. `reroute`: 仮の `video_plan` の `how` を `GFX2_HOW_SW` にし (借りた面は SW に落とせる)、`overlay_route(…, &c->how, &c->blit)`。見えない候補は `how` と一緒に `blit` も 0。
  2. **番地だけの更新**: `address_only` は `blit` が同じ事も見る。装置の層は今のまま (`h->res[0].issued` の時だけ `display`)。`blit` の候補は `overlay_blit_emit(h, &c[0], &c[0].clip)` だけを呼ぶ。どちらも 0 の後に `h->current[0] = c[0]`、0 以外はその番号で返す (`current` は前のまま。`replace` が新しい候補を片付ける)。
  3. カーソルの重なり (今の行): SW に落とす時に `c[0].blit = 0` も。その次の「借りた面が HW でなければ NOSYS」の行は消す。
  4. `prepare` の輪・`display` の輪は `!c[i].blit` の候補だけ。前の層を止める輪の「そのまま続ける」条件にも `!c[i].blit` を足す (装置の層から描いて写す道へ替わる時に、前の層を止める)。`prepare` が NOSPC・NOSYS の時は、借りた面でも SW に落とす (今の `goto reject` を消す)。
  5. `prepare` の輪の後の重なりの判定 (カーソルが `prepare` で SW に落ちた時) は、断る代わりに `c[0]` を SW に落とす: `res[0]` が新しく取った物 (`h->res[0]` と違う) なら `release` して `res[0]` を 0 に、`c[0].how = GFX2_HOW_SW`、`c[0].blit = 0`。
  6. ここで `c[0].frame[0] && c[0].how == GFX2_HOW_SW` なら `video_snapshot_frames((struct video_read_view *)c[0].video)`。0 以外は `goto reject` (表示はまだ何も変えていないので、前の物が残る)。写しを取るのはこの 1 か所だけ。
  7. `display` の輪の後、`c[0].visible && c[0].blit` で、`kind != 1` か `h->current[0].blit` = 0 なら `overlay_blit_emit(h, &c[0], &c[0].clip)` (装置の層の `display` に当たる)。失敗は `lost` へ。カーソルだけの更新 (`kind` = 1) では動画の箱を塗り直していないので、もう一度は出さない。
- **`layer_present`** (V/layer_present.c): `hit` に `!c->blit` を足す (`blit` の時 `how` は HW なので、効くのは「装置の層の箱」を数える 3 か所: `layer_rows_hit`・`compose` の 0 塗り・`end` を切る行)。帯の輪が全部 0 で終わった後に 1 回だけ、`h->current[0].visible && h->current[0].blit` なら `overlay_blit_emit(h, &h->current[0], r)`。0 以外は `h->done = 0` にしてから (箱を含む矩形の全部を次の present でやり直す)、輪の中と同じ番号の扱いで返す。裏を写す命令と動画の命令は同じ輪に順に入るので、待ちは置かない。
- 箱を消す・動かす時: front に残った動画は、今の `layer_repaint_change` が古い箱を裏から塗り直して消す (`blit` の箱も「前の候補の箱」として通る)。新しい候補が blit で箱に SW カーソルが重ならない時は、下地を ops->present(箱) で写す。park・`gfx2_layer_lost`・持ち主の終了は `overlay_drop` が面を返すだけで、front への命令は出さない。

**CPU で読むための写し (V/video_snapshot.c、C4b)**
```c
int video_snapshot_check(const struct video_plan *p);      /* path が NONE の平面を全部 READBACK で読めるか。0 か NOSYS */
int video_snapshot_frames(struct video_read_view *v);
```
- 今の `video_snapshot`・`video_snapshot_fill` は署名も順もそのまま。`video_snapshot_fill` の中だけ 2 か所を替える: (1) NONE の平面を断る行 → `video_snapshot_check(p)` が 0 でなければ NOSYS (頁を取る前)。(2) 行を写す輪 → NONE の平面だけ 64 行ずつの READBACK の帯。帯の失敗は、取った頁を返してその番号 (`out` は変えない)。
- `video_snapshot_frames(v)`: 呼び手が `fmt`・`w`・`h`・`n`・`live[]`・`alloc_owner` を入れて渡す。`v->npages` が 0 でなければ何もせず 0 (写しは 1 回だけ取る。借りている間は upload・lock が BUSY なので中身は変わらない)。中は `live[]`・`n` を手元の `struct video_plan` に、`fmt`・`w`・`h` を手元の `GFX2_VideoFrame` に写し、`video_snapshot` と同じ順で全部の平面の `video_begin(…, GFX2_CPU_R)` (前の書きを待つ) → `video_snapshot_fill` → `gfx2_cpu_end`。成功の時だけ `*v` が替わる。
- 帯 1 つの exec は static 1 本が作る (`video_snapshot_check` は最初の帯で同じ物を使う)。欄は `edge_exec` (V/transfer_rows.c) の読みの枝と同じ: 矩形 `{0, y, 幅, min(64, 残りの行)}`、幅 = `row_bytes` ÷ 形式の byte (面は 16 の倍数に切り上げてあるので、面の幅は使わない)。`GFX2_Op` = {`op` READBACK、`rop` SRCCOPY、`src` = 面の sid、`sx`・`sy`・`sw`・`sh` = 矩形、`pitch` = `row_bytes`}、`struct gfx2_exec` = {`op`、`src` = 面、`clip` = 矩形、`cpu` = 写しの中のその行、`cpu_pitch` = `row_bytes`、`planemask` = 形式の全部の bit}。**`clip` を空のまま渡さない** (後端の `check` は空の `clip` を条件を見ずに通す)。adapter は `gfx2_adapter_get(面->adapter)`。`video_snapshot_check` は、面が VRAM でないか `a->be->check(a->ctx, &ex)` が 0 でなければ NOSYS。写しは `a->be->readback(a->ctx, &ex, 写しの中のその行)`。平面の形式は器の形式 (INDEX8・RGB565・XRGB8888) なので、2D の READBACK がそのまま通る。
- 借りた面は写しを取った後も借りたままにする。写しの頁と借りた面は、どちらも `overlay_drop` が返す。カーソルが離れて HW に戻る時は `frame[]` をそのまま使う。
- **動画の写し 7 の SW も同じ関数で落とす**: `plan_blit` は `video_plan_input` の直後に、`out->how` が NOSUPPORT で `video_snapshot_check(out)` が 0 なら `out->how = GFX2_HOW_SW` に戻す (UPLOAD は戻さない)。`video_blit` は `src` に `.alloc_owner = LEDGER_OWNER_KERNEL` も入れ、`src.live[]` を埋める輪の後、NONE の平面が 1 枚でもあれば `video_snapshot_frames(&src)` を呼び (失敗はその番号)、そこから後の**全部の `return` の前**で `video_drop_snapshot(&src)` (写していなければ何もしない)。平面の `video_begin`・`gfx2_cpu_end` は待つだけなので今のまま残す。C5b でこまが VRAM に置かれるので、これが無いと「後端が断った写し (INDEX8 の画面など)」が SW でも出せなくなる。

### 4.5 flip (H4)
**今の作りを残す**: `gfx2_surf_quiesce` で描き終わりを待ってから `be->flip`。発行を後回しにすると、次の呼び出しが無いアプリの最後の 1 枚が出ない。変えるのは次の 3 つ:
- 画面の裏があっても、`gfx_fullscreen_owner()` が真なら通す。WM の下は BUSY のまま。SW の層か動画が見えている時は BUSY。
- 切り替えが済んだら (`gfx2_flip_poll`)、裏の全体を dirty にする。次の present が新しい front へ全部を写す。切り替え待ちの間の present は BUSY。
- head 1 の戻し: v1 の別名が無い head は `be->mode_set(ctx, head, 0, NULL, NULL)` で消し、0 なら走査の参照を外す。GF の `gf_v2_mode_set` は「head 1・mask 0・NULL」をその head だけ止める物として受ける。
- flip した後、元の走査の面 (`gfx2_head_info` の最初の `scanout_sid`) へも `gfx2_flip` で戻せる (その面は SCANOUT の用途を持ち、持ち主は呼び手)。`gfx2_draw_flip(g, NULL)` (L6) が使う。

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
   DRAW への LINE・ROP4・透明 MONO は帯に回す前に `gfx2_plan_draw_hw` でカードに聞き、受けた時は clip 全体を dirty にする。DSTKEY つき COPY も、中核が裏の面を使って 3 つの写しを発行した時は clip 全体を dirty にする。鍵つき HOSTDATA は `gfx2_plan_route` の ROUTE_SYNC の枝で、SRCKEY があり `binding->backing` がある時だけ ROUTE_BAND にする。裏が RAM の時は今のまま。
3. **重なる行をまとめる** (V/layer_present.c `layer_present`)。SW の層が当たる行は 1 行ずつでなく、続けて当たる行を `h->row_bytes / (r->w × h->cpp)` 行まで 1 回の `rows` で読み、行ごとに重ねて `front_row`。`repaint` と同じ形。`h->row` は 16 KiB 以上あるので大きさは変えない。
4. **cirrus・trident の答え**: sys/include/display_provider.h に `u32 native_hw;` (GFX2_CAP2D の bit)。sys/platform/pc98/gfx_selector.c で cirrus = FILL・COPY、trident = FILL・COPY・LINE。V/caps.c の `gfx2_caps` で `c.caps2d_hw |= a->provider ? a->provider->native_hw : 0;`。
5. **of_fb の色数**: `shim_caps` の `palette_entries = 0` の行を消す (`gfx2_caps_from_v1` の 256 が残る)。
6. **heap を作り直さない** (V/backend_reg.c `adapter_heap_init`): その adapter の、別名でない VRAM の面が FREE 以外で残っていれば何もせず返る。
7. カーソルの大きさの答えは変えない (SW でも 64×64 を受けるので正しい)。`gfx2_check_op` も変えない (§2)。

検査: gfx2_plan_actual・gfx2_how (NOSUPPORT の期待のうち VRAM の面)、gfx2_cursor_layer・gfx2_video_caps は回して見る。受入: 今の `gfxdiag` と、GeForce で鍵つきの絵を出すアプリ 1 本。

### 5.2 H2 — VRAM の番地と写像
- 機種のヘッダ `platform_vram.h` を 1 本ずつ新しく: `static inline void *platform_vram_va(u32 phys)`。PC-98 = `P2V_IO(phys)`、PowerMac = 供給が写した窓の中なら VA、外は NULL。V/v1_bridge.c・V/lock.c・gfx_core_surface.inc・gfx_core_framebuffer.inc (2 つ) の `P2V_IO` を替える。NULL は NOSYS。
- `gfx2_surf_page`: 先に `be->vram_map_attr` を見る。0 でなければそれを使い、`platform_vram_va` は引かない (窓の外の面も写せる)。0 なら `platform_vram_va` から今の式で出す。この順は Rage の R4a-2 が入れる ([RAGE128_DRV_DESIGN](../ppc/RAGE128_DRV_DESIGN.md) §7.2)。
- sync_write.c `gfxsync_row_write` の 2・4 byte の書きを LE の口 (x86 は素の書き、ppc は `stwbrx`・`sthbrx`) に。v1 の `cursor_image` の型の注記を「LE の語」に。

### 5.3 H3 — GART
- V/gart.c: 固定の 2 つの配列を adapter ごとの表に替える。
```c
struct gart_table { struct layer_pages mem; u32 n; u32 *pfns, *owners; };
static struct gart_table gart[GFX2_MAX_ADAPTERS];
```
  最初の確保の時に `caps.gart_bytes / 4096` 個ぶんを `pages_alloc` で取る。後端が替わっても、GART の面が 1 枚でも残る間は表を動かさない (貸した PFN の番地が移らない)。0 枚で大きさが違う時だけ取り直す。
- 頁は `pgalloc_alloc_n_owner` の上限に `be->gart_pfn_limit` (0 = 物理の上端)。GF = 0、Rage = 16 MiB の頁の番号。
- GF の `gart_bytes` を表の実際の大きさ (128 MiB) に。Rage は輪の 17 頁を除いた数を答え、`gart_bind` の中でずらす。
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
| Gz | 届かないコードを消す。**先に** V/layer_head.c の `layer_head_adopt` を `a->v1->cursor_show` から `a->be->cursor_show` に替える。消す物・残す物・検査の直しの一覧は 3g §4.12。診断だけが使う性能の段・電圧・ファン・状態の保存と、G7c が使う tile は残す |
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
| C4b | 重ね合わせ: 描いて写す道、SW に落ちる時の写し | V/overlay.c・layer_private.h・layer_present.c・layer_head.c・video_snapshot.c・video.h・video_blit.c・video_plan.c | 170 | 30 | C4a、C5a | §4.4、§4.1 の「単独の記録」 | gfx2_overlay、gfx2_video_order |
| C5a | COMPOSITE・動画の写し・装置の値を `ext` で | V/extended.c・extended.h・extended_2d.c・video_plan.c・video_ext.c・video.h・video_caps.c・owner_release.c・gfx2_int.h (`prop_*` の形) | 210 | 30 | C3b | §3.2、§4.1 の「単独の記録」から後ろ、3d §2.5 | gfx2_composite、gfx2_video_blit |
| C5b | MPEG の記録をマクロブロックに (公開の型の大きさが変わるので ABI の世代を 1 つ上げる)、ライブラリの入口 | os32_gfx2_mpeg.h・os32_gfx2_video.h と Rust の写し、V/ext_list.c・extended.c・extended.h、U/ の mpeg_*.c・mpeg_int.h・video_frame.c、gfxdiag_mpeg.h | 230 | 120 | C3b | 3d §6、§8 の 6 | gfx2_mpeg_sdk、gfx2_mpeg_export、gfx2_mpeg_prefix |
| Ga | GF の申告を合わせる | GF/gf_v2_ops.c | 15 | 6 | — | §6 | gfx2_video_caps、gfx2_gf_user_mode |
| Gb | 2D の受け口 (GAP 17・18) | GF/gf_v2_preflight.c・gf_v2_tables.c・accel_mono.c・accel_rop.c | 150 | 10 | G0 | §6 | gfx2_gf_preflight、gfx2_masked_rop |
| Gc | カーソル (GAP 23) | GF/layer_cursor.c | 40 | 10 | — | §6 | gfx2_gf_cursor_layer |
| Gd | clone・起動の時の端子 (GAP 25) | GF/gf_v2_display.c・display/service.c | 100 | 5 | H4 | §6 | gfx2_gf_display |
| Ge | fence の割り込み (GAP 29) | GF/gf_v2_fence.c・irq.c・fence.c | 80 | 0 | — | §6 | — |
| Gp | PLL の関門 (GAP 31) | GF/display/pll_program.c | 2 | 3 | — | §6 | gfx2_gf_pll |
| Gz | 届かないコードを消す | sys/conf/modules.mk、build/hwdev.mk、V/layer_head.c、GF/backend_geforce.c・service.c・internal.h・feature5_rom.c・feature5.h、GF/display/ の modeset.c・checks.c (消す)・load_row.c (消す)・hw_state.c・hw_state.h・palette.c・blank.c、sys/include/video_service.h、GF/gf_v2_weak.c (fixture へ移す)、tests/gfx/gfx2_gf_channel.py・gfx2_layer_issue.py・gfx2_gf_display.py、tests/registry.toml、tests/support/fixtures/gfx2/gfx2_gf_pll.c・gfx2_tmds_budget.c、HAL_V2_DESIGN.md | 5 | 650 | Gd、C4a | §6、3g §4.12 | 3g §4.12 の終わりの表 |
| G1a | 積む口 | GF/push.c・command.h・command.c、hwdev の契約の生成物 | 60 | 0 | — | 3g §4.2 の「命令の予約」 | gfx2_gf_channel |
| G1b | 3D の object・初期の語・`ext` の枝・caps の枠 | GF/gf3d.h・gf3d_objects.c・gf3d_list.c・gf3d_layout.c (`gf3d_level` のスタブ)、gf_v2_ops.c・gf_v2_life.c・accel_objects.c (印を消す)、modules.mk | 340 | 5 | C3b、G1a、Ga | 3g §4.1〜§4.3 | gfx2_gf_user_mode |
| G2 | 描き先・消し・枠 | GF/gf3d_target.c | 280 | 0 | G1b、C2 | 1 冊目 §3.3、3g §4.4・§4.13 | — |
| G3 | 頂点と図形、固定の頂点 | GF/gf3d_draw.c | 330 | 0 | G2、H3 | 3d §3、3g §4.5 | — |
| G4 | 深度・stencil・混ぜ・塗り方 | GF/gf3d_state.c | 230 | 0 | G2 | 3g §4.6 | — |
| G5a | texture の結び (線形) | GF/gf3d_texture.c | 220 | 0 | G2 | 3g §4.7 の「texture」、§4.8 の `gf3d_level` | — |
| G5b | 固定の fragment。**ここで `tier3d_now` = 1 にする** | GF/gf3d_fragment.c | 320 | 0 | G3、G4、G5a、G7a | 3d §3、3g §4.2 の置き場の表、§4.3 の `gf3d_emit`、§4.7 の「固定の fragment」 | — |
| G6 | プログラムと定数 | GF/gf3d_program.c | 170 | 0 | G5b | 3d §2.1、3g §4.5 の終わり | — |
| G7a | `layout` (2 の累乗の 2D も線形で答える。swizzle は G7b で入れる) | GF/gf3d_layout.c・gf_v2_ops.c、V/fence.c・cursor_layer.c | 230 | 0 | C2、G1b | 1 冊目 §4.2、3g §4.8 の `gf3d_layout` から「並びのまとめ」まで | — |
| G7b | COPY (swizzle・割り・縮めて出す) | GF/gf3d_copy.c、accel.h・accel_scale.c・gf_v2_ops.c・gf_v2_weak.c、tests/support/fixtures/gfx2/gf_v2_ops.c | 330 | 0 | G7a、G3、G5b、G9a | 3d §2.3、3g §4.2 の置き場の表、§4.8 の `gf3d_layout_swizzle` と「COPY」 | `gf3_scale_emit` の代わりを持つ fixture |
| G7c | tile の面 (GAP 21) | GF/gf_v2_alloc.c・gf_v2.h・tile.c・feature5.h・backend_geforce.c・gf3d_layout.c | 120 | 0 | G7a | 3g §4.8 の `gf3d_layout_tiled` と「`tiling` の枠」 | — |
| G8 | query・条件・MSAA・点と模様 | GF/gf3d_query.c、gf3d_state.c | 230 | 0 | G1b、G4、G7b | 3d §2.4、3g §4.6 の「追加の組」、§4.8 の「query」 | — |
| G9a | 拡大・YUV・GART (GAP 13・16・19) | GF/gf_v2_preflight.c・gf_v2_tables.c・accel_scale.c・accel_surface.c・gf_v2_ops.c | 220 | 25 | Ga、Gb | §6 | gfx2_gf_preflight、gfx2_video_caps |
| G9b | 3D の四角 (ALPHA・鍵つきの COPY・COMPOSITE・動画の写し・重ね合わせの写し) と斜めの線。上下の rop が違う ROP4 は、0xaacc だけを今の 2D の命令 3 つに開く (GAP 14・15・16) | GF/gf3d_quad.c・gf3d_fragment.c・gf3d.h・gf_v2_preflight.c・gf_v2_ops.c・gf_v2.h | 330 | 0 | G5b、G4、C5a | 3g §4.2 の置き場の表、§4.7、§4.9、1 冊目 §4.1 の「単独の記録」・§4.4 | gfx2_composite |
| G10a | PMPEG の文脈と割り込み | GF/gf_mpeg.c・irq.c・fifo.c・command.h | 230 | 0 | G1b | 3g §4.2 の置き場の表、§4.11 の 1 | — |
| G10b | PMPEG の命令 | GF/gf_mpeg.c | 350 | 0 | G10a、C5b、H3 | 3d §6、3g §4.11 | — |
| G11 | 装置の値 (GAP 27・28) | GF/gf_prop.c・gf_prop.h・volt.c・feature5.h | 200 | 0 | C5a、G1b | 3d §2.5、3g §4.10 | — |
| R8a | Rage: 土台・描き先 (その `layout`)・消し | R/r128_3d.c・r128_v2.c (`.layout`) | 350 | 0 | R4b、R7、C3b、C2 | 3d §5・§5.1 | — |
| R8b | Rage: 頂点と図形 | R/r128_3d_draw.c | 250 | 0 | R8a (面の頂点は R4c) | 3d §3・§5・§5.1 | — |
| R8c | Rage: texture とその `layout`。ここで `tier3d_now` = 1 | R/r128_3d_tex.c・r128_v2.c (能力の 1 行)、V/surface.c (今までの形の TEXTURE も `layout` に聞く)、GF/gf3d_layout.c (今までの形は NOSYS の 1 行) | 370 | 0 | R8d | §4.2、3d §3・§5・§5.1 | — |
| R8d | Rage: 深度・混ぜ・霧 | R/r128_3d_state.c | 250 | 0 | R8b | 3d §5・§5.1 | — |
| L1 | ライブラリ: 束・影・頂点の置き場・出す | os32_g3d.h・os32_g3d_table.h (新)、sdk/g3d/stub.c (新)、userland/lib/g3d/ (新)、build/shlib.mk の 6 行、build/libs.mk の 1 行、tools/mkshlib.py (`--c-table`)、os32_generations.h (印のマクロ)、U/surface.c・os32_gfx2_draw.h (`gfx2_draw_ident`)、userland/deploy.yaml | 650 | 0 | C1 | 3d §2・§3、3l §7.1 | — |
| L2 | 行列・変換・照明・切り落とし | userland/lib/g3d/ | 450 | 0 | L1 | 3l §7.1 の C・D、§7.1a | — |
| L3a | CPU の描き手: 図形・深度・stencil | 同上 | 420 | 0 | L1 | 3d §3、3l §7.1 の C・D、§7.2 (「受け渡し」まで自分で置く) | — |
| L3b | CPU の描き手: texture・mip | 同上 | 400 | 0 | L3a | 3d §3、3l §7.2 | — |
| L3c | CPU の描き手: env・霧・鍵・混ぜ・模様 | 同上、os32_gfx2_3d.h (`stipple` の注記) | 300 | 0 | L3b | 3d §3、3l §7.2 | — |
| L4a | NV40 の頂点の組立て | 同上 | 300 | 0 | L1 | 3l §7.3 | — |
| L4b | NV40 の fragment の組立てと定数 | 同上 | 380 | 0 | L4a | 3l §7.1 の E、§7.3 | — |
| L5g | 窓へ出す口: `gfx2_draw_copy_sid`・`os32gui_surface_copy_sid`。libos32gui の口が 1 本増えるので、.shlib と GUI のアプリは同じビルドで配る | U/transfer.c・os32_gfx2_draw.h、userland/rust/libos32gui (shlib.rs・draw.rs)、sdk/gui/stub.c・os32_gui_client.h、sdk/rust/os32api/src/gui/stub.rs | 70 | 0 | — | 3l §7.4 の頭 | — |
| L5 | 見本 `g3ddemo`、`gfxdiag 3d`・`dev` | userland/cmds/g3ddemo.c (新)、gfxdiag.c、build/apps.mk・app.conf、assets/i18n/ja.po・en.po、userland/deploy.yaml | 380 | 0 | L2、L3c、C3b、L5g | §8、3l §7.1・§7.4 | — |
| L6 | gx: 2 つ目の画面・flip・帰線・gamma・DPMS、端子の欄 (GAP 24・26)、gfxmode の新しい語 (端子は保存しない) | U/draw_display.c・context.c・surface.c・modekey.c、os32_gfx2_draw.h、gfxmodes.c、userland/shell/cmd_sys.c、docs/07_shell.md、docs/design/userland/system/gfxmodes.md | 300 | 0 | H4 | §4.5、3l §7.5 | gfx2_gx_extended |

実機で見て決める段 (ソースは定数か 1 関数):

| 段 | 見る物 | 後 |
|---|---|---|
| X1a | 固定の頂点の画面座標の通り方、表の向き、消し、最初の三角形 | G5b |
| X1b | mip・cube・volume (swizzle と線形) の並び、模様の向き、2D や同じ束で描いた直後の texture | G7b |
| X1c | FP16・FP32 の描き先、装置が index を VRAM から読む道 (通れば G3 の index の 1 関数を替える) | G7b |
| X1d | 裏から読む鍵、NV12・bicubic の四角、重ね合わせ。彩度・輪郭が画面の切り替えの後に残るか (残らなければ切り替えの後に書き直す) | G9b・C4b・G11 |
| X1e | PMPEG の命令・割り込み、色差の丸めが SW と合うか | G10b |
| X2 | DVI・TV・2 画面・gamma・半透明カーソル・上の解像度。**モニタの直結が要る。その段でユーザーに声を掛ける** | Gc・Gd・Gp・L6 |

**並べ方**: 最初は **C1 と H1** (触るファイルが 1 つも重ならない)。Ga・Gc・Ge・Gp・G1a・H4 も互いに独立で、枠が空いた時に足せる。C1 の後: {H2, H3}・{C3a}・{L1 → L2・L3a → L3b → L3c、L5g}・{C4a}。C3b の後: G1b → {G2 → {G3, G4, G5a}, G7a → G7c} → G5b → {G6, G7b → G8, G9b}、G11・G10a → G10b (C5b の後)。`gf_v2_ops.c` は Ga → H3 → {G9a、G1b → G7a} → G7b → G9b の順、`display_provider.h` は H1 → C3b の順で 1 本ずつ。
**最初に絵が出る列**: C1 → L1 → L2 → L3a → L3b → L3c → L5g → L5 (CPU の道、両機種)。続いて C3a → C2 → C3b → G1b → G2・G7a → G3・G4・G5a → G5b (GeForce、絵は G5b から)、R8a → R8b → R8d → R8c (Rage)。
**スタブの段** (U163、C3a の前): [GFX3D_STUBS](GFX3D_STUBS.md) の 1〜19・21〜72・108〜112 を置く (済み)。g3d (84〜107 と 114〜120・123〜125) は L1、Rage の 3D (73〜83) は Rage のスタブの段 (R-S) で置いた (済み)、`gfx2_mpeg_macroblocks` は C5b が置く。
- GF の `check`・`emit`・`readback` の頭に「`ext` があれば NOSYS」を置く (C5a が G1b より先でも `op` を読まない)。
- `ext` の 2・7・9・OVERLAY_SET の振り分けは G1b が 3 つの口に全部置く (3g §4.3 の終わりの表)。能力の 3D の欄は `gf3d_caps` が部ごとの `*_caps` を呼んで埋める。
- R8a の「前」の R7 は全部が要る (`r128_engine_use` と、大きさの違う COPY)。Gz は `STUB(` の付いた関数を「呼び手の無い関数」に数えない。
- L6 までは、flip できる面を作る口が INVAL を返すので、全画面の `g3d_present` は写して出す (NOSYS にはならない)。L5g まで窓へは出せない。L4b まで `g3ddemo -p` は「この装置では使えません」。L1〜L3c を動かして見るのは C3b の後。

## 8. 受入 (利用者の入口から、両機種で同じ手順)

1. **C1 の時**: 新しい口 `gfx2_surface_create_ex` は仮の実体で NOSYS。両機種の `make clean` → `make all`、`kapi_sync`・`kapi_abi`、GUI が今までどおり起動する。
2. **`gfxdiag 3d`** (L5)。出る行は両機種で同じ形:
   `gfxdiag 3d driver=<名> route=<cpu|fixed|program> tex=<枚>x<大きさ>` → `gfxdiag 3d volume argb8888 <OK|NOSYS>` → `gfxdiag 3d volume rgba16f <OK|NOSYS>` → `gfxdiag 3d OK`。
   中身: 64×64 の描き先 (色は画面が 32 bpp なら XRGB、ほかは 565。深度は Z24S8 か Z16) → 0x00204060 で消す → 赤 0x00ff0000 の三角形 (8,8)(56,8)(8,56)、z = 0.5 → 同じ所に z = 0.75 の緑 (深度で消えるはず) → `g3d_read` で画素 (16,16) が赤、(60,60) が消した色。成分ごとの差は 8 まで。違えば `gfxdiag 3d FAIL <画素> want=<> got=<>` で 1。3D が使えない機械では `gfxdiag 3d NOSYS` で 1。
   続けて立体の模様を 2 つの形式で描いて全画素を比べる (3l §7.4)。立体の無い装置 (CPU の道・Rage 128) は 2 行とも NOSYS で、FAIL にしない。画素が違えば、その形式の行が `FAIL L<段>(<x>,<y>,<z>) want=<> got=<>` になり 1。
3. **`g3ddemo`**: texture を貼った立方体が照明つきで回り、ESC で終わる。GUI の端末から打てば 256 × 192 の窓、文字の画面のシェルから打てば全画面。窓を動かしても崩れない。`-t` は 100 枚描いて `g3ddemo: 100 枚 <ms> ms route=<道>` の 1 行。道の期待: NP21/W・Trident・PEGC・of_fb = cpu、GeForce = fixed (`-p` で program)、Rage 128 = fixed。`-p` が使えない装置では `この装置では使えません`、CPU が足りなければ `この CPU では 3D は使えません` と出て 1 (文は全機種で同じ)。
4. **C3b の時** (3D の後端が無くても通る): `gfxdiag` の予約の行を、43 の `check` = 1 が NOSUPPORT を返す行に替える。gfx2_reserved_status は、3D を受ける仮の後端で「頂点の範囲が面を越える束は INVAL で、`emit` が 1 回も呼ばれない」に替える。新しい検査は足さない。
5. **`gfxdiag dev`** (GeForce): 温度・ファン・クロック・電圧・段を 1 行ずつ。無い物は `-`。
6. **重ね合わせ・MPEG**: `gfxdiag mpeg` と `gfxdiag overlay` ([GFX_OVERLAY_DIAG](GFX_OVERLAY_DIAG.md))。重ね合わせは形式ごとに照会した道を、MPEG は実行した道を `route=<layer|blit|cpu>`・`mpeg=<hw|sw>` で出す。`route` は SET の `check` = 1 の答えと `gfx2_ext_caps(GFX2_VIDEO_CAP(4, 形式, NEAREST))` から決める: 答えが HOW_SW → `cpu`、HOW_HW で `caps.hw` = 1 (装置に専用の層がある) → `layer`、HOW_HW で `caps.hw` = 0 → `blit`。`mpeg` は `gfx2_mpeg_macroblocks` の戻り値 (HOW_HW → `hw`、HOW_SW → `sw`)。

## 9. 残す違いと、できない物

**機種の間で残す違い**: プログラム・texture 3 枚目以降・cube/volume・異方性・複数の描き先・MSAA・query・tile・浮動小数点の形式・MPEG・装置の値は GeForce だけ (Rage は NOSYS と caps で答える、一覧は 3d §5)。プログラムの語は NV40 の言葉のまま。Rage の深度の面は RAW。GART の頁は Rage だけ 16 MiB より下。

**道の間で残す違い**: 動画の bicubic は、CPU の道が Catmull-Rom、GeForce の描いて写す道・動画の写しが手本の表 (Mitchell–Netravali、B = 3/4) で、輪郭の強さが少し違う。GeForce の bicubic は縦横とも 2 倍以上に広げる時だけ装置で行い、それより小さい倍率は CPU の道になる。

**装置に無い・公開の手順が無い**: GeForce = 専用の重ね合わせ (§4.4 の「描いて写す」で同じ見え方にする)、頂点からの texture、zcull の設定、PVP1、MPEG の IQ、FP16 の混ぜと双線形、色と Z の圧縮、geometry 以降、texture の配列、色表つきの texture、10 bit の走査、描き先ごとの混ぜの式、GART への描画。Rage 128 = MPEG の補助、色表つきの texture、2 つ目の CRTC、頂点の変換。semaphore は輪が 1 本なので要らない。

## 10. 確かめていない事
- どの段も組んでいない・動かしていない。GeForce の 3D と PMPEG の命令は、この機械で 1 度も出していない。NP21/W に GeForce の 3D が無い、も前提のまま。
- 固定の頂点・fragment の語は 3g §4.5・§4.7 に全部書いた。装置で動くかは X1a・X1b で見る。装置ごと・ライブラリの残りは 3g §4.13 と 3l §7.6。
- 描いて写す道は、裏を front に写してから動画を重ねるので、箱の中が一瞬だけ裏の色になる。目に見えるかは X1d。
- 装置の値の書き戻しは、控えた値を同じ口で書き直すだけで、起動の時の PLL の語そのものには戻らない。
- 能力を仮の面で聞いた答えと、本物の面の答えが違う事は無い前提 (後端の `check` は形式・置き場・大きさだけを見る)。
- H1 の 2 (先を読んでから帯で書く) が、裏を RAM に置くより速いかは測っていない。AGP の読み戻しが遅い時は、鍵の多いアプリで G9b が本命になる。
- Ge の「書いて割り込む」が NV44A の M2MF で効くか。
- Rage の全部 (HW2 の読みだけ)。霧の係数の向き、2D と 3D のレジスタの重なり。一覧は [RAGE128_DRV_DESIGN](../ppc/RAGE128_DRV_DESIGN.md) §12。
- UniNorth の AGP が cache を見に来ない事は推測 (掃いて害は無い)。
- GAP の行のうち、線・ROP4 を四角で描く形は手本が無い組み立て。
- 行数は見込み。文書 (HAL_V2_DESIGN・GFX_LIB2_* の「予約は NOSYS」の文など) は、その段で直す。

## 11. 決めた点
1. `gfx2_mpeg_block` を `gfx2_mpeg_macroblocks` に替える (C5b)。
2. 電圧・クロックの書きは、VBIOS の表にある値だけに限る (GFX3D_RECORDS §2.5)。
3. PLL の関門を外す。全画面は画面の裏があっても flip を通す。面の中身は LE。Rage の 3D は 4 段。
