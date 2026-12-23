# sys/include/gfx_mode.h — 設計
> 状態: **現行 (2026-10-31)** — 出所: GFX_MODES_DESIGN (D1 で移した)
ソース: `sys/include/gfx_mode.h`

- row は最小行幅。実 pitch は mode.pitch を採り、row 以下でないこと・必要な装置アラインを検査する。
- sys/include/gfx_mode.h は形式・モードの内部橋渡し。SDK 形式番号を参照し、数値の別定義を作らない。

## 3. ドライバの能力の表と HAL 境界

```c
/* sys/include/gfx_mode.h: 純データ。タイミングのバイト列は装置側に残す。 */
typedef struct GfxMode {
    u16 width, height;
    u8 format, dac_bits, hw_mode, reserved;
    u32 pitch;                 /* 1プレーンまたは packed 1行の実バイト数 */
    u32 pixclk_khz;
    u16 htotal, vtotal;
} GfxMode;
static inline int gfx_mode_layout(const GfxMode *m, u32 *plane_bytes,
                                  u32 *total_bytes);
```

- hw_mode はドライバ内のタイミング ID。画素寸法から GDC SYNC 列を合成しない。今のレジスタ書込み順・待ち上限は維持。
- DAC 幅は物理出力の値。アプリの RGB 0..15、既存の色キューブ・階調・変換丸めを変更しない。

## HAL v2 の列挙

Trident は準備済みのモードから画素クロックと水平・垂直総数を写す。PEGC・Cirrus・of_fb・98 標準は 0 のまま。共通の gfx2_mode_fill_timing は総数とクロックがあれば水平を 0.1 kHz 単位で切り捨て、垂直を mHz 単位で四捨五入する。GeForce も同じ式を使う。

v1 の変換では接続 0 のビットを立て、範囲の出所を GFX2_RANGE_DEVICE とする。98 標準のネイティブ行では conn_mask は 0。gfx2_mode_set は非ゼロの conn_mask と指定した接続に共通のビットがなければ OS32_ERR_INVAL を返す。
