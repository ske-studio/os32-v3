# IDE の DMA の読み書き

`sys/dev/ata/ide_dma.inc` は [モード設定](ide_mode.md) 済みの LBA28・512 B 媒体を
最大 128 セクタずつ READ DMA (C8h) と WRITE DMA (CAh) で読み書きする。割り込みは使わない。
踏み台と DBDMA の命令は ATA の命令より先に用意する。
DBDMA の ACTIVE 解除を待ち、その間は ATA レジスタを読まない。
ATA の完了確認後にチャネルを止め、ACTIVE と FLUSH が消え、DEAD が無ければ成功とする。
読みは共用の踏み台から呼び手へ、書きは命令の前に呼び手から踏み台へ、一括で写す。
踏み台を通す理由 (U210): 呼び手の置き場は物理の連続も 32 B の整列も決まっていない。
整列した頁を DBDMA の命令の列で直に渡す形は、まだ作っていない。

失敗時も停止を通り、そのドライブの DMA を切って [PIO](ide_pio.md) で同じ要求を再試行する。
SRST では同じ系統の両 unit の DMA を切る。ATAPI は PIO。FLUSH CACHE の所は向きに依らず同じ。
