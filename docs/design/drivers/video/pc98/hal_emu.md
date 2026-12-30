# sys/platform/pc98/video/hal_emu.c — 設計
> 状態: **現行 (2026-12-28)** — 出所: ユーザー決定 U170
ソース: `sys/platform/pc98/video/hal_emu.c`、`sys/platform/pc98/video/hal_emu.h`、`sys/platform/pc98/video/hal_emu_v2.c`、`sys/platform/pc98/video/hal_emu_3d.c`、`sys/platform/pc98/video/hal_emu_mpeg.c`、`sys/platform/pc98/video/hal_emu_video.c`、`sys/platform/pc98/video/hal_emu_layer.c`、`sys/platform/pc98/video/hal_emu_2d.c`

[SURFACE_PLACEMENT §3](../../../../decisions/gui/SURFACE_PLACEMENT.md) の 4 条件を満たす。CPU から直接使える番地は全ての面にある。

NP21/W (ai-debug フォーク) の仮想画面装置 hal-emu を HAL v2 につなぎ、PC-98 の表示装置の 1 つとして使う。装置の契約の正典は同フォークの ba53bdb の `docs/06-hal-emu.md` と `src/win9x/halemu/abi.h`。

- **使える条件**: NP21/W の ini の `[NekoProject21]` に `hal-emu=true` と `DRAWTYPE=2`。無ければ装置は見つからない。
- **選び方**: `GFX=hal_emu` か `auto`。`auto` では PCI の装置 (GeForce・Trident) が無い時だけ探し、見つかれば Cirrus より先に使う。探すのは NP21/W と分かった時だけ。
- **検出と予約**: CAPS の 1・2・4・64・256・512・0x800・0x1000・0x2000 がそろった装置を使う。起動時に CLIENT と DISPLAY を確保し、さらに RAM の 1/4 (上限 64 MiB、ページ単位で切り捨て) を連続で取り、VRAM とする。末尾 64 KiB をガンマ表・3D 命令・256 色の組・柄・MONO と ROP4 の bit に使う。16 MiB 予約時の heap は 16,320 KiB。BUFFER 面の大きさと配置は 64 バイト単位。予約に失敗すると確保した面を返し、`auto` は次の候補に進む。
- **画面**: 640×400 から 1920×1200 までの 21 の大きさで、それぞれ INDEX8・RGB565・XRGB8888 を選べる。大きさは GeForce の画面の表 (`edid.c`) のうち `gfxmode` が受ける範囲の物と、640×400・720×400。周波数は持たない。表示面は VRAM の 1 枚で、裏の面が VRAM に取れない時は主記憶に取るので、RAM 64 MB (VRAM 16 MiB) でも 1920×1200・32 bit を選べる。大きい画面で 3D やページ切替の面が足りない時は、面の作成が NOSPC になる。GUI がその大きさの表示面を持つ間に、子が別の大きな画面へ替えようとすると、子は失敗して閉じ、GUI の画面に戻る。行の長さは 64 バイト単位で、800×600 の INDEX8 は 832 バイト。既定は 640×480 の INDEX8。
- **描画**: 裏面は共通側が用意した VRAM の面を使い、無ければ主記憶に確保する。塗りと矩形転送に加え、柄・先の色の鍵 (1 色)・拡大縮小・単色の絵 (文字)・ROP4・前乗算の重ね合わせ・水平と垂直の線を装置へ送り、ホストからの書き込みと読み戻しは CPU が行ごとに写す。柄や鍵のない RGB565 → INDEX8 の SRCCOPY は装置で変換する。変換表は、渡した 256 色から装置が作る。既定の画面では裏面から表示面に写す。走査面を指定した後は垂直帰線に合わせた flip も使える。
- **戻り**: v1 に入ると既定の DISPLAY に戻す。装置を外すとエミュレータが PC-98 の文字画面を出し直す。OS の再起動時に装置の状態を消す。
- **3D** は固定機能 (tier 1)。色面 1 枚と任意の深度面、texture 1 枚、32 byte の変換済みの頂点 (埋め込み、または VRAM の BUFFER 面) と、BUFFER 面の 44 byte の変換前の頂点を扱う。変換前の頂点は、行列・光・材質を定数で渡し、回転と照明を装置が計算する。FLAT の時と頂点の面が取れない時は CPU が計算する。FLAT は共通のライブラリが図形の最後の頂点の色を写して送る。描き先の変更・等倍 COPY・束の終端・作業域の空き不足で SCENE2 を送り、色を主記憶に書き戻す。ホストの画面切替中に失敗しても SCENE2 だけは次のこまで描き直す。
- **MPEG** は、束の中のただ 1 件の記録 6 (絵 1 枚) を処理する。記録と主記憶の面の並びは [GFX3D_RECORDS](../../../../decisions/gui/GFX3D_RECORDS.md) §6。
  - 受けるのは 2032×2032 以内の NV12 のこまの絵で、参照が描き先と別の面の時だけ。ほかは絵ごと NOSYS を返し、共通ライブラリが CPU で復元する。項目の形はライブラリと中核が見るので、ここでは見直さない。絵の外を指す動きがある絵は、ライブラリが初めから CPU で復元し、装置へ渡さない。
  - 面の末尾の項目を順に読み、項目ごとに `HE_MPEG_BLOCK` を 1 回送る。送る頭 180 B と係数は、カーネルの中の固定の置き場に作る。
  - 係数の語は面の先頭から続けて読み、`cbp` の立った block ごとに、終端の印まで 64 個の short へ展開する (語の無い位置は 0)。INTRA の直流には 1024 を戻す。立っていない block は送らない。
  - `stage` は `cbp` から作る (0 なら残差なしの 2、ほかは逆量子化済みの 1)。使わない参照の番地は 0。
- **カーソルと映像**: `sys/platform/pc98/video/hal_emu_layer.c` が最大 64×64 の前乗算 ARGB カーソルと、画面内に収まる YUY2・UYVY・NV12 の重ね合わせ (最近傍・双線形) を装置に送る。先の色鍵は XRGB8888 の画面だけで使う。装置はガンマを通した後の画素と鍵を比べるので、ガンマを変えている間は鍵の色が合わない事がある。条件を外れた時は共通の層が処理を選び直す。
- **MPEG-1・2 の復号** は拡張 10 から同期命令 `HE_VIDEO_DECODE` を送る。START が NOSYS なら利用できない。INPUT で 1 枚分を渡すたびに OUTPUT で NV12 の面に取り出し、入力待ちまで繰り返す。最後は DRAIN の後に終端まで取り出す。
- **動画の変換と拡大縮小**: YUY2・UYVY・NV12 を XRGB8888 と INDEX8 の面へ写す。XRGB8888 の先に全体を出す時は装置が直に書く。切り抜きと INDEX8 の先は、呼出しの間だけ VRAM に作業の面を借りて 2 回で写す。INDEX8 は RGB565 を通した最近色なので、CPU の道と違う画素が出る。拡大縮小の標本は画素の中心で取る。
- **まだ無い物**: 2 画面には未対応。斜めの線・元の色の鍵・範囲の鍵・透明の柄・双線形の拡大・切り抜いた拡大・左端が 8 画素の境目に合わない文字は共通のソフト処理が受ける。段の分け方は [HAL_EMU_OFFLOAD_DESIGN](../../../../decisions/gui/HAL_EMU_OFFLOAD_DESIGN.md) を参照。
- 画面の絵は aidebug の `/api/appshot` で撮る。`/api/screenshot` には出ない。
