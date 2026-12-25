# sys/kern/ime/ime_dict.c — システム辞書と学習 DB の 2 接続、検索の合成、切替

> 状態: **現行 (2026-11-18)** — 出所: DICT_META_DESIGN・TASK_DICT_META (要約して移した)
ソース: `sys/kern/ime/ime_dict.c`・`sys/kern/ime/ime_dict_api.inc`・`sys/kern/ime/ime_suspend.c`・`sys/kern/ime/ime.c` (`ime_dict_boot`)・`sys/kern/ime/fep_body.c`

型・定数・誤りの意味は [ime_store.h の契約](ime_store.md)、学習 DB の中身は [ime_user_store](ime_user_store.md) にある。

## 何をするか

- システム辞書を読み取り専用 (RO) で、学習 DB を読み書き (RW) で、別々の常駐の group に開く (`FepStore`)。
- 変換では学習候補を先に返し、その後にシステム辞書の候補を続ける。学習は学習接続だけに書く。
- S/M/L の辞書を切り替える。学習 DB は 3 つの辞書で共通 (同じ `dict_id`)。
- 旧い 1 接続の口 (`ime_dict_open`・`ime_dict_search`・`ime_dict_reopen` ほか `IME_Dict`) はファイルの前半に残っているが、製品の経路はもう通らない (host 試験だけが呼ぶ)。

## 開く (`fep_store_open`)

起動 (`ime_dict_boot`) と、停止からの再開 (`ime_dict_suspend(0)`) が呼ぶ。

1. 学習 DB のパスを `user.path` に写す。長すぎるパスは切り詰めず、学習を止める。
2. `fep_meta_probe` で辞書を検査する (core の口、一時の RO 接続を開いて閉じる)。失敗ならそのまま返す。
3. 予約の照合: 辞書の `mem_reserve_kb` が `max(boot_reserve_kb, 今の meta の予約)` を超えたら `AGAIN` (「restart required」)。
   起動時に受け入れた辞書を、settings の小さい予約を理由に再び断らないためにこの形にしてある。
4. `store_system_open`: RO で開き、`PRAGMA cache_size=<meta の cache_pages>`、`exact` を準備する。成功してから `s->meta` を差し替える。
5. 学習 DB を開く (`fep_user_open` と文の準備)。失敗しても変換は続ける (戻り値 0)。理由を赤で表示する。

起動では常に `IME_DICT_PATH` (M) を開く。起動の前の S/L の選択は保存されない。

## 切替 (`fep_store_switch`、KAPI `ime_switch_dict`)

`ime_switch_dict(0|1|2)` が S・M・L を選ぶ (`ime_dict_api.inc`)。それ以外は -1。替わるのは system 接続 (`fep_m.db` など) だけで、`kkc.dic` を読み込んだ後の変換の候補は変わらない。

1. どちらかの接続が隔離されていれば `BUSY` (再起動の案内)。
2. **今と同じパスなら probe せず `fep_conn_ready` だけ返す。** 開いている inode を新しい接続で開くと VFS の同一 inode の排他で失敗するため。
3. 切替先を `fep_meta_probe` で検査する。この間、system・user と probe の 3 本の常駐 group が同時にある。`OS32_SQLITE_RESIDENT_GROUPS` が 3 なのはこのため。
4. 切替先の `mem_reserve_kb` が `boot_reserve_kb` を超えたら `AGAIN`。今の辞書はそのまま。予約はここで増やさない。
5. 旧 system を閉じて新しい辞書を開く。開けなければ旧パスで開き直す。それも失敗したら「dictionary unavailable; restart required」。学習データは残す。
6. `dict_id` か品詞の版が変わったら学習接続を閉じて開き直す (`fep_user_open` が不一致を検出して学習を止める)。

## 検索の合成 (`fep_store_search`)

