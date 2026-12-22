# tools/fep_to_sqlite.py — FEP のシステム辞書 (S/M/L) を作る、辞書の形式 1

> 状態: **現行 (2026-12-23)** — 出所: DICT_META_DESIGN・TASK_DICT_META (要約して移した)
ソース: `tools/fep_to_sqlite.py`・`build/assets.mk` (FEP 辞書の規則)

## 何をするか

Mozc dictionary_oss の抽出行 (`assets/mozc/README.OS32`) から、かな漢字変換のシステム辞書を SQLite で作る。
ゲストは辞書を読み取り専用で開き、ヘッダと meta を `sys/kern/sqlite_engine.c` の `fep_meta_probe` で検査する。
この文書の形式を変えたら、その検査と `sys/kern/ime/ime_store.h` の定数も揃える。

| 版 | 閾値 (元の cost) | 生成先 | ゲストのパス |
|---|---|---|---|
| S | 5500 以下 | `assets/fep_s.db` | `/db/fep_s.db` |
| M (既定) | 6000 以下 + keep | `assets/fep.db` | `/db/fep_m.db` |
| L | 6500 以下 + keep | `assets/fep_l.db` | `/db/fep_l.db` |

keep は旧 M にある組のうち cost が 6000 を超える行。S には足さないため語が減る。読み・表記のどちらかが UTF-8 で 31 byte を超える行と CP932 に写らない行を除く。
今の配備で載るのは M だけ。S/L は `build/assets.mk` に規則があるが配備していない。

## 形式 1

- page_size は 1024。ヘッダの user_version (offset 60〜63、ビッグエンディアン) に 1 を書く (`PRAGMA user_version = 1`)。
  ゲストの SQLite は `SQLITE_OMIT_SCHEMA_VERSION_PRAGMAS` のままでよい (ゲストはヘッダを直に読む)。
- `dict(yomi, kanji, pos_id, cost)` は `PRIMARY KEY(yomi,kanji) WITHOUT ROWID`。元の cost に文頭との連接コスト (`connection_bos.txt.xz`、左の文脈 ID で引く) を足した最小の値を採り、読みと表記が同じなら 20000 を足し、60000 で打ち切る。pos_id は 0。読み、表記の順に挿入する。
- `meta(key TEXT PRIMARY KEY, value TEXT NOT NULL)`。数値も十進の ASCII、文字列は UTF-8。

| key | 値 | ゲストの判定 (`fep_meta_probe`) |
|---|---|---|
| `format_version` | `1` | ヘッダの値と一致 |
| `min_fep_version` | `1` | `FEP_DICT_READER_VERSION` 以下 |
| `dict_id` | `mozc-oss` (S/M/L 共通、版の名前を含めない) | 64 byte 未満。学習 DB との照合に使う |
| `kind` | `system` | 一致 |
| `language` / `charset` | `ja` / `UTF-8` | 一致 |
| `variant` | `S`・`M`・`L` | 1 文字。固定の 3 パスならパスと一致 |
| `source` / `source_version` | `Mozc` / `snapshot-2026-12-23` | 空でない文字列 |
| `license` / `attribution` | 同梱の `LICENSE` の全文 (どちらも同じ原文) | 空でない文字列 |
| `build_tool` / `build_date` | `fep_to_sqlite.py/2` / UTC ISO 8601 | 空でない文字列 |
| `entry_count` | 最終の `dict` の行数 | 十進。起動時は数えない |
| `pos_table_version` | `1` | `FEP_DICT_POS_VERSION` と一致 |
| `cost_scale` | `mozc-raw-kana-v1` (元の cost + 文頭の連接 + かなのままの 20000) | 一致 |
| `mem_reserve_kb` | `192` (S/M/L とも) | 0 でない十進 |
| `cache_pages` | `16` | 0 でなく、`mem_reserve_kb` 以下、残りに学習の 8 頁が入る |
| `checksum` | `sha256:` + 64 桁の 16 進 | 形だけ。ゲストは計算しない |

- 必須の 19 キーが全部あること。1 つでも欠ければ `NOTFOUND`、重複・空・形の誤りは `INVAL`。知らないキーは読み飛ばす。
- 品詞の対応や cost の尺度を変えたら `dict_id` か `pos_table_version`・`cost_scale` を変える (古い学習 DB と取り違えないため)。
- `LICENSE` は UTF-8 で読む。空なら生成を失敗させる。
- `build_date` は `SOURCE_DATE_EPOCH` があればその時刻、なければ Unix epoch。
- 生成器は `cache_pages × 1024 ≤ mem_reserve_kb × 1024` を確かめる。

## checksum

`dict` の行だけを対象にする (meta は含めない)。`yomi`・`kanji`・`pos_id`・`cost` の昇順 (TEXT は BINARY) に、
各 TEXT は UTF-8 の byte 長 (u32 ビッグエンディアン) と本体、整数は符号つき i32 ビッグエンディアンを並べた列の SHA-256。
ゲストは起動で辞書を全部読まない。照合は生成と受入の側で行う。

## 旧形式 (形式 0)

user_version が 0 で page_size が 1024、`dict` の 4 列が prepare できれば旧形式として開く。meta は無くてよい。
2 以上は `INVAL` で断る。ヘッダが壊れた物を旧形式とみなさない。
旧形式の既定値 (`dict_id`・品詞の版・尺度・予約 192・cache 16、variant はパスから) は `sys/kern/ime/ime_store.h` の定数。

## 検査

`fep_dict_words` は M を 2 回作り、DB 全体と checksum の一致、25 万行以上、重複なし、今日・私・東京・日本・食べる・パソコンが各読みの 1 位であることを調べる。

- `fep-generator-meta` (`test_fep_generator_meta.py (旧版 3f7a52fc7577)`): 生成した meta を SQLite の中身と照合 (`entry_count`・checksum・原文)。
- `fep-meta` (`test_fep_meta.py (旧版 2eca3ea1b8a5)`): 独立に作った正解と、製品の probe で旧形式・未来版・壊れたヘッダ・meta の欠け。
