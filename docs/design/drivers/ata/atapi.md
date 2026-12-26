# atapi.c — ATAPI PACKET と待ち・回復

> 状態: **現行 (2026-10-31)**

装置選択、PACKET の受付待ち、DRQ ごとの状態確認、転送後 settle、完了確認を
本体に置く。ワード転送だけ [atapi_pio.inc](atapi_pio.md) に委譲する。
`actual` は成功時に有効バイト数を返し、途中エラーでは入口の 0 を維持する。
診断値はエラー時点の status/error/受信済み長を保持する。

SRST 発行前に `ide_multiple_reset_bank(1)` で同バンクの HDD 2台を失効させる。
SRST の失敗時も無効のままとし、次の HDD 要求で再設定する。
ATAPI 単体 DEVICE RESET は HDD の設定へ触れない。

両機種とも装置は `/boot/atapi.mod` (番号 20)、ISO9660 は常駐。
PowerMac は CD のバンクが有効な時に、CD・HDD・網のどの起動でも部品を読む (`pm_cd_boot`)。
初期化に成功すると常駐側が CD を登録する。部品が無くてもシェルへ進む。

## 落とし穴

L2 の短い待ち 20 回×10µs、以後 100µs、SRST 保持・回復待ちを維持する。
D5a では待ち・reset の条件や位置を変更しない。
READ(10) は最大 `ATAPI_READ_MAX_SECTORS` ごと、複数読み失敗時は既存どおり
必要な範囲を単セクタで再試行する。媒体なしやタイムアウトでは再試行しない。
ISO 側はその失敗結果を受けて必要セクタを
再取得する場合がある。媒体世代は既存の UNIT ATTENTION / NOT READY 規則で進める。

## CD 交換直後の読み出し

物理 CD の open・stat・一覧の開始時に TEST UNIT READY を出す。
TEST UNIT READY または READ(10) が UNIT ATTENTION または NOT READY を返したときは、REQUEST SENSE
で原因を確かめる。UNIT ATTENTION と最初の 3Ah (媒体なし) では TEST UNIT READY
を直ちに出す。3Ah が続けば媒体なしを返す。NOT READY の 04h/xx は 250ms 後に
TEST UNIT READY を出す。開始指示を要する 04h/02h では直ちに失敗を返す。
準備確認が通ったら READ(10) を再発行する。
TEST UNIT READY は最大 20 回で、ポーリング間隔の合計は最大 5 秒。各 PACKET
の転送には既存のコマンドタイムアウトが適用される。その他の NOT READY は
待たずに失敗を返す。
[SFF-8020i の TEST UNIT READY](https://www.jmargolin.com/project/SFF8020i.pdf#page=213)、
[T10 の ASC/ASCQ 一覧](https://www.t10.org/lists/asc-num.htm)を参照。

ISO9660 の PVD 読み出しが成功し、その間に ATAPI の媒体世代が進んだ場合、
初回 mount は新しい世代で PVD を読み直してから公開する。ATAPI の準備確認を
含む読み出しが失敗した場合はそのエラーで mount を終了する。
