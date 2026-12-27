# Rage 128 の残りの段の関数の一覧

設計は [RAGE128_DRV_DESIGN](RAGE128_DRV_DESIGN.md)、3D の分 (R8a〜R8d) は [GFX3D_STUBS](../gui/GFX3D_STUBS.md) の 73〜83。置き方の決まりは [POLICY_DEV](../../POLICY_DEV.md) §1 (U163)。

略: R/ = `sys/dev/video/rage128/`、P/ = `sys/platform/powermac/`、V/ = `sys/hal/gfx/v2/`、GF/ = `sys/dev/video/geforce/`。名と引数は案で、書く段が替えてよい (この表も直す)。

**今の様子**: R2a・R2b・R3 は中身まで済み。R2c〜R7 は、スタブを R-S の段で置いた。表の「今」の欄は、「無い」か今の代わりの名 = スタブだけがある、「まだ無い」 = 名も宣言もソースに無い (8 本。書く段が足す)。52・53 は欠番 (要らないと決めた。スタブは R4a-1 で消す)。86〜89 は、呼び手の段を先に入れる時だけ、表の「スタブの答え」の形で置く。

## 0. スタブの置き方の決まり

GFX3D_STUBS §0 と同じ (1 関数 = 1 段、呼び手が条件を見てから呼ぶ、呼び出しの行は呼び手の段が足す、検査 = NOSYS・`emit` に当たる物 = IO・void = 何もしない・`*_caps` = 何も書かない)。Rage で足す決まりは 4 つ。

1. **static にしない。** rage128.mod は `-Werror` で、呼ばれない static は警告で止まる。スタブは全部 extern で、`--gc-sections` が消す。口の表に入れる static (振り分け・口の殻・割り込みの受け) は、その段が書く (スタブなし)。
2. **宣言は新しいヘッダ 2 本に置く。** `R/r128_send.h` (送り・2D・番号・拡大) と `R/r128_disp.h` (EDID・カーソル・重ね・割り込み)。
3. **層の `check` のスタブは `*how = GFX2_HOW_SW` で 0 を返す。** `layer_io.check` が 0 以外を返すと、層の更新の全体が断られる (V/layer_head.c)。「できない」はこの口では SW と答える。
4. **既存の関数に足す所には印を 1 行**: `/* STUB(<段>): <足す事> */`。動きは変えない (§2)。

## 1. 表 (新しい関数)

### 1.1 R2a (12 本、済み)

| # | 宣言 | 置いたファイル | 呼び手 |
|---|---|---|---|
| 1 | `int r128_mode_build(GfxBackend *out);` 0 = 作った、1 = OF の行が無い | R/r128_mode.c | `rage128_module_init` |
| 2 | `int r128_mode_switch(const GfxMode *next);` §8.2 の順。今の行と同じなら 0。失敗は書き戻して INVAL | R/r128_mode.c | v1 の `init`・v2 の `mode_set` |
| 3 | `const GfxMode *r128_mode_now(void);` カードに今書いてある行 | R/r128_mode.c | r128_v1.c・r128_v2.c・r128_draw.c・r128_cursor.c。R6 の `r128_overlay_display` |
| 4 | `const struct r128_mode *r128_mode_timing(const GfxMode *m);` ID から時刻の行 | R/r128_mode.c | r128_mode.c・r128_cursor.c。`r128_edid_filter` (R2c)、`r128_overlay_display` (R6) |
| 5 | `int r128_mode_find(u32 id, const GfxMode **out);` 外した行は INVAL | R/r128_mode.c | v2 の `mode_set`・v1 の `set_mode` |
| 6 | `int r128_saved_regs(struct r128_regs *out);` 1 = 控えが有効 | R/r128_snapshot.c | r128_mode.c |
| 7 | `int r128_pll_write(const struct r128_regs *r);` §6.1 の順と待ち。失敗は IO | R/r128_clock.c | r128_mode.c |
| 8 | `void r128_dac_reload(void);` 控えの 256 色を書く | R/r128_dac.c | r128_mode.c (8 bit の行の時) |
| 81 | `void r128_mode_light(void);` 点灯 | R/r128_mode.c | v1 の `init`・v2 の `mode_set`・`r128_mode_switch` の失敗の道 |
| 82 | `const GfxMode *r128_mode_of(void);` OF の行 | R/r128_mode.c | v1 の `init`・`r128_mode_switch` |
| 83 | `int r128_calculate(const struct r128_mode *m, u32 bpp, struct r128_regs *out);` §6 の計算 | R/r128_clock.c | r128_mode.c |
| 84 | `void r128_ecp(u32 khz);` PLL 08 の bit 8-9 | R/r128_clock.c | r128_mode.c。`r128_overlay_display` (R6) |

