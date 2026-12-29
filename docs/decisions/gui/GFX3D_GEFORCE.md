# GeForce 6200 への訳 (3 冊目: 3D・四角・装置の値・PMPEG)

> 状態: **実装済み** (2026-12-28、G1〜G10)。本文の「まだ無い段」「後の段」「スタブ」は書いた時の順を示す記録。1 冊目は [GFX3D_DESIGN.md](GFX3D_DESIGN.md)、記録の意味は [GFX3D_RECORDS.md](GFX3D_RECORDS.md) (以下「3d」)。
この冊は 3d の §4 で、節の番号は 2〜4 冊目で通し (§1〜§3・§5・§6 は 3d、§7 は [GFX3D_LIB.md](GFX3D_LIB.md))。Ra266 の 6200 (2026-12-28) で `g3ddemo` の立方体 (固定・プログラムの両方の道) と `gfxdiag 3d` が動いた。ほかは実機で未確認 (§4.13)。 GeForce は割り込みと定期の見回りを使わない形に変えた (2026-12-29)。本文の割り込みの説明 (`vblank_irq`、NOTIFY、`drain`) は書いた時の物で、今の形は [layers.md](../../design/drivers/video/geforce/layers.md) が正。
略号: M = Mesa nv30 (MIT)、X・XN = xf86-video-nouveau/src (MIT)、XK = nouveau の dispnv04 (MIT)、XML = envytools の nv30-40_3d.xml、NM = Mesa nouveau_video.c と nvkm の mpeg/nv31.c・nv40.c・nv44.c (MIT)、V = sys/hal/gfx/v2、GF/ = sys/dev/video/geforce。「装置の値」= 番号だけを装置の事実として採った物 (出所を横に書く)。

## 4. GeForce 6200 (NV44A、class 0x4497) への訳

### 4.1 能力の答え
`tier3d` 3、`vs_version = ps_version = 1`、`max_tex_w = h = 4096`、`max_tex_d` 512、`max_tex_stages` 16、`max_streams` 16、`max_rt` 4、`max_aniso` 16、`max_vp_const` 468、`max_samples` 4、`max_prim` 65535、`max_index` 0xffffff (0x1814 の番号の欄が 24 bit)、`max_inline_words` 16000、`y_bias_256` 0。
欄は `gf_v2_ops.c` の `caps` に置き、**その機能の段が入った時に埋める** (段の表の「能力」)。途中の版で嘘を言わない。`tier3d_now` は G5b まで 0 (それまでの段は束の `check` の前で断られ、ライブラリは CPU の道のまま)。G5b で 1・lang 0・2 枚、G6 で lang 1・16 枚。
`gf3d_caps(g, o)`: `!gf3d.ready || gf3d.epoch != g->ch->epoch` なら何も書かない。ほかは `gf3d_target_caps`・`gf3d_draw_caps`・`gf3d_texture_caps`・`gf3d_fragment_caps`・`gf3d_program_caps`・`gf3d_copy_caps`・`gf3d_query_caps` をこの順に呼ぶ (後が前を上書きする)。`caps` (gf_v2_ops.c) は自分の欄を埋めた最後に呼ぶ。 `tier3d_now` が立った時だけ `fmt_surface` に A8・L8・ARGB1555 を加える。VRAM・GART の 1 段の texture・マスク用で、`fmt_render2d`・`fmt_scanout` は広げない。通常の 2D 描画は NOSYS で中核へ戻す。CPU が直接触れない VRAM は帯の READBACK・HOSTDATA で 1 byte を INDEX8、2 byte を RGB565 として画素の byte をそのまま渡す。

| 関数 | 書く欄 |
|---|---|
| `gf3d_target_caps` (G2) | `max_rt` 4 |
| `gf3d_draw_caps` (G3) | `max_streams` 16、`max_prim` 65535、`max_index` 0xffffff、`max_inline_words` 16000 |
| `gf3d_texture_caps` (G5a) | `max_tex_w` = `max_tex_h` = 4096、`max_aniso` 16 |
| `gf3d_fragment_caps` (G5b) | **`tier3d_now` 1**、`max_tex_stages` 2 |
| `gf3d_program_caps` (G6) | `vs_version` = `ps_version` = 1、`max_tex_stages` 16、`max_vp_const` 468 |
| `gf3d_copy_caps` (G7b) | `max_tex_d` 512 |
| `gf3d_query_caps` (G8) | `max_samples` 4 |

### 4.2 土台 (G1a・G1b)

**置き場の表** (3D・四角・PMPEG の全部。ほかの節はこの表を指す)

| 物 | どこ | 位置・大きさ | 寿命 |
|---|---|---|---|
| 固定の fragment の輪 (G5b・G9b) | VRAM の予約 | `base` + 枠 × 1024。枠 0〜1019 (1020 枠) | 予約は 1 回取ったら返さない |
| INDEX8 の色の表 | VRAM の予約 | 枠 1020 | 256 色。初回と表の変更時に IFC で置く |
| COPY の四角の fragment (G7b) | VRAM の予約 | 枠 1021 | `gf3d.blit_fp` = 0 の時に置く |
| bicubic の表 (G9b) | VRAM の予約 | 枠 1022・1023 (2 KiB) | `gf3d.bicubic` = 0 の時に置く |
| 3D の fence の notifier | VRAM の予約 | `base` + 0x100000 から 4 KiB (先頭の 32 B)。**DMA は 4 KiB 境界から始める** (M nv30_screen.c:563-567) | 同じ |
| query の枠 32 × 32 B | **instmem** | `gf_inst_alloc(f, 1024, GF2_OBJECT_ALIGN, true, &gf3d.query)`。DMA の番地は `vram_bytes − reserved + query.off` (今の M2MF の notifier と同じ式) | epoch ごとに取り直す。輪の作り直しで結果は消える |
| 3D の object 4 つと DMA の object | instmem | 層 2 の口が取る | epoch ごと |
| PMPEG の文脈 264 語・object (G10a) | instmem | §4.11 | epoch ごと |
| PMPEG の命令と係数 (G10a) | RAM の続きの 28 頁 | §4.11 | 1 度取ったら返さない |
| 頂点プログラムの置き場 512 命令 | 装置の中 | lang 1 = 0 番地から、固定の 6 命令 = 496〜501、四角の 2 命令 = 510・511 | §4.5・§4.8 |

VRAM の予約は 1 つで、大きさ 0x101000、番地は `base = (ch->B & ~0xfffU) - 0x101000` (push の輪のすぐ下)。取れなければ 3D は無し (`gf3d.ready` = 0、`tier3d_now` = 0) で動く。

**する事の順**

| 順 | する事 |
|---|---|
| 1 | GF/command.h に `GF2_RESERVE_MAX` (8174 語) と、`struct gf2_chan` の末尾に `u32 rsvd;` (大きさ 1044 → 1048。hwdev の契約の生成物は作り直す)。GF/push.c に `int gf2_reserve(struct gf2_chan *ch, u32 words, u32 dl)`。決まりは下の「命令の予約」 |
| 2 | VRAM の予約と query の枠を取る (上の表) |
| 3 | object を 4 つ作る。handle は `GF3D_HANDLE(i)` (下。i は `GF3D_OBJ_*`)。FENCE と QUERY は `gf2_dma_new(ch, handle, GF3_CLASS_NOTIFY, GF3_DMA_TARGET_VRAM, GF3_DMA_ACCESS_RW, 先頭, 先頭 + 大きさ − 1, &obj)`。先頭は VRAM の中の番地で、FENCE = `gf3d.base + GF3D_FENCE_OFF` (大きさ 32)、QUERY = 上の表の式 (大きさ 1024)。SWZSURF (0x309e) と CURIE (0x4497) は `gf2_gr_object_new(ch, handle, class, &obj)`。Curie は subc 7 に結ぶ (method 0 に handle)。SWZSURF は作るだけで、結ぶのと DMA を渡すのは G7b |
| 4 | 0x0180 から 13 語: `GF3_HANDLE_NOTIFY` (M2MF と同じ notifier)、VRAM、GART、VRAM、NULL、VRAM、VRAM、VRAM、GART、FENCE、QUERY、NULL、NULL。0x01b4 から 2 語: VRAM、VRAM。VRAM = `GF3_HANDLE_VRAM_DMA`、GART = `GF3_HANDLE_GART_DMA`、**NULL = `GF3_HANDLE_NULL` (数の 0 ではない)**。QUERY を NULL にすると PGRAPH の割り込み 0x80 で輪が閉じる (M nv30_screen.c:627-648) |
| 5 | 初期の語: 0x1450 = 4、0x1ea4 = {0x10, 0x01000100, 0xff800006}、0x1fc4 = 0x06144321、0x1fc8 = {0xedcba987, 0x6f}、0x1fd0 = 0x00171615、0x1fd4 = 0x001b1a19、0x1ef8 = 0x0020ffff、0x1d64 = 0x01d300d4、0x03b0 = 1 << 20、0x1da4 = 0 (M:660-689) |
| 6 | 初期の語の最後に、どの束も変えない既定を 1 回積む: 0x173c (VB_ELEMENT_BASE) = 0 |

**命令の予約** (G1a)

- 上限は command.h の `#define GF2_RESERVE_MAX ((GF2_PUSH_MAX - GF2_PUSH_SKIPS) / 2U - 1U)`。輪の大きさは変えない。
- `gf2_reserve(ch, words, dl)`: `dl` は `gf2_emit` と同じ絶対の期限。words が 0 か上限を超えれば `GF2_EINVAL` で、何も変えない。ほかは `gf2_fault_check` → state が RUN でなければ `GF2_ESTATE` → `push_reserve(ch, words, dl)` → 0 なら `ch->rsvd = words` (足さずに置き換える)。失敗したら rsvd = 0 にしてその番号を返す。
- `u32 rsvd;` は `struct gf2_chan` の末尾に足す (前の欄の位置を動かさない)。`gf2_start` が free を入れる所で 0 にする。いつも rsvd ≤ free。
- `gf2_emit`: 引数の検査は今のまま先に行う。state が RUN で `rsvd >= count + 1` なら、故障の検査も空き待ちもせずに頭と data を書き、free と rsvd から count + 1 を引いて 0。足りなければ rsvd = 0 にして今の道を通る (エラーにしない)。`gf2_push_reference` も頭で rsvd = 0 にする。
- 予約は必ず連続する。末尾の空きが足りなければ、`push_reserve` が先に折り返してから取る。末尾の余りは捨てる。
- 使い切らなかった残りは、次の `gf2_reserve` が置き換える。`gf2_kick` は rsvd を変えない。
- COPY は §4.8 の元の矩形ごと、gf3d_draw は包みごとに割って積む。単位は包み 1 つ (頭 1 語 + data 2047 語まで。埋めた頂点は頂点の境目 = floor(2047 / (stride / 4)) × (stride / 4) 語、index は 0x180c が 4094 個、0x1810 が 2047 個、0x1814 が 2047 語)。包みの前に、残りの予約が包みに足りなければ「この DRAW の残りの語」と上限の小さい方を予約する。この 2 行は gf3d.h の `gf3d_room` (下) の 1 本に置き、初期の語・状態の組も同じ物を使う (G1b)。
- **予約は速さのためだけで、足りなくても正しく積める。** VRAM 間の M2MF と `gf3_scale_emit` は輪の順で実行する。途中で fence を使う処理 (IFC、新たな fragment の置き込み、GART の M2MF、MPEG) の後で予約が足りなくなれば、`gf2_emit` が包みごとに空きを取る。

**GF/gf3d.h に置く物 (G1b)**
```c
#define GF3D_SUBC 7U
#define GF3D_RES_BYTES 0x101000U
#define GF3D_FRAG_BYTES 1024U             /* 1 枠 = 256 語 */
#define GF3D_FRAG_SLOTS 1020U             /* 固定の fragment の輪 */
#define GF3D_FRAG_PAL 1020U               /* INDEX8 の色の表 */
#define GF3D_FRAG_BLIT 1021U              /* COPY の四角 (G7b) */
#define GF3D_FRAG_BICUBIC 1022U           /* bicubic の表、2 枠 (G9b) */
#define GF3D_FRAG_LIST_MAX 546U           /* 1 束の DRAW の上限 (64 KiB ÷ 120 B) */
#define GF3D_FENCE_OFF 0x100000U
#define GF3D_VP_FIXED 496U                /* 固定の頂点プログラムの番地 (命令の番号) */
#define GF3D_GROUP_WORDS 512U             /* DRAW 1 つの前に積む状態の語の上限 */
#define GF3D_DEFAULT_WORDS 256U           /* gf3d_defaults の語の上限。予約の大きさだけに使う */
enum { GF3D_OBJ_SWZSURF, GF3D_OBJ_CURIE, GF3D_OBJ_FENCE, GF3D_OBJ_QUERY, GF3D_OBJ_COUNT };
#define GF3D_HANDLE(i) (GF3_HANDLE_GART_DMA + 1U + (i))   /* i = 4・5 は PMPEG の object と DMA (G10a) */

struct gf3d_frag_cursor { u32 at, slot, key[8]; bool have; };
struct gf3d {
    struct gf2_object obj[GF3D_OBJ_COUNT];
    struct gf_vram_reservation_node node;  /* 常駐。1 回取ったら返さない */
    u32 base;                              /* 予約の先頭。0 = まだ取っていない */
    u32 epoch;                             /* この epoch で gf3d_init を試した */
    u8 ready;                              /* object と初期の語まで済んだ */
    struct gf_inst query;                  /* query の枠 */
    u8 query_kind[32];                     /* 0xff 結果なし、0 隠れの数、1 時刻 (G8) */
    u8 vp_fixed;                           /* 固定の頂点プログラムが 496 番地にある (G3) */
    const GFX2_3dProgram *vp_loaded;       /* 0 番地にある lang 1 の頂点の記録。束の中だけ (G6) */
    struct gf3d_frag_cursor frag;          /* DRAW の輪と最後の鍵 (§4.7) */
    struct gf3d_frag_cursor quad[4];       /* 単色、掛ける、置換、鍵つき (§4.9) */
    const u32 *quad_words;                 /* 直近の動画・マスクの列。NULL は無効 */
    u16 quad_slot;
    u8 pal;
    u8 blit_fp, bicubic;                   /* 枠 1021 (G7b)・枠 1022 (G9b) を置いてある */
};
extern struct gf3d gf3d;                   /* 実体は gf3d_objects.c */
u32 gf3d_slot_rd(struct gf_v2 *, u32 id, u32 k);          /* query の枠の k 語目。gf_inst_read32。失敗は 0xffffffff (= 未完了) */
void gf3d_slot_wr(struct gf_v2 *, u32 id, u32 k, u32 v);  /* gf_inst_write32 */

/* 続く now 語が予約に入っていなければ、残り left 語 (上限まで) を取り直す */
static inline int gf3d_room(struct gf2_chan *ch, u32 now, u32 left, u32 dl)
{
    if (ch->rsvd >= now) return 0;
    if (left < now) left = now;
    return gf2_reserve(ch, left > GF2_RESERVE_MAX ? GF2_RESERVE_MAX : left, dl);
}
/* n / d の F32。0 の向きへ切り捨て。1 <= d <= 2^31。浮動小数点も 64 bit の割り算も使わない */
static inline u32 gf3d_f32(i32 n, u32 d)
{
    u32 a = n < 0 ? 0u - (u32)n : (u32)n, q = a / d, r = a % d, e = 150;
    if (!a) return 0;
    while (q >= 0x1000000u) { q >>= 1; ++e; }
    while (q < 0x800000u) {
        q <<= 1; r <<= 1; --e;
        if (r >= d) { r -= d; q |= 1; }
    }
    return (n < 0 ? 0x80000000u : 0) | e << 23 | (q & 0x7fffffu);
}
```
整数から F32 を作る所は全部 `gf3d_f32` を使う (0〜255 の色は `gf3d_f32(v, 255)`)。

**`gf3d_init(c, ch, dl)`** (gf3d_objects.c、G1b)。呼ぶのは `gf_v2_start` (GF/gf_v2_life.c) の中、`gf_v2_gart_start` が 0 を返した直後 (GART の DMA の object が要るため。`gf3_init` の終わりではまだ無い)。`gf_v2_start` は epoch が変わるたびに走るので、輪を作り直した時も同じ道を通る。
```c
    rc = gf_v2_gart_start(g, dl);
    if (rc) return rc;
    (void)gf3d_init(g->g3, g->ch, dl);          /* 失敗は 3D 無しで進む */
    if (g->ch->state != GF2_RUN) return OS32_ERR_IO;
    g->lost = 0;
```
1. 前に失敗していれば (`gf3d.epoch` が 0 でなく `ready` が 0) `GF3_ESTATE`。語を断られた輪は 2D ごと止まるので、作り直した輪に同じ語をもう一度積まない。`gf3d.epoch == ch->epoch` なら 0。
2. `base`・`node` のほかの欄を 0 に、`query_kind[]` を 0xff にし、**最後に** `gf3d.epoch = ch->epoch` を入れる (前の epoch の inst は F2 の stop が返している。GART の object と同じ型)。
3. `base` が 0 なら予約を取る: `ch->B` が 0x102000 未満なら `GF2_ENOSPC`。`at` (手元) = `(ch->B & ~0xfffU) - GF3D_RES_BYTES`、`gf_vram_reserve(ch, &gf3d, at, GF3D_RES_BYTES, &gf3d.node)` が 0 の時だけ `gf3d.base = at`、違えばその番号を返す。予約は返さない (registry は recover で消えない)。`gf_v2_start` は後端の登録より前に走るので、中核の `heap_range` はこの帯を避ける。
4. `gf2_fence_emit` → `gf2_fence_wait` で輪を空にし、`gf2_fifo_pause`。query の枠を取り、object を FENCE・QUERY・SWZSURF・CURIE の順に作る。途中で失敗したら、作った分を逆順に `gf2_object_del`・`gf_inst_free` し、輪を再開して最初の失敗を返す。全部できたら輪を再開する (失敗はその番号を返す。出した inst は F2 の stop が返す)。再開は、gf_v2_gart.c・accel_objects.c と同じ形の static `resume(ch)` (`gf2_fifo_resume` は void で、失敗は `ch->last_rc` に残る)。
5. subc 7 に上の表の 3〜6 を `gf2_emit` で積み、`gf2_fence_emit` → `gf2_fence_wait`。3〜5 の結果を `[gf3d] init rc=%d` で 1 行出し、0 なら `ready = 1`。失敗は object を消さずにその番号を返す。
6. `gf_mpeg_init` を呼ぶ (失敗は MPEG 無しで進む)。

終了の時にする事は無い (`gf3_fini` は触らない)。GF/accel_objects.c の `STUB(G1b)` の印は消す。

### 4.3 束の実行 (gf3d_list.c、G1b)

骨組みだけを書き、記録ごとの中身は部ごとの関数 ([GFX3D_STUBS](GFX3D_STUBS.md) の 26〜69) を呼ぶ。呼ぶ側が条件を見るので、まだ無い部は NOSYS を返すだけ。

**なめ方は 1 本** (`static int gf3d_walk(struct gf_v2 *g, const struct gfx2_ext *x, int emit, u32 dl, struct gf3d_need *need)`、gf3d_list.c)。`gf3d_check` は `emit = 0`、`gf3d_emit` の 3 回目は `emit = 1` で同じ関数を通る (呼ぶ条件と順を 1 か所にする)。

影 `struct gfx2_3d_state st` を全部 NULL から始め、`gfx2_ext_next` で記録を順に取る。変わった組は bit で持つ: TARGET、RASTER、STATE、VERTEX、VPROG、FRAG、TEX(0〜15)。初めは VPROG と FRAG だけ立てる (ほかは既定を積んである)。頭で `gf3d.vp_loaded = NULL`、手元の 1 bit `ext_on` = 0 (前に積んだ 33 が追加の組を使っていたか)。

