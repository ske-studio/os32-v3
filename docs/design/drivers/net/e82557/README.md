# drivers/net/e82557/README — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_A_DESIGN (D1 で移した)
ソース: `drivers/net/e82557/README`

### lan_module

- 受信 credit は `e82557_rx_free()` が既着を調べて返す空き RFD 数 (最大 23) × 1518 バイト。DMA は従来どおり 19 枠と 4 枠に分ける。

- PC-98 の kdebug は win の時だけ /var、/var/log を順に用意し、既存ならそのまま使う。/var/log/lan.log は win から各段階を記録・同期し、次の win で記録を始め直す。

```c
/* lan_start_module: candidate検査完了後、現位置で実行 */
const struct pci_driver *const drivers[] = { platform_lan_driver() };
pci_bound = 1;
pci_bind_all(drivers, sizeof(drivers) / sizeof(drivers[0]));
```

- lan_module_probe の状態検査→REGISTRATION参照→TICK参照→candidate.probe→DECLINE時の回収/隔離を不変にする。表からmod内アドレスを直接指さない。

| ファイル | 登録 |
|---|---|
| `sys/dev/net/e82557/lan_module.c` | `lan_module_load()` の先頭、同様に e82557 façade を登録 |

- tick_register が失敗したときの load の戻り値は各部品の既存の初期化失敗の値 (FM/PCM/LAN の MODULE_INIT_FAILED 相当、今の load の失敗の経路と同じ)。