### 1.2 R2b (5 本、済み)

| # | 宣言 | 置いたファイル | 呼び手 |
|---|---|---|---|
| 9 | `u32 r128_mode_depths(GfxMode *rows, u32 n, u32 max);` 16・32 bit の行を後ろに足し、数を返す | R/r128_mode.c | `r128_mode_build` |
| 10 | `void r128_dac_ramp(u32 bytes);` 直線の色表 | R/r128_dac.c | r128_mode.c (16・32 bit の行の時) |
| 11 | `void r128_mode_caps(GFX2_Caps *out);` 形式に RGB565・XRGB8888 を足す | R/r128_mode.c | `caps` (r128_v2.c) |
| 12・13 | `screen_bind`・`screen_rows` (static) | R/r128_draw.c | 表 `r128_draw` |

### 1.3 R2c (7 本)

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 14 | `void gfx_edid_range(const u8 block[128], struct gfx_monitor_range *out);` | V/edid_range.c (新) | R2c (GF/edid.c の `gf4_edid_range` の計算を移す) | `gf4_edid_range` (GF/edid.c、R2c)、`r128_edid_filter` (R2c) | — | まだ無い (GF/edid.c の中) |
| 15 | `int gfx_range_ok(const struct gfx_monitor_range *r, u32 pixclk_khz, u32 htotal, u32 vtotal);` 1 = 範囲の中 | V/edid_range.c | R2c (`in_range` の比べを移す) | `in_range` (GF/edid.c、R2c)、`r128_edid_filter` (R2c) | — | まだ無い (GF/edid.c の static。引数が `gf4_edid_state`・`gf4_timing`) |
| 16 | `int r128_ddc_read(u8 out[128]);` 線の組 2 通り (組ごとに頭と checksum を確かめる)、全体 100 ms | R/r128_ddc.c (新) | R2c | `r128_edid_load` (R2c) | NOSYS | 無い |
| 17 | `int r128_edid_load(void);` OF の写し → DDC。頭と checksum | R/r128_ddc.c | R2c | `rage128_module_init` (R2c が行を足す。印) | NOSYS (絞らない) | 無い |
| 18 | `void r128_edid_filter(GfxMode *rows, u32 n, u32 keep);` 範囲の外の行を外す。`keep` = OF の行 | R/r128_ddc.c | R2c | `rage128_module_init` (R2c、17 が 0 の時だけ) | 何もしない | 無い |
| 19 | `int r128_edid_block(u32 block, u8 out[128]);` | R/r128_ddc.c | R2c | v2 の `edid` の殻 (r128_v2.c、R2c) | NOSYS | `gfx2_display_edid` |
| 85 | `void gfx_edid_name(const u8 block[128], char out[16]);` 0xfc の記述の名前 | V/edid_range.c | R2c (GF/gf_v2_enum.c の輪を移す) | `enum_conn` (GF/gf_v2_enum.c、R2c)、後端の `enum_conn` (r128_v2.c、R2c) | — | まだ無い (GF/gf_v2_enum.c の中) |

14・15・85 は PC-98 のカーネルにも入るので、呼び手と一緒に R2c が置く (スタブを置いていない)。

### 1.4 R3 (3 本 + static 7 本、済み)

20〜22 は `r128_cursor_check`・`r128_cursor_display`・`r128_cursor_stop`。23〜29 は `const struct layer_io r128_layers` の static 7 本 (`layer_bind`・`layer_unbind`・`layer_check`・`layer_prepare`・`layer_display`・`layer_stop`・`layer_release`)。全部 R/r128_cursor.c。`c->kind == 1` はカーソル、0 は動画 (§1.9) へ振る。`layer_prepare` が `device_res` に 1 か 2 を入れ、`stop`・`release` はそれで分ける。

### 1.5 R4a-1 (25 本)・R4a-2 (1 本) — 送りの前面・MMIO の送り・2D・番号・面

30〜51・86〜88 は R4a-1、90 は R4a-2 が書く。

