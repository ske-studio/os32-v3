# sdk/allocator/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: API_CONTRACTS (D1 で移した)
ソース: `sdk/allocator/`

### 共有リンクの C コマンド

nano の割り当て処理は libos32cmd に入る。起動時に受け取ったコマンドの
`_end` を私有データの `os32_crt_heap_start` に保存し、ヒープの起点にする。
コマンド側には nano を重ねてリンクしない。

### nano_adapter.h

in-tree の C (fixture) 向けの SDK 内部口は `sdk/allocator/nano_adapter.h` に宣言する。
この header は `build/sdk` に入らず、公開 API にはしない。

## 索引

- [sdk/allocator/nano_adapter](nano_adapter.md)
