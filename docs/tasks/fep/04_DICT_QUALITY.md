# [P4] 辞書品質向上

> 上位: [`00_INDEX.md`](00_INDEX.md)
> 優先度: **中** ／ 依存: P3。§1・§2 は計画。実装状況は [索引の P4 行](00_INDEX.md#フェーズ別ドキュメント) を参照。

「辞書品質向上」。ランタイム (SQLite) とビルド時 (Python) の両面。

---

## 1. PRAGMA 最適化 (ランタイム)

確定時の学習 UPSERT (`fep_store_learn`) のラグを削減する。
`fep_user_open()` で DB オープン直後に PRAGMA を発行:

```c
/* fep_user_open() 内、prepare 前に追加 */
sqlite3_exec(db, "PRAGMA synchronous=OFF;", 0, 0, 0);
sqlite3_exec(db, "PRAGMA journal_mode=MEMORY;", 0, 0, 0);
sqlite3_exec(db, "PRAGMA temp_store=MEMORY;", 0, 0, 0);
sqlite3_exec(db, "PRAGMA cache_size=-256;", 0, 0, 0);  /* 256KB */
```

| PRAGMA | 効果 | リスク |
|--------|------|--------|
| `synchronous=OFF` | fsync 省略で書込即返り | クラッシュ時に直近学習が失われる |
| `journal_mode=MEMORY` | ロールバックジャーナルを RAM に | 書込中クラッシュで DB 破損可能性 |
| `cache_size` | ページキャッシュ拡大で検索高速化 | MEMSYS5 圧迫 (要計測) |

> **トレードオフ判断:** 学習辞書は「失っても再学習で回復する」性質なので
> `synchronous=OFF` の損失リスクは許容範囲。ただし `journal_mode=MEMORY` の
> DB 破損リスクは重い。**まず `synchronous=NORMAL` + `journal_mode=MEMORY` を
> 試し**、ラグが残るなら `OFF` に下げる段階導入とする。
> `cache_size` は MEMSYS5 の空き ([`00_INDEX.md` §0](00_INDEX.md#0-設計の前提条件)) を `mem_stat` で確認してから設定。

---

## 2. 頻度データ取り込みの案

外部の頻度表を使う場合は許諾と出所を確認し、[辞書生成](../../design/tools/kkc_build.md) のコストと候補順への影響を評価する。B8b では変更しない。

## 3. 辞書の種類

B8b で M に一本化した。S/L の配備と切り替えは終了。

## 4. 学習辞書の永続化検証

回帰テスト項目として明文化:
1. 数語を変換確定 (学習発生)。
2. NP21/W を**ソフトリセットせず再起動** (電源 off→on 相当)。
3. ext2 上の `/etc/fep_user.db` の `dict_user` が保持されていること。
4. 同じ読みで再変換し、学習候補が最優先に来ること。

`synchronous=OFF` 採用時は「正常 `ime off` / シャットダウン経由なら保持」を保証する。
→ シャットダウンシーケンス (`sys_shutdown` 等) で `ime_dict_flush()` (新規、
`PRAGMA wal_checkpoint` 相当 or `sqlite3_db_cacheflush`) を呼ぶフックを検討。

---

学習 DB の設定を変える場合は永続化と確定の待ちを確認する。辞書の順は `kkc_exact_same` で確認する。
