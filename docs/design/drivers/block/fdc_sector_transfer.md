# sys/dev/block/fdc_sector_transfer.inc — 単発読取りとトラック内書込み

> 状態: **現行 (2026-11-01)**

`fdc_transfer_sector_geom` は単発 READ とトラック内 WRITE のシーク、DMA 設定、
[コマンド送出](fdc_command.md)、IRQ 待ち、リザルト回収、再試行を共通化する。
公開入口は `fdc_transfer.inc` に残し、read の出力と write の const 入力を別々に渡す。
トラック内まとめ読みはこの骨格を使わない。

## WRITE DATA の範囲と DMA

メーカー資料は NEC µPD765A の WRITE DATA と µPD8237A の Terminal Count (TC)。
手本は FreeBSD の `sys/dev/fdc/fdc.c` (BSD-3-Clause、依頼添付の写しの行番号)。
893–908 行でシリンダ内の残りと要求残量から転送長を決め、959–968 行でそのバイト数を
ISA DMA に設定する。1019–1032 行の `NE7CMD_WRITE` は MFM・MT を指定し、
ヘッドとドライブ、C/H/R/N、EOT (トラックの総セクタ数)、GPL、DTL の順で送る。
要求が短ければ DMA が指定長に達した所で TC が立つ。

OS32 はヘッドが変わる前に要求を切り、MT を 0 にする。18 × 512 B または
8 × 1,024 B が既存の DMA 窓 9,216 B に収まり、次の面へ転送が進まない。
途中で終わる要求も EOT を `sect + count - 1`、DMA 長を `count × bps` とし、
TC と命令の終端を同じセクタに揃える。要求外のセクタの読取りや書戻しは行わない。
IRQ の上限はまとめ読みと同じ `fdc_rw_timeout_ticks` でセクタ数から求める。

## 結果と回復

- read は成功時だけ出力へコピーする。
- write は一つの範囲ごとに世代を進め、DMA への事前コピーを再試行の前に 1 回行う。
  失敗しても世代を戻さない。
- 送信途中の失敗・IRQ 待ち・短いリザルトは従来どおり再試行する。
  次の試行の前に回復し、DMA とリザルトの診断状態を消す。
- SEEK の NR は DMA 設定前に打ち切る。リザルトの NR は DMA を閉じ、回復前に打ち切る。
- write の NW は NR より先に見て DMA を閉じ、`FDC_RC_WRITE_PROTECTED` を返す。
- 最終失敗時は開いた DMA を中止し、既知シリンダを捨て、最後の試行を 1 行で報告する。

[Device の試験](fdc_track.md#device-の登録と-fatfs-の転送) で WRITE DATA の列と DMA 長を照合する。
