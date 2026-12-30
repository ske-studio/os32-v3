# sys/dev/block/fdc_command.inc — トラック内転送のコマンド送出

> 状態: **現行 (2026-11-01)**

`fdc_send_sector_command` はREAD/WRITE DATA の IRQ フラグを消し、
opcode、HD/drive、C/H/R/N、EOT、GPL、DTL を従来の順で送る。
EOT は R + count − 1 とし、最初の送信失敗で負を返す。
DMA 設定、IRQ 待ち、リザルト判定、回復は呼出し元が行う。
