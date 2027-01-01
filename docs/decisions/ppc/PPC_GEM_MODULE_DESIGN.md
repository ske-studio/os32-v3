# PowerMac の LAN の装置 GEM を部品 gem.mod にし、割り込みに載せる (確定設計)
> 出所: fable 起草、Opus・sol のレビュー、PM の採否 (2026-12-23 確定)
> 状態: **実装中 (2026-12-23)** — G1 は部品化、G2 の割り込みは後続。以下の現状と見積もりは設計時点のもの。

基点 fc2d78305 への適用では、sys/conf/images/ppc-flags.mk が sh を link-sh に統合するため sh も部品を読む。SQLite の後に GEM を渡す。ビルドの所有者は C_SELECTED と MOD_COMPILED、生成物は build/module.mk の mod_rule が登録する。 起動の行の rc はローダーの正の番号のまま出す (無い時は 2。ほかの部品と同じ形)。

2026-12-23、fable。r1 に採否 (ADJUDICATE.md、Opus O1〜O9・sol S1〜S11) を溶かした版。読んだ木: `~/wt/os32-v3/gem-read` (292c091aa)。大きさは ppc-irq-2 の組み済み .o の `size`・`nm -u` と見積もり (「約」)、root の枠は PM の実測 (ppc-irq-1)。make・検査は回していない。docs/archive・GPL のソースは読んでいない。手本は `~/os32-tmp/ref` の OpenBSD・NetBSD の gem (要因の扱いだけ)。[未] = 実物で確かめていない。前提: シングルタスク・協調切替、攻撃者・装置の故障・起きない場面に手当てをしない、測定を製品に足さない。

## 1. 実物 (設計時の木)
部品にする前の値。今の GEM は受信の 23 枠を持たず、DMA から共通の列へ直に写す ([gem.md](../../design/drivers/net/gem.md) の「受信」)。

| 物 | 所在 | 事 |
|---|---|---|
| 装置の本体 | sys/dev/net/gem/gem_{reset,phy,ring,mac,tx,rx}.c、gem.h の struct gem | text 12,156 B、data・bss 0。状態は呼び手の `struct gem` (gem.h)。未定義は memcpy・memset |
| adapter | sys/dev/net/gem/nic_gem.c の net_gem_adapter、nic_gem.h | text 1,972・bss 34,930 (受信 23 枠)。未定義は gem の 3 本・io_slice_take・`pm_lan_running_gem`・`pm_rh_stage` |
| 常駐の進行 | lan_service.c (`s.g`)、 `pm_lan_start`、 `pm_lan_poll`、 `pm_lan_running_gem` | 直の呼び: gem_enter_reset、gem_reset_step、gem_mif_init、gem_phy_sample、gem_ring_prepare、gem_mac_init、gem_ring_publish、gem_phy_step、gem_mac_enable_step。KBOOT_LINK=0 の枝だけ gem_tx・gem_rx・gem_poll・gem_phy_step。公開 net_start、やり直し reset |
| 機種の口 (常駐) | lan_gem_io.c の pm_lan_gem_io、gmac_dma.c の pm_gmac_dma_sync・pm_gmac_dma_init、gmac_tree.c、gmac_clock.c、pci_config.c の pm_gmac_early_quiesce、lan_diag.c | 部品へは `struct gem_io`・`struct gem_dma` の表と値で渡る |
| 始める所 | ppc_kernel.c の platform_boot_services (root の後)。`pm_lan_poll` の呼び手 5 か所は常駐 | 一覧は build/platform/powermac.mk の C_PLATFORM_CORE (gem 6 本)・C_PLATFORM_LINK (nic_gem.c) |
| 消す診断 | KBOOT_GEM_RX_DIAG (nic_gem.c、lan_gem_io.c、build/targets/ppc-powermac.mk、tests/support/ppc_fixture.py、tools/ppc/link_sh_run.py)、nic_gem.c の tx の HELLO の印と rh_observe.h の PM_RH_LINK_HELLO_SENT | `stat`・`nic_selftest`・`nic_trace`・`net_perf` は GEM に無い |
| 割り込みの土台 | mpic.c `pm_mpic_line_add`、irq_boot.c `pm_irq_pci` (呼び手なし)、pci_capture.inc の pci_irq 呼び出し (OHCI だけ採る) | INTMASK=~0 は gem_ring.c の gem_ring_publish・gem_reset.c の gem_reset_step。gem_poll は GEM_STATUS_ALIAS を読む |