送り方の表 (型。`R/r128_send.h`、R4a-1):
```c
struct r128_sender {
    int (*start)(void);                          /* 0、NOSYS = この送り方は使えない */
    int (*send)(const u32 *words, u32 n);        /* CCE の包みの語の並び */
    int (*idle)(u32 dl_us);                      /* 描画の回路が空くまで */
    int (*halt)(void);                           /* この送り方を止める */
    int (*hostdata)(const struct gfx2_exec *ex); /* HOSTDATA の命令 1 つ */
};
extern const struct r128_sender r128_mmio, r128_cce, r128_ring;
```

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 30 | `int r128_send_start(void);` `r128_ring` → `r128_cce` → `r128_mmio` の順に `start` を呼び、0 を返した物を今の送り方にする | R/r128_pkt.c (新) | R4a-1 | `r128_mode_light` (R4a-1 が行を足す)、`r128_engine_reset` (R4a-1) | NOSYS | 無い |
| 31 | `int r128_send(const u32 *words, u32 n);` 送り方が無ければ IO。100 ms 切れたらリセットして IO (送り直さない) | R/r128_pkt.c | R4a-1 | `r128_2d_emit`・`r128_fence_emit` (R4a-1)、`r128_cce_hostdata` (R4b)、`r128_scale_emit` (R7)、`r128_3d_*` (R8) | IO | 無い |
| 32 | `int r128_idle(u32 dl_us);` 送り方が無ければ 0。0 を渡すと回路は 1 回だけ見て、掃きは 1 ms まで。100 ms 切れたらリセットして IO | R/r128_pkt.c | R4a-1 | `r128_fence_state`・`r128_fence_wait`・`r128_2d_emit`・`r128_2d_readback` (R4a-1)、r128_draw.c の前面へ書く口・`child_defaults` (R4a-2)、`r128_gart_bind`・`r128_gart_unbind` (R4c) | IO | 無い |
| 33 | `int r128_send_stop(void);` 今の送り方の `idle` → `r128_fence_state` を 1 回 → `halt` | R/r128_pkt.c | R4a-1 | 後端の `stop` (r128_v2.c)・v1 の `init` の頭 (R4a-1 が行を足す)、`r128_mode_switch` の頭 (R4b が行を足す)、`r128_reboot` (R4c) | IO | 無い |
| 34 | `int r128_hostdata(const struct gfx2_exec *ex);` 今の送り方の `hostdata` | R/r128_pkt.c | R4a-1 | `r128_2d_emit` (R4a-1) | IO | 無い |
| 35 | `int r128_mmio_start(void);` | R/r128_send_mmio.c (新) | R4a-1 | 表 `r128_mmio` (30 が呼ぶ) | NOSYS | 無い |
| 36 | `int r128_mmio_send(const u32 *words, u32 n);` type 0 だけを解く。FIFO は 32 語ずつ、100 ms | R/r128_send_mmio.c | R4a-1 | 表 `r128_mmio` | IO | 無い |
| 37 | `int r128_mmio_idle(u32 dl_us);` | R/r128_send_mmio.c | R4a-1 | 表 `r128_mmio`、`r128_cce_start` (R4b)、`r128_ring_start` (R4c) | IO | 無い |
| 38 | `int r128_mmio_halt(void);` 何もしないで 0 | R/r128_send_mmio.c | R4a-1 | 表 `r128_mmio` | IO | 無い |
| 39 | `int r128_mmio_hostdata(const struct gfx2_exec *ex);` type 0 で HOST_DATA へ | R/r128_send_mmio.c | R4a-1 | 表 `r128_mmio` | IO | 無い |
| 40 | `int r128_2d_check(const struct gfx2_exec *ex);` FILL・COPY・MONO・HOSTDATA・READBACK | R/r128_2d.c (新) | R4a-1 | 後端の `check` の殻 (R4a-1) | NOSYS | `gfx2_display_check` |
| 41 | `int r128_2d_emit(const struct gfx2_exec *ex);` | R/r128_2d.c | R4a-1 | 後端の `emit` の殻 (R4a-1)・r128_draw.c の前面へ書く口・`screen_rows`・r128_v1.c の `child_defaults` (R4a-2) | IO | `gfx2_display_emit` |
| 42 | `int r128_2d_readback(const struct gfx2_exec *ex, u8 *kbuf);` 窓の外は作業域へ帯で | R/r128_2d.c | R4a-1 | 後端の `readback` の殻 (R4a-1)・`screen_rows` (R4a-2) | NOSYS | `gfx2_display_readback` |
| 43 | `void r128_2d_defaults(void);` 描画の既定と `r128_role` = 0 | R/r128_2d.c | R4a-1 (r128_v1.c を移す) | `r128_mmio_start`・`r128_engine_pulse` (R4a-1) | 何もしない | `init` の中に直書き |
| 44 | `int r128_engine_reset(void);` 100 ms 切れた時に 1 回。今の送り方を止める → `failed = emitted` (`done` は進めない) → 送り方を選び直す | R/r128_2d.c | R4a-1 | `r128_send`・`r128_idle` (R4a-1) | IO | 無い |
| 45 | `void r128_2d_caps(GFX2_Caps *out);` | R/r128_2d.c | R4a-1 | `caps` (r128_v2.c、R4a-1 が行を足す) | 何も書かない | 無い |
| 46 | `int r128_fence_emit(u32 v2, u32 dl_us);` 番号を 15e0 へ | R/r128_2d.c | R4a-1 | 後端の `fence_emit` の殻 (R4a-1) | NOSYS | `shim_fence` |
| 47 | `int r128_fence_state(u32 *completed, u32 *failed_upto);` 待たない。残りが無ければ装置を見ない | R/r128_2d.c | R4a-1 | 後端の `fence_state` の殻 (R4a-1) | NOSYS | `gfx2_display_fence_state` |
| 48 | `int r128_fence_wait(u32 v2, u32 dl_us);` | R/r128_2d.c | R4a-1 | 後端の `fence_wait` の殻 (R4a-1) | NOSYS | `shim_fence` |
| 49 | `int r128_heap_range(u32 *base, u32 *size, u32 *phys);` `R128_HEAP_BASE` から、最後の 4 KB を除く。`*phys` = `bar0` | R/r128_2d.c | R4a-1 | 後端の `heap_range` の殻 (R4a-1) | NOSYS | `gfx2_display_heap_range` |
| 50 | `int r128_surf_alloc(struct gfx2_surf *s);` | R/r128_2d.c | R4a-1 | 後端の `alloc` の殻 (R4a-1) | NOSYS | `shim_alloc` |
| 51 | `int r128_surf_kva(const struct gfx2_surf *s, u8 **va);` 窓の中だけ。外は NOSYS | R/r128_2d.c | R4a-1 | 後端の `kva` の殻 (R4a-1) | NOSYS | `shim_kva` |
| 86 | `void r128_engine_pulse(void);` HW §16 の手順と `r128_2d_defaults()`。送りには触らない | R/r128_2d.c | R4a-1 | `r128_engine_reset` (R4a-1、送り方が MMIO の時)、`r128_cce_start`・`r128_cce_halt` (R4b)、`r128_ring_start` (R4c) | 何もしない | まだ無い |
| 87 | `u32 r128_send_kind(void);` 0 無し・1 MMIO・2 CCE の PIO・3 輪 | R/r128_pkt.c | R4a-1 | 後端の `check` の殻 (R4a-1)、`r128_gart_bind`・`r128_2d_caps` の `gart_bytes` (R4c)、`r128_3d_check`・`r128_3d_caps` (R8) | 0 | まだ無い |
| 88 | `u32 r128_card_addr(const struct gfx2_surf *s);` VRAM は `gpu_off`、GART は 0x02000000 + `gpu_off` | R/r128_pkt.c | R4a-1 | `r128_3d_tex` (R8c) | `s->gpu_off` | まだ無い |
| 90 | `void r128_front_show(u32 wait);` 022c・0224・`pm_scan_view` を書く唯一の口 | R/r128_draw.c | R4a-2 | 後端の `flip`・`r128_scan`・前面へ書く口 (R4a-2)、`origin` (SC5) | — (スタブなし。R4a-2 の中だけで閉じる) | まだ無い |

