# sys/dev/block/fat_diskio.c — FatFs のディスク I/O

> 状態: **現行 (2026-10-31)**

FatFs のディスク操作を FDD と HDD のドライバへ渡す。
FDD では媒体ジオメトリを取得してアクセスする。

## 連続する直接書込み

`ff_write_file` は `f_write` の直前から `f_close` の直後まで、入力範囲、ドライブ、
論理セクタ長をディスク側に渡す。常駐 FAT と FatX は `sys/fs/fat/fat_write_run.inc` を
それぞれ取り込む。保留の記録は呼出し側のスタックに置く。loop の裏が同じ FatX なら、
内側の書込みを閉じてから外側の範囲へ戻す。FD・IDE・USB・loop に同じ判定が働き、SASI の 256 B 換算は
結合後も装置側で 2 刻みにする。

`disk_write` は全体が入力範囲に収まる要求だけを保留する。ドライブが同じで
入力番地と LBA が両方続く間だけセクタ数を伸ばす。FatFs の窓から来る FAT・
ディレクトリ・端の半端は、その前までを出してから直ちに書く。
入力をコピーせず、起動ログなど範囲外の書込みはその場で完了する。

続かない書込み、読取り、`CTRL_SYNC` では先に保留分を出す。
失敗時はその呼出しへエラーを返し、後続の転送を止める。成功した書きは `f_close` の
`CTRL_SYNC` で出し切る。`f_write` が途中で失敗して同期が省かれた時の残りは、
範囲の解除で捨てる。

## 落とし穴

- **FDD のジオメトリ**: 2HD 固定のセクタ長や SPT で変換すると 1.44MB 媒体の位置がずれる。
  読込み側もドライバの `fdc_get_geom` を使う (`sys/dev/block/fat_diskio.c`, `sys/dev/block/fat_diskio.c`)。
  セクタサイズ取得や書込みも同じ媒体情報と揃える。媒体変更時は両形式で確認する。
  関連するホスト試験は `test_fdc_track.py (旧版 1f253a73fa6c)`。

## 内部設計と契約 (D1)

- `sys/dev/block/fat_diskio.c` のget_fattimeはclock_service.hを読み、ClockDateへ `clock_read_date(&t)`、年は `t.year` を使う。自前pivot補正を除き、DOS_YEAR_BASE=1980の減算・ビット詰め・秒/2・読出し1回を維持する。