| 記録 | する事 (`emit = 0` は左、`emit = 1` は右の関数) |
|---|---|
| 33 | `gfx2_3d_apply`。RASTER・STATE・FRAG を立てる |
| 34 | apply。VERTEX を立てる |
| 35 | apply。TEX(unit) を立て、unit が 0・1 なら FRAG も |
| 36 | apply。stage 0 は FRAG (今の頂点が lang 1 なら VPROG も。0x1ff4 に fragment の `in_mask` が入るため)、stage 1 は VPROG・RASTER・VERTEX (0x1ff0 を固定と lang 1 で別の所が積むため) |
| 38 の op 0 | apply。TARGET と STATE を立てる (混ぜと描き先の形式の組を `gf3d_state_check` が見るため) |
| 40・41 | apply。STATE を立てる |
| 37 | `gf3d_constant_check` / `gf3d_constant` |
| 38 の op 1 | `gf3d_copy_check` / `gf3d_copy`。`emit` = 1 は後で期限を取り直す (下)。続けて全部の bit (TARGET・RASTER・STATE・VERTEX・VPROG・FRAG・TEX 16 個) と `flush` を立てる (四角の道が状態を壊すので、次の 32・39 の前に今の影から積み直す) |
| 42 | `gf3d_query_check` / `gf3d_query` |
| 6 | 続く 6 の列の最初の 1 つで `gf_mpeg_check` / `gf_mpeg_emit` を 1 回呼び、列の残りは飛ばす。後で `flush` を立てる |
| 39 | 下の 1・2 → `gf3d_clear_check` / `gf3d_clear`。後で RASTER を立て、stencil を消したなら STATE も |
| 32 | 下の 1〜8 |
| ほか | `emit = 0` は NOSYS、`emit = 1` は IO |

32 の前に、立っている bit の組だけをこの順で呼び、呼んだら bit を下ろす:
1. `gfx2_3d_rect(x, &st, 39 なら 1, &r)` が 0 (空) なら、この 32・39 は何もせず次へ (bit は下ろさない)。
2. TARGET・RASTER・VPROG のどれか: `gf3d_target_check` / `gf3d_target`。TARGET が立っていた時は `flush` を立てる。
3. STATE: `gf3d_state_check` / `gf3d_state`。続けて、今の 33 が追加の組 (sprite・模様・`sample_off`・`clip_planes`・MULTISAMPLE・ALPHA_COVERAGE・ALPHA_ONE のどれか) を使うか `ext_on` が立っていれば `gf3d_raster_ext_check` / `gf3d_raster_ext` を呼び、`ext_on` = 今の 33 が使うか (使わなくなった時も 1 回積んで既定へ戻す)。
4. VPROG: 頂点が lang 0 (36 が無い時も) なら `emit = 1` の時だけ `gf3d_vertex_fixed`。lang 1 なら `gf3d_program_check` / `gf3d_program`。`emit = 1` で lang 0 かつ `!gf3d.vp_fixed` の時は bit に関係なく呼ぶ。
5. VERTEX: `gf3d_vertex_check` / `gf3d_vertex`。
6. TEX(u): 面があれば `gf3d_texture_check` / `gf3d_texture`。外した unit は `emit = 1` の時に 0x1a0c + 32u = 0 を 1 語積む。
7. FRAG: fragment が lang 0 なら `gf3d_fragment_check` / `gf3d_fragment`。lang 1 なら `gf3d_program_check` / `gf3d_program` (4 で呼んでいれば呼ばない)。
8. `emit = 1` で `flush` が立っていれば 0x0110 = 0、0x1710 = 0、0x1fd8 = 2、0x1fd8 = 1 を積んで下ろす。→ `gf3d_draw_check` / `gf3d_draw`。

`emit = 1` では 2 の前に `gf3d_room(ch, GF3D_GROUP_WORDS, need->words, dl)` を呼ぶ。どの関数も 0 以外を返したら、そこでその番号を返す。

**束の期限**: 38 の op 1 は、`RUN(gf3d_copy, rec)` の直後に期限を取り直す (道によらず、COPY 1 つごとに 2 秒)。

```c
if (emit && gf_v2_deadline(g->ch, GF3_TIMEOUT_US, &dl)) return OS32_ERR_IO;
```

`dl` は値渡しなので、`gf3d_emit` の `dl` は古いまま残る。このため束の終わりの 0x0110 は `gf3d_walk` が積む: 最後の `return 0;` は `return emit ? word(g, 0x0110, 0, dl) : 0;`。GF/accel.h の「dl は取り直さない」は 1 回の転送の中の決まりで、変えない。

`struct gf3d_need` の意味: `words` = 積む語の上限 (予約の大きさを決めるだけ。少なくても正しく積める)、`frags` = fragment が lang 0 の DRAW の数 (0 なら 1 回目を飛ばす)。各 `*_check` が自分の分を足す。

**`gf3d_check(g, x)`**: `!gf3d.ready || gf3d.epoch != g->ch->epoch` なら NOSYS (能力はキャッシュなので、ここでも断る)。ほかは `gf3d_walk(g, x, 0, 0, &need)` の答え。

**`gf3d_emit(g, x)`**: 返すのは 0 か `OS32_ERR_IO` だけ (ほかの番号は全部 IO にする)。
0. `ready` と epoch を見る。`gf_v2_deadline(g->ch, GF3_TIMEOUT_US, &dl)`。`gf3d_walk(g, x, 0, 0, &need)` で `need` を得る。
1. **固定の fragment**: `need.frags` が 0 でなければ `gf3d_fragment_upload(g, x, dl)` (§4.7。中で `gf3_ifc` が fence を出して待つので、`rsvd` は 0 に戻る)。
2. **既定**: `gf2_reserve(ch, min(need.words + GF3D_GROUP_WORDS, GF2_RESERVE_MAX), dl)`。続けて `gf3d_defaults(g, dl)` (128。G9b の四角も同じ物を呼ぶ)。積む語: 0x1a0c + 32i = 0 (i = 0〜15)、0x1dac = 0、0x147c = 0、0x1ee8 = 0、0x1d7c = 0xffff0000、0x1478 = 0、0x1e98 = 0x01000000、`gf3d_state(g, NULL, &既定の影, dl)` (全部 NULL の影)、0x1710 = 0、0x1fd8 = 2、0x1fd8 = 1、0x1718 = 0 を 3 回。
3. **記録の順に**: `gf3d_walk(g, x, 1, dl, &need)`。
4. 最後の 0x0110 = 0 の 1 語は `gf3d_walk` の終わりが積む (取り直した期限を使うため)。`gf3d_emit` は積まない。

面の段の位置と pitch は、部の関数が `gf3d_level` (§4.8) で引く。texture・描き先の置き場が SYSMEM の時は各 `*_check` が NOSYS。
能力が古いまま 3D が使えなくなった時 (recover の後に `gf3d_init` が失敗した時) は、束が NOSYS (HOW_NOSUPPORT) で返る。
2D の object は別の subc で、3D の状態と混ざらない。描いた面を後の 2D が読む時は fence の番号が後なので、輪の順で足りる。

**口の表の振り分け** (gf_v2_ops.c、G1b が全部置く。まだ無い段の関数はスタブが断る)

| `ext` の番号 | `check` | `emit` | `readback` |
|---|---|---|---|
| 43 | `gf3d_check(g, x)` | `gf3d_emit(g, x)` | `gf3d_query_read(g, x, buf)` |
| 2・7・4 (OVERLAY_SET) | `gf3d_quad_check(g, ex)` | 締め切りを取って `gf3d_quad_emit(g, ex, dl)` | NOSYS |
| 9 | `gf_prop_check` | `gf_prop_set` | `gf_prop_get(g, rec, (i32 *)buf)` |
| ほか | NOSYS | IO | NOSYS |

`emit` の答えは 0 か IO に直す。9 だけは番号をそのまま返す (中核が LOST にしない)。

### 4.4 描き先・消し・枠 (G2)

**`gf3d_target_check`** の NOSYS: 色が RGB565・XRGB8888・ARGB8888 でない、深度が Z16・Z24S8 でない (狭い形式を 32 bit で書くと面の外へ出る。浮動小数点の色は X1c で描けた形式だけ、表に足して通す) / `gf3d_level` が NOSYS / 位置が 64 の倍数でない (小さい mip。COPY で置く) / 線形で pitch が 64 の倍数でない・0xffff を超える。`need->words += 50` (色 4 枚と枠を全部積む時の数)。

**`gf3d_target(g, x, st, dl)`** が積む語 (この順。W・H は `gfx2_3d_ref_size` の幅・高さで、標本の倍は掛けない):

| method | 語 |
|---|---|
| 0x1da4 | 0 |
| 0x0200 (3 語) | W << 16、H << 16、形式 |
| 0x02b8 (4 語) | 0、0、(W − 1) << 16、(H − 1) << 16 |
| 0x022c | 深度の pitch。深度が無ければ色 0 の pitch (いつも積む) |
| 0x020c (3 語) | 色 0 の pitch、色 0 の位置、深度の位置 |
| 0x0218 (2 語) | 色 1 の位置、pitch (2 枚以上) |
| 0x0288、0x0280 | 色 2 の位置、pitch (3 枚以上) |
| 0x028c、0x0284 | 色 3 の位置、pitch (4 枚) |
| 0x0220 | (1 << ncolor) − 1。2 枚以上は \| 0x10。色が無ければ 0 |
| 0x1d88 | H (原点と中心の旗は 0) |
| 0x0a20 (8 語) | 固定の頂点か 33 の `scale[0]` = 0: 0、0、0、0、0x3f800000 × 4。ほかは `translate[0..3]`、`scale[0..3]` |
| 0x0394 (2 語) | 同じ条件で 0、0x3f800000。ほかは `znear`、`zfar` |
| 0x0a00 (2 語) | W << 16、H << 16 |
| 0x08c0 (2 語) | `gfx2_3d_rect(x, st, 0, &r)` の r.w << 16 \| r.x、r.h << 16 \| r.y。答えが 0 (空) なら積まない (39 の前にだけ起きる。消しは自分の矩形を積む) |

- 形式の語 = 並び \| 色 \| 深度 \| 標本。並び: 線形 0x100、swizzle (`gf3d_level` の `linear` が 0) 0x200 \| log2(W) << 16 \| log2(H) << 24。色: 565 = 3、XRGB = 5、ARGB = 8、RGBA16F = 0x0b、RGBA32F = 0x0c、R32F = 0x0d。深度: Z16 = 0x20、Z24S8 = 0x40。標本: 2 = 0x3000、4 = 0x4000。
- 色が無い時: 深度が Z24S8 なら色 8、Z16 なら 3。位置と pitch は深度の物を色 0 にも入れる。深度が無い時: 色が 2 byte なら 0x20、ほかは 0x40。深度の位置と pitch は色 0 の物を入れる (M nv30_state_validate.c と同じ)。
- 位置 = 面の `gpu_off` + `gf3d_level` の off。VRAM の DMA の中の番地。**swizzle の描き先の pitch の語は 4096** (装置は使わないが、段の本当の pitch は 64 に届かず受けない。M nv30_miptree.c:569 と同じ値)。
- 描く範囲は scissor の語だけで切る (viewport の枠はいつも描き先の全体)。33 の SCISSOR が無い時も `gfx2_3d_rect` の答えを積むので、「切 = 0x10000000」は使わない。

**`gf3d_clear_check`**: NOSYS は無い (浮動小数点の色は中核が断る)。`need->words += 10`。
**`gf3d_clear(g, x, st, c, dl)`**: `gfx2_3d_rect(x, st, 1, &r)` が空なら 0。積む語: 0x08c0 (2 語) = r.w << 16 \| r.x、r.h << 16 \| r.y → mask の bit 1 (stencil) があれば 0x0328 (2 語) = 0、0xff → 0x1d8c (3 語) = 深度の語、色の語、`c->mask` (bit の意味が同じなのでそのまま)。
- 深度の語: Z24S8 は (depth & 0xffffff) << 8 \| (stencil & 0xff)、Z16 は depth & 0xffff、深度が無ければ 0。
- 色の語: mask に色の bit (0xf0) が無いか、色 0 が無いか、XRGB・ARGB・565 のほかの形式なら 0。XRGB・ARGB なら `c->color` のまま、565 なら (R >> 3) << 11 \| (G >> 2) << 5 \| B >> 3。色が 2 枚以上の時も色 0 の形式で詰める。
- 後で scissor と (stencil を消したなら) 状態を積み直すのは `gf3d_walk` (§4.3 の表の 39)。

**`gf3d_target_caps`**: `max_rt` = 4。

### 4.5 頂点と図形 (G3)・プログラム (G6)

**`gf3d_vertex_check`** の NOSYS: 面の置き場が SYSMEM、面の属性の `offset` か `stride` が 4 の倍数でない (手本は 4 byte の境界を約束する)。`need->words` に 19 + 2 × 面の属性の数 + 5 × 定数の属性の数 を足す。
**`gf3d_vertex(g, x, st, dl)`**:
- 0x1740 から 16 語を 1 包みで積む。slot i の語 = stride << 8 \| count << 4 \| type (type の番号は記録と装置で同じ)。使わない slot は 2。定数の属性 (sid 0 で stride 0) の slot も 2 (stride も count も 0。M nv30_vbo.c と同じ)。
- 面の頂点は slot ごとに 0x1680 + 4i = 面の `gpu_off` + `offset`、GART なら \| 0x80000000。**埋めた頂点 (sid 0 で stride ≠ 0) は 0x1680 を積まない** (VTXFMT の stride は頂点 1 個の byte のまま)。
- 定数の属性は slot ごとに 0x1c00 + 16i から 4 語 = 記録の末尾の埋めたデータ (3d §2.2) の `offset` から 4 語。0x1680 は積まない。
- 頂点が lang 0 の時だけ 0x1ff0 (1 語) = 34 にある slot の bit (幅 32 は 0x119、幅 40 は 0x319)。lang 1 の 0x1ff0・0x1ff4 は `gf3d_program` (G6)。

**`gf3d_vertex_fixed(g, dl)`**: `!gf3d.vp_fixed` なら 0x1e9c = 496 → 下の 6 命令を 1 命令ずつ (0x0b80 に 4 語、増分) → `vp_fixed = 1`。続けて 0x1ea0 = 496、0x1ff4 = 0x0000c003 (col0・col1・tex0・tex1)、0x1e94 = 0x103。
置き場は 496〜501 番地 (命令の置き場は 512。lang 1 は 0〜495 を使う)。lang 1 の頂点が 496 命令を超えて置いた時は G6 が `vp_fixed = 0` に戻す。510・511 番地は COPY の四角が使う (§4.8)。

| # | 命令 | 4 語 |
|---|---|---|
| 1 | MOV o[hpos].xyz = in0 (画面の座標のまま) | 401f9c6c 0040000d 8106c083 6041df80 |
| 2 | RCP o[hpos].w = in0.w (rhw → w) | 001f9c6c 1000000d 8106c09f e0421f80 |
| 3 | MOV o[col0] = in3 | 401f9c6c 0040030d 8106c083 6041ff84 |
| 4 | MOV o[col1] = in4 | 401f9c6c 0040040d 8106c083 6041ff88 |
| 5 | MOV o[tex0] = in8 | 401f9c6c 0040080d 8106c083 6041ff9c |
| 6 | MOV o[tex1] = in9、終わり | 401f9c6c 0040090d 8106c083 6041ffa1 |

語の欄 (128 bit。4 語目が bit 0〜31、1 語目が bit 96〜127。出所は envytools の docs/hw/graph/xf/isa.rst の Curie の列): bit 0 終わり、2〜6 出力の番号 (hpos 0、col0 1、col1 2、tex0 7、tex1 8、無し 0x1f)、7〜12 スカラーの結果の置き先 (無し 0x3f。先が出力のベクトルの命令は bit 12 も立つ。動いている 2 命令と同じ)、13〜16 ベクトルの書く成分 (w z y x)、17〜20 スカラーの書く成分、21〜37 元 2、38〜54 元 1、55〜71 元 0、72〜75 入力の slot、76〜85 定数の番地、86〜90 ベクトルの命令 (MOV 1、MUL 2)、91〜95 スカラーの命令 (RCP 2)、98〜105 条件の並び (0x1b)、106〜108 条件 (7 = いつも)、111〜116 ベクトルの結果の置き先 (無し 0x3f)、126 出力へ書く。元の 17 bit = 種類 (1 一時、2 入力、3 定数) \| 番号 << 2 \| 並び << 8 (x が上位、そのまま = 0x1b) \| 符号 << 16。使わない元は 0x1b02。
**0x1e94 = 0x103 の時、装置は hpos の x・y・z を画面の座標のまま使い (w で割らない、0x0a20 の変換も掛けない)、色と模様の遠近の補正に w を読む。w は rhw でなく、その逆数** (Ra266 の 6200 で 2026-12-28 に、`g3ddemo -p` の頂点の命令を替えて模様で確認。rhw を渡すと、斜めの面の模様が三角形の境で折れる。固定の頂点と色の補正は未確認)。手本 (nv30_draw.c) は MOV だけなので、ここは実機の結果に合わせて手本と変える。x・y・z に 1 / rhw を掛けて渡すと、rhw が 1 でない頂点が画面の外へ出る (Ra266 の 6200 で 2026-12-28 に確認)。rhw は正 (ライブラリの約束)。

**`gf3d_draw_check`** の NOSYS: index 無しで `first + count − 1` が 0xffffff を超える (index つきは面の大きさで縛られるので見ない)、埋めた頂点に index (3d §2.2)。埋めた頂点かどうかは `st->vertex->a[0]` が sid 0 で stride ≠ 0 かで決める (§4.5 の全部で同じ)。`need->words` に足す数: 8 + 図形の語 (index 無しの面: ⌈count / 256⌉、16 bit の index: ⌈count / 2⌉ + 1、32 bit: count、埋めた頂点: count × stride / 4) + 包みの数 (図形の語 / 2047 の切り上げ)。
**`gf3d_draw(g, x, st, d, dl)`**:
1. 0x1dac = (index があり `restart` が 1) ? 1 : 0。1 の時は続けて 0x1db0 = `restart_index`。
2. 0x1710 = 0 (頂点の控えを捨てる。手本は DRAW のたびに積む。同じ index でも、頂点や定数を替えた後に前の頂点を出さない)、0x1808 = `prim` (番号は記録と装置で同じ)。
3. 図形 (全部 非増分):
   - index 無し・面の頂点: 0x1814 に、256 個ごとに `0xff000000 | start`、端数は `(n − 1) << 24 | start`。start は `first` から。
   - index 無し・埋めた頂点: 0x1818 に 34 の埋めた語を `first × stride / 4` 語目から `count` 頂点。1 包みは ⌊2047 ÷ (stride / 4)⌋ 個の頂点まで (頂点の途中で切らない)。
   - 16 bit の index: 個数が奇数なら最初の 1 個を 0x1810 に 1 語。残りを 0x180c に `i1 << 16 | i0`。
   - 32 bit の index: 0x1810 に 1 個 1 語。
   - index は `gfx2_ext_index(&x->ref[index_sid − 1], index_off + i × 幅, index_bits)` で読む (命令に埋める)。
4. 0x1808 = 0。
- 包み (頭 1 語 + 2047 語まで) ごとに、積む前に `gf3d_room(ch, 包みの語, この DRAW の残りの語, dl)`。

**`gf3d_draw_caps`**: `max_streams` 16、`max_prim` 65535、`max_index` 0xffffff、`max_inline_words` 16000。

