# IDE の DMA の読み書き

`sys/dev/ata/ide_dma.inc` は [モード設定](ide_mode.md) 済みの LBA28・512 B 媒体を
最大 128 セクタずつ READ DMA (C8h) と WRITE DMA (CAh) で読み書きする。割り込みは使わない。
行き先と DBDMA の命令は ATA の命令より先に用意する。
DBDMA の ACTIVE 解除を待ち、その間は ATA レジスタを読まない。
ATA の完了確認後にチャネルを止め、ACTIVE と FLUSH が消え、DEAD が無ければ成功とする。
転送先の置き場は `ide_bus_dma_prepare` が決め、[ATAPI](atapi.md) の読みと共用する。呼び手の置き場が 4 B に揃い、
全部の頁の物理番地が引ければ、頁ごとに DBDMA へ直に渡す。ほかは共用の踏み台 64 KiB を通し、
書きは命令の前に、読みは成功して止めた後に、一括で写す。

失敗時も停止を通り、そのドライブの DMA を切って [PIO](ide_pio.md) で同じ要求を再試行する。
SRST では同じ系統の両 unit の DMA を切る。FLUSH CACHE の所は向きに依らず同じ。