今の役の変数 `extern u32 r128_role;` (R/r128_2d.c、`r128_send.h`) も R4a-1 が置く。組んだ語の置き場 `extern u32 r128_words[4097];` は R/r128_pkt.c に R4a-1 が置き、R4b も使う。static inline の小物 (数えない、`r128_send.h`): `r128_pkt0(u32 *out, u32 reg, u32 n)`・`r128_pkt0_same(...)`・`r128_pkt3(u32 *out, u32 op, u32 n)`。
後端の殻 (r128_v2.c の static `check`・`emit`・`readback`・`kick`・`fence_emit`・`fence_state`・`fence_wait`・`heap_range`・`alloc`・`kva`) は R4a-1 が書き、表の欄を差し替える。`check` と `emit` の殻は**先に `ex->ext` を見て**、3D (43) は `r128_3d_check`・`r128_3d_emit` (GFX3D_STUBS 74・75)、2・7 は 77・78 (`ex` を渡す)、`ext` が無ければ 40・41、`r128_2d_check` が NOSYS なら 75・76 へ振る。振り分けの行は全部 R4a-1 が書く (相手はスタブ)。

### 1.6 R4b (6 本)

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 54 | `int r128_cce_start(void);` マイクロコード → PIO で始める → 100 ms 以内に 15e4 の値。だめなら NOSYS (前の送り方のまま) | R/r128_send_cce.c | R4b | 表 `r128_cce` (30 が呼ぶ) | NOSYS | 無い |
| 55 | `int r128_cce_send(const u32 *words, u32 n);` 1000・1004 に 2 語ずつ、奇数は type 2 で埋める | R/r128_send_cce.c | R4b | 表 `r128_cce` | IO (届かない) | 無い |
| 56 | `int r128_cce_idle(u32 dl_us);` | R/r128_send_cce.c | R4b | 表 `r128_cce` | IO (届かない) | 無い |
| 57 | `int r128_cce_halt(void);` 07fc = 0 → 0704 = 0x08000000 → `r128_engine_pulse` | R/r128_send_cce.c | R4b | 表 `r128_cce`、`r128_ring_halt` (R4c)、`r128_cce_start` の失敗の道 | IO (届かない) | 無い |
| 58 | `int r128_cce_hostdata(const struct gfx2_exec *ex);` 9400 の包み。`r128_send` で送る | R/r128_send_cce.c | R4b | 表 `r128_cce`・表 `r128_ring` | IO (届かない) | 無い |
| 89 | `void r128_cce_microcode(void);` 07d4 = 0 → 256 組 | R/r128_send_cce.c | R4b | `r128_cce_start` (R4b)、`r128_ring_start` (R4c) | 何もしない | まだ無い |

