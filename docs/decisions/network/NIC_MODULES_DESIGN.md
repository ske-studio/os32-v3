# NIC の部品を装置の名前ごとに分ける — 設計 (確定)

> 状態: **現行 (2026-12-23)** — 確定 (fable r1 → Opus と sol → Opus の採否 → fable が確定版 → PM)。段の状態は V3_PLAN が持つ。
> S0〜S4 は木に在る。§1 と §2 の「今」の列は S0 の前の木の記録。部品の組み方は[共通の規則](../build/MODULE_BUILD_DESIGN.md)に揃い、NIC の部品も sys/conf/modules.mk の行で組む (個別の mk・ld は無い)。

2026-12-23。r1 に採否 (Opus) とユーザー・PM の決定を溶かした 1 本。読んだ木は wt/os32-v3/next-1223 (r1 は 4c8f32ae7、確定の確かめは 7ec87aacd)。大きさは同じコードの組み済みを `size`・`nm` で測った値と、そこからの見積もり (「約」)。ビルドと試験は回していない。docs/archive は読んでいない。前提: シングルタスク・協調切替・攻撃者なし・届かない一周と装置の故障に手当てをしない (U71)、測定を製品に入れない (U103)、両機種で利用者から見える物は同じ、動いている物の動きは読む条件のほかは変えない。ソースの参照は「パス + 関数・節の名前」。

## 0. 決定
| 誰 | 決定 |
|---|---|
| ユーザー (U104) | 「ドライバーはモジュール化してね。モジュール化前に1MBが超えたから入らないなんて言わないでね？」 |
| ユーザー (U104) | 「いや、lan.modでまとめるのではなくデバイス名で分離しないと。。。。」 |
| ユーザー (U105) | 「32に」 — `MODULE_RECORD_CAP` は固定のまま 17 → 32。行は使う部品の分だけ書く。番号は重ならず 1 以上ならよい |
| PM | 部品の名前は **e82557.mod** と **lgy98.mod** |
| PM | 呼び手の無い sfs_lan (と検査 sfs_stale_peer のその分) は段 S1 で消す。sfs_lan.h の使われている定数は残す |
| PM | 行は段 S0 で 18 (LGY98) だけ足す。19 GEM・20 ATAPI・21 OHCI は番号の予約で、行は PowerMac がその部品を作る段で足す (順は問わない) |
| PM | 古い /boot/lan.mod は、次の更新の `hsync boot` が vmkernel.old を置き換えた後に消す。実機 Ra266 で消す操作は、その時に PM がユーザーに確かめる |
| 採否 (Opus) | 読む条件は E (§4)。装置でない物 (netcd・sfs_block) は常駐。部品の参照は tick・IRQ・DMA だけ。公開した後は部品を降ろさず、LGY-98 にも替えない。段は S0 → S5 の順 |

## 1. 実物の確認
| 物 | 場所 | 確かめた事 |
|---|---|---|
| lan.mod の中身 | build/lan-module.mk の `LAN_OBJS`・`LAN_HOSTSVC_SOURCES` | lan_body・e82557・e82557_eeprom・e82557_desc・sfs_lan・nic_e82557・sfs_block・netcd。text 14,110・data 244・bss 400、ファイル 18,452 B |
| 常駐の受け口 | sys/dev/net/e82557/lan_module.c、lan_module.h の `LanModuleApi`、sys/platform/pc98/lan_match.c の `pc98_lan_probe` | 表は 25 個 (82557 12・sfs_lan 3・SfsIo 8・adapter 1・netcd 1)、text 4,595 B。設定 `E82557` (既定 1) が 0 なら断る |
| 読む場所 | sys/platform/pc98/kernel_boot_memory.inc の `kernel_boot_lan`・`kernel_boot_memory` | DMA の池が在れば**装置の有無を見ずに** `lan_module_load()`。start の中で `pci_bind_all` が走る。NETCD の設定が在る時は CD の部品より先、無ければ root の後の最後 |
| LGY-98 (常駐) | sys/dev/net/ne2000/lgy98.c の `lgy98_attach`、nic_lgy98.c、ne2000.c | text 8,959 B (lgy98 1,730・ne2000 6,435・ring 395・nic_lgy98 327・io 72)、bss 44,140 B (`ne2k_nic` 42,576・`lgy98_reflect_buf` 1,516)。BASE・IRQ・FLAGS は組む時の値 (build/config.mk の LGY98 の節、既定 0x10D0・5・0) |
| NIC の登録 | sys/net/nic.c の `net_adapter_register_named`・`net_start` | 名前と優先度 (82557=1、lgy98=2、gem=3)。AUTO は番号の小さい方。同じ adapter の 2 度目の登録は 0 を返す |
| 部品の枠 | tools/module_schema.py の `validate_components`、sys/kern/module/module_runtime.c の `module_load` | CAP=17 で満杯。検査が「番号は 1..行の数、1..CAP を全部」を求める。枠 1 つ = `struct module_record` 252 B (bss)、方針の行 48 B |
| 巻戻し | sys/kern/module/module_runtime.c の `module_start`・`module_abort` | start の失敗 → hook (NULL 可) → 参照が 0 ならページを返して ABSENT、残れば隔離。起動の後に降ろす口は無い |
| netcd・sfs_block | sys/dev/block/netcd.c の `netcd_register`、sys/fs/serialfs/sfs_block.c | 常駐の SFS と `dev_register` だけを使い、NIC を呼ばない。PowerMac は元から常駐 (build/platform/powermac.mk の `C_PLATFORM_USERSHELL`) |
| 更新 | userland/system/hsync.c、hsync_bootold.inc | `hsync boot` は /boot のカーネルと対の部品を一式運ぶ。宛先だけに在るファイルは消さない |
| import の生成器 | tools/gen_sqlite_imports.py の `definition_for` と `--module` | 選択肢は module_schema.py の `imports_symbol` から作る形に**もうなっている**。この設計では触らない |