**lang 1 の頂点と fragment (G6、gf3d_program.c)**。`gf3d_walk` が 32 の前に、頂点か fragment のどちらかが lang 1 で、その組の bit が立っている時に `gf3d_program` を呼ぶ。`gf3d_program` は lang 1 の側だけを積む (lang 0 の側は `gf3d_vertex_fixed`・`gf3d_fragment`)。
1. 頂点が lang 1 で `st->program[1]` が `gf3d.vp_loaded` と違う時だけ上げ直す: 0x1e9c = 0 (1 語)。命令 1 つごとに 0x0b80 から 4 語 (増分、`code[4k]`〜`code[4k + 3]`)。命令の数 (`words / 4`) が 496 以下なら `vp_loaded` = その記録。超えるなら `vp_fixed` = 0 にし、`vp_loaded` = NULL (その記録は呼ばれるたびに上げ直す)。
2. 頂点が lang 1 なら続けて: 0x1ea0 = 0、0x1ff0 から 2 語 = `in_mask`、`out_mask | (fragment が lang 1 なら fragment の in_mask、lang 0 なら 0xc003)`、0x1e94 = 33 の `scale[0]` が 0 でなければ 0x11 (hpos は clip 座標)、0 か 33 が無ければ 0x103 (画面の座標と w)。33 が替わった時も、頂点が lang 1 なら積み直す。
3. 頂点が lang 0 で fragment が lang 1 の時、0x1ff4 は固定の値 (0xc003) のまま。fragment の `in_mask` は見ない (3d §3 の 5 つを読む約束)。
4. fragment が lang 1 なら: 0x08e4 = (面の `gpu_off` + `offset`) | (VRAM なら 1、GART なら 2)、0x1d60 = `control` (`g3d_asm` が temp の数 << 24・0x80・0xe を入れた語そのまま)、0x0b40 = 0 (1 語)。面の中の語には触らない。定数だけを書き直した時も、ライブラリが 36 を積み直すので 0x08e4 がもう 1 度出る。
5. 四角の道 (§4.8) が壊すのは 510・511 番地だけなので、COPY の後も `vp_loaded`・`vp_fixed` はそのまま使える。
- **`gf3d_program_check`** の NOSYS: fragment が lang 1 で、`st->tex[0]` に KEY が立っている (鍵は固定の fragment が受け持つ)。33・35・36 のどれも FRAG を立てるので、鍵と 36 のどちらが後でもここを通る。`need->words` に足す数: 上げ直す時 (同じ比べを `check` でも回す) は 2 + 5 × 命令の数、頂点が lang 1 なら 7、fragment が lang 1 なら 6。`need->frags` には足さない。
- **37 (定数、`gf3d_constant`)**: 記録の所ですぐ積む (影に持たない)。定数 1 つごとに 0x1efc から 5 語 = 番地 (`first` + i)、`v[i]` の 4 語。`gf3d_constant_check` は `need->words` に 6 × `count` を足すだけで、断る物は無い。
- 同じ束の前の DRAW が読む fragment の位置を書き換えない (面は lock 中なら BUSY なので、前の束の分は lock が待つ)。

### 4.6 状態 (G4)

| 記録 | 訳 |
|---|---|
| 比べ (深度・stencil・α) | 0x0200 + 値 |
| stencil の op | 0 → 0x1e00、1 → 0、2 → 0x1e01、3 → 0x1e02、4 → 0x1e03、5 → 0x150a、6 → 0x8507、7 → 0x8508 |
| 混ぜの係数 | 0・1 はそのまま、2〜10 は 0x0300 + 値 − 2、11〜14 は 0x8001〜0x8004 |
| 式 | 0 0x8006、1 0x8007、2 0x8008、3 0x800a、4 0x800b |
| logic op | 0x1500 + 値 |
| 塗り方 | 塗り 0x1b02、線 0x1b01、点 0x1b00。捨て: 表 0x0404、裏 0x0405、両方 0x0408 |
| 表の向き | NV40 の時計回り 0x0900・反時計回り 0x0901。初めの値は下 |
| mask_off | bit 0〜3 = 描き先 0 の R・G・B・A、4〜15 = 1〜3。反転して COLOR_MASK と MRT の mask へ |
| 描き先ごとに混ぜない | 0x036c の 1 語目 (下の表) |
| 線の太さ | LINE_WIDTH = 値 (単位が同じ 1/8)、点は F32 をそのまま |
| 深度を止める | DEPTH_CONTROL 0x1d78 = 切 1 / 入 0x10 |

**`gf3d_state_check`** の NOSYS: 混ぜる (BL の bit 1) かつ描き先の色が浮動小数点。描き先を見るのはここだけで、`gf3d_state` は見ない (既定の時は `x` も `st->target` も NULL)。`need->words += 80`。
**`gf3d_state(g, x, st, dl)`** は 33・40・41 の全部の語を、変わった欄に関係なくこの順で積む (記録が NULL なら全部 0 の記録と同じ)。

| method | 語 |
|---|---|
| 0x0374 | logic op 入: 2 語 = 1、0x1500 + `logic`。切: 1 語 = 0 |
| 0x0300 | dither (BL の bit 3) |
| 0x036c (2 語) | 描き先 1〜3 の混ぜ (bit i = 混ぜる かつ bit 8+i が無い)、描き先 1〜3 の mask (`~mask_off` の bit 4i+0〜3 = R G B A を、語の bit 4i+1・4i+2・4i+3・4i+0 へ) |
| 0x0310 | 混ぜるが 1 つでもある: 3 語 = 描き先 0 で混ぜるか、`src_a` の訳 << 16 \| `src_rgb` の訳、`dst_a` の訳 << 16 \| `dst_rgb` の訳。続けて 0x0320 = `eq_a` の訳 << 16 \| `eq_rgb` の訳。無い: 1 語 = 0 |
| 0x031c | `color` (0xAARRGGBB のまま) |
| 0x0324 | `~mask_off` の A << 24 \| R << 16 \| G << 8 \| B (各 1 bit) |
| 0x0304 (3 語) | α の比べ (BL の bit 0)、0x0200 + `afunc`、`aref` |
| 0x0a6c (3 語) | 0x0200 + `zfunc`、深度を書く (DS の bit 1)、深度の比べ (bit 0) |
| 0x0380 (3 語) | 深度の範囲 (bit 4)、`bounds_min`、`bounds_max` |
| 0x0328 | stencil 入 (bit 2): 8 語 = 1、`wmask`、0x0200 + `func`、`ref`、`mask`、`fail`・`zfail`・`zpass` の訳。切: 2 語 = 0、0xff |
| 0x0348 | stencil 入 かつ 裏は別 (bit 3): 8 語 = 同じ並びで `back`。ほか: 1 語 = 0 |
| 0x0368 | FLAT なら 0x1d00、ほかは 0x1d01 |
| 0x1828 (6 語) | `fill_front` の訳、`fill_back` の訳、捨てる面 (1 → 0x0404、3 → 0x0408、ほか 0x0405)、表の向き (下)、POLY_SMOOTH、`cull` ≠ 0 |
| 0x0a60 (3 語) | OFFSET_POINT、OFFSET_LINE、OFFSET_FILL |
| 0x0a78 (2 語) | `offset_factor`、`offset_units` (F32 の bit のまま。記録の 1 は装置の 1 と同じ半段なので、手本の 2 倍は掛けない。3 つとも切なら積まない) |
| 0x03b8 (2 語) | `line_width` (0 は 8) & 0xff、LINE_SMOOTH |
| 0x142c | TWO_SIDE |
| 0x1ee0 | `point_size` (0 は 0x3f800000) |
| 0x1454 | 0 (FLAT の色は**最後の頂点**。3d §3。値の意味は M nv30_state.c の FLATSHADE_FIRST) |
| 0x1d78 | DEPTH_CLAMP なら 0x10、ほかは 1 |

- logic op と混ぜを両方立てた時は、混ぜを全部 0 として積む (logic op が勝つ)。
- 表の向き: `#define GF3D_FRONT_SCREEN_CW 0x0900` / `GF3D_FRONT_SCREEN_CCW 0x0901` を gf3d_state.c に 1 か所置く。FRONT_CCW が無ければ前、あれば後。**初めの値は推測** (手本は、上が 0 の窓で GL の反時計回りをそのまま 0x0901 にする。装置は画面で見た向きで判定すると読む)。X1a は `cull` = 2 の三角形で確かめ (`cull` = 0 では誤りが出ない)、出なければ 2 つを入れ替える。
- sprite・模様・多標本の語は `gf3d_raster_ext` (G8)。既定は `gf3d_defaults` が積む (§4.3)。

**追加の組 (G8、gf3d_state.c の `gf3d_raster_ext`)**。呼ぶのは `gf3d_walk` (§4.3 の 3)。積む語:
- 0x1d7c = `(~sample_off & 0xffff) << 16 | (ALPHA_ONE なら 0x100) | (ALPHA_COVERAGE なら 0x10) | (MULTISAMPLE なら 1)`。既定は 0xffff0000。
- 0x1ee8 = `sprite` が 0 なら 0、違えば `1 | sprite << 8`。
- 0x147c = STIPPLE なら 1、違えば 0。STIPPLE の時だけ続けて 0x1480 から 32 語 = `stipple[0..31]` をそのまま。
- 0x1478 = `clip_planes` の bit i ごとに `2 << 4i` の和 (M nv30-40_3d.xml.h の VP_CLIP_PLANES_ENABLE)。
- `gf3d_raster_ext_check` は断らない。`need->words` に 8 (STIPPLE なら 41) を足す。
- 多標本の描き先の形は §4.4、面の並びと 1 標本への取り出しは §4.8。

### 4.7 texture (G5a) と固定の fragment (G5b)

**texture (G5a、gf3d_texture.c)**

**`gf3d_texture_check`** の NOSYS: 置き場が SYSMEM / 多標本の面 / 下の表に無い形式 / CUBE で `gf3d_level` の `linear` が 1 (G7b が入ると swizzle になる)。**VOLUME は swizzle も線形も受ける** (§4.8、読めるかは X1b) / RGBA16F・RGBA32F・R32F で `min` か `mag` が 1 / UNNORMALIZED で 2D でない・`mip` ≠ 0・端が 2・3・4 以外 / KEY で unit ≠ 0・`min`・`mag`・`mip` のどれかが 0 でない (fragment が lang 1 の時は `gf3d_program_check` が断る) / COMPARE で形式が深度でない。`need->words += 13`。

**`gf3d_texture(g, x, st, unit, dl)`** が積む語 (u = unit、L = `gf3d_level` の段 0):

| method | 語 |
|---|---|
| 0x1840 + 4u | 深さ << 20 \| pitch。深さは VOLUME の d、ほかは 1。pitch は `linear` が 1 の時だけ (ほかは 0) |
| 0x1a00 + 32u (8 語) | 下の 8 つ |
| 0x0b00 + 4u | 0x00002dc4 |

1. 位置 = `gpu_off`。
2. 形式 = 番号 << 8 \| 0x8 \| 次元 (2D 0x20、CUBE 0x24、VOLUME 0x30) \| 0x8000 \| 段の数 << 16 \| `gf3d_level` の `linear` が 1 なら 0x2000 \| UNNORMALIZED なら 0x4000 \| 置き場 (VRAM 1、GART 2)。
3. 端 = (`wrap_s` + 1) \| (`wrap_t` + 1) << 8 \| (`wrap_r` + 1) << 16 \| COMPARE なら比べの訳 << 28 \| SRGB なら 0x00700000。比べの訳: 0→0、1→4、2→2、3→6、4→1、5→5、6→3、7→7。
4. 入 = 0x80000000 \| 最小 << 19 \| 最大 << 7 \| 異方性 (0・1 → 0、2 → 0x10、4 → 0x20、6 → 0x30、8 → 0x40、10 → 0x50、12 → 0x60、16 → 0x70)。`mip` = 0 なら最小 = 最大 = 0。ほかは 最大 = min(`lod_max` が 0 なら 0xfff、(段の数 − 1) << 8、0xfff)、最小 = min(`lod_min`、最大)。
5. 成分の並び (下の表)。
6. filter = (1 + `min` + 2 × `mip`) << 16 \| (1 + `mag`) << 24 \| 0x2000 \| (`lod_bias` & 0x1fff)。
7. 大きさ = w << 16 \| h。
8. 縁の色 = `border` のまま。

| 形式 | 番号 | 成分の並び |
|---|---|---|
| L8 | 0x01 | 0xa9fc |
| A8 | 0x01 | 0x0203 |
| ARGB1555 | 0x02 | 0xaae4 |
| ARGB4444 | 0x03 | 0xaae4 |
| RGB565 | 0x04 | 0xa9e4 |
| XRGB8888 | 0x05 | 0xa9e4 |
| ARGB8888 | 0x05 | 0xaae4 |
| DXT1・DXT3・DXT5 | 0x06・0x07・0x08 | 0xaae4 |
| AL88 | 0x0b | 0xaafc |
| Z24S8 (COMPARE) | 0x10 | 0xa900 |
| Z16 (COMPARE) | 0x12 | 0xa900 |
| Z24S8 (COMPARE なし) | 0x15 | 0xa900 |
| Z16 (COMPARE なし) | 0x0b | 0xa900 |
| GR16 | 0x15 | 0x290c |
| RGBA16F・RGBA32F | 0x1a・0x1b | 0xaae4 |
| R32F | 0x1c | 0x09e4 |

並びの語の作り方 (上の値の出所): 成分ごとに「出し方 (0 = 0、1 = 1、2 = texel) << 8 \| 元の成分 (B 3、G 2、R 1、A 0)」を、A はそのまま、R は << 2、G は << 4、B は << 6 して足す。**α の無い形式は A の出し方が 1、L8 は RGB の元が同じ成分**なので、固定の fragment は形式を見なくてよい。
外す時 (sid 0) は `gf3d_walk` が 0x1a0c + 32u = 0 を積む。
**`gf3d_texture_caps`**: `max_tex_w` = `max_tex_h` = 4096、`max_aniso` = 16。

**固定の fragment の語 (G5b、gf3d_fragment.c)**

語の欄 (1 命令 4 語。出所は X nv40_exa.c:781-860、M nv30_transfer.c の実例の語と、下の装置の値):
- 1 語目: bit 0 終わり、1〜6 置き先の一時の番号、9〜12 書く成分 (x y z w)、13〜16 読む入力 (col0 1、col1 2、tex0 4、tex1 5)、17〜20 texture の unit、24〜29 命令 (MOV 1、MUL 2、ADD 3、MAD 4、TEX 0x17、SLT 0x0a、KIL 0x12)。
- 2〜4 語目 (元 0・1・2): bit 0〜1 種類 (0 一時、1 入力、2 直後の 4 語の定数)、2〜7 番号、9〜16 並び (x が下位、そのまま = 0xe4)、17 符号。使わない元は 0x0001c800。元 0 だけ上に 0x1c9c0000 (条件 = いつも) を足す。
- 一時は r0 = 途中の色、r1 = texel と col1、r2 = 作業用。入力は元 0 に置く。符号を反転する元も元 0 に置く。
- 装置の値 (mesa の nvfx_shader.h で確かめた。採ったのは番号だけ): **飽和 = 1 語目の bit 31 (0x80000000)、捨てる (KIL) = 命令 0x12、比べる (SLT、元 0 < 元 1 なら 1) = 命令 0x0a**。その 2 つに付く欄: 条件の置き場を書く = 1 語目の bit 8、先が無い = 1 語目の bit 30、条件 = 2 語目の bit 18〜20 (GT 4、いつも 7)、条件の並び = 2 語目の bit 21〜28 (x が下位)。

| 部品 | 語 |
|---|---|
| 頭: r0 = col0 | 01003e00 1c9dc801 0001c800 3fe1c800 |
| 段 u の読み: r1 = texture u | u = 0: 17009e02 1c9dc801 0001c800 3fe1c800、u = 1: 1702be02 (後ろ 3 語は同じ) |
| env 0: r0 = r0 × r1 | 02001e00 1c9dc800 0001c804 0001c800 |
| env 1: r0 = r1 | 01001e00 1c9dc804 0001c800 0001c800 |
| env 2: r2.xyz = r1 − r0 → r0.xyz = r1.w × r2 + r0 | 03000e04 1c9fc800 0001c804 0001c800 → 04000e00 1c9dfe04 0001c808 0001c800 |
| env 3: r2.xyz = E − r0 → r0.xyz = r1 × r2 + r0 → r0.w = r0 × r1 | 03000e04 1c9fc800 0001c802 0001c800 + E の 4 語 → 04000e00 1c9dc804 0001c808 0001c800 → 02001000 1c9dc800 0001c804 0001c800 |
| env 4: r0.xyz = 飽和(r0 + r1) → r0.w = r0 × r1 | 83000e00 1c9dc800 0001c804 0001c800 → 02001000 1c9dc800 0001c804 0001c800 |
| col1 の読み (SPECULAR か FOG の時に 1 回): r1 = col1 | 01005e02 1c9dc801 0001c800 3fe1c800 |
| 鏡面: r0.xyz = 飽和(r0 + r1) | 83000e00 1c9dc800 0001c804 0001c800 |
| 鍵 (段 0 の texel が r1 にある所で): d = r1 − K → d² → d² < 1/65536 → x × y → × z (条件を書く) → 3 つとも真なら捨てる | 03000e04 1c9dc804 0001c802 0001c800 + (−K) の 4 語 → 02000e04 1c9dc808 0001c808 0001c800 → 0a000e04 1c9dc808 0001c802 0001c800 + 37800000 × 4 → 02000204 1c9c0008 0000aa08 0001c800 → 02000304 1c9c0008 00015408 0001c800 → 52000000 0011c800 0001c800 0001c800 |
| 霧: r2.xyz = r0 − F → r0.xyz = r1.w × r2 + F | 03000e04 1c9dc800 0001c802 0001c800 + (−F) の 4 語 → 04000e00 1c9dfe04 0001c808 0001c802 + F の 4 語 |
| 終わり | 01401e81 1c9dc800 0001c800 0001c800 |

並べる順: 頭 → 段 0 の読み → (鍵) → 段 0 の env → 段 1 の読みと env → col1 の読み → 鏡面 → 霧 → 終わり。texture の無い段は飛ばす。
定数は F32 の 4 語 (R、G、B、A の順)。0〜255 → F32 は `gf3d_f32(v, 255)`。−F・−K は語の bit 31 を立てる (0 はそのまま)。霧の色と K の A は 0。
鍵の境目 1/256 (2 乗して 1/65536): 8 bit の隣の値は 1/255 離れるので混ざらず、565 を装置が v / 31・v / 63 で広げても (上位の bit の繰り返しとの差は 0.0029 まで) 同じ画素に当たる。
LRP は使わない (NV40 の実例が無い。ADD と MAD の 2 命令にする)。**形式の α の有無は成分の並びの語が受け持つので、fragment の鍵に入れない。**
1 番長い組は 104 語 (416 B) で、1 枠 1024 B に入る。

**置き方と積み方**

**鍵** (8 語): [0] = 段 0 (有無 << 8 \| env)、[1] = 段 1、[2] = FOG・SPECULAR・KEY の bit、[3] = 段 0 の `env_color`、[4] = 段 1 の `env_color`、[5] = `fog_color`、[6] = `key`、[7] = 0。

**`gf3d_fragment_check`**: `need->frags += 1`、`need->words += 6`。断る物は無い (env・鏡面・霧・鍵の全部を描く)。

**`gf3d_fragment_upload(g, x, dl)`**:
1. `gf3d.frag.at > GF3D_FRAG_SLOTS - GF3D_FRAG_LIST_MAX` なら `gf2_fence_emit` → `gf2_fence_wait` で前の束の描画の終わりを待ち、`frag.at = 0`、`frag.have = 0` (1 束の枠は 546 以下なので、数を数えずに頭へ戻す。束の途中では一周しない)。 四角用の鍵と列の控え (§4.9) も全部無効にする。
2. 記録を頭からなめ (影は `gfx2_3d_apply`)、fragment が lang 0 の 32 ごとに鍵を作る (`gfx2_3d_rect(x, &影, 0, &r)` が 0 の 32 は飛ばす。3 回目の `gf3d_walk` も飛ばすので、枠の数が合う)。`frag.have` で鍵が同じなら何もしない。違えば枠 `frag.at` の語を作り、`frag.slot = frag.at++`、鍵を覚え、`frag.have = 1`。
3. 作った枠は 16 枠 (16 KiB、gf3d_fragment.c の static の `u32 [16 * 256]`) たまるごとと最後に `gf3_ifc` で送る。先の面は `struct gf3_surface { .off = gf3d.base, .bytes = 0x100000, .pitch = 1024, .width = 256, .height = 1024, .fmt = GF3_ARGB8888, .reservation_id・.generation = gf3d.node.value の物, .dma = 0 }`、矩形は `{0, 最初の枠, 256, 枠の数}`、元は `struct gf3_ram { 語の配列, 枠の数 × 1024, 1024 }`。枠の中の語は LE の u32。`gf3_ifc` は中で fence を出して待つので、0x0110 は積まない。
4. 3 回目のために、1 の後・2 の前の `frag.at`・`frag.have`・`frag.slot`・鍵を控えておく (gf3d_fragment.c の static の 1 組)。

