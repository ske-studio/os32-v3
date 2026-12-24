# PCI の IRQ を機器の種類で振り直す (共通の層と PC-98・PowerMac G4 の backend)

> 状態: **計画 (2026-12-25、PC-98 では作らない)** — 小さい形で設計したが、今の Ra266 と §2 の 5 つの構成のどれでも BIOS が線を分けていて、書き換える物が無い (DECISIONS U133)。割り振りの考え方は PC/AT の資料集 [04 章](../../pcat/04-pci-irq.md) へ移した。線が重なる構成が出た時に見直す。2026-11-09 の大きい設計は [PCI_IRQ_ROUTE_DESIGN](../../decisions/realhw/PCI_IRQ_ROUTE_DESIGN.md)。

## 0. ユーザー決定 (原文)
- 2026-11-09 (実機ノート経由):「デバイスの種類で IRQ を振り直す実装があったほうが良い」
- 2026-11-09「振り直す動作の基準はあくまで現代の人間が迷わない割り振りで、このような実装の曖昧さを現代基準で抽象化します」
- 2026-11-09「実装検証段階では色々なデバイスで組み合わせを試しましょう」
- 2026-11-09「これは、PowerPCでも効いてくる部分だと思っているのですが」

## 1. 詳細設計 (確定) の要約
全文は [PCI_IRQ_ROUTE_DESIGN](../../decisions/realhw/PCI_IRQ_ROUTE_DESIGN.md)。
- 根拠: Ra266 の 0:6.0 (NEC 1033:002c) の 0x60〜0x63 = PIRQ0〜3 → IRQ の表 (bit7 = 繋がない)。資料は Xa の 1033:0001 なので、書いた値が効くかは実機で確かめる。
- 層: 共通 (機器ごとの登録 `pci_irq_settle`・`pci_irq_attach`/`detach`・割り当ての一覧・種類ごとの方針) / backend (PC-98 = 0:6.0 の表と 8259、G4 = 起動の早い段で OF の木から表を作り MPIC を操作、読むだけ)。
- 段 1〜10 (共通・PC-98・lspci・82557・GeForce・dispatch の計数) は本線、段 P (G4 の backend) は os32powerpc。
- PM 決定: 候補の線は BIOS が使った {3,5,6} から / 挿し場所は決めず構成の表で受入 / 止め口は起動設定 `pci_irq_route=0` / G4 は初版は同じ優先度。
- 受入は構成の表 (HighPoint+GeForce・USB+GeForce の 2 通りの並び・USB と HighPoint の差し替え) を実機で。抜き差しはユーザー、採取は実機ノート。

## 2. 実機の組み合わせの記録 (2026-11-10、Ra266、事実だけ)
記録の全体は `~/os32-tmp/run/pci-combos/COMBOS.md`、証拠はノートの `~/os32-tmp/evidence/2026-11-10/`。0:6.0 の 0x60〜0x63 (PIRQ0〜3) は BIOS が書いた値。
| 0:12.x | 0:13.x | 0x60〜0x63 | IRQ の共有 | 結果 |
|---|---|---|---|---|
| HighPoint irq5 | GeForce irq6 | 05 06 80 03 | なし | 正常 (基準) |
| USB (OHCI irq5・OHCI irq6・EHCI irq10) | GeForce irq6 | 05 06 0a 03 | 0:12.1 と GeForce が 6、EHCI と CS4231 が 10 | 起動・GUI 正常 (USB のドライバは無い) |
| GeForce irq5 | USB (OHCI irq6・OHCI irq10・EHCI irq3) | 05 06 0a 03 | 0:13.1 と CS4231 が 10、EHCI と 82557 が 3 | 起動・GUI 正常 |
| GeForce irq5 | SCSI 1000:000f irq6 | 05 06 80 03 | なし | 起動・GUI 正常 (BAR の測定の後の dd1ddae。前の 53f95dd では GeForce が資源の検査で降りた) |