食い違い (r1 から残る物):
1. sfs_lan は製品で呼ばれていない。/host は `sfs_link_io` (sys/fs/serialfs/sfs_session_fg.c の `pc98_sfs_start`)。受け手の無い SFS の待ち行列 (sys/net/nic_rx.c、bss 6,056 B) はこの設計で触らない。
2. 今の lan.mod は 82557 の無い機械でも RAM に載る。池の無い機械では読まれず、LGY-98 だけでも NETCD が登録されない。
3. sys/platform/pc98/boot.c の `pc98_boot_nic_legacy` と sys/include/config.h の注「BASE 0 = 無効 (既定)」は build/config.mk「既定で有効」と逆 (S5 で直す)。
4. 測定の枝が残る: build/lan-module.mk の `LANBENCH_MEASURE`、sys/include/lan_contract.h、ne2000.c の `tick_probe_*`、ne2000_irq.inc の `BULK_OBSERVE`。製品の .o には出ない。呼び手の無い口: `lan_module_abort`、`e82557_recv`・`e82557_rx_free`・`e82557_loopback` の受け口。

## 2. 分け方
| 部品 (道) | 番号 | 入るソース | 読む機械 |
|---|---|---|---|
| **e82557.mod** (/boot/e82557.mod) | 9 (行の名前を替える) | e82557.c・e82557_eeprom.c・e82557_desc.c・nic_e82557.c・e82557_body.c (旧 lan_body.c) | PCI に 8086:1229 が在り、`E82557`≠0 で DMA の池が在る機械 |
| **lgy98.mod** (/boot/lgy98.mod) | 18 (新) | lgy98.c・ne2000.c (+ .inc 3 本)・ne2000_ring.c・ne2000_io.asm・nic_lgy98.c・lgy98_body.c (新) | 82557 が動かなかった機械 (§4) |
| 常駐 | — | netcd.c・sfs_block.c (text 2,088・data 84・bss 164。数 KiB で依存は常駐の SFS だけ、docs/POLICY_DEV.md の常駐と部品の判断)、共通の受け口 nic_module.c、装置ごとの受け口 2 本。sfs_lan.c はどこにも置かない | 全部 |

| 機械 | 今 | 後 |
|---|---|---|
| Ra266 (82557 だけ) | lan.mod。LGY-98 を毎回探して失敗の行 | e82557.mod だけ。LGY-98 は読まず・触らず・行なし。/host と NETCD は同じ |
| NP21/W (LGY-98 だけ、PCI なし) | lan.mod も載る (使うのは netcd だけ)。/host は LGY-98 | lgy98.mod だけ。/host は同じ。NETCD は常駐の netcd |
| どちらも無い | lan.mod が載る。LGY-98 の失敗の行。/host は直列 | lgy98.mod を読んで失敗の行 1 行、ページは返る。/host は直列。池なし・部品なしでも NETCD は登録され、ATAPI は cd1 になる |
| 両方ある | 両方を結び、AUTO は 82557 | 82557 だけ。`E82557=0` なら LGY-98 |
| DMA の池が無い | lan.mod を読まない。NETCD は登録されない | 82557 は同じく不可。LGY-98 の /host と NETCD は `SFS_LAN=1` の時に可 |
| 部品のファイルが無い | `[lan] module rc=` の 1 行、直列で続く | 同じ形の 1 行 (e82557.mod が無ければ lgy98.mod を試す) |

設定の組合せ (「82557」「LGY」はそのカードだけがある機械):

| 設定・機械 | 今 | 後 |
|---|---|---|
| NETCD + SFS_LAN=1、82557、池あり | 動く | 同じ |
| NETCD + SFS_LAN=1、LGY | コード上は動く (記録なし、台帳 NETCD-LGY98-NP21W) | 同じ。LGY は子の mount の前に始まる (`kernel_boot_hostsvc`) |
| NETCD だけ (SFS_LAN・PEER なし) | 登録は rc=0、読むと HOSTDOWN | 同じ (今も動かない) |
| NETCD + PEER だけ | 動かない | 同じ |
| SFS_LAN=1 だけ | /host が動く | 同じ |
| 82557、`E82557=0` | lan.mod は載るが断る。LGY を探して失敗の行 | e82557.mod を読まず、lgy98.mod を試して失敗の行 |
| 池なし、LGY、NETCD + SFS_LAN=1 | /host は可、NETCD は登録されない | 両方可 |
| 池なし、82557 | 動かない | 同じ |
| 池なし (または部品のファイルなし)、NETCD あり、物理 CD あり | netcd が登録されず ATAPI=cd0 | netcd=cd0、ATAPI=cd1 (池のある機械と同じ番号になる) |