表 `r128_mmio`・`r128_cce`・`r128_ring` の実体は置いてある。`start` が NOSYS なので選ばれない。

### 1.7 R4c (6 本 + static 1 本)

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 59 | `int r128_ring_start(void);` 文脈の `ring` が無ければ NOSYS | R/r128_send_ring.c (新) | R4c | 表 `r128_ring` (30 が呼ぶ) | NOSYS | 無い |
| 60 | `int r128_ring_send(const u32 *words, u32 n);` 語は LE、頭の 32 語を終わりの後ろへ写す、掃く、0714 | R/r128_send_ring.c | R4c | 表 `r128_ring` | IO (届かない) | 無い |
| 61 | `int r128_ring_halt(void);` `r128_cce_halt` → 0714・0710 = 0 → 0030 の bit 6 を立てる → 文脈の `bus_master(0)` | R/r128_send_ring.c | R4c | 表 `r128_ring` | IO (届かない) | 無い |
| 62 | `int r128_ring_idle(u32 dl_us);` | R/r128_send_ring.c | R4c | 表 `r128_ring` | IO (届かない) | 無い |
| 63 | `int r128_gart_bind(void *ctx, const u32 *pfn, u32 n, u32 *gpu_off);` 表の 17 番目から | R/r128_send_ring.c | R4c | 後端の表の `.gart_bind` (R4c が差し替え) | NOSYS | `gfx2_display_gart_bind` |
| 64 | `int r128_gart_unbind(void *ctx, u32 gpu_off, u32 n);` | R/r128_send_ring.c | R4c | 後端の表の `.gart_unbind` (R4c) | NOSYS | `gfx2_display_gart_unbind` |
| — | `static int r128_reboot(void *opaque);` `r128_irq_stop()` → `r128_send_stop()` | R/r128_send_ring.c | R4c | 再起動の口 (`sys_register_reboot`) | — (static) | まだ無い |

### 1.8 R5 (5 本 + static 1 本)

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 65 | `int r128_irq_start(void);` 動いていれば 0。文脈の `irq` が 0xff か、進まずに落とした後は NOSYS。0040 の bit 0 を落とす → 0044 = 1 → `irq_register` → 0040 の bit 0 を立てる → 100 ms | R/r128_irq.c | R5 | `r128_mode_light` (R5 が行を足す。`r128_send_start` の後、毎回) | NOSYS | 無い |
| 66 | `void r128_irq_stop(void);` 0040 = 0、`irq_unregister` | R/r128_irq.c | R5 | 後端の `stop` (R5 が行を足す)、65 の中の「100 ms 数が進まない」、`r128_reboot` (R4c) | 何もしない | 無い |
| 67 | `int r128_flip_arm(u32 offset, u32 wait);` 前の預かりを消す。`wait` が 1 で割り込みが動いていれば位置を預けて 0、ほかは NOSYS (呼び手が直に書く)。引数 `wait` は R4a-2 が足す | R/r128_irq.c | R5 | `r128_front_show` (R4a-2) | NOSYS | 無い |
| 68 | `int r128_flip_done(void *ctx, u32 head, u32 *retired_sid);` | R/r128_irq.c | R5 | 後端の表の `.flip_done` (R5 が差し替え) | NOSYS | `shim_flip_done` |
| 69 | `int r128_vblank_wait(void *ctx, u32 head, u32 after, u32 dl_us, u32 *seen);` | R/r128_irq.c | R5 | 後端の表の `.vblank_wait` (R5) | NOSYS | `gfx2_display_vblank_wait` |
| — | `static int irq_handler(unsigned int irq, void *arg);` 0044 の bit 0 を消す、預かった位置を 0224 へ、数を足す | R/r128_irq.c | R5 | `irq_register` | — (static) | 無い |