**`gf3d_fragment(g, x, st, dl)`** (3 回目、FRAG が立っている 32 の前): 控えた 1 組を 1 回目と同じ規則で進める (鍵が同じならそのまま、違えば次の枠。次の枠は 1 回目が割った順 = 控えた `frag.at` から 1 つずつ)。積む語: 0x08e4 = (`gf3d.base` + 枠 × 1024) \| 1、0x1d60 = 3 << 24 \| (KEY なら 0x80)、0x0b40 = 0 (1 語。手本も 1 語)。鍵が同じでも FRAG が立っていれば 0x08e4 を積み直す。

**`gf3d_fragment_caps`**: `tier3d_now` = 1、`max_tex_stages` = 2 (lang 0 だけ。`ps_version`・`vs_version` は G6)。

### 4.8 面の並び (`gf3d_layout`)・COPY・query (G7a・G7b・G7c・G8)

**`gf3d_layout(ctx, s, l)`** (G7a。口の表の `.layout` に入れる)

整数だけ。見るのは `w`・`h`・`d`・`fmt`・`pool`・`usage`・`shape`・`levels`・`samples`・`tiling` と BUFFER の `bytes` だけ (作る前の面でも、できた面の引き直しでも同じ答え)。
1. BUFFER: `l->bytes` = `s->bytes` を 256 に切り上げ。ほかは触らない。
2. NOSYS: **今までの形** (2D・1 段・1 標本・`tiling` 0・`fmt` < 0x40・TARGET でない。R8c が 1 行で足す。中核は NOSYS を受けて今の線形の式に戻るので、答えは変わらない) / 置き場が SYSMEM / w か h が 4096 を超える・d が 512 を超える / 線形の pitch が 0xffff を超える (装置の欄は 16 bit) / `levels` > 13 (VOLUME は 10) / 多標本で `levels` ≠ 1・2D でない・SCANOUT・圧縮 / CUBE・VOLUME で 2 の累乗でない / TARGET で RGB565・XRGB8888・ARGB8888・Z16・Z24S8 以外 (§4.4) / `tiling` = 1 は `gf3d_layout_tiled` の答え。
3. W = w、H = h。4 標本は W・H を 2 倍、2 標本は W を 2 倍。D = VOLUME なら d、ほかは 1。B = 1 画素 (圧縮は 4×4 の 1 塊: DXT1 8、DXT3・DXT5 16) の byte。幅の塊の数 nbx(W) は圧縮なら ⌈W / 4⌉、ほかは W。nby も同じ。
4. **同じ pitch の並び** (線形) にする条件 (gf3d_layout.c の static の 1 本にし、`gf3d_level` も同じ物を使う): 圧縮なら、SCANOUT か w・h・d のどれかが 2 の累乗でない時か置き場が GART の時。圧縮でなければ、`gf3d_layout_swizzle(s, l)` が NOSYS の時 (いつも呼ぶ。条件は下の 1 か所だけに書く)。pitch = nbx(W) × B を 64 に切り上げ。SCANOUT はさらに max(1024, pitch ÷ 4 以下の最大の 2 の累乗) に切り上げ。
5. 4 に当たらず圧縮: 段ごとに pitch = nbx × B (詰める)。RAW でない。
6. 4 に当たらず圧縮でない: `gf3d_layout_swizzle` の答え (RAW)。
7. 段を 0 から順に: off = 今の大きさ、pitch、1 枚 = pitch × nby(H)、大きさ += 1 枚 × D。W・H・D を半分 (1 で止める)。
8. CUBE: `face_bytes` = 大きさ (4 でなければ 128 に切り上げ。4 は pitch の倍数のまま — COPY が段を「面の頭からの行」で指す)、`bytes` = 6 倍。ほかは `bytes` = 大きさ。
9. `flags`: 多標本と 6 は `GFX2_LAYOUT_RAW`。`align` は中核が入れた値のまま (頁に切り上がるので、256 の境界は必ず満たす)。`tiling` = 1 だけ 65536。

**`gf3d_level(g, s, ref, &off, &pitch, &linear)`**: `linear` = 段が同じ pitch の行で並ぶ (1) か、swizzle か詰めた圧縮 (0) か。simple な面 (2D・1 段・1 標本・`tiling` 0・`fmt` < 0x40・TARGET でない。並びは中核の線形の式) は `gf3d_layout` を引かずに off = 0、pitch = `s->pitch`、`linear` = 1。ほかは `gf3d_layout` を引き直し、off = 段の off + 面の番号 × `face_bytes` + 枚の番号 × 1 枚 (形が VOLUME で `flags` に `GFX2_LAYOUT_RAW` がある時だけ、枚の分を足さず段の頭を返す。多標本は 2D だけなので、この条件は swizzle の立体とちょうど同じ)、pitch = 段の pitch、`linear` = `tiling` が 1 か上の 4 に当たるなら 1、違えば 0 (多標本は 4 に当たるので 1。`flags` の RAW とは別の物)。`gf3d_layout` の答えをそのまま返す (NOSYS も)。

**`gf3d_layout_swizzle(s, l)`** (gf3d_copy.c。**G7b が入るまでは NOSYS で、線形になる**)。0 を返すのは、次の全部に当たる面だけ。

| 条件 | 2D・CUBE | VOLUME |
|---|---|---|
| 置き場・標本・形式 | VRAM、1 標本、圧縮でなく `gf3d_format_bytes` が 1・2・4 | 同じ |
| 用途 | SCANOUT でない | SCANOUT も TARGET も無い (swizzle の立体へは描けない、M nv30_screen.c:321-325) |
| 大きさ | w・h が 2 の累乗で 2048 以下 | w・h・d がどれも 2 の累乗で 1〜512 (512 は swizzle を当てる上限。手本が立体に出す 10 段、M nv30_screen.c:101) |
| 段の先頭 | 全部の段が「幅 ≤ 2 か高さ 1」か「面の頭からの位置が 64 の倍数」 | 見ない |
| 段の数 | `gf3d_layout` の検査 (13) | 同じ (10) |

並び: 段の pitch = 段の幅 × byte、slice_bytes = pitch × 段の高さ、段を詰める (VOLUME の段の大きさは slice_bytes × 段の枚数)。CUBE は 1 面を 128 に切り上げ。`bytes` は 2D・CUBE・VOLUME のどれも 4 の倍数に切り上げる (`l->bytes = (total + 3) & ~3u`。道 6 の窓の長さの条件に合わせるため)。RAW。面に控えを持たず、要る所 (texture の形式の語、COPY の道) は `gf3d_level` で引き直す。

**VOLUME の swizzle**

各段の値。B = 1 画素の byte。段 l の大きさは W = max(w >> l, 1)、H = max(h >> l, 1)、D = max(d >> l, 1) (M nv30_miptree.c:485-487)。

| 欄 | 値 | 手本 |
|---|---|---|
| `level[l].off` | 前の段までの「W × H × D × B」の和。段の間に詰め物を入れない | M nv30_miptree.c:477・483 |
| `level[l].pitch` | W × B | 同 :478-480 |
| `level[l].slice_bytes` | W × H × B | 同 :482 |
| `bytes` | 全段の和を 4 の倍数に切り上げ | 切り上げは OS32 の都合 (道 6 の窓の長さ) |
| `face_bytes` | 0 | |
| `flags` | `GFX2_LAYOUT_RAW` | |

- `slice_bytes` は「1 枚ぶんの大きさ」で、1 枚の置き場ではない (1 枚は連続しない)。3d §1.1 の「面の中の番地」の式は RAW でない面だけの物。中核の検査「off + slice_bytes × 枚の数 ≤ bytes」(`gfx2_surf_layout`) はこの値で通る。
- 例: 8 × 8 × 4 の ARGB8888、4 段。`bytes` = 1172。

| 段 | 大きさ | off | pitch | slice_bytes | 段の byte |
|---|---|---|---|---|---|
| 0 | 8 × 8 × 4 | 0 | 32 | 256 | 1024 |
| 1 | 4 × 4 × 2 | 1024 | 16 | 64 | 128 |
| 2 | 2 × 2 × 1 | 1152 | 8 | 16 | 16 |
| 3 | 1 × 1 × 1 | 1168 | 4 | 4 | 4 |

桁の並べ方。lw = log2 W、lh = log2 H、ld = log2 D とする。画素 (x, y, z) の番号 v は、**下の桁から、x → y → z の順に、まだ桁の残っている軸だけを 1 つずつ**並べた物 (M nv30_transfer.c:612-641 の `swizzle3d_ptr`)。

- 回 r (r = 0, 1, …) の前に置いた桁の数: n(r) = min(r, lw) + min(r, lh) + min(r, ld)。
- x の桁 r (r < lw) の位置 = n(r)。y の桁 r (r < lh) の位置 = n(r) + [r < lw]。z の桁 r (r < ld) の位置 = n(r) + [r < lw] + [r < lh]。
- v = 3 つの軸の桁をそれぞれの位置に置いた物の OR。画素の位置 = 面の頭 + `level[l].off` + v × B。枚 (`slice`) は z で、番地には足さない。

| 段の大きさ | v の桁 (上 → 下) |
|---|---|
| 4 × 4 × 4 | z1 y1 x1 z0 y0 x0 |
| 8 × 2 × 4 | x2 z1 x1 z0 y0 x0 |
| 4 × 4 × 1 (d が 1 になった段) | y1 x1 y0 x0 |
| 8 × 2 × 1 | x2 x1 y0 x0 |
| 1 × 4 × 2 (w が 1) | y1 z0 y0 |
| 4 × 1 × 2 (h が 1) | x1 z0 x0 |
| 1 × 1 × 4 | z1 z0 |
| 1 × 1 × 1 | v = 0 |

- 軸の大きさが 1 なら、その軸は桁を出さない。場合分けは要らない。
- d が 1 の段は 2D の swizzle と同じ番号になる。手本は d ≤ 1 で `swizzle2d_ptr` に切り替える (M nv30_transfer.c:595-610・645-655) が、上の式で ld = 0 と置いた物と同じなので、OS32 は式を 1 本だけ持つ。
- 実装は次の 1 つ (gf3d_copy.c)。2D・CUBE の swizzle は `d` = 1 で同じ式になる。r は 2D の 2048 まで回す。

```c
/* Mesa nv30_transfer.c の swizzle3d_ptr。d = 1 なら swizzle2d_ptr と同じ番号。 */
static u32 spread(const struct image *im, u32 v, u32 axis)
{
    const u32 size[] = {im->w, im->h, im->d};
    u32 out = 0, bit = 0;
    for (u32 r = 1; r < 4096; r <<= 1)
        for (u32 i = 0; i < 3; ++i) {
            if (r >= size[i]) continue;
            if (i == axis && (v & r)) out |= 1u << bit;
            ++bit;
        }
    return out;
}
```

- y と z の分は 1 行に 1 回だけ求める。x は桁の組 xm = `spread(im, im->w − 1, 0)` を使い、xb = (xb − xm) & xm で 1 画素ずつ進める。線形の面は xm = 0xffffffff とすれば同じ式で 1 ずつ進む。

VOLUME の並びと使える道:

| VOLUME | 並び | 使える道 |
|---|---|---|
| VRAM、1・2・4 byte、3 辺が 512 以下、TARGET・SCANOUT なし | swizzle、RAW | texture・38 の COPY (道 6)。lock は NOSYS |
| 8・16 byte (RGBA16F・RGBA32F) | 線形 | texture・lock・道 1 |
| w か h が 512 を超える | 線形 | 同上 |
| GART | 線形 | 同上 (COPY は元だけ) |
| TARGET つき | 線形 | 同上と、1 枚ずつの描き先 (`gf3d_target` は線形の立体だけを受ける) |
| 圧縮 | VRAM は詰める、GART は線形 | texture・lock・道 1 |

- 線形の立体を装置が読めるかは確かめていない (§4.13)。
- texture の語 (§4.7) は swizzle でも同じ関数で決まる: `linear` が 0 なので 0x2000 を立てず、0x1840 + 4u = d << 20 (pitch は 0)。手本と同じ (M nv30_texture.c:248-249・288-294)。
- mipmap は装置で作らない (`g3d_mipmaps` は VOLUME に NOSYS)。swizzle の立体へは描けず、縮める COPY に立体の道が無い。段はアプリが `g3d_upload` で段ごと・枚ごとに入れる。

**`gf3d_layout_tiled(g, s, l)`** (G7c)。受けるのは VRAM の 2D・1 段・1 標本・圧縮でない形式だけ (GART を含めほかは NOSYS)。pitch = `gf5_tile_pitch(幅 × byte)`、bytes = pitch × 高さ を pitch × 64 の倍数へ切り上げ、境界 65536、RAW でない。

並びのまとめ:

| 面 | 並び |
|---|---|
| BUFFER | 線形。256 byte 境界 |
| 圧縮 | 2 の累乗の VRAM の面は段ごとに詰める (pitch = ⌈w/4⌉ × 8 か 16)。線形の旗は立てない。ほかは同じ pitch の線形。どちらも RAW でない |
| `gf3d_layout_swizzle` が受ける 2D・CUBE | swizzle。RAW |
| `gf3d_layout_swizzle` が受ける VOLUME | x・y・z の交互の swizzle。段ごとに 枚 × slice_bytes の大きさ。RAW |
| ほか (2 の累乗でない・SCANOUT・**GART の面**・8 と 16 byte の形式・上の条件に合わない 2 の累乗) | 全段で同じ pitch (64、SCANOUT は 1024 の倍数)。段を縦に積む。RAW でない |
| ほかの圧縮でない VOLUME (GART・TARGET つき・8 と 16 byte・w か h が 512 超) | 線形。段ごとに 枚 × slice_bytes。2 の累乗だけ。RAW でない |
| 多標本 | 線形で、2 標本は幅 2 倍、4 標本は幅・高さ 2 倍。段は 1。RAW |
| `tiling` = 1 | `gf3d_layout_tiled` |

- **GART の面は、2 の累乗でも必ず線形 (RAW でない)。** RAW の面は lock が NOSYS で、COPY の先は VRAM だけなので、GART の RAW の面には中身を入れる道が無い。`g3d_upload` が RAW の texture へ入れる道 (GART の 2D・用途 STAGING) はこれに頼る。
- simple な面は、置き場にも用途にも関係なくいつも中核の線形 (用途 TEXTURE の時だけ中核が先に `layout` に聞くが、手順 2 で NOSYS。1 冊目 §4.2)。

**`tiling` の枠 (G7c、gf_v2_alloc.c)**

`u32 gf5_tile_pitch(u32 row_bytes)` (GF/tile.c): `p` = row_bytes を 64 に切り上げ、`a` = max(1024, p / 4 以下の最大の 2 の累乗)、答え = `p` を `a` に切り上げた値。`tile_pitch_valid` と同じ式で、答えは必ず通る。

- `struct gf_v2` に `struct gf5 *g5` を足す。`geforce_backend_feature5_bind` (backend_geforce.c) の中で `gf_v2_inst.g5 = g` を入れる。
- `gf_v2_alloc`: VRAM で `s->tiling` の時、予約と `priv[0..2]` の記入後に `gf_v2_features()` で `geforce_context->feature5_out` の現在の表を取る。`ops->tile_find(ops->ctx, &slot)` → `ops->tile_set(ops->ctx, slot, &(struct gf5_tile){s->gpu_off, s->bytes, s->pitch, priv[0], priv[1]})`。成功時は `priv[3] = slot + 1`。表が無い時と find の EBUSY は NOSPC。失敗時は `gf_vram_release` を呼び、解放に成功した時だけ node と `priv` を 0 にして、最初の失敗を返す。
- `gf_v2_release`: `priv[3]` があれば同じ取り方で `ops->tile_clear(ops->ctx, priv[3] − 1)`。set・clear は `SERVICE_TIMED_OP` が待ちの期限を取り直す。clear の成否によらず予約を返し、成功した時だけ node と `priv[0..3]` を消す。最初の失敗を返す。
- `tiling` = 0 の面は今のまま (`priv[3]` = 0)。GART の面に `tiling` = 1 は `gf3d_layout_tiled` が NOSYS。

**COPY (G7b)**

`gf3d_copy_check` が上から順に見て、最初に合った道を選ぶ。ただし元か先が swizzle の VOLUME の組は、1 より前に分けて 6 か NOSYS にする (1〜5 には来ない)。どれにも合わなければ NOSYS。「swizzle」は `gf3d_layout_swizzle` が 0 を返す面、「線形と同じ並びの段」は段の幅 ≤ 2 か高さ 1 の段。段の位置 = `gpu_off` + 面 × `face_bytes` + `level[段].off` + 枚 × `slice_bytes` (swizzle の VOLUME は枚の分を足さない)。

| # | 組 | 道 |
|---|---|---|
| 1 | 等倍。元も先も「線形」か「線形と同じ並びの段」(圧縮・線形の VOLUME・8 と 16 byte の形式・多標本どうしを含む) | `gf3_m2mf`。pitch は線形なら面の pitch、swizzle の段なら 段の幅 × byte。`rowbytes` = 矩形の幅 × byte、`rows` = 矩形の高さ (圧縮は block の数 × block の byte と block の行の数、多標本は幅・高さを標本の倍で)。番地 = 段の位置 + y × pitch + x × byte |
| 2 | 等倍。元も先も swizzle で、段の大きさが同じで、矩形が段の全体 | `gf3_m2mf` で段をそのまま写す (pitch = 段の幅 × byte、`rows` = 段の高さ) |
| 3 | 元が線形 (1・2・4 byte、1 標本か多標本)、先が swizzle で、先の段の位置が 64 の倍数、段の幅・高さ ≥ 2、元の段の幅・高さ ≥ 2 | `gf3_scale_emit`。先の `struct gf3_surface` に `swz` を入れる (下) |
| 4 | 元も先も線形 (565・XRGB・ARGB・L8)、拡大縮小か多標本 → 1 標本、元の段の幅・高さ ≥ 2 | `gf3_scale_emit` (先は SURFACE2D) |
| 5 | 元が swizzle (1・2・4 byte)、先が VRAM で、先の段の位置が 64 の倍数、線形の先だけ pitch も 64 の倍数、先の段の幅・高さ ≥ 2、先が swizzle なら 2・4 byte | 四角を 1 枚描く (下の表) |
| 6 | 等倍で、元と先の標本の数が同じで、元か先が swizzle の VOLUME | CPU が 1 画素ずつ写す (`copy_cpu`、下) |

- 同じ面・同じ段・同じ面・同じ枚の等倍は、どの道よりも前に NOSYS で断る (同じ面で `off` も枚 `z` も同じ時。swizzle の VOLUME の `off` は枚を含まないので、枚も比べる)。
- 3・4 に渡す `struct gf3_surface` は面の全体を指す: `off` = `gpu_off`、`bytes` = 面の bytes、`pitch` = 面の pitch、`width` = 段 0 の幅 (多標本は倍)、`height` = bytes ÷ pitch、`fmt` は byte の幅で選ぶ (4 → `GF3_ARGB8888`、2 → `GF3_RGB565`、1 → `GF3_Y8`)、`reservation_id`・`generation` = `priv[0]`・`priv[1]`、`dma` = GART なら `GF3_HANDLE_GART_DMA`。段は矩形の y に「(段の位置 − `gpu_off`) ÷ pitch」を足して指す。先が swizzle の時だけ、`off` = 段の位置、`bytes` = 段の slice_bytes、`width`・`height` = 段の大きさ、`pitch` = 64、`swz` = `1 | log2(段の幅) << 16 | log2(段の高さ) << 24`。
- filter: 3・4 は `GFX2_3dCopy.filter` が 0 なら 0 (最近傍)、1 なら 2 (双線形・隅)。多標本 → 1 標本は必ず 2 で、元の矩形を標本の倍 (2 標本は幅 2 倍、4 標本は幅・高さ 2 倍) にする。
- **accel.h・accel_scale.c の直し (G7b)**:
  - `struct gf3_surface` の最後に `u32 swz;` (0 = 線形)。今の初期化子は欄を増やさなくてよい (0 になる)。
  - `gf3_scale_emit` の `bool` の引数を `u32 filter` に替える: 0 = 最近傍 (線形の先は 2D と同じ CORNER・半歩の補正・DITHER、swizzle の先だけ CENTER・切り捨て)、1 = 双線形・中心 (0x00010000 | 0x01000000、今の true と同じ)、2 = 双線形・隅 (0x00020000 | 0x01000000)。今の呼び手 (gf_v2_ops.c の STRETCH、gf_v2_weak.c の弱い実体、fixture gf_v2_ops.c の代わり) は false → 0、true → 1。
  - `dst->swz` ≠ 0 の時: `gf3_surface_set` を呼ばず、subc 6 に SWZSURF を結ぶ (0x0000 = G1b の SWZSURF の handle) → 0x0184 = `GF3_HANDLE_VRAM_DMA` → 0x0300 から 2 語 = (4 byte 0x0a、2 byte 0x04、1 byte 0x01) | log2 幅 << 16 | log2 高さ << 24、`dst->off`。続けて今の列 (SIFM を subc 6 に結ぶ…)。`gf3_scale_check` は、先の検査を「VRAM の予約の中・`off` が 64 の倍数・幅と高さが 2〜2048 の 2 の累乗」に替える (SURFACE2D の形式と pitch は見ない)。
  - SIFM の SURFACE (0x0198) を毎回書く: `swz` なら SWZSURF の handle、違えば `GF3_HANDLE_SURFACE2D`。
  - filter = 0 で先が swizzle の時、または filter = 2 の時は 0x02fc = 1 (切り捨て) を先に積み、終わりに 0x02fc = 0 (今の初期値の DITHER) へ戻す。filter = 1 は積まない (2D の STRETCH は今のまま)。
  - 元の矩形の y が 4095 を超える時と元の `off` が 256 の倍数でない時 (64 の倍数ではある) を通す (G9a の「1024 角に割る」所が元の番地を進めて吸収する)。