## 3. 口 — 装置に依らない 1 つの形
```c
/* sys/include/nic_driver_contract.h (新)。types.h だけに依る。sys/net・module_runtime を include しない */
struct NetAdapter; struct dma_buf; struct nic_slot;            /* 前方宣言だけ */
enum NicUp { NIC_UP = 0, NIC_NONE = 1, NIC_QUARANTINED = 2 };  /* attach の戻りだけに使う */
struct NicDriver {                 /* 装置が出す表。部品では init が埋め、部品を使わない像では const のまま使う */
    const char *name; u32 priority;                            /* "82557",1 / "lgy98",2 / "gem",3 (今の値) */
    int  (*attach)(struct nic_slot *host, const void *where);  /* where は装置ごとの型 */
    void (*tick)(void);            /* NULL 可 (GEM)。82557・LGY-98 は常に埋める */
    int  (*rx_state)(void);        /* NULL 可。値は enum NetRxState */
    const struct NetAdapter *adapter;  /* acquire/release → NetNicOps (tx・rx・mac・poll・rx_credit_bytes・fg_service) */
    const void *dev;               /* 装置ごとの尾。82557: struct E82557Ops / lgy98: struct Lgy98Ops / gem: gem の関数の表 */
};
/* 部品が import する受け口。使う装置だけが import する */
int nic_host_irq_register(struct nic_slot *s, unsigned irq, int (*fn)(unsigned int irq, void *arg), unsigned flags);
int nic_host_irq_unregister(struct nic_slot *s);
int nic_host_in_irq(void);         /* kctx_irq_depth != 0。部品は変数を import できない */
/* sys/net/nic_module.h (新、常駐だけ)。slot は装置ごとの受け口が static で 1 つ持つ */
struct nic_slot { struct module_handle handle; struct NicDriver drv;
                  int (*irq_fn)(unsigned int, void *); unsigned irq_line; void (*tick_fn)(void); };
int  nic_module_load(struct nic_slot *s, const struct module_request *q, const void *where); /* 部品の rc。0 = RUNNING */
int  nic_slot_publish(struct nic_slot *s, enum NetRxState (*rx_state)(void)); /* net_adapter_register_named(name, priority, adapter, rx_state) */
void nic_slot_tick(struct nic_slot *s);     /* if (s->tick_fn) s->tick_fn(); 装置の 1 行の入口から */
int  nic_slot_callable(struct nic_slot *s); /* 部品が MODULE_RUNNING の時だけ 1 */
static int nic_start(struct module_record *r, u32 entry, u32 *exports)       /* sys/net/nic_module.c。lifecycle は .start だけ */
{
    struct nic_slot *s = loading;       /* loading・loading_where は nic_module_load が置く static。前景 1 本なので 1 組 */
    if (((int (*)(struct NicDriver *))(uptr)entry)(&s->drv)) return MODULE_INIT_FAILED;
    if (s->drv.tick && !tick_ref(s)) return MODULE_INIT_FAILED; /* IF=0 で MODULE_REF_TICK → s->tick_fn の順 */
    int up = s->drv.attach(s, loading_where);
    if (up == NIC_NONE) tick_drop(s);   /* 隔離は参照を残し、module_abort が隔離する */
    return up == NIC_UP ? 0 : MODULE_INIT_FAILED;
}
```
- `nic_module_load`: `q` を写して `.lifecycle = {.start = nic_start}` を入れ、`module_load` → `module_start` → `module_exports` の確かめ。戻りは部品の rc だけで、`enum NicUp` を混ぜない。quiesce・detach・stop_dma の hook は置かない。
- 巻戻しの道は 1 本: attach が NIC_NONE → 共通が tick を外す → `module_abort` が参照 0 を見てページを返す。NIC_QUARANTINED (今ある 82557 の道だけ) → 参照が残り `module_abort` が隔離する。
- 契約: 「NIC_NONE は、自分が登録した IRQ・BH・DMA を全部外してから返す」「NIC_QUARANTINED は参照 (tick・IRQ・DMA) が残っている時だけ返す」「NIC_UP = 部品が使える。link や送受信ができる事ではない」「publish は同じ表で何度呼んでもよい」「`where` の寿命は装置ごと。GEM は常駐の static で持ち続けてよい。82557 は attach の間だけで、体が写す (`pci_bind_all` の局所の値)」。
- 置き場: `nic_module_load`・`nic_slot_*`・`nic_start` は sys/net/nic_module.c で、IRQ も DMA も呼ばない。IRQ の中継と `nic_host_in_irq` は sys/net/nic_irq.c (`irq_register(irq, 中継, s, flags)`、中継は `s->irq_fn` を呼ぶだけ、参照は MODULE_REF_IRQ。今の `lan_module_irq_register` の順)。DMA の中継は 82557 の受け口に残す (今の `lan_module_dma_alloc`・`lan_module_dma_free`、参照は MODULE_REF_DMA)。3 つとも PC-98 の一覧だけに入れ、PowerMac は GEM の部品の段で nic_module.c だけを足す。
- 公開の後: `nic_slot_publish`・`net_start` の失敗は rc を行に出すだけ。LGY-98 に替えず、部品も降ろさない。

