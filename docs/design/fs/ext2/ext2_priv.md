# sys/fs/ext2/ext2_priv.h — 内部宣言と読取・書込保持

> 状態: **現行 (2026-10-31)**

範囲 I/O の上限は読み 64、書き 128 セクタ。復号した inode 1 件は ctx と番号で照合する。
間接表 3 枚・端数データ 1 枚は 1 KiB の HD 間で共有し、1 KiB の loop は使わない。
4 KiB の HD と loop はそれぞれ私有する。[配置と作業域](../../../decisions/fs/EXT2_FEATURES_DESIGN.md) に従う。

`ext2_reset_mount_cache(ctx)` は inode とその mount が使う枠の valid を消す。
`ext2_read_cache_reset()` は mount 入口と format 時に共有枠を無効にする。
全枠の照合・登録は mounted かつ fs_error なしの場合に限る。

- [生 I/O](ext2_super_block_io.md) の全書込みは Device 発行前に全失効する。
  第 2 セクタだけ失敗しても、旧枠を hit しない。inode、表、データ、日時、
  truncate、unlink／再利用、rename、format の変更を同じ口で扱う。
- 生の読取失敗（範囲／sector を含む）と `ext2_fs_error()` 入口も全失効する。
  エラー通知内の superblock 書込みには追加のフックを置かない。
- mount 入口は早期失敗より前、unmount は sync 後かつ ctx 解放より前に全失効する。
  sync 失敗でも行う。ctx の同一アドレス再利用へ持ち越さない。

mount 中の無通知媒体交換や ext2 外の直書きは検知しない。
媒体交換は unmount→交換→mount の運用に従う。

## D6 の共有契約

実体と既存 write の接続は [batch](ext2_file_write_batch.md) が所有する。
管理欄とブロック本体を分け、開始と破棄では管理欄だけを初期化する。

`Ext2WriteWork` は同期 write 1 回につき `(ctx, ino)` 1 組が所有する固定領域。
1 KiB の HD は batch の静的領域 `ext2_shared_work` を使う。loop は backing ファイルの書込みで別の ext2 に同期的に再入するため、mount ごとに専用の領域を確保し、umount で解放する。create の inode 予約前は
`ino == EXT2_WRITE_NEW_INO` (0)。D1 とは別配列で、D1 reset は D6 を捨てない。
begin は D1 を全失効し、begin/finish/abort は D6 の全 valid を落とす。
inode・ディレクトリ・データの scratch は各 Ext2Ctx に置く。loop の端数読取と間接表読取も自分の scratch を使い、backing 側の D1 キャッシュへの転送先と分ける。

保持する型は群番号付きのブロック bitmap 4 枠、inode bitmap 1 枚、間接表 6 枚 (上位 1、葉 5)、
生 inode 表 1 枚とデコード値・窓開始値、予約/進捗 70 件、inode 予約 1 件。
表の slot 0 は上位、slot 1〜5 は単間接/下位。表または bitmap の枠が足りなければ
`EXT2_WRITE_AGAIN` で予約を区切り、書けた窓を確定して続ける。
inode bitmap の群は `inode_reservation.group`、表のキーは `physical`。
各 valid は所有者が一致する間だけ有効。生 inode 表の隣接 inode・未知欄を保つ。
製品の ILP32 配置は `STATIC_ASSERT` で記録 16B と作業領域 40KiB 以下を固定する。
既存 native host 模型の LP64 の u32 では、この配置検査を適用しない。

窓は最大 `EXT2_WRITE_WINDOW_BLOCKS` (64) data 件、表予約は最大 6 件。
data 記録は `record[0..data_count)`、表記録は `record[64..64+table_count)`。
記録は logical/physical、親の物理番号、項目 index、種別、状態を持つ。
親 0 は inode.block、他は保持する LE32 表。追加は既存の 0 項目だけに限る。
NEW は当窓の予約、DATA_DONE は要求全体の成功、BITMAP_DONE は媒体の bit 確定、
LINKED は RAM の親への追加を表す。閉じた窓の書込み済み予約は取消対象にしない。

| 担当 | 口と受渡し |
|---|---|
| bitmap | reserve/reserve_inode は現行探索順で RAM だけに予約。cancel は未確定の新規 bit だけを RAM で取消。commit は各 bitmap 書込み成功後だけ空き数を減らし meta_touch |
| bmap | get は未割当 0 と IO を分離。set は必要な全 0 表を予約し追加位置を記録。trim は data_done 以後と不要な新規表を取消。commit は dirty な下位→上位だけ排出 |
| inode | load は生表を一度読み initial があれば create の初期値を採用。commit は対象欄だけ encode |
| batch | begin/map/reserve/data_done/commit_window/finish/abort が上記をまとめる |

begin の initial は既存なら NULL、create なら初期 inode。create は名前の存在確認後、
全置換は既存 truncate 成功後に begin する。reserve は logical 昇順で既存/新規の
data 記録を追加し、そのポインタを返す。map は検索のみで窓へ追加しない。
data_done(n) は成功 prefix を n 件前進させる。失敗した範囲要求は全件未計上。
段 2 はこの記録列を使い、buf の連続性と物理番号 +1 を満たす完全なブロックを
最大 128 セクタで切る。データの大きなコピーや次窓の先読みは追加しない。

stream は枠が足りる間、窓末で記録を消し dirty 枠を次窓に保持する。
commit_window は未完了 suffix を trim し、data 成功→bitmap→下位表→上位表→
inode の順で公開。create/全置換はdefer_inodeにより最終finishまでinodeを保留する。clean 枠は次窓へ保持し、窓開始 inode と件数を更新する。
finish は残りの窓/inode を排出して閉じ、従来の sync は呼び手が完了する。
create は finish→既存 add_entry→sync、stream の短い正値は対応する inode と
sync の成功後だけ返す。inode/sync IO では過去の窓が成功していても IO を返す。
metadata IO は既存口の fs_error に従い以後の通常書込みを止め、abort する。
data IO は fs_error を立てず、成功 prefix だけを commit する。

abort は I/O をせず全保持を捨てる。公開不明の bit/参照を逆書込み・再利用しない。
create の data 失敗では既存の ext2_create_abort_unwritten→ext2_release_blocks
より先に abort し、返した bit を保持 bitmap が再度立てる経路を作らない。
