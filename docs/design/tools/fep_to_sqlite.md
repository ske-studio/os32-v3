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
- `dict(yomi, kanji, pos_id, cost)` は `PRIMARY KEY(yomi,kanji) WITHOUT ROWID`。元の cost に文頭との連接コスト (`connection_single_column.txt.xz の行 0`、左の文脈 ID で引く) を足した最小の値を採り、読みと表記が同じなら 20000 を足し、60000 で打ち切る。pos_id は 0。読み、表記の順に挿入する。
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

## 連文節辞書の形式

`python3 tools/kkc_build.py -o assets/kkc.dic assets/kkc.con` で生成する。多バイト整数は符号なし LE、固定長文字列の余りと詰め物は 0。版と最小読者版はともに 1。id_hash は id.def 全体の CRC32。参照読み手は `tools/kkc_read.py`。

| 部分 | 先頭からの配置 (数値は byte 位置) |
|---|---|
| dic 128 B | 0 KKD1、4 版 u16、6 最小読者版 u16、8 塊数 u16、10 索引位置 u16、12 heap 位置 u32、16 heap 長 u32、20 データ位置 u32、24 語数 u32、28 id_hash u32、32 mozc-oss[48]、80 snapshot-2026-12-23[48] |
| dic 索引まで | 128 から文頭コスト u16 × ID 数 (丸め前)。索引は塊ごとの heap 相対位置 u16。heap は各塊の先頭の読みを長さ u8 と符号列で格納 |
| dic データ | 1024 B 境界から 1024 B ごと。前の読みとの共通長 u8、残長 u8、残り、語数 u8、語の列を繰り返し、0xff で終了。塊の初めは共通長 0。読みは最大 2 塊に分かれるので先頭の読みが一致する塊の直前も調べる |
| 語 | UTF-8 表記長 u8、表記、左 ID u16、右 ID u16、元コスト u16。左右同じなら左の bit15 を立て右を省く |
| con 64 B | 0 KKC1、4 版 u16、6 最小読者版 u16、8 ID 数 n u16、10 倍率 64 u16、12 一般名詞 ID u16、14 数 ID u16、16 未知語コスト 3000 u16、20 id_hash u32、24 mozc-oss[24] |
| con 本体 | 旗 u8 × n (bit 0 から自立・接頭・数・サ変名詞・サ変動詞)、行情報 (例外列への相対位置 u32、既定値 u8) × n、ビット列 u32 × ceil(n/32) × n、順位 u16 × ceil(n/64) × n、例外値 u8 の列 |

値は整列していない (con の行情報は 5 byte 刻み、dic の語は奇数番地にも来る)。どちらも byte 列から LE で組み立てて読む。道の計算は con の行 0 を、単文節の順は dic の文頭行 (丸め前) を使う。

行は前語の右 ID、列は次語の左 ID。64 で割り四捨五入して 0〜255 に収め、行の最頻値 (同数は先着) 以外を列順に記録する。列 0 は最下位ビット。順位はその 64 列の手前までの行内例外数。復号時は倍率を掛ける。

M の抽出条件で読みを 1〜12 字の U+3041〜3096 (1〜86) と長音 (87) に限定する。読み・表記・左右 ID ごとに最小の元コストを残し、表記は 31 byte 以下かつ読みの字数 × 6 byte 以下。単文節は dic の文頭コストを左 ID で引き、段 A と同じ加算・同表記の最小化・かなの加算を行い、コスト、表記順に先頭 32 件を返す。
`kkc_format` は固定入力の語・長さ・候補順・旗・全升を読み戻し、2 回の出力のバイト一致を確かめる。

## 連文節の辞書引きと経路

単文節では連接表の有無によらず、辞書の文頭行を使う。配布用 M の SQL
で読みごとに cost、kanji の順に取った先頭 32 件と一致させる。符号にない
読みは除き、11〜12 字は新辞書だけにあるので参照読み手で確認する。

連文節では右 ID と次の左 ID の連接、語の元コスト、文頭と文末の ID 0
への接続を足した最小の経路を取る。同点は先着。かなには 1 字 15000 の
一般名詞を補う。符号外は元の文字を 1 字ずつ残し、表の未知語コストと
一般名詞 ID を使う。半角・全角の数字には数 ID を使う。次が自立語で
直前が接頭語でなく、数の連続、サ変名詞とサ変動詞、符号外の字の連続の
いずれでもなければ文節を切る。位置は UTF-8 の字単位で、共通の先頭を
残して打ち直した結果は一括入力と同じになる。

上限は入力 127 字、格子 3072 語、長さ込みの表記 24 KiB、文節 24 個。
表なしでの連文節は KKC_E_FORMAT、入力長超過は KKC_E_ARG、塊の取得失敗は
KKC_E_IO。作業領域・格子・表記・文節・出力の不足は KKC_E_FULL とし、
出力が足りない時は部分書き込みをしない。表記の容量は末尾の NUL を含む。

切れ目の指定は字の境目ごとに 0 で自動、1 でその位置をまたぐ語を除き
文節を切り、2 で語の境目でも文節を続ける。登録語は feed 後に新しい順に
全出現位置へ足し、次の feed で取り除く。同じ区間で最安の辞書語が非自立の
場合と同じ読みの 2 件目以降は候補専用とする。それ以外はコスト 0 で、
同じ表記の辞書語の左右 ID を使い、なければ一般名詞とする。

候補は文節全体に一致する最新の登録語、最小経路、語境界に合う登録語、
文節全体または先頭語を置き換える辞書語（語コスト順）から同じ表記を
まとめて最大 30 件。末尾にひらがな・カタカナを付ける。学習用には
候補の先頭語の読みと表記を返し、末尾 2 件では両方を空にする。

## 連文節辞書の読み込み

FEP はシステム辞書を開いた後、/db/kkc.dic と /db/kkc.con の頭と版・ID を確認する。
辞書が使えなければ段階 0、辞書だけなら 1、連接表も使えれば 2。
起動の段階は予約時点の見込みで、初回の入で読み込んだ後に確定する。
大領域は表全体、小領域は Rust の作業領域・辞書のデータ開始位置まで・1 KiB の塊 16 個。
起動時に両方を引いて 1024 頁残るときだけ大領域を予約し、小領域は初回の入で取る。
大領域の不足は 1、小領域の不足や塊の読み取り失敗は 0 に戻す。
空白の単文節変換はどの段階でも従来の辞書を使う。

辞書の FD は保護し、表は読むたびに閉じる。切では両領域を保ち、更新のための
停止では FD を閉じる。再開後の入で再び頭から確認し、収まらない領域だけ取り直す。
起動の取り消しで両領域を返す。kkc_host は「きょうはいいてんきです」を
「今日はいい天気です」と照合し、更新前の塊や表が残らないことを確認する。