装置ごとの受け口 (常駐、82557。段 S3 の後の名前):
```c
/* sys/dev/net/e82557/e82557_module.c (旧 lan_module.c の装置の分 + lan_match.c) */
static struct nic_slot slot; static void e82557_tick_entry(void) { nic_slot_tick(&slot); }
static int pc98_e82557_probe(const struct pci_dev *dev)     /* pci_bind_all が 8086:1229 に一致した時だけ呼ばれる */
{
    if (slot.handle.generation) return PCI_PROBE_DECLINE;                              /* 同じ型の 2 枚目 */
    if (!sysconfig_get_int(SYS_SYSTEM_CFG, "E82557", 1)) return PCI_PROBE_DECLINE;     /* 意味は今のまま */
    if (tick_register(PC98_TICK_E82557, e82557_tick_entry)) return PCI_PROBE_DECLINE;
    int rc = nic_module_load(&slot, &request, dev), up = rc;  /* ここで初めて部品を読む。request は今の lan_module_load の値 */
    if (!rc && !(up = nic_slot_publish(&slot, e82557_rx_entry))) up = net_start(NET_NIC_AUTO, NULL);
    kprintf(KLOG_ATTR, "[e82557] module rc=%d pair=%08x tick=%d\n", up, pair, slot.tick_fn != 0);
    struct module_record *r = module_record_get(slot.handle);
    return !rc ? PCI_PROBE_OK : r && r->state == MODULE_QUARANTINED ? PCI_PROBE_QUARANTINE : PCI_PROBE_DECLINE;
}
int e82557_up(void) { return nic_slot_callable(&slot); }
int e82557_send(const void *b, u32 n)                       /* kdebug の peek -l の口 */
{ const struct E82557Ops *o = nic_slot_callable(&slot) ? slot.drv.dev : 0; return o ? o->send(b, n) : OS32_ERR_NOSYS; }
```
| 今の lan_module.c | 行き先 |
|---|---|
| `lan_handle`・`lan_callable`・`tick_target`・`e82557_tick` | `struct nic_slot`・`nic_slot_callable`・`nic_slot_tick` (共通)、tick の番号と 1 行の入口 (装置) |
| `lan_irq`・`lan_module_irq_register/unregister` | sys/net/nic_irq.c。IRQ の後の `net_rx_schedule()` は体の `e82557_irq` の出口へ (LGY-98 の動きを変えない) |
| `lan_module_dma_alloc/free`・`lan_module_trace`・`lan_rx_state` | 82557 の受け口に残る。`lan_rx_state` の中身は体の `.rx_state` へ、受け口は 1 行の `e82557_rx_entry` |
| `lan_module_probe`・`lan_start_module`・`lan_module_load` | `pc98_e82557_probe`・`nic_start`・`nic_module_load`。`pci_bind_all` を呼ぶ所は装置の `e82557_boot` |
| 呼び手の在る受け口 (`e82557_send`・`e82557_get_mac`・`e82557_state`・`e82557_stat`) | 82557 の受け口に残る (`slot.drv.dev` を通す) |
| `lan_module_session_acquire/release`、`lan_quiesce`・`lan_detach`・`lan_stop_dma`・`quiet_done`、登録の参照、表の番地の再検査、`lan_module_abort`、`e82557_recv`・`e82557_rx_free`・`e82557_loopback` の受け口、体の `lan_module_quiet`・`lan_module_release` | 消す |
- LGY-98 の受け口 (sys/dev/net/ne2000/lgy98_module.c、常駐): `lgy98_boot()` が static の `where = {CONFIG_LGY98_BASE, CONFIG_LGY98_IRQ, CONFIG_LGY98_FLAGS, np2_detect()}` を作り、`tick_register(PC98_TICK_LGY98, 1 行の入口)` → `nic_module_load`。rc が MODULE_INIT_FAILED なら何も出さずに戻る (体が失敗の行を出している)。rc=0 で `LGY98_FLAG_REFLECT` が無い時だけ publish → `net_start(NET_NIC_AUTO, NULL)`。最後に `[lgy98] module rc=%d pair=%08x` の 1 行。`ne2k_get_mac` (呼び手は boot_token_pc98.c の `platform_boot_token` だけ) は、RUNNING の時だけ `struct Lgy98Ops` の mac を呼ぶ受け口にする。
- LGY-98 の体 (`lgy98_attach` → 表の `.attach`): `tick_register`・`net_adapter_register_named`・`net_start` と BUSY の例外を消す。`irq_register` → `nic_host_irq_register`。失敗の出口は 1 つ: `ne2k_init` の失敗も IRQ の拒否も、`ne2k_stop()` → `io_unregister(IO_SVC_NE2K_BH)` → 今の失敗の行 → NIC_NONE。BASE・IRQ の値の検証の失敗は何も登録していないので、そのまま NIC_NONE。成功は今の `[lgy98] base … irq … mac …` の行を出して NIC_UP。`.tick = lgy98_tick` は常に埋める。ne2000.c の `wait_allowed` は `nic_host_in_irq()`、`tick_count` は `ktime_ticks()`。

GEM の 14 件 (PPC_GEM_NEEDS.md)。os32powerpc の返事は「口は足りる。step の欄は要らない」:

| # | 要る事 | 判定 | 形 |
|---|---|---|---|
| 1 | 1 歩ずつ進む初期化 | 満たす | attach は装置に触らず NIC_UP。進行は常駐の lan_service.c が `dev` の関数を 1 歩ずつ呼ぶ。口に step の欄は足さない |
| 2 | 走行中の reset のやり直し | 満たす | reset → `net_unbind` → RUNNING で publish から呼び直す (同じ表なら 0 が返る) |
| 3 | link・速度・全二重 | 装置の側 | 読み手は GEM の常駐だけ。`dev` の関数で読む |
| 4 | 割り込み無しの予算つき poll | 満たす | `NetNicOps` の `poll` と `fg_service`。`nic_host_irq_*` は import しない |
| 5 | 常駐が作った DMA の置き場 | 満たす | attach の時には無く、reset の後に `dev` の関数へ渡す。共通に DMA の口は無い |
| 6 | DMA の同期 | 装置の側 | `where` の入出力の表。x86 の 2 装置に呼び手が無い |
| 7 | I/O・時計・master を表で | 満たす | `where` で渡す。口は名前での import を求めない |
| 8 | 隔離で終わる | 満たす | 動いた後は装置の状態 (acquire が NOSYS)。部品は降ろさないので置き場も部品も返らない。新しく作る LGY-98 と共通には隔離の道を足さない (U71) |
| 9 | 部品を使わない像 | 満たす | `struct NicDriver` を const の表で直に使う (`gem_nic_driver.attach(0, &where)`)。契約のヘッダに module_handle は無い |
| 10 | sys/net の無い像 | 満たす | 契約のヘッダは types.h だけ。sh は `dev` の表だけ使う |
| 11 | 受信の置き場 | 満たす | 部品の bss (mem の上限 65,536)。LGY-98 も同じ形 |
| 12 | 名前・優先度つきの登録 | 満たす | `nic_slot_publish`。失敗し得る事の後に呼ぶ |
| 13 | 状態を常駐が持つ | 満たす | 口は状態の置き場を決めない。`where` で渡す |
| 14 | MAC を常駐から | 満たす | `where` に入れる。口が返す MAC は `NetNicOps.mac` |