### 1.9 R6 (5 本)

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 70 | `int r128_overlay_check(const struct layer_candidate *c, u32 *how);` VRAM・位置合わせ・2048 以下・1/16 以上 | R/r128_overlay.c (新) | R6 | `layer_check` (R3、`kind == 0`) | `*how = GFX2_HOW_SW`、0 | 無い |
| 71 | `int r128_overlay_prepare(const struct layer_candidate *c, struct layer_res *r, u32 dl_us);` 0410 の待ち (20 ms → NOSYS) | R/r128_overlay.c | R6 | `layer_prepare` (R3) | NOSYS (中核が SW に落とす) | 無い |
| 72 | `int r128_overlay_display(const struct layer_candidate *c, struct layer_res *r, u32 dl_us);` | R/r128_overlay.c | R6 | `layer_display` (R3) | IO (届かない) | 無い |
| 73 | `int r128_overlay_stop(struct layer_res *r, u32 dl_us);` | R/r128_overlay.c | R6 | `layer_stop` (R3、`device_res == 2`) | IO (届かない) | 無い |
| 74 | `void r128_overlay_release(struct layer_res *r);` | R/r128_overlay.c | R6 | `layer_release` (R3) | 何もしない | 無い |

### 1.10 R7 (6 本)

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 75 | `int r128_scale_check(const struct gfx2_exec *ex);` STRETCH・ALPHA。INDEX8・鍵の旗・切り抜きの端数が出る時は NOSYS | R/r128_scale.c (新) | R7 | 後端の `check` の殻 (R4a-1) | NOSYS | 無い |
| 76 | `int r128_scale_emit(const struct gfx2_exec *ex);` | R/r128_scale.c | R7 | 後端の `emit` の殻 (R4a-1) | IO (届かない) | 無い |
| 77 | `int r128_scale_ext_check(const struct gfx2_exec *ex);` 拡張 2 (合成)・7 | R/r128_scale.c | R7 (中核の C5a の後。引数は R4a-1 が替える) | 後端の `check` の殻 (R4a-1) | NOSYS | 無い |
| 78 | `int r128_scale_ext_emit(const struct gfx2_exec *ex);` | R/r128_scale.c | R7 (C5a の後) | 後端の `emit` の殻 (R4a-1) | IO | 無い |
| 79 | `void r128_engine_use(u32 what);` 2D・拡大・3D の切り替え | R/r128_scale.c | R7 | `r128_2d_emit` (R4a-1)、`r128_scale_emit` (R7)、`r128_3d_emit` (R8a) | 何もしない (2D しか無い間は正しい) | 無い |
| 80 | `void r128_scale_caps(GFX2_Caps *out);` | R/r128_scale.c | R7 | `caps` (r128_v2.c、R7 が行を足す) | 何も書かない | 無い |

### 1.11 数

| 段 | 関数 | うち static | 今 |
|---|---|---|---|
| R2a | 12 | 0 | 済み |
| R2b | 5 | 2 | 済み |
| R2c | 7 | 0 | スタブ 4、まだ無い 3 |
| R3 | 10 | 7 | 済み |
| R4a-1 | 25 | 0 | スタブ 22、まだ無い 3 |
| R4a-2 | 1 | 0 | まだ無い 1 |
| R4b | 6 | 0 | スタブ 5、まだ無い 1 |
| R4c | 6 (ほかに再起動の口の static 1 本) | 0 | スタブ 6 |
| R5 | 5 (ほかに割り込みの受けの static 1 本) | 0 | スタブ 5 |
| R6 | 5 | 0 | スタブ 5 |
| R7 | 6 | 0 | スタブ 6 |
| 計 | 88 | 9 | 済み 27、スタブ 53 (ほかに消す 2)、まだ無い 8 |

R-S が置いた 58 本は、上のスタブ 53 本、消す 2 本 (52・53)、R3 が中身を書いた 3 本 (20〜22)。

## 2. 中身を足す既存の関数

場所は、その関数の中の印 `/* STUB(<段>): … */` か、印の無い物は関数の名で指す。

