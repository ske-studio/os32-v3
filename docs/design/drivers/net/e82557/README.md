# drivers/net/e82557/README — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_A_DESIGN (D1 で移した)
ソース: `sys/dev/net/e82557/` (常駐の受け口 `e82557_module.c`、部品 `/boot/e82557.mod` の体 `e82557_body.c`)

### e82557_module

- 受信 credit は `e82557_rx_free()` が既着を調べて返す空き RFD 数 (最大 23) × 1518 バイト。DMA は従来どおり 19 枠と 4 枠に分ける。

- PC-98 の kdebug は win の時だけ /var、/var/log を順に用意し、既存ならそのまま使う。/var/log/lan.log は win から各段階を記録・同期し、次の win で記録を始め直す。

- 起動の `e82557_boot()` が、常駐の表 1 行 (8086:1229) を `pci_bind_all` に渡す。一致した時だけ `pc98_e82557_probe` が走り、`E82557=0` なら断り、そうでなければ部品を読む。DMA の池が無い時は `e82557_boot()` を呼ばず、`e82557_pci_bind_fallback()` が空の表で結線だけ済ませる。
- `pc98_e82557_probe` の順は、`tick_register` → `nic_module_load` (部品の読み込みと `attach`) → `nic_slot_publish` → `net_start`。最後に `[e82557] module rc=… pair=…` で結果を出し、次の行に `[e82557] tick=…` を出す。
- 部品は `struct NicDriver` (sys/include/nic_driver_contract.h) を返す。常駐の表から部品の中の番地を直接指さず、`struct nic_slot` (sys/net/nic_module.h) を通して呼ぶ。
- `attach` が `NIC_NONE` を返せば参照を外して部品のページを返し、`NIC_QUARANTINED` なら参照を残して隔離する (`sys/net/nic_module.c` の `nic_start`)。

| ファイル | 登録 |
|---|---|
| `sys/dev/net/e82557/e82557_module.c` | tick は `pc98_e82557_probe()` の中、部品を読む前に常駐の `e82557_tick_entry` を登録 |

- tick の登録に失敗したら部品を読まずに `PCI_PROBE_DECLINE` を返す。

設計は [NIC_MODULES_DESIGN](../../../../decisions/network/NIC_MODULES_DESIGN.md)。