リンクの速さ: 折衝と、1000 を外す・戻す条件は [gem.md](../../design/drivers/net/gem.md) の「自動折衝」「再折衝」。G4 の実機は 1000 Mbps でつながる (2027-01-01、9 起動のうち 8 回)。残りの 1 回は折衝が失敗し、やり直しても 1000 にならず 100 でつながった (原因は未確認)。

## 2. 像ごとの形 (条件は mk の変数 1 つ)
`FEATURE_GEM_MODULE` = FEATURE_EXEC と FEATURE_LINK が両方 1 の時 1 (build/platform/powermac.mk)。部品の行・常駐の一覧・root の一覧はこの変数だけを見る。C の側の条件は部品を組む時の `-DOS32_GEM_MODULE` だけ (§7 反論 1 の 1 か所を除く)。

| 像 | GEM | 常駐に入る | root の /boot/gem.mod |
|---|---|---|---|
| core・neg1 (KBOOT_LINK=0) | 静的 | gem 6 本 + gem_body.c | 無し |
| link (root 無し) | 静的 | 上 + nic_gem.c | 無し |
| link-sh (sh も同じ像)、製品 CD (powermac)、C-GUI (PPC_C_GUI=1)、救済 FD、物理 CD (INSTALL_CD_PHYSICAL=1) | 部品 | gem_boot.c + sys/net/nic_module.c (G2 で nic_irq.c)。gem 6 本・gem_body.c・nic_gem.c は**入れない** | 載る |
| HDD | 部品 | 同上 | MINIMAL.PKG が root の像から写す。tools/ppc/install_packages.py の `required` に足す |

