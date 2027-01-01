# IDE の転送モード

検出時に `sys/dev/ata/ide_mode.inc` が IDENTIFY 語 53 bit 1 を確認し、
語 49 bit 8 があれば語 63 から MWDMA、
語 53 bit 2 もあれば語 88 から UDMA を選ぶ。語 93 の上位 3 bit が
011 の場合だけ UDMA3 以上を許す。制御器の上限内で UDMA を優先する。

両 unit の検出後、SET MULTIPLE に続けて SET FEATURES (03h) で DMA のモードを渡す。
拒否されたら DMA を使わない。PIO のモードと timing は起動時のまま変えない
(PIO には CRC が無く、書きの誤りに気付けない)。公開 IDENTIFY は設定を変えない。
[PowerMac](../../../ppc/ata.md) では選択のたびに unit の timing を書く。
PC-98 は上限が −1。