- 道 3・4 の等倍と多標本の解決は、元の幅 (64 byte 境界からの前置きを含む) が 2047 以上か高さが 2047 を超えた時、元の物理矩形を 1024 角に分ける。端は残りの幅・高さ。先の相対位置と大きさは元の値を横・縦それぞれの標本の倍率で割る。検査と発行で同じ順に全片を `gf3_scale_check`・`gf3_scale_emit` に通す。拡縮は元を割らない。
- `need->words` は 3・4 の 1 片ごとに面 (swizzle 7 語、線形 8 語) + 結び 6 語 + 形式 3 語 + 切り捨ての設定と戻し (swizzle か filter = 2 の時 4 語) + 先の 1024 角ごとに 14 語。道 1・2 は `GF3_M2MF_MAX_ROWS` 行ごとに 16 語、元が GART の時は最後の参照 2 語も足す。道 6 は 0x0110 の 2 語。束の予約は §4.3 の上限で切り、足りない分は `gf2_emit` が取り直す。 例: 2048 角の swizzle への等倍は 4 片 × 34 語、1024 × 768 の 4 標本の解決は 4 片 × 35 語。64 KiB の束は 80 byte の COPY なら最大 819 枚。元 8192 角の解決でも 64 片 × 35 語 × 819 枚で `u32` に収まる。
- `gf3_scale_emit` と VRAM 間の `gf3_m2mf` は同じ輪の順で進み、束の fence で完了を見る。GART の M2MF は CPU にも見える面、PCI の M2MF は staging の再利用があるためその場で待つ。`gf3_ifc` は新しい語を置いた時に fence を待つ。
- 道 1〜5 は CPU で並べ替えない。`GFX2_REF_CPU` を COPY の元に付けるのは中核の 1 冊目 §4.1 の決まり (元が GART で先が RAW) のままで、道 1〜5 では待ちが 1 回増えるだけ。道 6 はこの pfn で GART の元を読む。
- M2MF の後の NOP と OFFSET_OUT (条件つきの描画が壊れるのを防ぐ、M nv30_transfer.c) は `gf3_m2mf` が自分で積む。
- **四角の道 (道 5、gf3d_copy.c)**。積む語は次の順。値の無い所は手本と同じ固定の値。`F(n)` は `gf3d_f32(n, 1)`。

| 順 | method | 語 |
|---|---|---|
| 1 | 0x1e9c | 510 |
| 2 | 0x0b80 (4 語) | 0x401f9c6c 0x0040000d 0x8106c083 0x6041ff80 |
| 3 | 0x0b80 (4 語) | 0x401f9c6c 0x0040080d 0x8106c083 0x6041ff9d |
| 4 | 0x0a00 (2 語) | W << 16、H << 16 (W・H = 先の段の大きさ) |
| 5 | 0x0200 (5 語) | W << 16、H << 16、形式、stride、先の段の位置。形式 = (4 byte: 0x08 \| 0x40、2 byte: 0x03 \| 0x20、1 byte: 0x09 \| 0x20) \| (線形 0x100、swizzle 0x200 \| log2 W << 16 \| log2 H << 24)。stride = 線形は面の pitch、swizzle は 64 |
| 6 | 0x02b8 (4 語) | 0、0、(W − 1) << 16、(H − 1) << 16 |
| 7 | 0x0220 | 1 |
| 8 | 0x0a20 (8 語) | 0、0、0、0、0x3f800000 × 4 |
| 9 | 0x0394 (2 語) | 0、0x3f800000 |
| 10 | 0x0374・0x0300・0x0310 | 0、0、0 |
| 11 | 0x0324 | 0x01010101 |
| 12 | 0x0a70 (2 語) | 0、0 |
| 13 | 0x0328・0x0348・0x0304 | 0、0、0 |
| 14 | 0x0368 | 0x1d00 |
| 15 | 0x183c | 0 |
| 16 | 0x1828 (2 語) | 0x1b02、0x1b02 |
| 17 | 0x0a68・0x147c | 0、0 |
| 18 | 0x1ea0 | 510 |
| 19 | 0x1ff0 (2 語) | 0x00000101、0x00004000 |
| 20 | 0x1e94 | 0x103 |
| 21 | 0x1478 | 0 |
| 22 | 0x08e4 | (`gf3d.base` + `GF3D_FRAG_BLIT` × 1024) \| 1 |
| 23 | 0x1d60 | 0x02000000 |
| 24 | 0x1a00 (8 語) | 元の段の位置、形式の語、0x00030303、0x80000000、並び、filter、元の段の幅 << 16 \| 高さ、0。形式の語 = (4 byte 0x0500、2 byte 0x0400、1 byte 0x0100) \| 1 << 16 \| 0x08 \| 0x4000 \| 0x8000 \| 0x20 \| (VRAM 1、GART 2)。並び = 4 byte 0xaae4、2 byte 0xa9e4、1 byte 0xaaff。filter = 最近傍 0x01012000、双線形 0x02022000 |
| 25 | 0x1840 | 0x00100000 (元は swizzle なので pitch 0) |
| 26 | 0x0b40 | 1 |
| 27 | 0x1fd8 | 1 |
| 28 | 0x08c0 (2 語) | dw << 16 \| dx、dh << 16 \| dy |
| 29 | 0x1808 | 8 |
| 30 | 頂点 4 つ: 0x1580 (3 語)、0x1900 (1 語) | (sx, sy)-(dx, dy)、(sx + sw, sy)-(dx + dw, dy)、(sx + sw, sy + sh)-(dx + dw, dy + dh)、(sx, sy + sh)-(dx, dy + dh) の順。0x1580 = `F(x)`、`F(y)`、0。0x1900 = 先の y << 16 \| 先の x |
| 31 | 0x1808 | 0 |

  - 四角の fragment (8 語: 0x17009e00 0x1c9dc801 0x0001c800 0x3fe1c800 0x01401e81 0x1c9dc800 0x0001c800 0x0001c800) は枠 1021 (§4.2 の表) に置く。置き方は G5b の `gf3d_fragment_upload` と同じ (`gf3_ifc`、語は LE)。`gf3d.blit_fp` が 0 の時だけ置いて 1 にする。`gf3d_init` (輪の作り直しを含む) で 0 に戻る。
  - 四角の頂点プログラムは 510・511 番地に、四角のたびに上げる (lang 1 の 496 命令を超えるプログラムは DRAW のたびに上げ直すので、壊してよい)。
  - `need->words` には 140 と `GF3D_GROUP_WORDS` を足す。後の積み直しは `gf3d_walk` がする (§4.3 の表の 38 の op 1)。
  - 深度の面は色の形式で読む (Z16 は 2 byte、Z24S8 は 4 byte の行)。最近傍・等倍だけ (深度の拡大縮小は NOSYS)。

- **swizzle の VOLUME の道 (道 6、gf3d_copy.c)**。束の COPY の実行の中で、CPU が GART の面 (pfn) と VRAM の窓 (`gf_vram_view_map`) を 1 画素ずつ写す。手本の `nv30_transfer_rect_cpu` (M nv30_transfer.c:657-676) と同じやり方。

  装置の命令では、立体の 1 枚を swizzle の段へ入れられない。SIFM の SWZSURF は 2D だけ (手本は立体なら断る、M nv30_transfer.c:405-406)、四角は立体へ描けない (同 :60)、M2MF は行の間隔が一定の時だけで (同 :515)、1 枚の画素は段の中に散らばる (連続するのは D = 1 の段と、W ≤ 2 かつ H ≤ 2 の段だけ)。手本も m2mf・sifm・blit の全部に断られて CPU の道に落ちる (同 :571-577・678-699)。先の面の頭は段の頭で、z を別に渡す (M nv30_miptree.c:108-112・120・385-388)。

  | 案 | 中身 | 採否 |
  |---|---|---|
  | A | ライブラリが段の全体を並べ替え済みで GART の面に書き、段を丸ごと M2MF で写す | 採らない。並びの式 (装置の物) を共通のライブラリが持つ事になり、RAW の意味「並びが装置の物」(3d §1.1) に反する。記録の COPY は「1 枚の中の矩形」しか言えない。`g3d_upload` は 1 枚ずつ受ける約束で、VRAM → GART の COPY は INVAL なので、ライブラリが段の全体の控えを持ち続ける事になる |
  | B | ドライバが段を GART へ読み戻し、1 枚を差し替えて書き戻す | 採らない。段の大きさの GART の作業場が要り、1 枚ごとに段の全体が 2 回流れる |
  | **C** | ドライバが、VRAM の窓を CPU で直に読み書きする | **採る。** 記録・KAPI・ライブラリ・中核 (V) を変えない。1 枚の中の一部も受けられる |

  **欄**: `struct image` に `u32 d, z; bool vol;` を足す。`image_level` が入れる。raw = `linear` が 0 で圧縮でない、として、`vol` = raw かつ VOLUME、`swz` = raw かつ VOLUME でない。`vol` なら `d` = max(`s->d >> ref->level`, 1)、`z` = `ref->slice`。ほかは `d` = 1、`z` = 0。

  **選び方** (`copy_image`、検査と実行で同じ)。最初の検査 (同じ面で `off` も `z` も同じ等倍、深度の拡大縮小・filter) のすぐ後、道 1 より前に見る:

  | 条件 | 答え |
  |---|---|
  | `s.vol` も `d.vol` も偽 | 道 1〜5 へ |
  | 等倍でない、または元と先の標本の数が違う | NOSYS |
  | ほか | 道 6。検査は `need->words += 2` で 0。実行は `copy_cpu` の答え |

  - 相手は、線形 (GART・VRAM、`tiling` を含む)、2D・CUBE の swizzle、立体のどれでもよい。矩形が 1 枚の一部でも、同じ立体の別の枚・別の段でもよい。形式は元と先で同じ (中核の検査) なので、相手も 1・2・4 byte で圧縮でない。
  - GART は元にしか来ない (`copy_record`: 先は VRAM だけ)。その時の先は必ず `vol` = RAW なので、中核が `GFX2_REF_CPU` を付けて pfn を渡している。
  - `filter` は見ない (等倍なので同じ値になる)。

  **実行** `copy_cpu`。戻り値は 0 か、0 以外 (`gf3d_emit` が全部 IO にする)。

```c
static struct gf_vram_view copy_view[2];   /* 前景 1 本。閉じ損ねた窓を持ち続けるため静的 */

static i32 copy_view_close(void *owner, struct gf_vram_view *view)
{
    (void)owner;
    if (!view->mapped) return 0;
    __sync_synchronize();
    (void)view->va[0];                     /* UC の書き込みを流し切る */
    return gf_vram_view_unmap(view);
}

/* 道 6。Mesa nv30_transfer.c の nv30_transfer_rect_cpu。 */
static int copy_cpu(struct gf_v2 *g, const struct gfx2_ext *x, const GFX2_3dCopy *c,
                    const struct image *s, const struct image *d, u32 cpp, u32 dl)
{
    const struct image *im[] = {s, d};
    const u32 left[] = {c->sx, c->dx}, top[] = {c->sy, c->dy};
    const u32 *pfn = s->s->pool == GFX2_POOL_GART ? x->ref[c->src.sid - 1].pfn : NULL;
    volatile u8 *va[2] = {NULL, NULL};
    u32 first[2], mask[2];
    struct gf2_fence f;
    int rc = 0;
    GF3D_EMIT(g->ch, dl, 0x0110, 0);
    if (gf2_fence_emit(g->ch, &f, dl) || gf2_fence_wait(g->ch, f, dl)) return OS32_ERR_IO;
    for (int i = 0; i < 2 && !rc; ++i) {
        bool raw = im[i]->swz || im[i]->vol;
        mask[i] = raw ? spread(im[i], im[i]->w - 1, 0) : ~0u;
        first[i] = raw ? spread(im[i], left[i], 0) : left[i];
        if (!i && pfn) continue;
        if (i && s->s == d->s) { va[1] = va[0]; continue; }
        copy_view[i].close = copy_view_close;
        rc = gf_vram_view_map(&copy_view[i], g->ch, im[i]->s->gpu_off, im[i]->s->bytes, &va[i]);
    }
    for (u32 y = 0; !rc && y < c->sh; ++y) {
        u32 row[2], at[2] = {first[0], first[1]};
        for (int i = 0; i < 2; ++i) {
            const struct image *p = im[i];
            row[i] = p->off - p->s->gpu_off + (p->swz || p->vol ?
                     (spread(p, top[i] + y, 1) | spread(p, p->z, 2)) * cpp :
                     (top[i] + y) * p->pitch);
        }
        for (u32 n = 0; n < c->sw; ++n) {
            u32 so = row[0] + at[0] * cpp;
            const volatile u8 *from = pfn ? (const volatile u8 *)P2V((pfn[so >> 12] << 12) + (so & 4095)) : va[0] + so;
            volatile u8 *to = va[1] + row[1] + at[1] * cpp;
            if (cpp == 4) *(volatile u32 *)to = *(const volatile u32 *)from;
            else if (cpp == 2) *(volatile u16 *)to = *(const volatile u16 *)from;
            else *to = *from;
            for (int i = 0; i < 2; ++i) at[i] = (at[i] - mask[i]) & mask[i];
        }
    }
    for (int i = 0; i < 2; ++i)
        if (copy_view_close(NULL, &copy_view[i])) rc = OS32_ERR_IO;
    return rc;
}
```

  - 順: 0x0110 (描き終わりを待つ) → fence を出して待つ → 窓 → 写す → 窓を閉じる。前の束と、同じ束の前の描画・COPY が、元を書き終わり先を読み終わってから CPU が触る。
  - 窓は面の全体。`gpu_off` は頁の境界、`bytes` は線形なら 64 の倍数、swizzle なら 4 の倍数なので、窓の条件 (4 byte 境界・1 つの予約の中) に合う。元と先が同じ面の時は 1 つを共用する (重なる窓は `ledger_device_map_prepare` が断る)。
  - 画素は頁をまたがない (元も先も、位置は cpp の倍数)。値は語の並びを変えずに写す (ライブラリが装置の並びで書いてある)。
  - 窓が開かない・閉じない時は IO で、中核が束を失敗にする (LOST)。ほかの後端の失敗と同じ扱いで、手当ては足さない。
  - 後始末は §4.3 のまま: `gf3d_walk` が COPY の後で全部の bit と `flush` を立て、次の DRAW の前に 0x0110 と texture の cache の掃き出しを積む。束の最後の COPY の後は、次の束の `gf3d_defaults` が掃き出す。
  - `gf_vram_views_close` (止める時・立て直しの時) には `copy_view_close` が答える。
  - 速さは測っていない。UC の窓なので、VRAM が元の時は 1 画素ごとに PCI の読みになる。

  swizzle の VOLUME への公開の口の答え:

  | 口 | 約束 | 答え |
  |---|---|---|
  | `g3d_upload` (3l §7.1) | その段の 1 枚の全体を 1 回で入れる | RAW の道 (GART の作業用の面に 1 枚を書く → 38 の COPY) が道 6 に当たる。段も枚も順は自由 |
  | 38 の COPY (3d §2.3) | 矩形は 1 枚の中の任意 | 元か先の等倍は、相手の置き場と並びによらず受ける。拡大縮小と多標本 → 1 標本は NOSYS |
  | 38 の TARGET | 用途に TARGET が要る | TARGET つきの立体は線形なので、1 枚ずつ描ける |
  | `gfx2_lock` | RAW は NOSYS (3d §1.1) | NOSYS。中身を読むには、線形の 2D の面へ COPY して lock する |

**Mesa と違えた理由** (コードと手本から言える事だけを書く。推測は「推測」と書く)

| OS32 の条件 | 手本 | 理由 |
|---|---|---|
| 幅か高さが 2048 を超える 2D・CUBE は線形 | 大きさで分けない (M nv30_miptree.c:444-449・467-468。上限は 4096、M nv30_screen.c:100) | 手本が線形 → swizzle に使う SIFM は先が 2048 まで (M nv30_transfer.c:411-413)。envytools の試験も SWZSURF の大きさの欄を log2 で 0xb までとする (hwtest/pgraph_class_surf.cc:161-166。NV4x が対象かは確かめていない)。手本はその先を四角 (M nv30_transfer.c:56-71) か CPU (同 :571-577・657-676) に落とす。OS32 で 2D・CUBE の線形 → swizzle の道は SIFM (道 3) だけなので、2048 を超える面は入れる道が無い。四角の道を線形の元に広げていないのは、道を増やさない為 (推測) |
| 段の先頭が 64 の倍数でない 2D・CUBE (幅 ≤ 2 か高さ 1 の段は除く) は線形 | 揃えを条件にしない (M nv30_miptree.c:471-488) | SIFM の先 (M nv30_transfer.c:408-409) は 64 の倍数が要る。装置は四角の描き先の位置を 64 に切り捨てる (同 :60・195-199)。合わない段は手本では SIFM が使えない。四角は、位置を切り捨てた分を x で補正できる時は使い (同 :195-205)、だめなら CPU に落ちる (同 :571-577)。OS32 は、行と同じ並びの段 (幅 ≤ 2 か高さ 1) だけ M2MF で入れられ、ほかの合わない段には入れる道が無い |
| VOLUME は段の先頭の揃えを見ない | 同じ | SIFM も四角の描き先も使わない。texture の語に入れる位置は面の頭だけで、段の位置は装置が数える (M nv30_fragtex.c:127-129) |
| 1 画素が 4 byte を超える形式は線形 (VOLUME も) | 幅で分けない (M nv30_miptree.c:467-468) | 手本に「4 byte を超える swizzle の形式は扱いが違うらしい。正しく支えていない」の注記があり (M nv30_miptree.c:128-140)、texture にも出していない (M nv30_format.c:120・125・128)。SWZSURF・SIFM の形式は 1・2・4 byte だけ (M nv30_transfer.c:437-451)、四角も 4 byte まで (同 :64-67)。swizzle の並びは候補が 2 通りあり、線形は 1 通りしか無い |
| 立体を swizzle にするのは 3 辺が 512 まで。超えたら線形 | 立体は 10 段 (M nv30_screen.c:101) | 手本が立体に出す上限に合わせた。装置の限界を示す物ではない |
| TARGET つきの立体は線形 | 立体を描き先にしない (M nv30_screen.c:321-325) | 手本の理由は swizzle の立体へ描けない事。OS32 は線形にして描けるまま残す |
| 上の条件に合わない立体は線形 | 2 の累乗の立体は必ず swizzle (M nv30_miptree.c:444-449・467-468)。線形は 2 の累乗でない時だけ (同 :444-451・471-488、M nv30_texture.c:290-292) | GART は CPU が lock で書くため、TARGET は描くため、8・16 byte は swizzle の並びが分からないため、512 超は手本に例が無いため |