## 3. 口
```c
/* sys/dev/net/gem/gem.h に足す (#include "nic_driver_contract.h"。types.h だけに依る形は変わらない) */
#define PM_NET_NIC_GEM "gem"                     /* nic_gem.h から移す */
#define GEM_MODULE_OPS_VERSION 1u                /* G2 で 2u。tools/module_schema.py の行 19 と同じ値 */
struct GemWhere {                                /* 常駐の static (lan_service.c)。寿命は最後まで */
    struct gem *(*running)(u8 mac[6]);           /* = pm_lan_running_gem。RUNNING かつ READY の時だけ非 0。MAC も返す */
    u8 irq;                                      /* G2 で足す。MPIC の source、0xFF = 無し */
};
struct GemOps {                                  /* NicDriver.dev。型は gem.h の gem_enter_reset など の関数と同じ */
    void (*enter_reset)(struct gem *);
    int (*reset_step)(struct gem *, unsigned long long now);     int (*mif_init)(struct gem *);
    int (*phy_sample)(struct gem *, struct gem_phy_sample *);    int (*phy_step)(struct gem *, unsigned long long now);
    int (*ring_prepare)(struct gem *, struct gem_dma *);         int (*mac_init)(struct gem *, const u8 mac[6]);
    int (*ring_publish)(struct gem *);                           int (*mac_enable_step)(struct gem *, unsigned long long now);
    int (*irq_open)(struct gem *);               /* G2 で足す */
};
extern const struct NicDriver gem_nic_driver;                  /* gem_body.c */
int nic_gem_attach(struct nic_slot *host, const void *where);  /* nic_gem.c。where を static に置いて NIC_UP */
const struct NicDriver *gem_driver_get(struct GemWhere *where); /* 常駐の進行が 1 回呼ぶ。0 = 使えない。部品の像は gem_boot.c、静的な像は gem_body.c */
int gem_module_init(struct NicDriver *out);                    /* 部品の入口 (OS32_GEM_MODULE の時だけ定義) */
/* nic_gem.h に残す: #include "sys/net/nic.h"、extern const struct NetAdapter net_gem_adapter; */

/* sys/dev/net/gem/gem_body.c (新) */
#include "gem.h"
static const struct GemOps ops = { gem_enter_reset, gem_reset_step, gem_mif_init, gem_phy_sample, gem_phy_step,
                                   gem_ring_prepare, gem_mac_init, gem_ring_publish, gem_mac_enable_step };
#if defined(OS32_GEM_MODULE) || KBOOT_LINK       /* nic_gem.c が同じリンクに在る時 */
#include "nic_gem.h"
#define GEM_NIC .attach = nic_gem_attach, .adapter = &net_gem_adapter,
#else
#define GEM_NIC
#endif
const struct NicDriver gem_nic_driver = { .name = PM_NET_NIC_GEM, .priority = 3, GEM_NIC .dev = &ops };
#ifdef OS32_GEM_MODULE
int gem_module_init(struct NicDriver *out) { *out = gem_nic_driver; return 0; }
const struct { u32 version; int (*initialize)(struct NicDriver *); } gem_module_ops = { GEM_MODULE_OPS_VERSION, gem_module_init };
#else
const struct NicDriver *gem_driver_get(struct GemWhere *where)
{ if (gem_nic_driver.attach) gem_nic_driver.attach(0, where); return &gem_nic_driver; }
#endif

/* sys/platform/powermac/gem_boot.c (新、常駐、MOD_gem_RESIDENT)。include と request は lgy98_module.c と同じ組 */
extern const u32 gem_kexports[];
extern const struct module_symbol_contract gem_import_contracts[], gem_export_contracts[];
static struct nic_slot slot;
const struct NicDriver *gem_driver_get(struct GemWhere *where)
{
    u32 pair = 0; int pair_valid = platform_module_pair(&pair);
    const struct module_request request = { .path = SYS_GEM_MOD, .name = "gem",
        .policy = { KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, GEM_MODULE_ABI_GEN, pair, GEM_MODULE_OPS_VERSION, pair_valid,
                    GEM_IMPORT_COUNT, gem_import_contracts, gem_export_contracts, MODULE_ID_GEM },
        .imports = gem_kexports };
    int rc = nic_module_load(&slot, &request, where);
    kprintf(KLOG_ATTR, "[gem] module rc=%d pair=%08x\r\n", rc, pair);
    return rc ? 0 : &slot.drv;
}
```
- 82557・LGY-98 との違いは 3 つだけ: attach は装置に触らない (進行は常駐が `dev` の表を 1 歩ずつ呼ぶ)、tick は NULL (100 Hz の保証は `net_jiffy` の `io_request`、nic.c の net_jiffy)、公開は常駐の進行が RUNNING で行う (`nic_slot_publish` の中身と同じ 1 行を、静的な link と同じ形で直に書く)。
- import (tools/prototypes/gem_imports.def、組んだ .o の `nm -u` で確定): G1 = `io_slice_take`・`kmemcpy`・`kmemset`。G2 で `nic_host_irq_register`・`net_rx_schedule`。`pm_*`・`ppc_*`・変数は import しない。`tick_probe_*`・`bulk_count` が未定義に出たら止まって報告。
- 計数 5 語 (`tx_packets`・`rx_packets`・`rx_drops`・`uncertain_tx`・`half_reset_timeouts`) は残す (PM 決定)。

## 4. 起動の順・行・部品が無い時
```
root を開く → pm_lan_start: 時計・PCI の ID・master の確かめ (PCI master の確認) → pm_lan_gem_io
  → gem_driver_get(&where)   "[gem] module rc=0 pair=xxxxxxxx"   … 部品の像だけ。静的な像は行なし
  → gem->enter_reset         "[lan] state=1 link=0"          … 今のまま
2 秒の直の poll → pm_link_enable_lan → pm_hostfs_boot → USB → awacs
```
- 装置が無い: 今の `[lan] off code=-2`。部品は読まず `[gem]` の行も出ない (82557 と同じ)。
- 部品が読めない (無い・対が合わない・root が無い): `[gem] module rc=<正の番号> pair=…` (無い時は 2。ほかの部品と同じ形) → `[lan] off code=-2` → 画面と鍵盤で続く (PC-98 の lgy98.mod を外した像と同じ)。**root の無い link-sh は LAN が出ない** (PM・os32pm 決定)。部品は降ろさない。
- root 無しで LAN を使う検査・道具 (rg `root_frame_bytes`・`start_media_root`・`root_ready` で棚卸し): **1 つ**。