| ファイル | 関数・表 | 段 | 足す事 | 印 |
|---|---|---|---|---|
| R/rage128_body.c | `rage128_module_init` | R2c | `if (!r128_edid_load()) r128_edid_filter(…)` | STUB(R2c) |
| R/r128_v1.c | `init` | R4a-1 | 影の検査の後に `r128_send_stop()`。既定の直書き 7 本を消す | STUB(R4a) (直書きの頭。送りの始めはここでなく `r128_mode_light` に) |
| 同 | 同 | R4a-2 | 頭の 0224・022c の 2 行を消す (0228 は残す) | 無し |
| 同 | 同 | R5 | 印を消すだけ (割り込みの始めは `r128_mode_light` に) | STUB(R5) |
| 同 | `child_defaults` | R4a-2 | 影を 0 → 前面を FILL で黒 → `r128_idle` → `r128_enter`。`r128_scan` を呼ばない | 無し |
| R/r128_mode.c | `r128_mode_light` | R4a-1 | 末尾に `r128_send_start()` | 印は STUB(R4b) だが R4a-1 が足す |
| 同 | 同 | R5 | その後に `r128_irq_start()` を毎回 (動いていれば何もしない) | 無し |
| 同 | 同 | R4c・R5 | 最後に、`gfx2_active()` が自分なら `gfx2_caps_refresh` (先に入る段が足す) | 無し |
| 同 | `program` | R4a-2 | 0224・022c の 2 行を消す | 無し |
| 同 | `r128_mode_switch` | R4b | 消灯の前に `r128_send_stop()` | STUB(R4b) |
| 同 | `r128_mode_depths` | R4a-2 | 一覧に出す条件を heap の大きさに (1920x1200x32 が出る) | 無し |
| R/r128_v2.c | `caps` | R4a-1・R7 | `r128_2d_caps(out)`、`r128_scale_caps(out)` | STUB(R4a)・STUB(R7) |
| 同 | 同 | R4c・R5・R8c | `gart_bytes`、`flip_vblank`・`vblank_irq`、`r128_3d_caps(out)` | 無し (上の 2 つの下) |
| 同 | `enum_conn` | R2c | EDID がある時 `edid_blocks = 1`・`monitor_name`・範囲の 5 欄と `range_src` | STUB(R2c) |
| 同 | `validate` | R4a-2 | VRAM の面を通す (`kva` は見ない)。SYSMEM は 8 bit の行で `kva` がある時だけ | 無し |
| 同 | `flip` | R4a-2 | VRAM の面なら `front` に入れて `r128_front_show(0)` | STUB(R4a) |
| 同 | 同 | R5 | `GFX2_FLIP_VBLANK` を受け、`r128_front_show(1)` | STUB(R5) |
| 同 | `stop` | R4a-1 | `return r128_send_stop() ? OS32_ERR_IO : 0;` | STUB(R4a) |
| 同 | 同 | R5 | 先に `r128_irq_stop()` | STUB(R5) |
| 同 | 表 `r128_v2` | R2c | `.edid` を殻に | STUB(R2c) |
| 同 | 同 | R4a-2 | `.vram_map_attr = PTE_PCD` | 無し |
| 同 | 同 | R4a-1 | `.check`・`.heap_range`・`.alloc`・`.kva`・`.emit`・`.readback`・`.kick`・`.fence_emit`・`.fence_state`・`.fence_wait` の 10 欄を殻に | STUB(R4a) |
| 同 | 同 | R4c | `.gart_bind`・`.gart_unbind`、`.gart_pfn_limit` = 16 MiB の頁番号 | STUB(R4c) |
| 同 | 同 | R5 | `.flip_done`・`.vblank_wait` | STUB(R5) |
| 同 | 同 | R8a | `.layout = r128_3d_layout` | 無し |
| R/r128_draw.c | `screen_bind`・`r128_release`・`screen_rows`・`present`・`front_row`・`r128_scan`・`r128_present` | R4a-2 | `front` の 1 つと `r128_front_show`、渡された VRAM の裏を借りる、`store_row`・`copy_rect` を消す (設計 §8.5「画面の裏と走査の面」) | 無し |
| 同 | 表 `r128_draw` | R4a-1 | 印と、スタブ `r128_native_check`・`r128_native_run` (R/r128_2d.c と宣言) を消す。表は今のまま | STUB(R4a) |
| R/rage128_module.h | `struct rage128_context`、版 | R4c | `dma_sync`・`bus_master`・`ring`・`ring_phys`・`gart`・`gart_phys`、版を上げる | STUB(R4c) |
| 同 | 同 | R5 | `irq`、版を上げる | STUB(R5) |
| P/rage128_boot.c | `pm_rage128_load` | R4c | 16 MB より下に続きの 25 頁 (輪 17、表 8)、上の 6 欄 | STUB(R4c) |
| 同 | 同 | R5 | `pm_irq_pci` → 0xff でなければ `pm_mpic_line_add` (負なら 0xff に) → `ctx.irq` | STUB(R5) |
| P/console_text.c | `default_mode_from_config` | R2c | `format` が `GFX_FMT_PACKED8` の行だけを比べる | 無し |
| 同 | `fault_line` | R4a-2 | VA = NULL なら 0224 = 0、`va` = 内蔵、頭の行を塗ってから描く | 無し |
| P/display_provider.c | 表 `providers` の rage128 の行 | R4a-2 | `.scan_pool = GFX2_POOL_VRAM` | STUB(R4a) |
| V/lock.c | `gfx2_surf_page` | R4a-2 | `vram_map_attr` があれば `platform_vram_va` を引かない (設計 §7.2) | 無し |
| userland/lib/gfx/v2/context.c | `gfx2_draw_mode` | R4a-2 | 裏の置き直しと NOSPC の回り道 (設計 §7.1) | 無し |
| P/pci_capture.inc | `pci_function` | R5 | 1002:5046 にも `pci_irq` を呼ぶ | STUB(R5) |
| GF/edid.c | `gf4_edid_range`・`in_range` | R2c | 中身を 14・15 の呼び出しに (`in_range` の `range_valid` の行は残す) | STUB(R2c) |
| GF/gf_v2_enum.c | `enum_conn` の名前の輪 | R2c | `gfx_edid_name` の呼び出しに | 無し |
| tools/prototypes/rage128_imports.def | 一覧 | R2c・R4a-2・R4c・R5 | R2c: 14・15・85。R4a-2: `kmalloc`・`kfree`・`gfx2_sysmem_alloc`・`gfx2_sysmem_free`。R4c: `sys_register_reboot`。R5: `irq_register`・`irq_unregister`。`gfx2_caps_refresh` は R4c と R5 の先に入る方 | — |
| tools/prototypes/geforce_imports.def | 一覧 | R2c | 14・15・85 | — |