**VOLUME の swizzle と期限で変える関数** (行は見積もり。診断の側は 3l §7.4)

| ファイル | 関数 | 直し | 行 |
|---|---|---|---|
| GF/gf3d_copy.c | `gf3d_layout_swizzle` | VOLUME の枝 (3 辺 512、TARGET、段に D を掛ける、64 の検査を飛ばす)、`bytes` の切り上げ | +10 |
| 同 | `struct image`・`image_level` | `d`・`z`・`vol` | +6 |
| 同 | `spread`・`copy_view_close`・`copy_cpu` (新、static) | 上の全文 | +70 |
| 同 | `copy_image` | 道 6 の選び方、同じ面の検査に `z` | +7 |
| GF/gf3d_layout.c | `gf3d_level` | RAW の VOLUME は枚を足さない | +1 |
| GF/gf3d_list.c | `gf3d_walk`・`gf3d_emit` | 期限と 0x0110 (§4.3) | +1 |

- 変えない: `surface_layout`、gf3d_texture.c、gf3d.h、`max_tex_d` 512、V、userland/lib/g3d、sdk/kapi.json。CPU の道 (`g3d_texture` が NOSYS)・Rage 128 (面を作る所で NOSYS)・`layout` の口が無いカード (中核が NOSYS) の立体への答えも変えない。
- 登録検査は増やさない。gf3d_copy.c・gf3d_layout.c・gf3d_list.c を名指しする検査は無い。gfxdiag.c は tests/registry.toml が入力に持つ。実装者は、この 4 つのソースと文書を `touched_checks.py` に渡し、出た直接の検査と両機種の `make all` (gfxdiag.c は共通) を回す。

**query (G8、gf3d_query.c)**。枠は §4.2 の表の instmem の 32 × 32 B で、4 語ずつ `gf3d_slot_rd`・`gf3d_slot_wr` で読み書きする。

| op | CPU がする事 | 積む語 | `need->words` |
|---|---|---|---|
| 0 始まり | `query_kind[id]` = 0xff | 0x17c8 = 1、0x17cc = 1 | 4 |
| 1 終わり | 枠の [3] の上位 byte が 1 (前の束の分が未完了) なら、前に出した fence を待つ。[0]〜[2] = 0、[3] = 0x01000000、`query_kind[id]` = 0 | 0x1800 = 1 << 24 \| id × 32、0x17cc = 0 | 4 |
| 3 時刻 | op 1 と同じ (`query_kind[id]` = 1) | 0x1800 = 1 << 24 \| id × 32 | 2 |
| 4 条件 | なし | 0x0110 = 0、0x1e98 = 0x02000000 \| id × 32 | 4 |
| 5 外す | なし | 0x1e98 = 0x01000000 | 2 |
| 2 結果 | なし | なし | 0 |

  - `gf3d_query_check` は断らない (0)。op 4 の id が「終わった id」かは中核が見る (3d §2.4)。
  - `gf3d_query_read(g, x, buf)`: 束の op 2 の記録を前から順に、記録ごとに 12 byte (`ready`、`lo`、`hi` を CPU の並びの u32 で) を `buf` に詰める。`query_kind[id]` = 0xff なら 3 語とも 0。[3] の上位 byte が 0 でなければ、`wait` = 1 の時だけ最大 100 ms 読み直し、それでも 0 でなければ 3 語とも 0。完了していれば `ready` = 1、隠れの数は `lo` = [2]・`hi` = 0、時刻は `lo` = [0]・`hi` = [1]。戻り値は 0。

### 4.9 2D の命令を 3D の四角で (G9b、gf3d_quad.c)

**入口**
- GF/gf3d.h に `static inline int gf3d_quad_op(const GFX2_Op *op)`: `op->op == GFX2_OP_ALPHA`、または `GFX2_OP_COPY` で `flags & GFX2_F_SRCKEY`、または `GFX2_OP_LINE` で `sx != dx && sy != dy` の時 1。
- gf_v2_ops.c の `check`: LINE で `gf3d_quad_op` が 1 なら `reduce_draw` を通さず `gf3d_quad_check(ctx, ex)`。`gf_v2_plan` の頭 (`check_shape` より前): `gf3d_quad_op(ex->op)` なら `return gf3d_quad_check(g, ex)`。`emit`: `gf_v2_plan` が 0 で締め切りを取った後、`gf3d_quad_op(op)` なら `gf3d_quad_emit(g, ex, dl)` (0 でなければ IO)。
- 拡張の記録 (2・7・OVERLAY_SET) は G1b の `ext` の枝から来る (§4.3 の振り分けの表)。
- `gf3d_quad_check` と `gf3d_quad_emit` は、同じ static `quad_plan(g, ex, &q)` で場合を決める (check と emit が同じ答えになる)。`check` は積まない。

**受けない物 (NOSYS)**: `g->lost`・3D が使えない (`gf3d.ready` = 0 か epoch が違う)。先が VRAM でない・形式が RGB565・XRGB8888・ARGB8888 でない・番地が 64 byte の倍数でない・幅か高さが 4096 を超える。元が別名 (`GFX2_SF_ALIAS`)・INDEX8。先と元 (mask) が同じ面。DSTKEY (中核が 3 つの写しに分ける)。2D の元 (COMPOSITE の元を含む) が A8・L8・ARGB1555。unit 1 の A8 マスクは通す。鍵つき COPY の元が ARGB8888 (α も比べる SW へ)。鍵が範囲 (`skey.v != skey.x`)。鍵つきの COPY で rop が 0xcc でない・模様つき・planemask が全部でない。上下の rop が違う ROP4 のうち、下の「ROP4」で受けない組。動画で NV12 でない・先が ARGB8888 (α に 1 を書く語が手本に無い)。動画の BICUBIC で `target` が `src` の 2 倍に足りない (幅か高さのどちらかでも)。ほかは部の `*_check` の答えに従う。

**積む順 (`gf3d_quad_emit`)**
1. `gf2_reserve(g->ch, 語の数, dl)`。語の数は `gf3d_quad_check` が出す: `GF3D_DEFAULT_WORDS` + 部の `*_check` (target・state・vertex・draw・texture) が同じ合成の記録に返す `struct gf3d_need.words` の和 + 直に積む語 (下の表)。`GF2_RESERVE_MAX` を超える組は無い。
2. `gf3d_defaults(g, dl)` (§4.3)。
3. 合成の記録をスタックに全部作り、`struct gfx2_3d_state st = {0}` に入れてから、部の関数を次の順に呼ぶ (`gf3d_target` が 33 の scissor を読むので、呼ぶ前に `st` を埋め切る)。op の道は `struct gfx2_ext_ref lref[2] = {{ex->dst, GFX2_CPU_W}, {ex->src, GFX2_CPU_R}}` と `struct gfx2_ext lx = {NULL, 0, lref, 2}` を使い、拡張の道は `ex->ext` をそのまま使う。
   - 38 (op 0、`ncolor` = 1、`color[0].sid` = 先の番号 + 1、深度なし) → `gf3d_target`。
   - 33 (`flags` = `GFX2_RS_SCISSOR`、`sx・sy・sw・sh` = `ex->clip`。`ex->clip` が空の拡張の記録は、先の面と描く矩形の交わり) と 41 (下の混ぜの表) → `gf3d_state`。
   - `gf3d_vertex_fixed`。
   - texture: 35 (`unit`、`sid` = 番号 + 1、`wrap_s = wrap_t = wrap_r = 2`、`min = mag` = 0 か 1、`flags` = `GFX2_TX_UNNORMALIZED` と要れば `GFX2_TX_KEY`、`key`、`env`) → `gf3d_texture`。動画の平面だけは直に積む (下)。その後に 0x1fd8 = 2、0x1fd8 = 1。
   - fragment: 固定の物は `gf3d_fragment_one(g, x, &st, dl)`、決まった語は `gf3d_fragment_put(g, words, n, control, dl)` (どちらも新。下)。
   - 頂点: 34 (3d §3 の並びの inline、4 頂点。texture が 2 枚か動画なら幅 40、ほかは 32) → `gf3d_vertex`、32 (`prim` = 6 帯、`first` = 0、`count` = 4。線は `prim` = 2、`count` = 2) → `gf3d_draw`。
   - 最後に 0x0110 = 0 を 1 回。
4. 頂点の値: 四角は (x0,y0)・(x1,y0)・(x0,y1)・(x1,y1) の順。x0・y0 は描く矩形の左上、x1・y1 は右下 (幅・高さを足した値) の整数。z = 0、1/w = 0x3f800000、霧と鏡面の語 = 0xff000000、色は下の表。s・t は元の矩形の同じ角 (texel の整数)。矩形は切らずに置き、切るのは scissor に任せる (切った角の texel が端数になるのを避ける)。F32 は `gf3d_f32(n, d)` (§4.2)。座標は d = 1、線の中心は d = 2。

**op の道**

| 命令 | texture と fragment | 色 | 混ぜ (41 の `src_rgb = src_a`、`dst_rgb = dst_a`) |
|---|---|---|---|
| ALPHA、`GFX2_F_ALPHA_PIXEL` あり | 元を unit 0、最近傍。固定の fragment、`env` = 0 (掛ける) | α = `fg.x & 255` として 0xαααααααα (元は掛け済みの色なので、色にも α を掛ける) | 1、5 (`gfx2_px_over` の式 s × α + d × (1 − s.a × α) になる) |
| ALPHA、なし | 同じ、`env` = 1 (置き換え)。元が ARGB8888 で先も ARGB8888 は NOSYS (元の α を 1 と読ませる口が無い) | 0xffffffff | 13、14、`color` = α << 24。α = 255 は混ぜを切る |
| COPY + SRCKEY | 元が ARGB8888 なら NOSYS。ほかは元を unit 0、最近傍、`GFX2_TX_KEY`、`key` = `skey.v` を 0xRRGGBB にした値 (565 は上位の bit の繰り返しで広げる)。固定の fragment、`env` = 1 | 0xffffffff | 切る |
| 斜めの LINE | texture なし。固定の fragment。頂点は (dx + 0.5, dy + 0.5) から (sx + 0.5, sy + 0.5) へ (終点を除く) | ARGB8888 は `fg.v` の α もそのまま。ほかは `fg.v` を先の形式から 0xAARRGGBB に (α = 255) | `i = gf_v2_fill_alu(op->rop)` (新。gf_v2_preflight.c の `masked` の中の `fill[]` をファイルの static に上げ、番号を返す。無ければ −1) が 0 以上なら `flags` = 4・`logic` = i (i = 3 は切る)。−1・模様つき・planemask が全部でない時は NOSYS |

- 混ぜの欄が「切る」でない行は、41 の `flags` = 2 (混ぜる)、`eq_rgb = eq_a` = 0。「切る」は 41 を全部 0 で渡す。
- ALPHA は拡大・縮小つき (`sw・sh` と `dw・dh` が違ってよい)。元の角は (sx, sy)・(sx + sw, sy + sh)。
- 斜めの線は X1d で SW (`gfx2_px_line`) と同じ画素かを見る。違えば gf3d_quad.c の定数 1 つで NOSYS に戻す。

**ROP4 (上下の rop が違う物)**
- 四角でなく、今ある 2D の命令 3 つに開く (gf_v2_ops.c の `check`・`emit` の ROP4 の枝。今は上下が違うと NOSYS を返している所)。受けるのは `rop` = 0xaacc (mask が 1 の画素は元を写し、0 の画素は先のまま) だけ。ほかの組は NOSYS (SW の帯)。
- 条件: 元と先が別の面・同じ形式・どちらも VRAM、模様・鍵・filter なし、planemask が全部。
- 開いた 3 つ (どれも元の `ex` の写しで `op` だけ替える。位置・大きさ・`clip`・`cpu`・`cpu_pitch` は元のまま): (1) COPY、rop 0x66 (先 ^= 元)。(2) MONO、`fg.v` = 0、`bg.x` = `GFX2_CX_TRANSPARENT`、mask は `ex->cpu` (mask が 1 の画素を 0 にする)。(3) COPY、rop 0x66。mask = 1 の画素は 0 ^ S = S、mask = 0 の画素は D ^ S ^ S = D になる。
- `check` は 3 つを順に `gf_v2_plan` に通し、全部 0 なら 0 (1 つでも NOSYS なら NOSYS。先が ARGB8888 は (1) が断るので SW)。`emit` は 3 つを順に今の op の道で積む (同じ fence)。

**COMPOSITE (拡張 2)**
- 描く矩形 = (`dx`, `dy`, `w`, `hgt`)。元の角 = (`sx`, `sy`)、mask の角 = (`mx`, `my`)。面の元は unit 0・tex0、mask は unit 1・tex1 (単色の元でも mask は unit 1)。どちらも最近傍。単色の元は頂点の色 = `solid` (掛け済みの ARGB をそのまま)、面の元は 0xffffffff。
- 混ぜ (手本 XN nv40_exa.c の `NV40PictOp` と `NV40_SetupBlend`。数字は `GFX2_BLEND_*`):

| rule | 元 | 先 | | rule | 元 | 先 |
|---|---|---|---|---|---|---|
| CLEAR | 0 | 0 | | OUT | 7 | 0 |
| SRC | 1 | 0 | | OUT_REVERSE | 0 | 5 |
| DST | 0 | 1 | | ATOP | 6 | 5 |
| OVER | 1 | 5 | | ATOP_REVERSE | 7 | 4 |
| OVER_REVERSE | 7 | 1 | | XOR | 7 | 5 |
| IN | 6 | 0 | | ADD | 1 | 1 |
| IN_REVERSE | 0 | 4 | | | | |

  直し: 先に α が無い形式 (565・XRGB) では、元の係数 6 → 1、7 → 0。mask が COMPONENT の時は、先の係数 4 → 2、5 → 3。mask が COMPONENT で、先の係数が 4 か 5 の rule のうち元の係数が 0 でない物 (OVER・ATOP・ATOP_REVERSE・XOR) は NOSYS。元 = 1・先 = 0 になった時は混ぜを切る。
- fragment:

| 元 | mask | fragment | 語 (4 語で 1 命令。`control` = 0x02000000) |
|---|---|---|---|
| 面 | 無し | 固定、`env` = 1 | `gf3d_fragment_one` |
| 単色 | 無し | 固定、texture なし | `gf3d_fragment_one` |
| 面 | A8 | 手本 PFP_C | 1702b102 1c9dc801 0001c800 3fe1c800 / 17009e00 1ff5c801 0001c800 3fe1c800 / 02001e81 1c9dc800 0001fe04 0001c800 |
| 面 | COMPONENT、先の係数が 2・3 でない | 手本 PFP_CCA | 17009f00 1c9dc801 0001c800 3fe1c800 / 1702be02 1c95c801 0001c800 3fe1c800 / 02001e81 1c9dc800 0001c804 0001c800 |
| 面 | COMPONENT、先の係数が 2 か 3 | 手本 PFP_CCASA | 17009102 1c9dc801 0001c800 3fe1c800 / 1702be00 1ff5c801 0001c800 3fe1c800 / 02001e81 1c9dfe04 0001c800 0001c800 |
| 単色 | A8 | 組み替え: mask の α を読む → 色を r0 へ → 掛ける | 1702b102 1c9dc801 0001c800 3fe1c800 / 01403e80 1c9dc801 0001c800 3fe1c800 / 02001e81 1c9dc800 0001fe04 0001c800 |
| 単色 | COMPONENT、先の係数が 2・3 でない | 組み替え: 色を r0 へ → mask を r1 へ → 掛ける | 01403e80 1c9dc801 0001c800 3fe1c800 / 1702be02 1c9dc801 0001c800 3fe1c800 / 02001e81 1c9dc800 0001c804 0001c800 |
| 単色 | COMPONENT、先の係数が 2 か 3 | 組み替え: 同じ読み方 → 色の α × mask | 01403e80 1c9dc801 0001c800 3fe1c800 / 1702be02 1c9dc801 0001c800 3fe1c800 / 02001e81 1c9dfe00 0001c804 0001c800 |

  手本の語は XN nv40_exa.c の `NVAccelInitNV40TCL` の同じ名の列。**頭の語の命令の番号だけ 0x18 (TXP) を 0x17 (TEX) に替えてある** (四角の texture 座標は割らない。手本の NV12 の列が同じ入力を 0x17 で読んでいる。固定の頂点プログラムは 4 成分を写すので w = 1 で、0x18 でも結果は同じはず)。「組み替え」は、手本の `mov r0, a[col0]` (PFP_PASS、01403e81…) の終わりの bit を落とした命令と、上の列の命令を並べ替えた物。

**色の表による展開 (拡張 11)**