## 4. 読む条件 (E)
- 82557: `pci_bind_all` が 8086:1229 に一致した時だけ `pc98_e82557_probe` が走り、`E82557`≠0 なら部品を読む。DMA の池が無い時は今と同じく `pci_bind_all(NULL, 0)`。
- LGY-98: `pc98_boot_nic_legacy` を `if (!e82557_up()) lgy98_boot();` に。呼ぶ場所と順は今のまま (`kernel_boot_hostsvc` か kernel.c の BOOT_NIC_LEGACY)。`CONFIG_LGY98_BASE == 0` (`make kernel-nolgy98`) なら読まない。
- 設定 `E82557`・`E82557_PHYVENDOR`・`SFS_LAN`・`SFS_LAN_PEER`・`NETCD` と、組む時の `LGY98_BASE`・`LGY98_IRQ`・`LGY98_FLAGS` の意味は変えない。新しい設定の語は足さない。
- 採らなかった案: いつも読んで部品が探す (Ra266 で毎回 0x10D0 を触り失敗の行が残る)、検出を常駐に置く (2 か所になる)、NP21/W の時だけ (実カードが黙って使えなくなる)、新しい設定の語。

## 5. 枠・媒体・更新
- 枠 (U105): `MODULE_RECORD_CAP` 17 → 32。`validate_components` は「行の数 ≤ CAP」「番号が重ならない」「番号は 1 以上」だけにする (「1..CAP を全部」と「1..行の数」の 2 つを外す)。番号の予約:

| 番号 | 名前 | 道 | 行を足す段 |
|---|---|---|---|
| 18 | LGY98 | /boot/lgy98.mod | S0 (この設計) |
| 19 | GEM | /boot/gem.mod | [G1 部品化](../ppc/PPC_GEM_MODULE_DESIGN.md)、割り込みは G2 |
| 20・21 | ATAPI・OHCI | /boot/atapi.mod・ohci.mod | PowerMac がその部品を作る段 |
- 番号や枠の数で配列を引く所は無い (確かめた): `module_records[]` は空きを前から探した添字 (`module_load`) で、番号は記録の中の値。方針は `component_policy` (sys/kern/module/module_image.c) が番号を順に探す。Python は番号を鍵にした辞書 (`POLICIES`)。CAP を回るだけの所は `has_dependents`・`sqlite_fault_address` (sys/arch/x86/kernel/isr_handlers.c)・sys/kern/module/debug_probe.c・tools/np21w_mcp/gui.py の `_module_base`。番号のビット表も無い。番号が飛んでも壊れない。
- 行の値は段の節に書く (行 18 は S0、行 9 は S3)。行 9 の ops_version は、表の形を変える段 (S1・S2) ごとに 1 つ上げる (今 5)。
- 媒体: build/core.yaml の lan.mod の項を e82557.mod と lgy98.mod (tags [core]) に替えると、FD・MINIMAL・導入・HDD が揃う (8.3 に収まる)。ほか build/kernel.mk の `KERNEL_PAIRED_MODULES`、tools/pc98_in2_image.py、sys/include/config.h の `SYS_LAN_MOD`。PowerMac の媒体は変えない。
- 更新の途中: 新しいカーネルは lan.mod を開かず、古いカーネルは e82557.mod を開かない。`hsync boot` は古いカーネルの LAN で /boot 一式を運ぶので、再起動の後は新しい対になり LAN が続く。順は今のまま (hsync boot → 再起動 → ver → hsync → 再起動)。
- 古い lan.mod: /boot に 18 KB 残る。vmkernel.old (古いカーネル) と対で、戻した時の LAN になる。**次の更新**の `hsync boot` が vmkernel.old を置き換えた後に `rm /boot/lan.mod` を 1 回。hsync に消す仕組みは足さない。

## 6. 大きさ (見積もり)
S3・S4 の後の実測: e82557.mod 14,424 B、lgy98.mod 11,436 B、PC-98 の常駐は text+data+bss で 50,784 B 減った。下は設計の時の見積もり。

| 物 | 前 | 後 |
|---|---|---|
| PC-98 常駐 (kernel.bin 764,960 B) | — | text+data 約 −7.9 KB (LGY-98 −8,959、netcd・sfs_block +2,172、受け口 約 −1.2 KB、行 +48)。bss 約 −40.2 KB (LGY-98 −44,140、+164、枠 252 × 15 = +3,780) |
| vmkernel.lz4 (474,531 B) | — | 約 −4.8 KB |
| 部品のファイル | lan.mod 18,452 | e82557.mod 約 14 KB + lgy98.mod 約 11 KB |
| FD の空き | 約 168 KB (PM の値) | 約 166 KB |
| PowerMac 常駐 | — | bss +3,780・rodata +48 (枠と行だけ) |

動いている時の RAM: Ra266 約 −52 KB (常駐 −48.1 KB、部品 4 → 3 ページ)。NP21/W 約 −8 KB (常駐 −48.1 KB、lan.mod 16 KB が無くなり lgy98.mod 14 ページ 56 KB)。どちらの NIC も無い機械 約 −64 KB。

