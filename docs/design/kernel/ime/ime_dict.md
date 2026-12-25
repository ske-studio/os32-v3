# sys/kern/ime/ime_dict.c — 学習・登録の語と辞書の候補の合成

ソース: `sys/kern/ime/ime_dict.c`・`sys/kern/ime/ime_dict_api.inc`・`sys/kern/ime/ime_suspend.c`・`sys/kern/ime/ime.c` (`ime_dict_boot`)・`sys/kern/ime/fep_body.c`

型・定数・誤りの意味は [ime_store.h の契約](ime_store.md)、学習 DB の中身は [ime_user_store](ime_user_store.md) にある。

## 何をするか

学習 DB だけを SQLite の常駐接続で開く。学習を開始できなくても変換を続ける。
システム辞書は [kkc.dic](ime_kkc.md) の 1 つで、互換用の `ime_switch_dict` は M (1) で 0、他は OS32_ERR_NOSYS を返す。

## 検索の合成 (`fep_store_search`)

段階 1・2 では [単文節の検索](ime_store.md#単文節の検索) で辞書を引く。
段階 0 では学習・登録の語とひらがな・カタカナだけを使う。

- 読みの長さによらず完全一致で学習と辞書から各 32 件まで引く。見つからなければ入力側で末尾を 1 字ずつ縮める。「とうき」から「とうきょう」の語は出さない。
- 学習は直近の確定順、同時刻は頻度降順、同頻度は表記昇順。残りを辞書の cost 昇順、同点は表記昇順で埋める。
- NULL と表記の重複を除き最大 32 件。両表とも読みと表記の組は一意なので続き読みは不要。

## 候補の次の入力

候補を確定し、a〜z は次のローマ字入力にする。残りかながなければ記号はローマ字変換表を通して確定列に足す。残りがあれば通常入力に渡す。空の入力欄の数字はすぐ確定する。
CUI と WM とも「kyou Space ha Enter」で「今日は」、「kyou Space .」で「今日。」が出る。確定列を先に渡し、次の打鍵を失わない。

## 検索結果の保持

- SQLite の TEXT のポインタは次の step・reset で失効するため、表記の比較に使う文字列は全長を保持し、表示欄に合わせて切り詰める。
- 学習側で SQL が失敗したら途中の結果を捨て、辞書だけで検索し直す。

## 回復 (`store_recover`)

- 開き直すのは FD の失効 (`STALE`) か、初回の I/O 失敗 (`io_retried` が 0) のときだけ。
- 開き直す前に `<path>-journal` を見る。空でないジャーナルが残っていればその接続を止める (ホットジャーナルを別の inode で開かない)。

## 学習と学習 DB の管理

- `fep_store_learn`: `INSERT … ON CONFLICT(yomi,kanji) DO UPDATE SET freq=freq+excluded.freq, last_ts=excluded.last_ts`。確定時に同じ読みの最大の `last_ts` に 1 を足し、確定順として保存する。64 ビット整数の上限に達した場合は、同じ読みの順位を同じ書き込みで詰め直す。学習が止まっていれば何もしない。
- `fep_store_user_list`・`_delete`・`_export`・`_clear` (KAPI `ime_user_*`) は学習接続だけに送る。学習が止まっていれば -1。
- KAPI の入口 (`ime_dict_api.inc`) は呼び手の番地を検査し、結果を内部の staging に置いてから写す (`copy_to_caller`)。
  上限と戻り値は `docs/KAPI_SPEC.md` の公開 NUL 入力の担当表。
  - 全部の入力を写し終えてから SQL を選ぶ。`kanji` の写しの失敗を NULL や空に読み替えない (「同じ読みの全候補の削除」に化けるため)。
  - `list` は staging に集め、finalize で SQLite を抜けてから出力先を検査し直して写す。途中の失敗で部分的な一覧を返さない。staging の使用中の印は、どの失敗でも下ろす。
  - `list` の yomi・kanji は 32 byte の表示欄で、長い語は UTF-8 の境目で切る。切れた語はそのまま `delete` の鍵には使えない。入力の上限 (256 byte) とは別。
  - `export` の出力の FD は呼び手の物で、常駐の group には入れない。

## 停止と再開 (`ime_dict_suspend`、KAPI、`hsync --fep-off`)

入力モードと学習のパスを保存し、入力を切って辞書と学習接続を閉じる。
再開時に学習 DB を開き直してモードを戻す。次の入で辞書と連接表を読み直す。

## core との境目

起動時に `ime_boot_connections()` で学習接続の数 (0 または 1、閉じ損ねた group も含む) を確認する。
予約は [SQLite の起動](../sqlite_engine.md) で決める。

## 検査

`kkc_host` で候補順・重複除去・学習 SQL 失敗・辞書の読み取り失敗と停止・再開を確かめる。
