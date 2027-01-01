# atapi_pio.inc — ATAPI の 16bit ワード転送

> 状態: **現行 (2027-01-01)**

CDB の送出と、DRQ ごとのデータ転送を受け持つ内部実装。
`atapi_pio_send_cdb` は 12 バイトを little-endian の 6 ワードで送る。
`atapi_pio_read` は受信語を消費し、有効バイト数を加えた終端を返す。
バスのストリーム転送がバイト順を保つ。

偶数長かつ全体が受信バッファ内なら、非整列可の `ide_unaligned_word` で格納する。PowerMac は `ide_bus_data_read` に語数を渡す。
それ以外はバイトごとに応答・受信範囲を見て格納する。奇数 DRQ の上位端数と
受信容量外は読み捨て、装置が渡した有効バイト数には含める。

## 落とし穴

待ち・reset・ステータス・診断・actual・DRQ 後 settle は
`atapi.c` の責務。
CDB はバスの書き込み口で送り、READ(10) の DMA は `atapi.c` が扱う。
[PIO 試験](../../tools/tests/cd_read_host_pio.md) は L2 と同じ語列・境界を確認する。