## 7. 段
順は S0 → S5。実機の更新は S3・S4 の後に 1 回。GEM の部品の段 (PowerMac) は S2 が main に入った後。全段の共通: 実装者は触った機種の `make all` と、下の検査を回す。import の表は組んだ .o の `nm -u` から作り、`tick_probe_*`・`bulk_count` が未定義に出たら止まって報告 (U103)。tests/registry.config_sources.toml は道具で作り直す。S1〜S4 は src_owner・build_sources・include_layers・link_layers・collection_contract_regress も回す。

### S0 枠
- 触る: tools/module_schema.py、sys/kern/module/module_schema.h (`python3 tools/gen_module_schema.py` で生成)、tests/sound/awacs_boot.py。
- やる事: `MODULE_RECORD_CAP` を 32 に。`validate_components` は「行の数 ≤ CAP」「番号が重ならない」「番号は 1 以上」だけにする。行 18 を足す: `name='LGY98'`、`path='/boot/lgy98.mod'`、記号 `lgy98_module_init`・`lgy98_import_slots`・`lgy98_module_ops`、image・mem の上限 65,536、再配置 2,048、load_span_max 81,920、ops_version 1、ほかは行 9 (LAN) と同じ形。awacs_boot は AWACS の行だけを見る。
- 消す物: `validate_components` の「番号は 1..行の数」と「1..CAP を全部」、awacs_boot の `MODULE_RECORD_CAP != 17`。
- 検査: awacs_boot。両機種の `make all`。
- 終わり: 起動の部品の行が今と同じ。枠 32、行 18 本。

### S1 装置でない物を常駐へ、sfs_lan を消す
- 触る: build/lan-module.mk、tools/prototypes/lan_imports.def、lan_module.h・lan_module.c・lan_body.c、tools/module_schema.py (行 9 の ops_version 6) と lan_module.h の `LAN_MODULE_OPS_VERSION`、kernel_boot_memory.inc の `kernel_boot_memory`、build/platform/pc98.mk、build/sources/order.mk、build/sources/ownership.mk、sys/fs/serialfs/sfs_lan.h、tests/system/sfs_stale_peer.py と tests/support/fixtures/sfs_stale_peer、tests/registry.toml。
- やる事: netcd.c・sfs_block.c を build/platform/pc98.mk の常駐の一覧に足す (powermac.mk は触らない。netcd.c・sfs_block.c の中身も触らない)。NETCD の所は `netcd_register(netcd_alias)` を直に呼ぶ (行 `[netcd] register rc=` は同じ)。`LanModuleApi` を 25 → 13 に。
- 消す物: 部品から sfs_lan.o・sfs_block.o・netcd.o とその import。lan_module.c の sfs_lan の受け口・`sfs_lan_io`・`lan_module_netcd_register`・`netcd_registered`・start の中の netcd の検査。sys/fs/serialfs/sfs_lan.c。sfs_lan.h は定数と #include を残し、型と関数の宣言だけ消す (読むのは kpeek.c・sfs_link_io.c・hostfs_io.c・試験の台 loop_mount)。sfs_stale_peer の sfs_lan の分 (受け口・`module` の走行・変異 drop_accepted_peer)。既定の走行の筋書きの扱いは PM が依頼文に書く (§9 の 1)。
- 検査: sfs_stale_peer、block_module_pairs (固定の値、変異 old_lan_contract の目印)、e82557_irq、netcd_read_deadline、gfx2_layer_park、pcm_boot_order。netcd.c を触った時は ppc_fd_media・ppc_fd_boot も。
- 終わり: lan.mod は 82557 だけ。NETCD は NIC の種類・池・部品に依らず登録される。

### S2 共通の口 (部品の名前は lan.mod のまま)
- 触る: sys/include/nic_driver_contract.h・sys/net/nic_module.{c,h}・sys/net/nic_irq.c (新)、lan_module.{c,h}・lan_body.c・nic_e82557.c・e82557.c、lan_match.c、lan_imports.def、行 9 の ops_version 7 (`LAN_MODULE_OPS_VERSION` も)、build/platform/pc98.mk・build/sources/ownership.mk・order.mk、試験の台 (e82557_irq の model.c、nic_dispatch、sfs_stale_peer.py)、tests/registry.toml。
- やる事: §3 の形にする。`LanModuleApi` → `struct NicDriver` + `struct E82557Ops`。`lan_module_probe` を §3 の `pc98_e82557_probe` の中身にし (設定の確かめは `pc98_lan_probe` のまま)、`lan_module_load` は `pci_bind_all` を呼ぶだけにする — attach に `where` を渡すので、**部品を読むのはこの段から PCI の一致の後**。体は `.attach` で今の `e82557_probe` を呼び、戻りを OK → NIC_UP・DECLINE → NIC_NONE・QUARANTINE → NIC_QUARANTINED に写す。`nic_acquire` は状態だけを見る。行の名前は `[lan] module rc=` のまま。
- 消す物: §3 の表の「消す」の行の全部。
- 検査: e82557_irq (変異 no_irq_schedule の目印は `net_rx_schedule` の移った先へ。release_omits_second は目印の関数ごと消える)、nic_trace、nic_dispatch (session の代役を消す)、lan_nic_fg、sfs_stale_peer (登録の引数を lan_module.c から正規表現で抜いている所)、block_module_pairs、x86_pcat_common_compile (`-DOS32_LAN_MODULE` は名前を替えない)。
- 終わり: Ra266 は今と同じ行と動き。82557 の無い機械は lan.mod を読まず `[lan]` の行が出ない。/host と NETCD は同じ。