## 3. 中核の段を待つ所・待たない所

| 段 | 待つ物 | 今書けるか |
|---|---|---|
| R2c | 無し | 書ける |
| R4a-1 | 無し (R2b・H1・H2 は入っている) | 書ける |
| R4a-2 | R4a-1 | R4a-1 の後 |
| SC5 | R4a-2 と、縦の巻きの SC1〜SC4 (`gfx2_mirror_new` は SC4) | その後 |
| R4b・R4c | R4a-1 の前面と語の束 (30〜34 のスタブで足りる)。R4c は H3 (入っている) | 並べて書ける。動かすのは R4a-1 の後 |
| R5 | H4 (入っている)。割り込みの元は実機で確かめる | 書ける。flip を動かすのは R4a-2 の後 (`flip`・`r128_mode_light` の行も R4a-1 と当たる) |
| R6 | C4a (入っている)。動かすのは R4a-2 の後 (VRAM の走査) | 書ける |
| R7 | STRETCH・ALPHA (75・76) は待たない。**合成と拡張 7 (77・78) は C5a の後** (`composite_hw`・`video_blit_hw` が後端へ聞く。CONVERT も同じ記録) | 75・76・79・80 は書ける |
| R8a | C3b・C2 (入っている)、R4b、**R7 の全部** (`r128_engine_use` と、38 の COPY の拡大縮小) | R7 の後 |

## 4. 入れると動きが変わる所

- R4a-1: 見える物は変わらない。heap が出るので、アプリが VRAM を頼んだ面だけが VRAM になる (その面の錠は R4a-2 から)。
- R4a-2 の `scan_pool = GFX2_POOL_VRAM`: GUI の走査と裏が VRAM の面になる。`screen_bind` ほか r128_draw.c の直し・`validate`・`flip`・`child_defaults`・heap の頭の値と一緒に入れる (片方だけだと、裏が RAM に落ちるか、走査が出ないか、heap を壊す)。
- R4a-2 の `gfx2_draw_mode` と `gfx2_surf_page` は両機種の共通のソース。裏が RAM に落ちた時と、`vram_map_attr` を入れた後端だけで動きが変わる。
- `rage128_context` に欄を足す (R4c・R5): 版が上がる。カーネルと部品は同じビルドで配る。
- V/edid_range.c (R2c): PC-98 のカーネルと GeForce の部品にも入る。
