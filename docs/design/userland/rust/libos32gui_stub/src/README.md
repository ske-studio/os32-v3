# userland/rust/libos32gui_stub/src/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: API_CONTRACTS (D1 で移した)
ソース: `userland/rust/libos32gui_stub/src/`

### lib

Rust stub の `init` は OP_INIT 成功後だけ retry を有効化し、アプリ側 trampoline を登録する。
`set_trim_hook(f: fn() -> u32)` は任意のキャッシュ解放 hook を置く。
trampoline はアプリ allocator の IN_TRIM を前後で立て下ろしする。

追加 GUI は基本のスタブを使い、bind_only で基本の表だけを解決する。
アプリ側は基本を初期化し、os32api::gui::stub::extra::run にハンドラを渡す。
追加側は自分の窓のイベントを受け持ち、ほかは元の表へ転送する。
メニューの非表示・破棄後に on_modal を呼ぶので、その中から次を開ける。
