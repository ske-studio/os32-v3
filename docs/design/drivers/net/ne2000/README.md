# drivers/net/ne2000/README — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_D1_DESIGN (D1 で移した)
ソース: `sys/dev/net/ne2000/` (常駐の受け口 `lgy98_module.c`、部品 `/boot/lgy98.mod` の体 `lgy98_body.c`)

### ne2000

- 部品の中に在り、tick は登録しない (登録は常駐の `lgy98_module.c`)。
- ne2k_init は既存の NE2K_ERR_* のうち初期化失敗の値を返す。

### lgy98

- 受信 credit は ring の空きページ数 (16/32 KiB で最大 57/121) と RXQ の空き枠数 (最大 23) × 6 の小さい方に、1 ページの 256 バイトを掛けて返す。

| ファイル | 登録 |
|---|---|
| `sys/dev/net/ne2000/lgy98_module.c` | `lgy98_boot()` の中、部品を読む前に常駐の `lgy98_tick_entry` を登録。失敗なら部品を読まない |

- 82557 が動いていない時だけ、`sys/platform/pc98/boot.c` の `pc98_boot_nic_legacy` が `lgy98_boot()` を呼ぶ。`CONFIG_LGY98_BASE` が 0 (`make kernel-nolgy98`) なら読まない。
- カードが無い時は体の `lgy98_attach()` が IRQ・BH を外し、失敗の行を出して `NIC_NONE` を返す。部品のページは返る。
- 設計は [NIC_MODULES_DESIGN](../../../../decisions/network/NIC_MODULES_DESIGN.md)。
