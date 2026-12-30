# sys/dev/video/geforce/geforce_body.c — 設計
> 状態: **現行 (2026-10-30)** — 出所: GF_DRIVER_DESIGN (2026-10-29 確定、D0 で移した)
ソース: `sys/dev/video/geforce/geforce_body.c`

本番 context/復帰 callback は起動中保持して module を pin し、正常終了後も予約は保持する。owner の核移設、共通装置 registry、N1 lease の再設計は行わない。
module 初期化で platform の wc_start を backend に結び付ける。描画開始時に video_start と GeForce V2 の開始処理を経て、初回転送の前に wc_start を呼ぶ。1 は WC、0 は UC で続行し、負値なら開始に失敗する。

診断の常駐 ROM/plan/lease は別の起動で既存寿命を維持する。

共通 stop は gf_production_quiesce の成否にかかわらず wc_stop を呼び、いずれかの失敗を呼び手に返す。GUI の停止・装置の切替では共通 stop が wc_stop で lease を返す。同じ出力を使う全画面の子では保持する。
