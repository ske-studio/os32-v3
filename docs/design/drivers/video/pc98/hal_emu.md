# sys/platform/pc98/video/hal_emu.c — 設計
> 状態: **現行 (2026-12-28)** — 出所: ユーザー決定 U170
ソース: `sys/platform/pc98/video/hal_emu.c`、`sys/platform/pc98/video/hal_emu.h`、`sys/platform/pc98/video/hal_emu_v2.c`、`sys/platform/pc98/video/hal_emu_3d.c`、`sys/platform/pc98/video/hal_emu_mpeg.c`

NP21/W (ai-debug フォーク) の仮想画面装置 hal-emu を HAL v2 につなぎ、PC-98 の表示装置の 1 つとして使う。装置の契約の正典は同フォークの a517ff0 の `docs/06-hal-emu.md` と `src/win9x/halemu/abi.h`。

- **使える条件**: NP21/W の ini の `[NekoProject21]` に `hal-emu=true` と `DRAWTYPE=2`。無ければ装置は見つからない。
- **選び方**: `GFX=hal_emu` か `auto`。`auto` では PCI の装置 (GeForce・Trident) が無い時だけ探し、見つかれば Cirrus より先に使う。探すのは NP21/W と分かった時だけ。
- **検出と予約**: CAPS の 1・2・64・256 がそろった装置を使う。起動時に CLIENT と DISPLAY を確保し、さらに RAM の 1/4 (上限 16 MiB、ページ単位で切り捨て) を連続で取り、VRAM とする。末尾 64 KiB はガンマ表と3D 命令用に残す。予約に失敗すると確保した面を返し、`auto` は次の候補に進む。
- **画面**: 640×480・800×600・1024×768 のそれぞれで INDEX8・RGB565・XRGB8888 を選べる。行の長さは 64 バイト単位で、800×600 の INDEX8 は 832 バイト。既定は 640×480 の INDEX8。
- **描画**: 裏面は共通側が用意した VRAM の面を使い、無ければ主記憶に確保する。塗りと矩形転送は装置へ送り、ホストからの書き込みと読み戻しは CPU が行ごとに写す。既定の画面では裏面から表示面に写す。走査面を指定した後は垂直帰線に合わせた flip も使える。
- **戻り**: v1 に入ると既定の DISPLAY に戻す。装置を外すとエミュレータが PC-98 の文字画面を出し直す。OS の再起動時に装置の状態を消す。
- **3D** は固定機能 (tier 1)。色面 1 枚と任意の深度面、texture 1 枚、32 byte の埋め込み頂点を扱う。描き先の変更・等倍 COPY・束の終端・作業域の空き不足で SCENE2 を送り、色を主記憶に書き戻す。ホストの画面切替中に失敗しても SCENE2 だけは次のこまで描き直す。
- **MPEG** は 2032×2032 以内の NV12 のフレーム画像を扱う。束全体を検査し、逆量子化済みの係数を動かさずにマクロブロックごとに `HE_MPEG_BLOCK` を送る。場の画像や面外を参照する動きなどは束ごと NOSYS を返し、共通ライブラリがソフト処理する。
- **まだ無い物**: 装置によるカーソル描画、映像の拡大、2 画面には未対応。カーソルと残りの 2D は共通のソフト処理が受ける。段の分け方は [HAL_EMU_DESIGN](../../../../decisions/gui/HAL_EMU_DESIGN.md) を参照。
- 画面の絵は aidebug の `/api/appshot` で撮る。`/api/screenshot` には出ない。