縦横それぞれ 1〜10 倍の整数倍。fragment (20 語、`control` = 0x04000000) は unit 1 から番号 i を読み、(i + 0.5) / 256 で unit 0 の表を最近傍で引く。[命令列と RGB565 の広げ方](PAL_BLIT_DESIGN.md#4-geforce-6200)。

**動画の写し (拡張 7) と重ね合わせ (OVERLAY_SET)**
- 受けるのは NV12 だけ。先は 7 が `dst` の面、OVERLAY_SET が参照 3 (front)。描く矩形 = `target`、元の角 = `src` の (x, y)・(x + w, y + h)。tex0 = Y の texel の座標、tex1 = その半分 (`gf3d_f32(v, 2)`)。色 0xffffffff、混ぜは切る。`op` = CONVERT は `filter` = 最近傍として同じ道。
- texture は `gf3d_texture` を通さず、手本 XN nv40_xv_tex.c の `NV40VideoTexture` の語を直に積む (平面の面は器の形式 INDEX8・RGB565 で作ってあり、L8・AL88 として読ませるため)。unit u は 0x1a00 + 32u から 8 語と 0x1840 + 4u の 1 語:

| unit | 番地 | 形式 | 端 | 入 | 並び | filter | 大きさ | 縁 | 0x1840 + 4u |
|---|---|---|---|---|---|---|---|---|---|
| 1 = Y (平面 0) | 面の番地 | 0x0001e128 \| (VRAM 1、GART 2) | 0x00030303 | 0x80000000 | 0x0000aaff | 双線形 0x02023fd6、最近傍 0x01013fd6 | w << 16 \| h | 0 | 0x00100000 \| pitch |
| 2 = C (平面 1) | 面の番地 | 0x0001eb28 \| (1、2) | 0x00030303 | 0x80000000 | 0x0000aa1b | 同じ | ((w + 1) / 2) << 16 \| (h + 1) / 2 | 0 | 0x00100000 \| pitch |
| 0 = bicubic の表 | 表の番地 | 0x00018519 | 0x00030301 | 0x80000000 | 0x0000aae4 | 0xf2023fd6 | 0x02000001 | 0 | 0x00100000 |

- 大きさの w・h は `f.w`・`f.h`。見せる範囲は `src` で切る (MPEG のこまは符号化の大きさ、3d §6)。
- fragment (`control` = 0x04000000):
  - `correct` = NONE、`filter` が最近傍・双線形: 手本 PFP_NV12_BILINEAR の 32 語をそのまま。
```
17028200 1c9dc801 0001c800 3fe1c800   04000e02 1c9c0000 00000002 0001f202
3f9507c8 bf5ee393 3f078fef bf8a6762   1704ac80 1c9dc801 0001c800 3fe1c800
04000e02 1c9cab00 0001c802 0001c804   00000000 bec890d6 40011687 00000000
04000e81 1c9d5500 0001c802 0001c804   3fcc432d bf501a37 00000000 00000000
```
  - `correct` = MATRIX (組み替え、40 語): 1 命令目はそのまま → `02000e02 1c9c0000 0001c802 0001c800` + 定数 (Ky の 3 つ、0) → 4 命令目 (C を読む) はそのまま → `04000e02 1c9cab00 0001c802 0001c804` + 定数 (Ku の 3 つ、0) → `04000e02 1c9d5500 0001c802 0001c804` + 定数 (Kv の 3 つ、0) → `03000e81 1c9dc804 0001c802 0001c800` + 定数 (Ko の 3 つ、0)。定数は `gf3d_f32` で作る。基の表 B (行 R・G・B、列 Y・U・V・足す数) = (298, 0, 409, −57120)、(298, −100, −208, 34656)、(298, 516, 0, −70816) (`gfx2_yuv_argb` の式と同じ)。行 i (`m` = `matrix + 4i`) について、列 c の係数 = (m[0]·B[0][c] + m[1]·B[1][c] + m[2]·B[2][c]) / 65536、足す数 = (m[0]·B[0][3] + m[1]·B[1][3] + m[2]·B[2][3] + 256·m[3]) / 16711680。
  - `filter` = BICUBIC (`correct` = NONE だけ。MATRIX つきは NOSYS): 手本 PFP_NV12_BICUBIC の 29 命令 (定数を入れて 116 語) を、XN nv40_exa.c の `NVAccelInitNV40TCL` の並びのまま写す (頭は 01008600 1c9dc801 0001c800 3fe1c800、終わりは 04400e81 1c9d5500 0001c802 0001c904 と定数 3fcc432d bf501a37 0 0)。
- bicubic の表 (512 個 × 4 byte、手本 XN nouveau_xv.c の `NVXVComputeBicubicFilter`): 置き場は枠 1022・1023 (§4.2 の表)。最初に BICUBIC を出す時に作って `gf3_ifc` で置き、`gf3d.bicubic` = 1。作り方は整数で: i = 0〜511、x = (2i + 1) / 1024。f(t) は |t| < 1 で (18|t|³ − 33|t|² + 18) / 24、1 ≤ |t| < 2 で (−6|t|³ + 33|t|² − 60|t| + 36) / 24。w0 = f(x + 1)、w1 = f(x)、w2 = f(x − 1)、w3 = f(x − 2)。byte 0 = trunc((w0 + w1) × 127)、byte 1 = trunc((1 − x + w3 / (w2 + w3)) × 127)、byte 2 = trunc((1 + x − w1 / (w0 + w1)) × 127)、byte 3 = 0 (符号つき 8 bit、0 の向きへ切り捨て。分母を 1024³ × 24 に通分して 64 bit で計算する)。
- **重ね合わせ**: 参照 0〜2 = 平面、3 = front、4 = 裏。`key_mode` = 0 は、動画の写しと同じ四角を front へ 1 回。`key_mode` = 1 は 2 回描く: (1) 同じ四角を front へ、(2) 裏 (参照 4) を unit 0・最近傍・`GFX2_TX_KEY`・`key` = 裏の形式の生の `key` を COPY と同じく RGB に広げた値・`env` = 1 の固定の fragment で、`target` と同じ矩形・同じ座標 (元の角 = 先の角) で front へ。裏の画素が `key` と等しい所は (2) が捨てるので動画が残り、ほかは裏の画素になる。**front は読まない**。2 回とも 1 つの `emit` (1 つの fence) の中で積む。scissor は 2 回とも `ex->clip`。

**`gf3d_quad_emit` が使う fragment の 2 本** (GF/gf3d_fragment.c、G9b が足す。語を作る中身は G5b の static をそのまま呼ぶ)
- `gf3d_fragment_put` は直近の動画・マスクの列の番地と枠を覚える。NV12・bicubic・mask・色の表による展開は static の番地を使う。行列から作る列は前の 40 語と比べ、内容が変わったらその列の記憶を消す。
- `gf3d_fragment_one` は単色・掛ける・置換・鍵つきごとに §4.7 の 8 語の鍵と枠を覚える。色や座標は頂点の値なので同じ語を使える。DRAW の最後の鍵と枠は別に持ち、16 枠ずつ送る道と再生の順を保つ。
- どちらも一致すればその枠を結ぶ。違えば `frag.at` に `gf3_ifc` で送り、成功してからその枠を覚えて次に進む。空きがなければ §4.7 と同じ fence を待ち、DRAW と四角の控えを消して先頭に戻す。初期化でも忘れる。どちらも 0x08e4 = 位置 | 1、0x1d60 = `control` (固定は §4.7)、0x0b40 = 0 を積む。同じ設定の SET では動画と裏の 2 枠を再利用し、番地だけの更新で IFC の待ちを挟まない。

### 4.10 装置の値 (GF/gf_prop.c、G11)

口は 3 本 (`gf_prop_check`・`gf_prop_set`・`gf_prop_get`)。記録と控えの決まりは 3d §2.5 と 1 冊目 §4.6。

- 3 本とも頭で `const struct gf5_test_ops *ops = geforce_context && geforce_context->feature5_out ? *geforce_context->feature5_out : NULL` (gf_v2_ops.c の `caps` と同じ取り方)。item 1〜5・8 は `ops` が NULL なら NOSYS。item 6・7 は `ops` を使わない。
- gf5 の番号の直し方 (1 つの static): `GF5_ENODEV`・`GF5_ENOTSUP` → NOSYS、`GF5_EINVAL`・`GF5_ERANGE` → INVAL、`GF5_EBUSY`・`GF5_ESTATE` → BUSY、ほか → `gf_prop_check`・`gf_prop_get` は NOSYS、`gf_prop_set` は IO。
- `int gf_prop_get(struct gf_v2 *, const GFX2_Prop *, i32 v[2])` (`v[0]` = 今の値、`v[1]` = 書き戻す値)。

| item | `gf_prop_check` (書きの時だけ値を見る) | `gf_prop_get` の `v[0]` / `v[1]` | `gf_prop_set` |
|---|---|---|---|
| 1 温度 | `ops->therm_read(ctx, &t)` が 0 | `t.milli_c` / 同じ | 呼ばれない (中核が INVAL) |
| 2 ファン | `fan_get` で % を読み、手動は下限以上 100 以下、自動は 0xffffffff | 現在の % / 下位 byte から %・cstate・mode・元の min_duty | 手動は `gf5_fan_manual` で `th_update` を即時に行う。自動は元の cstate で AUTO にする |
| 3 コア・4 メモリ | `clock_read` が通り、書く値が ROM の段にある。コアを上げる時は下の電圧条件も見る。続いて `clock_calc` | `now.core_khz` または `now.mem_khz` / 同じ | `clock_read` → 指定の欄を替え、共用 PLL の `shader_khz` を 0 にする → `clock_calc` → 3 は `clock_prog`、4 は `ram_prog`。検査時も同じ計算。復元には控えた値を使う |
| 5 電圧 | `volt_get` が通り、書く µV は `gf5_volt_check_uv` で表の行に一致。下げる時は今のコアに要る電圧も見る | µV / 同じ | `volt_set`。コアと対で戻す時は下記の順 |
| 6 彩度 | `head` < 2。書きは `value` ≤ 255 | CR 0x45 が 0 なら 0、違えば CR 0x5b / 同じ | `level = value >> 2`。`level` = 0 なら CR 0x45 = 0。違えば CR 0x45 = 0x80、CR 0x5b = `level << 2` (読むと `value & 0xfc` が返る) |
| 7 輪郭 | `head` < 2。書きは `value` ≤ 63 | RAMDAC 0x634 の下 6 bit / 同じ | RAMDAC 0x634 = `value` (0 = 無し、1〜31 = 強める、32〜63 = ぼかす。63 が一番弱いぼかし) |
| 8 性能の段 | `ops->perf_count(ctx, &n)` が 0 で n > 0。書きは `value` < n、`perf_get` で読んだ段の `clock_calc` が通り、ファンを操れるカードでは fanspeed が 1〜100 | 今の `clock_read` と `core_khz`・`mem_khz` が両方等しい最初の段の番号。無ければ −1 / 同じ | `perf_select(ctx, value)`。再計算が失敗した時も RAM・ファン・電圧を書かずに返す |

- item 8 で `fan_get` が ENODEV ならファンの控えと復元を飛ばし、使える部品で段を替える。ほかは item 2・8 の初回の書きの直前に mode・%・cstate・ROM の下限を控える。下限は ROM の正の min_duty を優先し、無ければ控えた % を使う。読めない、正の下限が決まらない、または NONE・MANUAL の控えが範囲外で復元できない時は NOSYS。0%・100 超は INVAL。下限未満なら item 2 は INVAL、item 8 は下限へ上げる。MANUAL の段替えは実際の % と比較して上げる時はコアの前、下げる時は後に書く。
- item 2 の終了復元は cstate を控えに戻し、AUTO は温度制御を再開、MANUAL は控えた % を即時に書く。NONE は控えた % を書いてから NONE にする。最後に下限を ROM の値へ戻す。
- item 3 を上げる時は要求コアに合う ROM の段、item 5 を下げる時は現在のコアに合う段から、段替えと同じ電圧表で必要な µV を引く。現在値には PLL の係数を解いて読みと同じ式で計算した値も使う。段で決まらない、必要電圧が一意でない、または新しい組が必要電圧を割る場合は INVAL。控えた組の復元は表外の起動値も使う。
- item 5 と 3 が両方控えてある時は、5 で電圧を読み、控えが高ければ先に電圧を上げる。低ければ 5 では保留し、3 でコアを戻せた後に電圧を下げる。等しければコアだけ戻す。片方だけならその項目を戻す。
- item 3・8 でコアを書けたら復元時も含めて熱保護の `down_active` を消す。まだ熱ければ次の測温で取り直す。熱で下げている間の item 5 の降圧は冷却後の復帰先の必要電圧も満たす時だけ通す。復元の PLL が熱上限を超える時は、上限と電圧を保ち、`entry_clock` の core・shader を控えたコアに替える。冷えてから熱保護の段列で戻す。

- 6・7 のレジスタ: CRTC の番号の口は `0x6013d4 + head × 0x2000` (番号を 1 byte 書き、`+ 1` の番地で値を 1 byte 読み書き)、RAMDAC は `0x680634 + head × 0x2000` (32 bit)。読み書きは `struct gf_io *io = &g->ch->f->io` の `io->read`・`io->write(io->opaque, 0, 番地, 幅, 値)` (backend_geforce.c の `scanout_index` と同じ形)。`io` の失敗は `gf_prop_check`・`gf_prop_get` が NOSYS、`gf_prop_set` が IO。拡張の CR の鍵は表示の部が入る時に開けてあるので (display/service.c)、ここでは触らない。
- `gf_v2_mode_set` は VRAM 外の走査面を装置に渡す前に INVAL で断る。VRAM が足りず SYSMEM に迂回した時は、今の画面と adapter の世代を保つ。
- 6・7 の値は、今の mode の切り替えでは書かれない (CR 0x45・0x5b と 0x634 を書くのは、起動の時の状態の保存と復元 hw_state_crtc.c・hw_load.c だけ)。復元 (部品を止める時) は起動の時の値に戻す。mode を替えた後にも値が残るかは実機の X1d で見て決める (残らなければ、`gf_v2_mode_set` の後に控えた今の値を書き直す)。
- 3・4・5・8 を書く前の「輪を空にする」は、`clock_prog`・`ram_prog`・`perf_select` の中の今の手順に任せる (`gf_prop_set` は足さない)。
- `gfxdiag dev` (L5) は item 1・2・3・4・5・8 を head 0 で読み、NOSYS の物は `-` と出す。

### 4.11 MPEG の実行 (G10a・G10b、gf_mpeg.c)

記録の決まりは 3d §6。

**装置で通る条件** (`gf_mpeg_check` が見る。1 つでも外れたら NOSYS → ライブラリが SW で解く。中核は `check` を `emit` より前に束の全体で呼ぶので、外れた記録が途中にあっても何も書かない内に返る。`gf_mpeg_emit` は見直さない)
- `gf_mpeg` の使える印が立っていて、epoch が同じ。
- こま (列の最初の記録で 1 回。束の中の 6 は全部同じ絵である事を中核が見ている): dst が NV12。dst と `fmt` ≠ 0 の src の 2 平面とも VRAM、`raw` = 0、1 標本、`tiling` = 0、`gpu_off` と pitch が 64 の倍数、pitch が全部 dst の Y と同じ。`w`・`h` が 2032 以下 (大きさのレジスタ 0x27c が 11 bit。envytools pmpeg.xml)。
- 記録ごと: `stage` = DEQUANT か ZERO、`picture` = FRAME、`pred` = INTRA・FRAME・FIELD・DUAL_PRIME。場の絵は手本に「Untested」とあるので出さない。
- 使う tap (FRAME は k = 0、FIELD・DUAL_PRIME は k = 0・1。INTRA は見ない) の `ref` が 0 か、2 以下で `src[ref − 1].fmt` ≠ 0。
- `ref` ≠ 0 の使う tap が指す 16 × 16 (FIELD・DUAL_PRIME は場の 16 × 8) が、半画素の 1 画素ぶんを含めて、こま (W = `dst.w`・H = `dst.h`) の中に収まる (絵の外を指す動きは装置へ出さない)。輝度の `dx`・`dy` で見る: 横は 0 ≤ x + ⌊dx / 2⌋ かつ x + ⌊dx / 2⌋ + 16 + (dx & 1) ≤ W。縦は、FRAME が 0 ≤ yl + ⌊dy / 2⌋ かつ yl + ⌊dy / 2⌋ + 16 + (dy & 1) ≤ H、FIELD・DUAL_PRIME が場の行で 0 ≤ `mby` × 8 + ⌊dy / 2⌋ かつ `mby` × 8 + ⌊dy / 2⌋ + 8 + (dy & 1) ≤ H / 2 (x・yl は 2 の「記録 1 つ」と同じ)。色差は、輝度が収まれば収まる。

1. **G10a (gf_mpeg.c・irq.c・fifo.c)**。状態は gf_mpeg.c の中の static の 1 つ (`struct gf_mpeg`: `ch`、`epoch`、object、文脈の `struct gf_inst`、命令と係数の DMA の object、頁の先頭、使える印)。`gf_mpeg_init(c, ch, dl)` の順:
   1. `epoch` が `ch->epoch` と違えば object・文脈・DMA の object の控えを 0 にする (前の実体は層 2 の停止が片付けている。gf_v2_gart.c と同じ扱い)。使える印を 0 にする。
   2. 頁をまだ取っていなければ、続きの 28 頁 (112 KiB) を `pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, 28, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE, pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &first)` で取る。取れなければ NOSPC で戻る (MPEG 無し)。1 度取ったら返さない。番地は `P2V(first × 4096)`。命令 16 KiB (先頭から)・係数 96 KiB (16 KiB から) の 1 組。束は 64 KiB までなので、命令は最大 192 記録 × 20 + 2 = 3842 語、係数は最大 22708 語で、どちらも 1 束が必ず入る。
   3. エンジンの初期の語: 0x00b0e0 = 0x20、0x00b0e8 = 0x20、0x00b32c = 0、0x00b314 = 0x100、0x00b220 = 0x31、0x00b300 = 0x02001ec1、0x00b32c の bit 0 を 1、0x00b100 = 0xffffffff、0x00b140 = 0xffffffff。0x00b200 の bit 0 が 0 になるのを最大 2000 ms 待つ (過ぎたら BUSY で戻り、0x00b140 = 0 に戻す)。
   4. 文脈: `gf_inst_alloc(f, 264 × 4, 16, true, &ctx)`、0x78 の語 = 0x02001ec1、`gf_inst_read32` で 0 番地を読み戻す。`gf2_fifo_bind_mpeg(ch, ctx.off)` (新、fifo.c。`gf2_fifo_bind_gr` と同じ作りで、レジスタ 0x00330c と RAMFC の 0x54 に `ctx_off >> 4`)。
   5. object: `gf_mpeg_object_new(ch, handle, &obj)` = `gf_inst_alloc(f, 16, 16, false)` → 0 番地 = 0x3174、4・8・12 = 0 → 読み戻し → `gf2_ramht_add(ch, handle, GF2_RAMHT_ENGINE_MPEG, inst.off, &cookie)`。`GF2_RAMHT_ENGINE_MPEG` = 2 を command.h に足す。失敗は `gf2_gr_object_new` と同じ番号で返す。
   6. 命令と係数の DMA: `gf2_dma_new(ch, handle2, GF2_DMA_IN_MEMORY, GF2_DMA_TARGET_PCI, GF2_DMA_ACCESS_RW, first × 4096, first × 4096 + 112 KiB − 1, &dma)` (線形の PCI の DMA。**GART の DMA は頁の表の形 (線形でない) なので、PMPEG には渡せない**)。
   7. 輪に積む: subc 0 に PMPEG の object をこの輪の初期化で 1 回だけ結ぶ (0x0000 = handle)。同じ subc の PFIFO REFERENCE (0x0050) は結び付けを変えない。続けて 0x0190 = handle2、0x01a0 = handle2、0x01b0 = `GF2_HANDLE_VRAM_DMA`。fence を出して待つ (3 つの method は割り込みの中で処理される)。成功したら使える印 = 1、`epoch` = `ch->epoch`。
   - handle = `GF3D_HANDLE(4)`、handle2 = `GF3D_HANDLE(5)`。
   - 途中で失敗したら、その回に作った物を `gf2_object_del`・`gf_inst_free` で返し、0x00b140 = 0 にして、失敗の番号を返す (`gf3d_init` は MPEG 無しで進む)。使える印が 0 の間、`gf_mpeg_check` は NOSYS。
   - **irq.c**: `GF_IRQ_PMC_MPEG` = 0x00000001 を足して `GF_IRQ_PMC_KNOWN` に入れる。`unused_drain` は、attach の時 (initial) だけ 0x00b100 を掃き、poll の時は飛ばす。`drain` の中で、`poll` か PMC の bit 0 が立っていれば `gf_mpeg_irq(f)` を呼ぶ (fifo・graph の掃きの後)。
   - **`gf_mpeg_irq(f)`**: 使える印に関係なく動く。stat = 0x00b100、type = 0x00b230、mthd = 0x00b234、data = 0x00b238 を読む。stat = 0 なら戻る。stat の 0x01000000 が立っていて、(a) type = 0x20 で mthd = 0 なら 0x00b308 を読んで同じ値を書く。(b) type = 0x10 で mthd が 0x190・0x1a0・0x1b0 なら、`data << 4` が命令と係数の DMA か `ch->vram_dma` の `inst.off` と同じ時だけ、その object の 0・4・8 番地 (dma0・dma1・dma2) を `gf_inst_read32` で読み、base = `(dma2 & 0xfffff000) | (dma0 >> 20)`、size = dma1 + 1、dma0 の 0x2000 が立っている事を見て: 0x190 は 0x00b300 の 0x00030000 の欄 = `dma0 & 0x00030000`、0x00b334 = base、0x00b324 = size。0x1a0 は 0x00b300 の 0x000c0000 の欄 = `(dma0 & 0x00030000) << 2`、0x00b360 = base、0x00b364 = size。0x1b0 は `dma0 & 0x00030000` が 0 の時だけ 0x00b370 = base、0x00b374 = size。最後に必ず 0x00b100 = stat、0x00b230 = 1。
   - 終わり (層 3 の停止) に足す物は無い (層 2 の停止がエンジンと instmem を片付ける)。
2. **G10b (gf_mpeg.c)**。`gf3d_walk` が、6 が続く列の最初の記録で 1 回だけ呼び、列の残りは飛ばす。列 = `first` から、番号が 6 でない記録か束の終わりまで。`int gf_mpeg_check(struct gf_v2 *, const struct gfx2_ext *, const GFX2_ExtHeader *first)` は条件だけを見る (0 か NOSYS。中核の `check` と `gf3d_emit` の見積りの 2 回通る)。語数は数えない (列の頭の fence で予約が 0 になり、`gf2_emit` が包みごとに空きを取る)。引数の `need` は消す。`gf_mpeg_emit` の答えは 0 か IO だけ。
   - **列の頭**: fence を出して待つ (前の 3D・2D と前の束の復元が終わってから始める)。初期化で結んだ subc 0 のまま、輪へ、0x0200 + 8 × 番号 から 2 語 = Y の `gpu_off`・CbCr の `gpu_off` を、使うこまの分だけ積む。**こまの番号 = 0 が dst、1 が src[0]、2 が src[1]** (tap の `ref` と同じ値)。
   - **命令の面の頭** (位置 0): 2 語 = 0x720000c0、0。
   - **記録 1 つ** (x = `mbx` × 16、yl = `mby` × 16、yc = `mby` × 8、cur = 0):
     - INTRA でなければ、輝度の動き → 輝度の dct の頭 → 色差の動き → 色差の dct の頭。INTRA は輝度の dct の頭 → 色差の dct の頭。
     - dct の頭 (2 語): `cur << 20 | 0x00010000 | (mbx が偶数なら 0x00008000) | 0x00080000`、輝度だけ `dct` = FIELD なら `| 0x00800000`。輝度は `| 0x90000000 | (c >> 2) << 24`、色差は `| 0x80000000 | (c & 3) << 26` (c = `cbp`。INTRA は記録の決まりで必ず 0x3f、ZERO は 0)。続けて `0xa0000000 | x | y << 12` (y = 輝度 yl、色差 yc)。
     - 動き (tap 1 つにつき 2 語)。FRAME は `tap[0][i]` を i = 0、1 の順、FIELD・DUAL_PRIME は i = 0、1 の外側の輪と k = 0、1 の内側の輪で `tap[k][i]`。`ref` = 0 は飛ばす。h = `dx`、v = `dy` (FRAME はこまの半画素、ほかは場の半画素)。色差は h = h / 2、v = v / 2 (C の割り算。0 の向き)。
       頭 = `ref << 20 | (輝度 0xd0000000、色差 0xc0000000) | (h & 1 なら 0x04000000) | (v & 1 なら 0x02000000) | (i = 1 なら 0x08000000)`。FRAME は `| 0x01000000 | 0x00080000`。FIELD・DUAL_PRIME は `| 0x00010000 | (k = 1 なら 0x00800000) | (parity = 1 なら 0x00020000)`。
       座標 = `0xe0000000 | X | Y << 12`。X = x + (輝度は h を 2 で割って切り下げ、色差は h & ~1)。Y = y + (FRAME は v を 2 で割って切り下げ、ほかは v & ~1)。y は輝度 yl、色差 yc。切り下げは `(v & ~1) / 2` (負でも下へ)。
     - 係数 (係数の面へ): bit 5 から 0 の順に block を見て、`cbp` の bit が立っていれば 0 でない係数を行の順に `(u32)(u16)値 << 16 | i × 2`、その block の最後の語に `| 1`。全部 0 なら 1 語 = 1。INTRA の直流は 1024 (画素の 128) を引いて渡す。装置が INTRA の画素に 128 を足すため (Ra266 の 6200 で 2026-12-28 に確認)。bit が立っていない block は何も書かない。記録の `coeff[][]` は立っている block だけが前から詰めてある。
   - **語は LE で書く** (`le32_wr`。G4 でも装置は LE で読む)。
   - **列の終わり**: 命令と係数の書いた範囲を `arch_dma_flush(va, bytes, 1)` で掃き、輪の subc 0 へ: 0x0160 から 2 語 = `pitch | 0x00010000`・`dst.h << 16 | dst.w`、0x0310 から 2 語 = 0・1、0x0380 から 2 語 = 命令の面の位置・語 × 4、0x038c から 2 語 = 係数の面の位置・語 × 4、0x0394 = 1。この一連の語を積む直前に、次の fence の番号を `mpeg_seq` に記録する。積んだ後は待たずに戻り、中核が fence を出して kick する。命令・係数の面は 1 組で足りる (次の列の頭で復元の終わりを待ってから書く)。
3. 待ちは列の頭と、MPEG 以外を積む 2 つの入口、フェンスの済みの判定で足りる。PMPEG の終わりの割り込みは使わない。
   - `emit` は LIST 以外の処理の前に、`gf3d_walk` は列の中の MPEG 以外の記録を積む前に、復元が残っていれば fence を出して待つ。
   - wait と poll は REFERENCE が対象の番号に届いてから、`mpeg_seq` が 0 でなく対象がその番号以降なら 0x00b200 を読む。
   - bit 0 が 0 なら `mpeg_seq` を消して済みとする。1 なら poll は未完で戻り、wait は同じ期限で待ち続ける。

- 記録の欄は、装置の命令に要る物を全部持っている: マクロブロックの位置 = `mbx`・`mby`、intra = `pred`、輝度と色差の cbp = `cbp >> 2` と `cbp & 3`、場の DCT = `dct`、絵の種類 = `picture`、予測の種類と前・後 = `pred` と `tap[][].ref`、動き = `tap[][].dx・dy` (半画素の旗は下 1 bit)、場の選び = `tap[][].parity`、面 = `dst`・`src[]` の平面、大きさ = `dst.w`・`dst.h`。足す欄は無い。
- 色差の動きは、後端が輝度の値を 2 で割って作る。**丸めは記録の決まり (0 の向き) を使う**。手本 `nouveau_vpe_mb_mv` は (v + 1) / 2 を渡していて、正の奇数で 1 違う。どちらが装置の読み方に合うかは X1e。

### 4.12 Gz で消す物・残す物

順: (1) V/layer_head.c の `layer_head_adopt` の `a->v1->cursor_show` の行を `if (a->be->cursor_show) (void)a->be->cursor_show(a->ctx, h->head, 0);` に替える。(2) 下の一覧を消す。(3) 検査の一覧を直す。`STUB(` の付いた関数は数えない。

**消す物** (呼び手が無い事は `git grep -w` で見た)

| # | 消す物 | 場所 | 残っている参照 |
|---|---|---|---|
| 1 | gf_v2_weak.c を部品から外す (弱い実体 39 本。全部に強い実体がある) | sys/conf/modules.mk | gf_v2_*.c・accel_*.c の強い実体 |
| 2 | `geforce_set_mode`・`geforce_dpms`・`geforce_cursor_image`・`geforce_cursor_move`・`geforce_cursor_show`・`geforce_vsync`・`geforce_page_flip`・`geforce_gamma` と、v1 の表の 8 つの欄 | GF/backend_geforce.c | 定義と表の行だけ。v1 の口を呼ぶのは V/v1_shim.c (`.v2` の無い adapter だけ)、V/gfx2_v1_display.h (pegc・of_fb・r128 が自分の v1 で使う)、V/layer_head.c (順の (1) で替える) |
| 3 | `display_result` (static) | GF/backend_geforce.c | 2 の 8 本の中だけ |
| 4 | `geforce_heat_stop_request` (部品の側の写し) | GF/backend_geforce.c | 部品の中に呼び手なし。常駐の側 (geforce_module.c) は残す |
| 5 | `gf_start` の `display4` の枝より後ろ (層 4 より前の表示の開始)。`display4` が無い時は −1 を返す 1 行にする | GF/service.c | `display4` を入れるのは `gf4_service_init` だけで、失敗すると部品の初期化が止まる |
| 6 | `gf_display_palette` の `display4` の枝より後ろ、`gf_display_blank` の `display4` の枝より後ろ。どちらも 5 と同じく −1 を返す 1 行にし、使わなくなった `GF_SEQ_*` の定数も消す (関数と表の欄は残す) | GF/display/palette.c・blank.c | 呼び手は `gf_palette`・`gf_blank` だけで、`display4` がある時しか届かない |
| 7 | `gf_display_modeset` と static の `load_section`・`load_row`・`load_wait` | GF/display/modeset.c (ファイルの後ろの半分は残す)、宣言 GF/internal.h | 呼び手は 5 で消える所だけ |
| 8 | checks.c の全部 (`gf_display_checks`・`display_check`・`check_saved`) | GF/display/checks.c、宣言 GF/internal.h | 同じ |
| 9 | load_row.c の全部 (`gf_load_row`) | GF/display/load_row.c、宣言 GF/internal.h | 7 と、fixture の代わり 2 つ (下) |
| 10 | `gf4_hw_state_reset` | GF/display/hw_state.c・hw_state.h | 定義と宣言だけ |
| 11 | `gf5_rom_release` | GF/feature5_rom.c・feature5.h | 定義と宣言だけ |
| 12 | `video_query`・`video_display_start`・`video_blank` | GF/service.c、sys/include/video_service.h | 定義と宣言だけ |

- 消した後に使われなくなった static (`gf_failure` は `gf_palette`・`gf_blank` が使うので残る) は、`-Werror=unused-function` が出した物を消す。使われなくなった include も外す。
- ビルドの一覧: sys/conf/modules.mk の `gf_v2_weak.c`・`display/checks.c`・`display/load_row.c`、build/hwdev.mk の `GF_DISPLAY_SOURCES` の `checks`・`load_row`。

**残す物** (届かないように見えるが、診断・受入・ほかの機種・表が使う)

| 残す物 | 理由 |
|---|---|
| `struct video_ops` と `gf_video_ops` の 8 つの欄 (`gf_display_query`・`gf_display_mode_info`・`gf_start`・`gf_display_framebuffer`・`gf_palette`・`gf_display_start`・`gf_blank`・`gf_display_stop`、その下の `gf_display_blank`・`gf_display_palette`) | 表は devinit.c が渡す。型は tools/hwdev_layout.json の契約。中身は消す物の 5・6 だけ減る |
| `gf5_tiles_init`・`gf5_tiles_retire`・`gf5_tile_find`・`gf5_tile_set`・`gf5_tile_clear` | G7c が使う |
| `gf5_perf_count`・`gf5_perf_get`・`gf5_perf_select`・`gf5_heat_step`、`gf5_volt_*`・`gf5_gpio_*`、`gf5_fan_*`・`gf5_therm_*`、`gf5_state_save`・`gf5_state_restore`・`gf5_state_boot_target`・`gf5_state_free`、`gf4_diagnostic_save`・`gf4_diagnostic_abandon`・`gf4_hw_save` の組 | 診断だけが使う (1 冊目 §1 の 7) |
| `gf_foundation_revoke`・`geforce_foundation_display` | foundation_test.c |
| gf4 の口の `scan_prepare`・`scan_discard` | diag/gf_display_test.c |
| `gf_accept_transfer` | build/geforce-pc98.mk が `-Dgf_present_rect=gf_accept_transfer` で受入の像に使う |
| `gfinit_mode_calc`・`gfinit_mode_pll_ok`・`gf_mode_*` (display/calc.c ほか) | hwdev の diag/gfinit_plan_c.c |
| `gfinit_resources`・`gfinit_resources_rejected`・`gf_production_identify`・`pci_locate_fn0` | カーネル・hwdev の側が使う (部品の中では届かないが、ソースは共用) |
| `gf_display_baseline`・`gf_init_run` | recover.c |
| `gf3_service_start` | command_test.c |
| `display_deadline`・`display_ops`・`feature5_poll` (backend_geforce.c) | 2 の 8 本のほかに呼び手がある |
| `STUB(` の付いた関数の全部、`gf2_reserve` | 後の段が中身を入れる |
| `GfxBackend` の v1 の 8 つの欄 (型) | pegc・of_fb・r128 が使う |

**gf_v2_weak.c を使う検査の直し**: 弱い実体は「部品の一部だけを組む host の試験」の代わりなので、tests/support/fixtures/gfx2/gf_v2_weak.c へ移す (中身は同じ。include は fixture の gf_v2_ops.c と同じ書き方で `sys/dev/video/geforce/` を指す)。検査は足さない・減らさない。

| 直す所 | 直し方 |
|---|---|
| tests/gfx/gfx2_gf_channel.py の `SOURCES` (gfx2_how・gfx2_gf_range が同じ一覧を使う)、gfx2_layer_issue.py | 道を新しい置き場に |
| tests/gfx/gfx2_gf_display.py の `GF` の一覧 (gfx2_gf_route・gfx2_gf_preflight・gfx2_transfer_edges・gfx2_video_caps・gfx2_handoff_devices・gfx2_gf_user_mode が同じ一覧を使う) | 一覧から外す (強い実体の単位を全部並べているので要らない) |
| tests/registry.toml の `sources`: gfx2_how・gfx2_gf_channel・gfx2_gf_range・gfx2_layer_issue | 道を新しい置き場に |
| 同: gfx2_gf_display・gfx2_gf_route・gfx2_gf_preflight・gfx2_transfer_edges・gfx2_video_caps・gfx2_handoff_devices・gfx2_gf_user_mode | その道を消す |
| docs/decisions/gui/HAL_V2_DESIGN.md の weak の仮の実体の文 | 「`gf_v2_weak.c` は tests/support/fixtures/gfx2/ に置く」に |
| tests/support/fixtures/gfx2/gfx2_gf_pll.c・gfx2_tmds_budget.c | `gf_load_row` の代わりを消す |
| 移した gf_v2_weak.c と fixture の gf_v2_ops.c の `gf3_scale_emit` | G7b が引数を替えた後なら `u32 filter` に揃える |

tools/ci/replay/move_map.json は過去の移動の記録なので触らない ([SRC_MOVE](../../SRC_MOVE.md))。

### 4.13 確かめていない事 (この冊の分)

| 段 | 事 | 今の扱い |
|---|---|---|
| G1b | 3D の QUERY の DMA が、4 KiB 境界でない instmem の番地で通るか (FENCE は 4 KiB 境界が要る) | 今の M2MF の notifier と同じ形で通る前提。だめなら `gf_inst_alloc` の境界を 4096 に |
| G2 | 0x1d88 の効き方 (手本は fragment の座標の向きに使う) | 高さだけを積む (欄は 12 bit なので、高さ 4096 では 0 になり原点の旗が立つ。効くのは画素の位置を読む fragment だけの見込み) |
| G2 | 多標本の描き先で RT_HORIZ・scissor に論理の大きさを積む事、CLEAR が描き先 1〜3 にも効くか・COLOR_MASK に従うか | 手本と同じ語。X1c |
| G3 | 頂点のスカラーの命令の結果が、立てた 4 成分の全部に同じ値で入る事 | 入る前提。X1a の三角形の位置で分かる |
| G4 | 表の向きの初めの値 | 定数 2 つを入れ替えるだけ。X1a |
| G4 | 0x1454 = 0 で、帯・扇も最後の頂点の色になるか | X1a の三角形で見て、最後の頂点に揃える |
| G5a | GR16 の成分の並び 0x290c、深度を COMPARE なしで読む時の並び、浮動小数点の texture | 表の値で積む。浮動小数点は手本でも texture に出していない |
| G7b | swizzle の VOLUME の桁の式が装置と合うか、CPU で書いた直後の texture が 0x0110 と cache の掃き出しだけで見えるか | 手本の式と手順のまま。`gfxdiag 3d` の argb8888 (3l §7.4) |
| G5a・G7b | 線形の VOLUME と、浮動小数点の texture を読めるか | 線形で出す。`gfxdiag 3d` の rgba16f。線形が読めないと分かったら、8・16 byte は swizzle (M nv30_miptree.c:128-140 の「幅を cpp ÷ 4 倍、4 byte の単位」も候補) を試し、GART・TARGET・512 超は texture に結ぶ所で NOSYS にする |
| G7b | swizzle の VOLUME が元の COPY、VRAM どうし、同じ立体の別の枚。大きい立体 (64 MiB 級) の所要 | `copy_cpu` の同じ式。動かす場面は無い。所要は測っていない |
| G5a・G7b | mip つきの 2D の浮動小数点の面を線形で読めるか。CUBE を線形で読めるか | 2D の浮動小数点は線形で出し X1b で見る (だめなら定数 1 つで NOSYS)。CUBE の線形は NOSYS |
| G5b | fragment の入力 col1 の番号 2 (col0 = 1 と tex0 = 4 の間からの類推) | 2 で積む。鏡面・霧の絵で見る |
| G5b | 飽和・KIL・SLT を使う列 (env 4・鏡面・鍵) が思ったとおりに動くか | 番号は装置の値だが、並べ方は自前。X1a・X1d |
| G5b | `gf3_ifc` (ARGB8888 の面へ SRCCOPY) が 32 bit を値のまま置く事 | 置く前提。違えば `gf3_download` で読んで分かる |
| G6 | GART に置いた lang 1 の fragment を装置が読めるか | 値は手本にあるが、手本の fragment は VRAM。ライブラリも VRAM に置く (§7.1) |
| G6・G7b | 0x0110・0x1e98 の値 | 手本の値のまま |
| G7b | 多標本の旗 (0x1d7c) を立てた束の中の四角の COPY | 手本と同じく四角では 0x1d7c を積まない。崩れたら四角の列に 0xffff0000 を足す |
| G8 | `stipple[32]` の行と bit の向き、時刻の単位 | 3d §1.1 の向き。手本は値をそのまま ns として返す |
| G9b | 「組み替え」の fragment 3 つと MATRIX の 40 語、0x18 → 0x17 の差し替え | X1d |
| G9b | 斜めの線・ALPHA の拡大縮小・鍵が SW と同じ画素になるか、NV12 の変換の丸め (1 段の差)、bicubic の表の byte が手本の作り方と全部一致するか | X1d。線は定数 1 つで NOSYS に戻せる |
| G11 | 彩度・輪郭の値の意味 (0x634 の 32〜63 がぼかし)、mode の切り替えの後に残るか、2 つ目の head で効くか | X1d で見て決める |
| G10b | 色差の動きの丸め (記録は 0 の向き、手本は (v + 1) / 2)、`cbp` = 0 で dct の頭だけを出す形、DUAL_PRIME、係数の番号が行の順である事 | X1e |
| G10b | 0x720000c0 の意味、0x0160・0x0164 に 64 の倍数でない大きさを渡した時、列ごとに違う値を渡した時 (手本は作る時に 1 回だけ)、EXEC が終わる前に FIFO が先へ進むか | どちらでも正しい。フェンスの後に 0x00b200 を見る。値は列の頭でだけ変わり、その時は前の列が止まっている。X1e |
| G10b | 幅・高さが 2032 を超えるこま | 大きさのレジスタが 11 bit なので条件で外した (SW で解く) |
| G10a | subc 0 に PMPEG の object を初期化で 1 回結ぶ時に割り込み (type 0x20) が来るか、部品の import に `pgalloc_alloc_n_owner`・`pgalloc_limit_pfn` があるか | 来ても処理する。無ければ足す |
| G10b | PMPEG の tile のレジスタ | 今の tile.c は書かないので、`tiling` = 1 のこまは条件から外した |
| Gz | 一覧はビルドで確かめていない | 消した後の `make all` で見る |

前提で扱わない: `gf3d_emit` の途中の失敗の後の状態の戻し (次の束が頭で既定を積む)、object を作る途中の装置の故障、`gf5_tile_set` が FAULT になった後、PMPEG のエラーの割り込み (掃くだけ)、枠・番号の一周、lang 1 の命令の中身、rhw が 0 以下の頂点。

### 4.14 出所 (手本。節の中に書いていない物)

| 節 | 手本 |
|---|---|
| 4.2 | M nv30_screen.c:563-567・627-689 |
| 4.4 | M nv30_state_validate.c の nv30_validate_fb・nv30_validate_fragment・nv30_validate_scissor・nv30_validate_viewport、nv30_clear.c、XML の CLEAR_BUFFERS |
| 4.5 | M nv30_draw.c の nv30_render_validate (:334-366)・vroute (:210-217)、nv30_vbo.c (:205-252、:340-368、:462-476、:625-645)、nv30_push.c、X nv40_exa.c:715-773、envytools docs/hw/graph/xf/isa.rst、M nv30_vertprog.c の nv30_vertprog_validate (:205-219)、nv30_fragprog.c の nv30_fragprog_validate |
| 4.6 | M nv30_state.c の blend・zsa・rasterizer、nv30_state_validate.c の multisample・stipple・clip |
| 4.7 | M nv30_fragtex.c・nv30_texture.c・nv30_format.c、nv30_context.c:233-237 (0x0b00)、X nv40_exa.c:499-506・781-860 |
| 4.8 | M nv30_miptree.c の nv30_miptree_create、nv30_transfer.c の m2mf・sifm・rect_blit・`swizzle3d_ptr`・`nv30_transfer_rect_cpu`、nv30_screen.c:101・321-325 (立体の大きさ・描き先)、nv30_query.c |
| 4.9 | XN nv40_exa.c の `NV40PictOp`・`NV40_SetupBlend`・`NV40EXACheckComposite`・`NVAccelInitNV40TCL`、nv40_xv_tex.c、nouveau_xv.c の `NVXVComputeBicubicFilter` |
| 4.10 | XK crtc.c の `nv_crtc_set_digital_vibrance`・`nv_crtc_set_image_sharpening` |
| 4.11 | nvkm mpeg/nv31.c・nv40.c・nv44.c、fifo/nv40.c・nv04.c:502-505、mc/nv17.c:39、Mesa nouveau_video.c。許諾文の無い nouveau_video.h は使っていない |
