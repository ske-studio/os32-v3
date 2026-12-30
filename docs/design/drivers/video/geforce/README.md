# drivers/video/geforce/ — 設計
> 状態: **現行 (2026-10-30)** — 出所: GF_DRIVER_DESIGN (2026-10-29 確定、D0 で移した)
ソース: `drivers/video/geforce/`

GUI/グラフィックコンソール→RAM CLIENT→`gfx_present/dirty`→`backend_geforce`→video service→GF 部品。KAPI とアプリ側描画経路を変えない（[HW1]、`sys/include/gfx_hal.h`）。

配置は **`geforce.mod`＋核の薄い予約/復帰口**（U5）。下層/中層は `hwdev/gf/`、HAL のバックエンドは `drivers/video/geforce/` (共通層は `gfx/`、TASK_SRC_LAYOUT L2 で移った)、診断 adapter は `kdebug/` と従来 hwdev.mod。本番は KDEBUG=0 で動く。
## PowerMac

[gf-words](../../../../decisions/ppc/GEFORCE_PPC_DESIGN.md) で LE の語の読み書きとマップの呼び出しを共通化した。PowerMac での動作は未確認。
両機種で組み、画面の表にも登録済み (経路・資源の識別・写像・読み込みは `sys/platform/powermac/geforce_port.c`)。
試せる機械が見つかるまで `geforce.mod` の配布は PC-98 だけ。PowerMac の実機動作は未確認。

## 索引

- [sys/include/video_service.h](../../../include/video_service.md)

### 個別設計書

- [layers](layers.md) — 層 1〜4 をまたぐ決まり (起動と停止の順・所有・投入)
- [backend_geforce](backend_geforce.md)
- [geforce_body](geforce_body.md)
- [geforce_module](geforce_module.md)
- [geforce_platform](geforce_platform.md)
- [gf_present](gf_present.md)
- [gf_v2_enum](gf_v2_enum.md)

- [gf_wc](gf_wc.md)

- [gf_accept](gf_accept.md)

- [gf_display_data](gf_display_data.md) — EDID・TV の計算と表を核から geforce.mod へ移す設計票 (2026-12-11、設計中)
