# sys/kern/ime/ime_store.h — 辞書の接続の内部契約 (core と FEP 部品の共有)

## 何をするか

[学習 DB](ime_user_store.md) の接続を FEP が所有する。ハンドルはアプリに渡さない。
形式と品詞の版は 1、ページは 1024 B、キャッシュは 8 ページ。
新規作成時の ID は mozc-oss。旧 ipadic-2.7.0 の学習もそのまま読む。

## 型と不変条件

- `FepConn` — 接続 1 本。`db`、準備済みの文 `exact`・`learn`、常駐の group、パス、`isolated`、`io_retried`。
- `FepStore` は学習の接続 `user` と利用可否 `user_enabled` を持つ。
  `g_ime.store` が値で 1 つだけ持つ (`ime_current_store()`)。
- 初期化は `{0}` だけ。`isolated` になった接続は 0 に戻さず、group も再利用しない (再起動まで隔離)。
- 閉じる順は `group_begin_close` → 全部の文を finalize → `sqlite3_close` → `group_finish` (`fep_conn_close`)。
  どこかで失敗したら `isolated=1` で `OS32_ERR_BUSY`。finalize の戻り値は最後の評価の結果なので、破棄の成否に使わない。
- `fep_conn_ready` は SQL を一切流さずに、`INVAL` (NULL)・`BUSY` (隔離)・`AGAIN` (未接続)・`IO` (エンジンや FD が使えない)・`STALE` (FD が失効) の順に判定する。開き直しは呼び手 (`ime_dict.c`) の仕事。
- この口のどれも、途中で yield せず、IME へコールバックしない (シングルタスク・協調切替の前提)。

## 単文節の検索

段階 1・2 は `kkc_exact` の候補と学習 DB の結果を[合成する](ime_dict.md)。
段階 0 と `KKC_E_IO` が出た検索では学習 DB の語だけを返す。かな候補は入力側が加える。

## 誤りの番号

接続操作の口は 0 か負の `OS32_ERR_*` を返し、SQLite の rc を外へ出さない。

| 値 | 意味 |
|---|---|
| `INVAL` | 引数・ヘッダ・meta の不一致 (版・ID・品詞・パスの範囲) |
| `IO` | SQL・読み取りの失敗、作りかけの学習 DB |
| `NOTFOUND` | ファイルやキーが無い |
| `STALE` | FD が失効した |
| `BUSY` | 隔離された接続、閉じる途中の失敗、常駐の group の空きが無い |
| `ROFS` | 学習 DB に書けない |
| `AGAIN` | 未接続、起動時の値が未確定 |

`ime_user_*` の KAPI が返す、操作ごとの既存の負値 (`IME_DICT_ERR_*`、`-1`) はそのまま。