### S3 e82557.mod に改名
- 触る: e82557_module.{c,h}・e82557_body.c (改名。lan_match.c を吸収)、sys/conf/modules.mk の `e82557` の行 (手書きの行 `lan` を替える。規則は build/module.mk、リンクスクリプトは共通の build/x86-module.ld)、tools/prototypes/e82557_imports.def (改名)、sys/conf/features/lan.mk、config.h (`SYS_E82557_MOD`)、行 9 の名前・道・記号、build/core.yaml、build/kernel.mk、build/kernel-objects.mk、build/sources/order.mk・ownership.mk、build/kdebug.mk の `HWDEV_HEADERS`、tools/clang_ast/build.py の部品の名前の並び、tools/pc98_in2_image.py、tools/ops/check_arm_compile.py、kernel_boot_memory.inc の `kernel_boot_lan` (→ `kernel_boot_e82557`)、tools/ci/replay/reviewed-differences.tsv と move_map.json。
- やる事: 名前だけ替える (`lan_module_*` → `e82557_*`、`lan_module_load` → `e82557_boot`、行は `[e82557] module rc=`)。行 9 は `name='E82557'`、`path='/boot/e82557.mod'`、記号 `e82557_module_init`・`e82557_import_slots`・`e82557_module_ops`。core.yaml の lan.mod の項は e82557.mod (tags [core]) に。中身は S2 のまま。
- 組み方: 部品の .o の並び・R1 の像・import の生成・リンク・梱包は共通の規則が出すので、個別の mk・ld は作らない。行には `NEED := LAN`、部品だけの旗 `-DOS32_LAN_MODULE` (測定の像 `TICK_PROBE_BUILD=1` の時だけ `-DLANBENCH_MEASURE` も)、受け口 `RESIDENT` を書く。
- 消す物: lan.mod・`SYS_LAN_MOD`・`MODULE_ID_LAN`・lan_match.c・LAN の個別の mk と ld。
- 検査: block_module_pairs (名前と固定の値)、sfs_stale_peer (lan_imports.h の道、lan_body.c)、pcm_boot_order、gfx2_layer_park、gfx2_sync_package、ppc_hdd_install_7450、deploy_generation、gfx2_final_i1〜i3、gf_display_data。
- 終わり: 像に /boot/e82557.mod。NP21/W は `[e82557]` の行が出ず /host が LGY-98 で動く。

### S4 lgy98.mod、読む条件 E
- 触る: lgy98_module.c・lgy98_body.c・tools/prototypes/lgy98_imports.def (新)、sys/conf/modules.mk の `lgy98` の行 (新)、build/platform/pc98.mk (ne2000_io.asm の NASM の規則を 1 つ。行の `LIBS` が `$(BUILD_OUT)/lgy98/ne2000_io.o` を引く)、lgy98.c・nic_lgy98.c・ne2000.c、sys/platform/pc98/boot.c の `pc98_boot_nic_legacy`、config.h (`SYS_LGY98_MOD`)、`CONFIG_LGY98_*` が受け口から見える事 (今は lgy98.c の `lgy98_init` が使う。build/config.mk の LGY98 の節)、order.mk・ownership.mk・kernel-objects.mk、sys/conf/features/pc98-devices.mk、core.yaml、kernel.mk、kdebug.mk、clang_ast/build.py、pc98_in2_image.py、tests/registry.toml。
- やる事: §3 の LGY-98 の 2 項。`pc98_boot_nic_legacy` を `if (!e82557_up()) lgy98_boot();` にする (呼ぶ場所と順は今のまま。`CONFIG_LGY98_BASE == 0` なら読まない)。core.yaml に lgy98.mod (tags [core]) を足す。import は 16 本 (cpu_delay_us・io_register・io_unregister・io_request・io_slice_limit・io_slice_take・kprintf・kmemcpy・kmemset・ktime_ticks・net_rx_batch_begin_slice・net_rx_batch_demux・net_rx_batch_end・net_rx_schedule・nic_host_irq_register・nic_host_in_irq)。
- 組み方: e82557 と同じく共通の規則で組み、個別の mk・ld は作らない。
- 消す物: 常駐の一覧から LGY-98 の 5 本 (lgy98.c・ne2000.c・ne2000_ring.c・nic_lgy98.c・ne2000_io.asm。部品が組む)、`lgy98_init`、BUSY の例外。
- 検査: lgy_irq (変異 poll_after_refusal の置換文)、lan_nic_fg (unwired_lgy_fg)、sfs_stale_peer (lgy98.c から抜く所、lgy_priority の目印は表の `.priority` へ)、nic_dispatch、include_layers (new_nasm_device_edge)、collection_contract、gfx2_sync_package、ppc_hdd_install_7450、deploy_generation、gfx2_final_i1〜i3、gf_display_data。
- 終わり: 常駐から LGY-98 が無くなる。Ra266 は LGY-98 を読まず・触らず・行なし。

### S5 後片付け・文書
- 触る: tools/guest_acceptance.yaml の kpeek-T5-lan-fallback・kpeek-T5-lan-82557 の前提の文、`pc98_boot_nic_legacy` と config.h の注 (食い違い 3)、「lan.mod」と書いた注 (nic.h・kpeek.c・userland/shell/cmd_peek.c)、docs/decisions/network/ (この設計)・docs/decisions/realhw/RA266.md、スキル os32-realhw-update に lan.mod を消す時期の 1 行。
- 消す物: 無し (コードの動きは変えない)。検査: 文書の検査と lint。終わり: 木に「lan.mod」の語が残らない (netcd.c・sfs_block.c の先頭の注は、次に触る時に)。

