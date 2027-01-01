# IDE の DMA 読み取り

`sys/dev/ata/ide_dma.inc` は [モード設定](ide_mode.md) 済みの LBA28・512 B 媒体を
最大 128 セクタずつ READ DMA (C8h) で読む。割り込みは禁止したまま
DBDMA の ACTIVE 解除を待ち、その間は ATA レジスタを読まない。
ATA の完了確認後にチャネルを止め、ACTIVE と FLUSH が消え、DEAD が無ければ
共用の踏み台から呼び手へ一括で写す。

失敗時も停止を通り、そのドライブの DMA を切って [PIO](ide_pio.md) で同じ要求を再試行する。
SRST では同じ系統の両 unit の DMA を切る。書込みと ATAPI は PIO。
