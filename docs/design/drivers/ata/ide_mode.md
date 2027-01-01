# IDE の転送モード

検出時に `sys/dev/ata/ide_mode.inc` が IDENTIFY 語 53 bit 1 を確認し、
語 64 から PIO3/4、語 49 bit 8 があれば語 63 から MWDMA、
語 53 bit 2 もあれば語 88 から UDMA を選ぶ。語 93 の上位 3 bit が
011 の場合だけ UDMA3 以上を許す。制御器の上限内で UDMA を優先する。

両 unit の検出後、SET MULTIPLE に続けて SET FEATURES (03h) を PIO、DMA の順に出す。
拒否された種類は設定しない。公開 IDENTIFY は設定を変えない。
[PowerMac](../../../ppc/ata.md) では選択のたびに unit の timing を書く。
光学と同じ系統は起動時の PIO 欄を保つ。PC-98 は全種類の上限が −1。