### 受入 (PM)
- NP21/W (LGY-98、利用者の入口。S1〜S3 は各段の「終わり」の文を起動の行と /host で見る。下は S4 の後): 起動の行 `[lgy98] module rc=0` と今の `[lgy98] base 0x10d0 irq 5 mac …`、`[e82557]` の行なし。**HostDrv を外した ini で** (HostDrv が /host を先に取る。台帳 NETCD-LGY98-NP21W、ini の一時の変更は承認の範囲を PM が確かめる) `sfs lan on` → 再起動 → `ls /host`、`hsync --verify`、LAN の rshell で `ver`、NETCD の /cd0 の読み、`peek -l` が `lan unavailable (state=OFF), serial`。lgy98.mod を外した像は 1 行を出して直列で続く。
- 実機 Ra266 (82557、S3・S4 の後に更新 1 回、スキル os32-realhw-update): `hsync boot` → 再起動 → `ver` → `hsync` → 再起動。`[e82557] module rc=0` が出て `[lgy98]` の行が 1 つも出ない、`ls /host`、NETCD の読みを 1 つ、lanbench (運んだ量・時間・速さ)、`peek -l`。lan.mod は消さない (§0)。
- 作らない場合: hsync の途中の中断、両方のカードを同時に結ぶ事、起動の後の部品の入れ替え、LGY-98 の隔離、公開の失敗の後の戻し。

## 8. ほかの部品の名前と中身 (挙げるだけ)
| 部品 | 中身 | 「装置の名前ごと」に合うか |
|---|---|---|
| usb.mod (14) | sys/dev/usb の全部: OHCI の制御器、EHCI の引き渡し、列挙・ハブ、HID・パッド | 合わない。名前は役目 (バス)、装置 (OHCI) と装置に依らない物が混ざる |
| cd.mod (4、行の名前 ATAPI_ISO) | atapi.c・cd_body.c と iso9660.c・iso9660_media.c | 合わない。装置 (ATAPI) と FS (iso9660) が混ざる |
| fm.mod (6) | fm.c・fm_adpcm.c・opn_probe.c・opn_chip.c | 中身は 1 つの装置の系列 (OPN 系)。名前は方式の名前 |
| pcm.mod (7) | pcm_cs4231.c・pcm_hw.c ほか (置き場は sys/dev/sound/cs4231) | 中身は 1 つの装置 (CS4231)。名前は役目の名前 |

usb.mod と cd.mod はその後に分けた (PC-98、2026-12-23): usb・ohci・usbkbd・usbmouse・xgip と、atapi (番号 20) + 常駐の ISO9660 ([USB_PARTS_DESIGN](../usb/USB_PARTS_DESIGN.md))。上の 2 行は分ける前の姿。

## 9. 気づき (採否・決定と実物が合わない所。直していない)
1. **sfs_stale_peer の「sfs_lan の分」は 3 つより広い**。tests/support/fixtures/sfs_stale_peer/exchange.c は、引数なしの既定の走行でも `SfsLan` の状態 (`lan.linked`・`lan.peer`・`lan.hello`) を直に見る筋書き (期限切れの HELLO、固定の相手、更新) で、`module` の走行はその受け口版。sfs_lan.c を消すと残るのは名前と優先度の確かめ (`check_names` の lgy98・82557・gem) だけ。変異 keep_expired_rx (sfs_client.c) を落とす走行もこの筋書きの見込み (未確認)。筋書きを製品の `sfs_link_io` に載せ替えるか、検査を縮めるかは PM の判断が要る。S1 の前。
2. **採否の `nic_start` は attach に `where` (pci_dev) を渡すので、部品を読む前に PCI の一致が要る**。r1 の S2「今の順のまま口だけ替える」は組めない。この版は「PCI の一致の後に読む」を S2 に入れ、S3 を改名だけにした (S2 で NP21/W の起動の行から `[lan] module` が消える)。段の順は変えていない。
3. `lan_module_release` を消すと、e82557_irq の変異 release_omits_second (目印がその関数の中だけ) も消える (25 → 24 本)。台の model.c の quiet・release の場面も無くなる。
4. 採否の §7「sfs_lan.h の定数を使う」3 本のほかに、試験の台 tests/support/fixtures/loop_mount/session.c も sfs_lan.h を読む (使うのは sfs_proto.h の `SFS_LAN_MAX_PAYLOAD`)。#include を残せば組める。
5. 採否の `nic_start` は、`.tick` が NULL の装置が NIC_QUARANTINED を返すと参照が 0 でページが返る。GEM の attach は NIC_UP しか返さないので起きないが、契約に「参照が残っている時だけ返す」の 1 文を足した。
6. DMA の中継の名前は採否に無い。今の `lan_module_dma_*` を受け口に残し、S3 でほかと一緒に `e82557_` へ替える形にした。`nic_slot_publish` の第 2 引数 (受け口の 1 行の rx_state) は、契約のヘッダが `enum NetRxState` を知らないための形で、r1 の「装置の受け口の rx_state」を引数にしただけ。
7. tools/gen_sqlite_imports.py は読んだ木でもう `--module` を表から作り、機種ごとの .def を選ぶ (`definition_for`)。r1 の順の案と採否の「S3 で 1 行だけ触る」は要らなくなった。
8. 確かめていない物: 層の検査が sys/net/nic_irq.c・nic_module.c を PC-98 の一覧だけに置く形を通すか、§6 の受け口の大きさ (約 −1.2 KB は r1 の見積もりのまま)、FD の空き 約 168 KB。

## 10. 気づきへの PM の決定 (2026-12-23)
- 1: sfs_stale_peer は、名前と優先度の確かめ (`check_names`) だけに縮める。SfsLan の筋書き (exchange.c・facade.c と `module` の走行) は消す。期限の扱いは、今使っている側の `sfs_deadline_cancel` が同じ事を確かめている。変異 keep_expired_rx は `sfs_deadline_cancel` に移して RED を確かめ、落ちなければ止まって報告する。
- 2〜7: この版のとおり。8 は実装の段の検査で確かめ、通らなければ止まって報告する。
