# [P7] 連文節変換 (再開・設計確定)

> 上位: [`00_INDEX.md`](../../tasks/fep/00_INDEX.md)
> 優先度: **再開 (2026-12-23)** — 日本語入力は段 A (単文節のまま直す、実装中) → 連文節 の順に進む。ユーザー 2026-12-23「それであればrustで書き直したほうが良いように思いますが。」「FEPは段Aから設計に入って」「段A以降もOK」。連文節の設計は確定した: [FEP_RENBUNSETSU_DESIGN](../../decisions/fep/FEP_RENBUNSETSU_DESIGN.md) (本体は Rust、つなぎは C)。段 A は [FEP_A_DESIGN](../../decisions/fep/FEP_A_DESIGN.md)。
> 以下の「保留」の記述は再開前の物で、設計の細部は上の 2 つの設計が優先する。

現状は単文節最長一致。連文節は実装コスト/メモリの兼ね合いで保留。
本書では**インターフェースだけ将来拡張可能に**しておく設計指針を示す。

---

## 1. 拡張余地の確保

- [`00_INDEX.md` §1.2](../../tasks/fep/00_INDEX.md#12-状態機械の明確化) の状態列挙 (`IME_ST_*`) に将来 `IME_ST_BUNSETSU` を足せる構造にしておく。
- 文節境界を持つため `IME_State` に将来 `int bunsetsu[8]; int bunsetsu_n;` を追加できる
  余白を意識 (今は追加しない)。
- ← → キー (`KEY_LEFT`/`KEY_RIGHT`) は P1 で候補ページ送りに使うが
  (`01_UI_CANDIDATE.md` §3)、連文節導入時は「文節境界調整」に転用する想定
  → キーバインドは将来再設計。

---

## 2. アルゴリズム概要 (実装時)

- Viterbi / bi-gram 最適分割。2-gram 連接コストテーブルが必要 (辞書サイズ大幅増)。
- メモリ予算との両立が前提条件。現行の MEMSYS5 容量は `lib/sqlite3/os32_sqlite_vfs.c`、予算の分け方は [sqlite_engine の「予算」](../../design/kernel/sqlite_engine.md#予算) を参照。連接コストは別 DB ファイルに分離し、
  オンデマンドで bi-gram を引く方式を検討。

---

## 3. 判断

> 実装コストが非常に高く、メモリ制約との兼ね合いもあるため、**当面着手しない。**
> 単文節変換 + 学習辞書 (`04_DICT_QUALITY.md`) で十分な品質を目指す方針を維持する。

---

*前: `06_MISC.md` ／ 次: (なし) ／ 索引: [`00_INDEX.md`](../../tasks/fep/00_INDEX.md)*