| 検査・道具 | root 無しの LAN | 扱い |
|---|---|---|
| b04_boot_lifetime の "missing" (link-sh、tests/system/b04_boot_lifetime.py) | 使う (`lan=true`、待ち中の前景の link dispatch を要求) | G1 で期待を全部替える (§5) |
| 同じ検査の変異 direct_before_media_root・direct_wait (tests/registry.toml) | root の行と待ち中の直の poll だけを見る | 残る見込み [未: G1 で RED を確かめる] |
| ppc_netcd・ppc_netcd_host・ppc_link_session・ppc_usb_lan・ppc_dma_pool、tools/ppc/link_sh_run.py | 使わない (root の在る link-sh) | 一覧の規則で gem.mod が入る |
| kboot-link を使う物 (ppc_boot・ppc_media_build ほか) | 静的なので変わらない | — |

## 5. 段 G1 部品化 (1 日) — これだけ読めば組める形
順に: (a) 移動 → (b) 装置の側 → (c) 常駐 → (d) 組み方 → (e) 検査の追従 → (f) 組んで測る。
- **(a)** `git mv sys/platform/powermac/nic_gem.{c,h} sys/dev/net/gem/`。
- **(b) nic_gem.c**: include から lan_boot.h・rh_observe.h・sys/net/link.h を消す。`static const struct GemWhere *gem_where; int nic_gem_attach(struct nic_slot *host, const void *w) { (void)host; gem_where = w; return NIC_UP; }` を足す。`pm_lan_running_gem(` の 9 か所を `gem_where->running(` に。`tx` は HELLO の判定を含む戻り処理を `return g ? result(gem_tx(g, frame, len)) : OS32_ERR_HOSTDOWN;` に (HELLO の印を消す)。RX_DIAG の 4 か所を消す。表・`poll`・`fg_service` の中身は触らない。**nic_gem.h**: `PM_NET_NIC_GEM` を gem.h へ。**gem.h**・**gem_body.c**: §3 (irq の 2 欄は G2)。**rh_observe.h**: `PM_RH_LINK_HELLO_SENT` を消し注を「16 は欠番」に。**lan_gem_io.c**: RX_DIAG を消す。
- **(c) lan_service.c**: `#include "nic_gem.h"` を消す。`static struct GemWhere where = { pm_lan_running_gem }; static const struct NicDriver *drv; static const struct GemOps *gem;` を `s` の後に。`pm_lan_start` の pm_lan_gem_io 成功後に `drv = gem_driver_get(&where); if (!drv) { off(LAN_ENODEV); return LAN_ENODEV; } gem = drv->dev;`。直の呼び 9 種 (§1 の reset と RUNNING 中の再確認を含む) を `gem->名前(` に (KBOOT_LINK=0 の枝の gem_tx・gem_rx・gem_poll は直のまま)。登録を `net_adapter_register_named(drv->name, drv->priority, drv->adapter, 0)`、net_start の `PM_NET_NIC_GEM` を `drv->name` に。**gem_boot.c**: §3。**sys/include/config.h**: `#define SYS_GEM_MOD "/boot/gem.mod"`。
- **(d) 組み方**:
```make
# build/platform/powermac.mk
FEATURE_GEM_MODULE := $(if $(filter 11,$(FEATURE_EXEC)$(FEATURE_LINK)),1,0)
C_GEM := $(addprefix sys/dev/net/gem/,gem_body.c gem_reset.c gem_phy.c gem_ring.c gem_mac.c gem_tx.c gem_rx.c)
# C_PLATFORM_CORE の末尾の gem 6 本を消し:  C_PLATFORM_CORE += $(if $(filter 1,$(FEATURE_GEM_MODULE)),sys/platform/powermac/gem_boot.c sys/net/nic_module.c,$(C_GEM))
# C_PLATFORM_LINK の nic_gem.c を:        $(if $(filter 1,$(FEATURE_GEM_MODULE)),,sys/dev/net/gem/nic_gem.c)
# sys/conf/modules.mk (awacs の後)
MODULES += gem
MOD_gem_ON := powermac
MOD_gem_NEED := GEM_MODULE
MOD_gem_SRCS := $(C_GEM) sys/dev/net/gem/nic_gem.c
MOD_gem_CFLAGS := -DOS32_GEM_MODULE
MOD_gem_LDFLAGS := --gc-sections -u gem_module_ops --defsym memcpy=kmemcpy --defsym memset=kmemset
MOD_gem_RESIDENT := sys/platform/powermac/gem_boot.c
```
  - build/targets/ppc-powermac.mk: KB_ROOT_AWACS の後に `KB_ROOT_GEM := $(if $(filter 1,$(FEATURE_GEM_MODULE)),$(KB_OUT)/gem.mod)`。ROOT_MANIFEST の条件・依存・ root-shell.config の printf に `$(KB_ROOT_GEM)`。ROOT_MANIFEST の python に `d.update({"/boot/gem.mod":sys.argv[11]} if sys.argv[11] else {})` を足し、installers を `sys.argv[12:]`、引数を `"$(KB_ROOT_AWACS)" "$(KB_ROOT_SQLITE)" "$(KB_ROOT_GEM)" $(KB_INSTALLERS)` に。gem-rx-diag.flags の規則 (RX_DIAG) を消す。`FEATURE_GEM_MODULE` が modules.mk を読む前に決まる事を確かめる [未]。
  - tools/module_schema.py: 行 19 = `name='GEM'`、`path='/boot/gem.mod'`、`module_id=19`、`ops_version=1`、記号 `gem_module_init`・`gem_import_slots`・`gem_module_ops`、ほかは行 18 (LGY98) と同じ。`python3 tools/gen_module_schema.py` で module_schema.h。tools/prototypes/gem_imports.def は awacs_imports.def の形で 3 本。
  - build/sources/ownership.mk・order.mk: gem_body.c (デバイス固有実装)・gem_boot.c (機種固有実装) の所属、nic_gem の新しい道、gem の構成ごとの行 (静的 = core・neg1・link・sh、部品 = link-sh・powermac)、生成物 5 種 × 2 構成 (awacs の mod_rule と同じ形)、nic_module.c を PowerMac の 2 構成にも。tools/ppc/install_packages.py の `required` に `'/boot/gem.mod'`。
