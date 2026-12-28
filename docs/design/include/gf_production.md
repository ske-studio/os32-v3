# sys/include/gf_production.h — 設計
> 状態: **現行 (2026-10-30)** — 出所: GF_DRIVER_DESIGN (2026-10-29 確定、D0 で移した)
ソース: `sys/include/gf_production.h`

**PC-98 の `GFX=` の選び方** (ユーザー決定 U169)。名前の指定はその装置だけを試し、使えなければ pc98 に落とす。`auto`・未設定・知らない名前は、起動のたびに GeForce → Trident → hal-emu → Cirrus → PEGC → pc98 の順で最初に見つかった物を使い、結果は保存しない。GeForce と Trident は PCI の一覧、hal-emu は NP21/W の装置の番号で、起動の予約の時に決め (`sys/platform/pc98/gfx_surfaces.c`)、決めた後の失敗は pc98 に落とす。GUI の自動起動 (`GUI=1`) でも同じ。最初の `gfx_init`（GUI または CUI の描画アプリ）で、承認待ち無しに devinit を一度行う（N5、`sys/hal/gfx/gfx_core.c`）。
**診断 owner/lease は `sys/dev/video/geforce/diag/gfinit.c` のまま**（F7）。核から `int gf_production_selected(void)` 一つを export し、GeForce を表示に選んだ起動 (GFX=geforce、または auto で GeForce に決まった時) では gfinit の入口で拒否する。診断を使う時は `gfxmode pc98` などで起動する。本番の成否や GUI 終了後にも拒否を保ち、診断と本番は設定変更＋再起動で入れ替える。S0/緊急復帰入口は止めない。
