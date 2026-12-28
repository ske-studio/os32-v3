# sys/dev/video/geforce/display/modeset.c — 設計
> 状態: **現行 (2026-10-30)** — 出所: GF_DRIVER_DESIGN (2026-10-29 確定、D0 で移した)
ソース: `sys/dev/video/geforce/display/modeset.c`

| 機能・ファイル語幹 | 中身・初版の境界 | nouveau（`N/` 以下） | VBE 対応 |
|---|---|---|---|
| モード設定 `modeset` | 中層から共有列を呼ぶ組立て | `dispnv04/crtc.c:708,731`、`hw.c:827` | 4F02、p.40 |
PLL2/IO_RESTRICT_PLL2 と P3 PLL は列全体の成功時だけ解除し、正常 stop で完了済みPLLを戻さない。
`gf4_mode_load` は `ms_section`・`ms_row`・`ms_wait` を `struct gf_load_io` で `gf_load_state` に渡す（`sys/dev/video/geforce/gf_load_state.h`）。`ms_row` が共有列の 1 行を書く。
AR は状態レジスタを読んでから index・data を書く。palette は DAC の mask の行で `gf4_lut_load` がまとめて送り、index・data の行は飛ばす。LIVE の行は実行時に読んだ値に keep を掛けて書く。FP の行は、FP が動いていない時は書かない。