- **(e) 検査の追従**:
  - tests/support/ppc_fixture.py と tools/ppc/link_sh_run.py の `KBOOT_GEM_RX_DIAG=1`、同 `gem_assessment`・overflow_probe の読みを消す。
  - **tests/system/ppc_dma_pool.py**: gem_ring.c への `probe_rings` の差し込み (常駐の関数を部品から呼ぶ形で、mkmod が断る) を lan_service.c へ移す: `r = pm_gmac_dma_init(s.boot, &dma);` の後に `if (r == GEM_OK && !s.g.ring_prepare_step) probe_rings(dma.cpu, 1);`、`gem->ring_prepare` が GEM_OK を返した所に `probe_rings(dma.cpu, 0);`。変異 ring_dirty (gem_ring.c を直に書き換える型) が今も RED になる事、変異入りの gem.mod が root に入る事を、像を組んで確かめる。
  - **変異は直に書き換える型 (`replace`) だけを使う**: `KB_MUT_SRC`・`KB_MUT_FILE` の差し替え (ppc-powermac.mk) は常駐の TU 用で、規則で組む部品には届かない。
  - tests/registry.toml の `sys/platform/powermac/nic_gem.{c,h}` 26 か所 (nic_dispatch・lan_nic_fg の変異の `replace` と sources) を新しい道に。変異 gem_reuses_lgy_slot の `replace` は gem.h に。fixtures/nic_dispatch/dispatch.c (代役 `pm_lan_running_gem` を `struct GemWhere` に入れて `nic_gem_attach(0, &w)` を 1 回)、fixtures/sfs_stale_peer/names.c、tests/system/sfs_stale_peer.py (gem の名前と優先度の抜き先を gem_body.c の `.name`・`.priority` に、82557・LGY-98 と同じ正規表現)、tests/system/nic_dispatch.py、tests/registry.config_sources.toml (道具で作り直し)、tools/ci/replay/move_map.json、awacs_boot (行の数)、docs の「nic_gem.c」の道。b04_boot_lifetime・ppc_dma_pool の patch が当たる文 (`r = pm_gmac_dma_init(s.boot, &dma);`・`enum service_state before`・`pm_gmac_rh_sample();\n    if (q->clock_rc)`) は残す。