辞書の側は、読み込み後の段階 1・2 では `kkc.dic`、ほかは system 接続から取る ([単文節の検索](ime_store.md#単文節の検索))。以下の「辞書」はその時に引いている方。

- 読みの長さによらず完全一致で学習と辞書から各 32 件まで引く。見つからなければ入力側で末尾を 1 字ずつ縮める。「とうき」から「とうきょう」の語は出さない。
- 学習は直近の確定順、同時刻は頻度降順、同頻度は表記昇順。残りを辞書の cost 昇順、同点は表記昇順で埋める。
- NULL と表記の重複を除き最大 32 件。両表とも読みと表記の組は一意なので続き読みは不要。

## 候補の次の入力

候補を確定し、a〜z は次のローマ字入力にする。残りかながなければ記号はローマ字変換表を通して確定列に足す。残りがあれば通常入力に渡す。空の入力欄の数字はすぐ確定する。
CUI と WM とも「kyou Space ha Enter」で「今日は」、「kyou Space .」で「今日。」が出る。確定列を先に渡し、次の打鍵を失わない。

## 検索結果の保持

- SQLite の TEXT のポインタは次の step・reset で失効するため、表記の比較に使う文字列は全長を保持し、表示欄に合わせて切り詰める。
- 非短縮の罰則: cost が非負で、表記の byte 長が読み以上なら `IME_NONSHORTENING_COST_PENALTY` (300) を足す。
- 学習側が途中で失敗したら、合成の結果を全部捨て、辞書だけで検索し直す。`kkc.dic` の読み取りの失敗は、合成の前に system へ替える。system の I/O 失敗は system を回復してから 1 回やり直す。

## 回復 (`store_recover`)

- 接続ごとに行う。学習の障害で system を閉じない。
- 開き直すのは FD の失効 (`STALE`) か、初回の I/O 失敗 (`io_retried` が 0) のときだけ。
- 開き直す前に `<path>-journal` を見る。空でないジャーナルが残っていればその接続を止める (ホットジャーナルを別の inode で開かない)。
- system を開き直して辞書の ID・品詞の版が変わっていたら、学習接続も検査し直す。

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

- `on=1`: 今の辞書と学習のパスと入力モードを保存し、IME を OFF にして両接続を閉じる。
- `on=0`: 保存したパスで `fep_store_open` し、モードを戻す。辞書が大きくなっていれば `AGAIN` で FEP を止めたままにする。
- 使用中の辞書のファイルは差し替えない。更新は「選んでいない辞書を更新 → 切替 → 元の辞書を更新」か、この停止の間に行う。

## core との境目

- 起動後、core は `ime_boot_connections()` (`fep_body.c`、実体は `fep_store_live_connections`) で常駐の接続数 (学習ありで 2、なしで 1) を受け取り、`os32_sqlite_outer_boot_check(live, reserve)` に渡す。閉じ損ねた group も数える。
- 予算の状態の持ち主は core と SQLite。`boot_reserve_kb` は参照用の写し。

## 落とし穴

- 製品の SQLite は `CAST` を省いて組む (`lib/sqlite3/os32_sqlite_config.h` の `SQLITE_OMIT_CAST`)。FEP とゲストの SQL に `CAST` を書かない。
- 同じ辞書を選び直すと probe が排他に当たる (上の切替の 2 で避けている)。
- 予約の照合の位置を動かすと、起動の経路 (`fep_store_open`) と切替の経路の両方に効く。直したら起動の試験 (`sqlite-module-proto-host`・`fep-core-boot`) も回す。

## 検査

- `fep-store-search` (`test_fep_store_search.py (旧版 bfa4904873f8)`): 合成の順・同点・打ち切り・学習の失敗で system だけに戻ること・学習の有無で接続数が 1/2。
- `fep-boundary-host` (`test_fep_boundary.py (旧版 d3104d219a4c)`): 製品の入口が store を使うこと、切替・起動の失敗の扱い。
- `fep-meta` (`test_fep_meta.py (旧版 2eca3ea1b8a5)`): 実物の SQLite で probe・切替・旧形式・未来版。
- `fep-budget-host`・`fep-worst-load-host`・`fep-standard-host` (`旧検査登録`): 2 接続と probe の最大の使用量が予約に収まること。
- `hsync-fep-host` (`test_hsync_fep.py (旧版 358108dc9614)`): 停止と再開を hsync から。
- ゲスト: `userland/diag/fep_meta_test.c` (S→L→S で学習の頻度が残る、予約を超える切替で今の辞書が残る、ID・品詞の不一致で学習が止まり変換は続く)。

連文節の[読み込み](ime_kkc.md)と[操作・学習](ime_bunsetsu.md)も参照。
