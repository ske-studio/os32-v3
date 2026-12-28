# tools/module_schema.py — 設計
> 状態: **現行 (2026-10-31)** — 出所: HWDEV_CORE_API・HWDEV_DESIGN (D1 で移した)
ソース: [tools/module_schema.py](../../../tools/module_schema.py)

`COMPONENTS` の `HWDEV` 行に、部品の ID、`ops_version`、export の名前と件数、サイズ上限を定義する。生成ヘッダと `mkmod.py` はこの定義を使う。部品ごとの上限とその由来は [08_build の上限表](../../08_build.md#起動時に読む部品の大きさの上限と由来) を参照。

`tools/gen_sqlite_imports.py` は schema のパス・版・ID と契約表から `<名>_request` を `<名>_kexports.c` に生成する。宣言は `<名>_imports.h` と FEP の `fep_resident.h` に置く。pair は読み込み時に `module_load` が取得する。

部品ごとの import 数の上限は設けない。import はリンク時の未解決参照と、読み込み時の契約との件数・各シンボルの完全一致で検査する。テーブルが像に収まる照合は維持する。