- **試験 2 本 (今ある場合の差し替え)**:
  1. b04_boot_lifetime の "missing": observe の期待を「root 無し → `[gem] module rc=` が 0 以外 → `[lan] off` → `ready` の行で LAN の開始 1 回・DMA 0・直の poll 0 → 待ちに入り、前景の link dispatch は**起きない**」に替える (`lan` を false として扱う枝に入れ、`link` の行の要求を消し、`waiting`・`media` は残す)。同じ場合の中で、root は読めて gem.mod だけ無い走行 (一覧から /boot/gem.mod を抜いた link-sh) を 1 回足す: `[gem] module rc=` が 0 以外、`[lan] off`、`Loading /sys/shell.bin` まで進む。変異: `gem_driver_get` (gem_boot.c) が rc を見ずに `&slot.drv` を返す。
  2. ppc_link_session: 起動の行に `[gem] module rc=0` を足す (/host の往復は今の場合が見る)。変異: `nic_gem_attach` が `gem_where` を置かない。
- **(f) 完了条件**: PowerMac の 6 構成 + 救済 FD (`make … fd-media`) + 物理 CD (`physical-install-elfs`) + C-GUI を組む。PC-98 の `make all` (schema・共通の表)。`nm -u` で import を確定。大きさ (常駐 text・bss、gem.mod、root の枠、救済 FD・C-GUI の枠) を実測して書く。越えたら止まって報告。回す検査: b04_boot_lifetime・ppc_link_session・ppc_dma_pool・nic_dispatch・lan_nic_fg・sfs_stale_peer・awacs_boot・ppc_fd_media・`tests.infra.ci lint`。KAPI は変えない。

## 6. 段 G2 割り込み (N11-4、半日〜1 日。G1 と N11-1・2 の後)
下の `packet_count` と「置き場」は設計時の物で、今の nic_gem.c には無い。実装する時は、`fg_service` の戻りの条件と試験 ② を今の形に合わせる。

