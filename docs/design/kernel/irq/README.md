# kernel/irq/ — 設計
> 状態: **現行 (2026-11-07)** — 出所: DEP_DIR_B_DESIGN・DEP_DIR_D1_DESIGN (D1 で移した)
ソース: `kernel/irq/`

### irq_math

- スプリアス処理は現行 `irq_eoi_plan` のまま。IRQ7/15 の新たな判定、EOI 統合、I/O wait の追加はしない。

容量は選択先 `platform_irq_limits.h`、PC98 は16線/動的10線。controller の口は `sys/include/platform_irq.h` で、操作は IF=0。
`platform_irq_claim` は成功 1、知らない token・不正な出力は負で出力を変えない。`deliver` が 1 の時だけ配り、`needs_finish` が 1 の時だけ `platform_irq_complete` を 1 回呼ぶ。偽の割り込みの見分けと EOI は機種の後端が持ち、共通は PIC・OpenPIC を知らない。

## 索引

- [sys/kern/irq/irq.c](irq.md)
- [sys/kern/irq/tick.c](tick.md)
