# GUI プロトコル レイアウト参考 (PROTO_LAYOUT)

> 上位: [GUI v1.1 の作業票](TASKS.md)・[GUI の API 契約](../../design/sdk/include/os32/os32_gui_shared.md)

> 発行: K1 (2026-09-06) / 親: [TASKS.md](TASKS.md) §4 / 契約: [memmap.md](../../design/include/memmap.md) T2 / U2
> C 側正典: `sdk/include/os32/os32_gui_shared.h` (STATIC_ASSERT で固定)
> Rust 側: `sdk/rust/os32api/src/gui/proto.rs` (C レーンが写す)

数値・配置の更新先は C 共有ヘッダだけであり、Rust の写しは
`check_gui_proto.py (旧版 9dfb30aa7e08)` で照合する。本書は配置の読み方を説明する参考資料で、
独立した数値表を持たない。以後の追加は契約 T5 の末尾追記に従う。

## スロットの構造

スロットはヘッダ、要求、応答、イベントリング、引数バッファ、予備の順に並ぶ。
`GuiSlotHeader` の `ring_head` はアプリ (消費者)、`ring_tail` は WM (生産者) が書く。
`GuiEvent` は種別・sub・serial・WindowId の共通ヘッダと payload を持つ。
WindowId は index と generation を含み、Widget の value は packed の非整列フィールド。
各構造体の型・サイズ・オフセットは
[`os32_gui_shared.h`](../../../sdk/include/os32/os32_gui_shared.h) の構造体と `STATIC_ASSERT` を参照する。

### 版 3 の要求と応答

各語は機種のバイト順の u32。result は i32。w・h はクライアント寸法。

|op|要求|応答 (スロット +528)|
|---|---|---|
|INIT|arg = 3|GuiRespInit (12 B) adapter, adapter_gen, fmt|
|19 RESIZE / 26 WIN_BIND|GuiReqWinBind (28 B) window, a, ag, sid, sg, w, h|GuiRespResult (4 B) result|
|27 WIN_BIND_INFO|GuiReqWindow (4 B) window|GuiRespBindInfo (24 B) a, ag, fmt, w, h, bound|
|6 / 32 / 33|予約|NOSYS、応答不変|

イベント 17 は RESIZE_FAILED。Configure の sub は FINAL = 0、PROPOSED = 1。
イベント 18 は WHEEL (sub = 0)。クライアント座標 x, y (i16 @8, @10)、
lines (i16 @12、正は奥へ回して上の行を表示)、末尾 2 B は 0。
未対応のアプリは無視する。

## SHM 予約 (memmap.h)

GUI は SHM 末尾の予約範囲をスロットに分割する。
容量と範囲は [`memmap.h`](../../../sys/include/memmap.h) の
`MEM_SHM_SIZE` / `MEM_SHM_GUI_SIZE` / `MEM_SHM_GUI_OFFSET`、
アプリからの計算は [`os32_gui_shared.h`](../../../sdk/include/os32/os32_gui_shared.h) の `GUI_SHM_OFFSET` / `GUI_SLOT_SIZE` / `GUI_SLOT_MAX` が正典。
[`sys/kern/mm/shm.c`](../../../sys/kern/mm/shm.c) はこの範囲を `SHM_RESERVED` に固定し、
`shm_alloc` は配らず、`shm_free` / `shm_cleanup_all` は触らない。

## 番号・上限・色

op・イベント種別・上限・Style.flags・システム色は
[`os32_gui_shared.h`](../../../sdk/include/os32/os32_gui_shared.h)、
エラー定義は [`os32_kapi_shared.h`](../../../sdk/include/os32/os32_kapi_shared.h) を参照する。
TRIM の配送・消費・DONE の順序は [API 契約 T5a](../../design/sdk/README.md#trim-contract) に従う。