- **頭に観測** (コードなし、HW-BASIC の台本、QEMU 7400・7450): INTMASK に `~0x30` を書き、**1 枚だけ**受けた後に GEM_STATUS_ALIAS → GEM_STATUS → ALIAS の順に読み、「RX_DONE (bit 4) が立ち、STATUS の読みで消える」を見る。立たない・消えない時は止まって報告。RX_BLANKING (gem_ring.c の GEM_RX_BLANKING) の時間の欄は BSD どうしで食い違うので、遅れの大きさは言わない。
- **開ける要因**: `GEM_INTR_RX_DONE` (0x10)・`GEM_INTR_RX_NOBUF` (0x20) だけ (`INTMASK = ~0x30`)。どちらも「GEM_STATUS を読むと消える」bit 0〜6 の中なので、ISR は 1 回読むだけで線が下がる。送信の回収は割り込みに載せない (下の `fg_service` が `tx_pending` の間 IO_MORE を返す)。
```c
/* nic_gem.c。gem.h に GEM_STATUS 0x000c・GEM_INTR_RX_DONE・GEM_INTR_RX_NOBUF (gemreg.h) と GEM_IRQ_WATCH 0x30u */
#ifdef OS32_GEM_MODULE
static struct nic_slot *irq_host; static struct gem *irq_g; static int irq_on;   /* irq_host は nic_gem_attach が置く */
static int gem_irq(unsigned int irq, void *arg)              /* EE=0、有界、整数だけ。状態も輪も見ない */
{
    (void)irq; (void)arg;
    if (!(irq_g->io.read32(irq_g->io.ctx, GEM_STATUS) & GEM_IRQ_WATCH)) return IRQ_NONE;
    net_rx_schedule();
    return IRQ_HANDLED;
}
#endif
int gem_irq_open(struct gem *g)                              /* GemOps.irq_open。常駐が RUNNING に入るたび、公開の前に呼ぶ */
{
#ifdef OS32_GEM_MODULE
    irq_g = g;
    if (gem_where->irq != 0xFF && !irq_on)
        irq_on = !nic_host_irq_register(irq_host, gem_where->irq, gem_irq, IRQ_F_SHARED);   /* 1 回だけ。外さない */
    if (irq_on) g->io.write32(g->io.ctx, GEM_INTMASK, ~GEM_IRQ_WATCH);
    return irq_on;
#else
    (void)g; return 0;
#endif
}
static const struct NetNicOps ops_irq = { tx, rx, mac, 0, credit, fg_service };   /* acquire が irq_on の時に選ぶ。82557・LGY-98 と同じ poll 無し */
/* fg_service の出口 (予算切れの 2 つの `return IO_MORE` は今のまま): 走査の予算 8 を使い切った時は scan_out = 1 */
    return !irq_on || (g && (scan_out || packet_count || g->tx_pending)) ? IO_MORE : IO_WAIT;
```
- **`fg_service` の戻り**: 今は全部の出口が IO_MORE。`poll` が 0 だと nic.c の poll_due の 1 ms の絞りが外れるので、そのままでは空でも毎回回る。割り込みの時は、仕事が残る時 (予算切れ・走査の 8 枠を使い切った・受けた枠が置き場に残る・置き場の満杯・`tx_pending`) だけ IO_MORE、ほかは IO_WAIT (e82557.c・ne2000.c と同じ形)。見回りの表 (`irq_on` が 0) の戻りは今のまま。
- **開く直前に着いた枠**: `irq_open` から `net_start` (bind) までに割り込みが来ると `pending` は bind で消える (nic.c の net_bind) が、bind の `io_request` (nic.c の net_bind) と `net_jiffy` (10 ms) が最初の見回りを起こす。足す物は無い。
- **gem_poll との競り**: ISR が触るのは GEM_STATUS (前景は読まず ALIAS を読む) と `net_rx_schedule` だけ。読んで消える値の受け渡しは作らない (bit 6 の RX_TAG_ERR を使うのは `error_status` の写しだけで、その読み手は静的な像の lan_diag.c)。`ops_irq` では `net_tick` が `poll` を呼ばない (nic.c の net_tick) ので、刻みの中でフレームを写す道が無くなる。
- **reset**: gem_reset_step と gem_ring_publish が INTMASK=~0 に戻し、RUNNING に戻った所で常駐が `irq_open` を呼んで開け直す。GMAC の線は mac99 (0x1e)・3,3 (0x29) とも専用。reset の間に ISR が STATUS を読んでも害は無い。
- **呼び手**: gem_boot.c の `gem_driver_get` が、`nic_module_load` の前に `const struct pm_gmac_boot *b = &ppc_boot_info()->gmac; u8 line = pm_irq_pci((int)b->root_node, (b->bdf >> 16) & 255, (b->bdf >> 11) & 31, (b->bdf >> 8) & 7); if (line != 0xFF && pm_mpic_line_add(line)) line = 0xFF; where->irq = line;` (静的な像は lan_service.c の初期値 0xFF のまま)。lan_service.c は RUNNING の公開の前 ( `host_mailbox_init` の前) に `gem->irq_open(&s.g);` の 1 行。採取は pci_capture.inc の pci_irq 呼び出し を `if (f->class_code == 0x0c0310 || (vendor == 0x106b && device_id == 0x21)) pci_irq(...)` に。番号が無い・登録できない機体は `ops` (見回り) のまま、行は足さない。
- **触る**: gem.h (定数 4・`GemWhere.irq`・`GemOps.irq_open`・OPS_VERSION 2)、nic_gem.c (+約 30 行)、gem_body.c (1 語)、gem_boot.c (+4 行)、lan_service.c (+2 行)、pci_capture.inc (1 行)、gem_imports.def (+2)、module_schema.py (ops_version 2)、powermac.mk (sys/net/nic_irq.c)、ownership.mk。nic.c・irq.c・mpic.c は触らない。
- **試験 2 本**: ① 週次 ppc_usb_lan に N11 §8 と同じ読み (`irq_lines` の GEM の行の `tick_stamp` が進む、`irq_unexpected` が増え続けない、ログに `[irq] storm`・`[isr] unclaimed` 無し、-icount 無し)。変異 (直に書き換える型): `gem_irq_open` が INTMASK に ~0 を書く / `gem_irq` が GEM_STATUS を読まない。② nic_dispatch の場合を替える: `irq_on` の表は `poll` が無く、空の輪で IO_WAIT、8 枠を使い切った時・置き場に枠が残る時・`tx_pending` の時は IO_MORE。追従: ppc_g4_boot の採取の模型に GMAC の行 (mac99 の `00007800 0 0 1 → 0x1e`)。
- **何が変わるか (測らずに言える範囲)**: (1) 待っている間の応答: 今は次の DEC (1 kHz) で起きて ms に 1 回見る。割り込みは NAP をその場で起こす (RX_DONE がフレームの何枚目・何 µs 後に立つかは観測まで言わない)。(2) 何も来ない時: 装置のレジスタの読みが毎 ms → `net_jiffy` の 10 ms に 1 回 (上の `fg_service` の戻りが入った形で)。(3) 刻みの中の写しが無くなる。(4) CPU の休みの長さ (DEC が 1 kHz で起こす) と連続の転送の速さ (受信後と見回り方式の送信成功後は 5 ms の間、前景が毎周受信を調べ、眠らない、idle_work.c の idle_wait_step) は変わらない見込み。

