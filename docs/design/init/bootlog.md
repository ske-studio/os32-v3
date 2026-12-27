# sys/kern/init/bootlog.c — 起動ログの収集と保存

> 状態: **現行 (2026-10-31)**

起動中の文字出力を保持し、ヘッダと末尾を付ける。
ext2 または FAT に保存し、前回の世代を残す。

`bootlog_mirror_start` は `bootlog_text` の本文だけを `port_putchar` で送り、以後の端末出力を直列に写す。
PC-98 は BOOTSERIAL=1 で直列を初期化した後、PowerMac は ESCC の登録成功時に始める。
PowerMac はシェルに渡す時に BOOTSERIAL=1 以外なら写しを止める。以降も rshell 中は写す。
非常用の直書きは起動ログにも LAN にも入らず、ESCC のない G4 には出ない。

PowerMac の LAN は `bootlog_text` で保存用の本文を先頭から最大 256 バイトずつ読む。ヘッダと末尾、収集終了後の診断は送らない。ホストの世代が変わると先頭に戻る。同じ世代では 200 または 4xx で位置と連番を進め、4xx は失った件数とバイト数に加える。LOG の破棄バイト数には溜めのあふれも含む。

## 落とし穴

- **保存途中のログ**: 容量を超えると後ろが捨てられ、`dropped` が増える (`sys/kern/init/bootlog.c`, `sys/kern/init/bootlog.c`)。
  前の一時ファイルを消し、今回分の完全な書込みを確認してから旧ログを回し、新しいログを公開する (`sys/kern/init/bootlog.c` の `bootlog_save_with()`, `sys/kern/init/bootlog.c` の `bootlog_save_with()`, `sys/kern/init/bootlog.c` の `bootlog_save_with()`, `sys/kern/init/bootlog.c` の `bootlog_save_with()`)。
  旧ログが無い場合は旧世代を残す。`boot.new` の残存だけでは完全な書込みを保証しない。
  ヘッダの Commit・Image CRC と `ver` を照合する。回帰は `test_bootlog.py (旧版 389fac4a955a)`。
