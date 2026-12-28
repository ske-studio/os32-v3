# sys/platform/pc98/video/hal_emu.c — 設計
> 状態: **現行 (2026-12-28)** — 出所: ユーザー決定 U170
ソース: `sys/platform/pc98/video/hal_emu.c`、`sys/platform/pc98/video/hal_emu.h`

NP21/W (ai-debug フォーク) の仮想画面装置 hal-emu v1 を、PC-98 の表示装置の 1 つとして使う。装置の契約の正典はフォークの `docs/06-hal-emu.md`。

- **使える条件**: NP21/W の ini の `[NekoProject21]` に `hal-emu=true` と `DRAWTYPE=2`。無ければ装置は見つからない。
- **選び方**: `GFX=hal_emu` か `auto`。`auto` では PCI の装置 (GeForce・Trident) が無い時だけ探し、見つかれば Cirrus より先に使う。探すのは NP21/W と分かった時だけ。
- **画面**: 640×480・256 色だけ。面は CLIENT・DISPLAY・DRAW とも物理連続の主記憶。表示への転送、塗り、同じ面の中の転送を装置に任せる。命令は OUT が戻った時に終わっているので、待ちは無い。
- **戻り**: 装置を外すと、エミュレータが PC-98 の文字の画面を出し直す。
- **まだ無い物**: ほかの解像度と色数、カーソル、動画、3D、2 画面。カーソルと残りの 2D は共通のソフトの処理が受ける。
- 画面の絵は aidebug の `/api/appshot` で撮る。`/api/screenshot` には出ない。