## 7. 大きさ・前後・受け入れ・反論
大きさは設計時の見積もり (受信の 23 枠を含む)。

| 物 | 今 | G1 の後 (見積もり) | G2 |
|---|---|---|---|
| 常駐 text (部品の像) | 2,069,744 (powermac) | 約 −12.9 KB (gem 12,156・nic_gem 1,972 が出て、gem_boot・nic_module・表 約 1.3 KB が入る) | +約 0.5 KB |
| 常駐 bss | 888,832 | 約 −34.9 KB | 同じ |
| gem.mod | — | 約 16〜17 KB (text + gem_phy.c の表 + 再配置 約 110 件 + 頭。mem 約 50 KB、13 ページ) | +約 0.3 KB |
| 製品の root の枠 | 761,856 / 1,048,576 B (余り 286,720 B = 約 280 KiB) | +約 10.5 KB (LZ4 の比 0.63 の仮定 [未]) → 余り 約 270 KiB | 同じ |
| core・link・neg1・sh | — | 表ごしの呼びで数十 B 増える | 変わらない |
- 救済 FD・物理 CD・C-GUI・MINIMAL の枠は別々に G1 で実測する (常駐 −約 12.9 KB、root は生で +約 16.5 KB)。
- 前後: lan-stream (`fixed_frames` = nic_gem.c の表の 1 語、G2 の後は 2 つの表) とは先に入った方に後が合わせる (G1 が先なら道が変わる事を本線に知らせる)。usb-split・N11-3 とは pci_capture.inc の pci_irq 呼び出し と ownership.mk でぶつかるだけ。N2 は読んだ木で段の中身を特定できていない [未] — ぶつかるとすれば ppc-powermac.mk の root の一覧。
- 受け入れ QEMU (7400・7450、link-sh・製品 CD・HDD 導入後): G1 = `[gem] module rc=0 pair=…` → `[lan] state=5 link=1`、`ls /host`、LAN の rshell で `ver`・`ls`、救済 FD で netcd の読み 1 つ、gem.mod を外した像は 1 行を出して画面と鍵盤で続く。G2 (-icount 無し) = 同じ操作 + 試験 ① の読み、開く直前に送った 1 枚・8 枚を超える連続・reset の後の受信が届く、`pm_irq_pci` が 0xFF の像 (変異) で見回りのまま /host が動く。
- 実機 G4 (U41: QEMU の後)。台帳: PPC-LINK-G4 の前提に「製品像は /boot/gem.mod を読む」。新しい行 **N11-GEM-RH**「PowerMac3,3 で GMAC の線 (0x29 の見込み) が配られ、1 枚だけ受けて RX_DONE が立ち、`[irq] storm` が出ず、LAN の rshell で ver・ls」(期待の> 出所: この設計 §6 と PPC_IRQ_DESIGN §2)。
- 未決: 無し。
- **反論 1 (S6・O5「C の側は OS32_GEM_MODULE だけ」)**: gem_body.c の表は、静的な像のうち nic_gem.c と sys/net が在る link と、無い core・neg1・sh を分ける必要があり、`KBOOT_LINK` を 1 か所だけ見る (§3 の `GEM_NIC`)。ほかの C の条件は OS32_GEM_MODULE だけにした。

## 危ない点
- 開ける要因を bit 0〜6 の外に広げると、ISR が下位の status を読むまで線が下がらず、嵐の勘定が線を閉じて黙って見回りに落ちる。QEMU の GEM の「読んで消える」動きと実機 3,3 の 0x29 は未確認 (G2 の頭の観測で止める)。
- nic_gem.c の移動は変異の目印 26 か所の道を一括で替える (取りこぼすと「当たる文なし」で落ちる)。ppc-powermac.mk の ROOT_MANIFEST は argv の番号で引くので、gem の項を足すと installers の番号がずれる。
- 隔離の後も ISR は GEM_STATUS を読む (手当ては足さない)。
