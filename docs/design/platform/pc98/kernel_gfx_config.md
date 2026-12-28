# sys/platform/pc98/kernel_gfx_config.inc — 設計
> 状態: **現行 (2026-10-30)** — 出所: GF_DRIVER_DESIGN (2026-10-29 確定、D0 で移した)
ソース: `sys/platform/pc98/kernel_gfx_config.inc`

**PC-98 の `GFX=` の選び方** (ユーザー決定 U169)。名前の指定はその装置だけを試し、使えなければ pc98 に落とす。`auto`・未設定・知らない名前は、起動のたびに GeForce → Trident → hal-emu → Cirrus → PEGC → pc98 の順で最初に見つかった物を使い、結果は保存しない。GeForce と Trident は PCI の一覧、hal-emu は NP21/W の装置の番号で、起動の予約の時に決め (`sys/platform/pc98/gfx_surfaces.c`)、決めた後の失敗は pc98 に落とす。GUI の自動起動 (`GUI=1`) でも同じ。
