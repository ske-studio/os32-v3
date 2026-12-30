# USB と CD の部品を、装置と機器の種類ごとに分ける
> 状態: **現行 (2026-12-23)** — 起草 fable、レビュー Opus・sol・os32powerpc、採否 Opus、確定 PM。段の状態は §8 の表と票が持つ
> §2 は着手前の姿、§3 の大きさは見積もり。今の PC-98 は §3 の形になっている。実測のファイルの大きさ (先頭の 4 KB の領域を含む): usb.mod 18,304 B・ohci.mod 10,492 B・usbkbd.mod 6,380 B・usbmouse.mod 5,888 B・xgip.mod 6,700 B・atapi.mod 7,865 B。

前提: 前景 1 本・協調切替・攻撃者なし。届かない一周と装置の故障には手当てをしない (U71)。測定を製品に入れない (U103)。動いている物の動きは、部品を読む条件のほかは変えない。新しい機器の中身はメーカー資料と BSD/MIT の実装を手本にし、GPL を写さない ([HW3])。
大きさは x86 の組み済みの .o を `size` で測った値 (「測」) と、そこからの見積もり (「約」)。

## 1. 決定

両機種の 7 部品の要求表と共有 IRQ の登録・配送・解除は `sys/dev/usb/usb_load.c` に置く。枠数は `usb_platform.h` の USB_HC_SLOTS、登録前の回線処理は各機種の usbp_irq_line が担う。

| 出所 | 決定 |
|---|---|
| ユーザー U110 | USB はホスト側の装置と、つなぐ機器の種類ごとに部品を分ける。CD は装置 (ATAPI) と読み方 (ISO9660) を分ける。両機種とも |
| ユーザー U111 | PowerMac の USB も PC-98 と同じ形: 割り込みは要因を `hc->isr_pending` に置くだけ、処理は 100 Hz の `usb_service` |
| ユーザー U104・U105・U107 | 部品は装置の名前で分ける。枠は 32 (番号は飛んでよい)。両機種で同じ形 |
| ユーザー U112 | 部品を新しく足す段は、mod-build の共通の規則の後 |
| 芯 | 部品 usb.mod (番号 14 のまま)。HID の解析とハブは芯に同居 |
| 読む時 | OHCI が在る機械で、起動の時に、クラスの部品を全部読む。降ろさない |
| ISO9660 | 常駐。部品にしない |
| 鍵盤とマウス | 別の部品 |
| `has_irq = 0` の道 | 残す (IRQ が取れない構成でも見回りで動く) |
| pad2_map.c・pad2_table.S | 製品から外す (呼び手はホストの試験だけ) |
| 鍵盤の表 hid_jp.c | 常駐に 1 つ。usbkbd.mod は常駐の getter で読む |

## 2. 実物の確認
| 物 | 場所 | 事 |
|---|---|---|
| 今の usb.mod | build/platform/pc98.mk の `PC98_USB_BODY_SOURCES` | 芯・OHCI・HID・パッド・鍵盤の表が 1 本。ファイル 37,244 B、RAM 9 ページ |
| 読む条件 | sys/platform/pc98/usb_load.c の `pc98_usb_boot` | DMA の池が在れば、OHCI が無くても読んで載せたまま |
| 常駐に在る USB | build/platform/pc98.mk の `C_PLATFORM` | EHCI の引き渡し (ehci_handoff.c・ehci_quiesce.c)・usb_input.c・HC を探す体 |
| クラスの表 | sys/dev/usb/usb_classes.c、usb_enum.c の `usb_enum_step` (EX_A6) | 固定の表。合わない interface は `unsupported class` の行を出し、挿し直すまで見直さない |
| 部品と部品 | sys/kern/module/module_runtime.c の `dependencies_ready`・`has_dependents` | 依存の部品が RUNNING でなければ読まない・依存される間は返さない。**部品の名前を部品が import する仕組みは無い** (import は常駐の関数だけ、変数は不可) |
| 参照の数え | 同 `module_abort` | 参照を読むのはここだけ |
| 起動の後の読み | sys/kern/idle_work.c の `idle_work_run` | service・tick は割り込み禁止、idle は VFS の途中に重なり得る。挿した時にファイルを読める安全な前景の点は無い |
| DMA の区切り | sys/dev/usb/usb_dmamem.c | 中身は `struct ohci_dmamem` (HCCA・ED の木・16 B の区切り) で、OHCI の物 |
| cd.mod | sys/dev/ata/cd_module.c の `cd_start`、cd_body.c | ドライブが無くても、ISO9660 の登録を抱えて 3 ページ載ったまま |
| ISO9660 | sys/fs/isofs/iso9660.c、sys/kern/init/boot_root.c | Device の口だけを使い ATAPI を呼ばない。netcd・loop も使う。PowerMac は root (RAM の ISO9660) を開く前に要る |
| 組む旗 | build/config.mk の `CFLAGS_BASE = $(KERNEL_CFLAGS)`、build/targets/ppc-powermac.mk の `KB_FLAGS` | 部品は常駐と同じ旗。`USB_STAT_DIAG` (`struct usb_hc` の形が変わる) も両方に届く。両機種とも `kernel-usb-stat-diag` で立て、製品像では外す |

## 3. 部品の一覧と番号
| 部品 | 番号 | 中身 | 大きさ | ページ |
|---|---|---|---|---|
| **usb.mod** (芯) | 14 | usb_cfgparse・usb_detach・usb_enum・usb_explore・usb_hc_dead・usb_hub・usb_req・usb_service・usb_xfer・usb_class.c (旧 usb_classes.c)・hid_report.c・usb_core_body.c (新) | 約 14.2 KB | 4 |
| **ohci.mod** | 21 | ohci_done・ohci_init・ohci_roothub・ohci_sched・ohci_unlink・ohci_dmamem.c (旧 usb_dmamem.c)・ohci_body.c (新: init・`ohci_isr`・`struct usb_hc` 3 個 2,280 B) | 約 8.6 KB | 3 |
| **ehci.mod** | 22 | ehci_body・ehci_dmamem・ehci_done・ehci_init・ehci_roothub・ehci_sched・ehci_unlink ([USB_EHCI_DESIGN](USB_EHCI_DESIGN.md) §7)。両機種に配る | — | — |
| **usbkbd.mod** | 23 | hid_kbd.c・hid_kbd_map.c・usbkbd_body.c (新) | 2,081 B (測) | 1 |
| **usbmouse.mod** | 24 | hid_mouse.c・usbmouse_body.c (新) | 1,606 B (測) | 1 |
| **xgip.mod** (PowerMac は 2026-12-26 から、HDD だけ) | 25 | xgip_pad.c・xgip_body.c (新) | 2,469 B (測) | 1 |
| **hidpad.mod** (PowerMac は H7 から) | 28 | hid_pad.c・hidpad_body.c・pad2_map.c・pad2_table.S (製品表 0 件) | PC-98 4,232 B、PowerMac 10,904 B (測) | 2 |
| **atapi.mod** | 20 | atapi.c・atapi_body.c (旧 cd_body.c) | 約 3.8 KB | 1 |

- 行は 1 つの表 (tools/module_schema.py) に両機種で 1 本ずつ。上限の値は今の行 14 と同じ、ops_version は 1 (kernel と同じ像で組むので段ごとに上げない)。行 21〜25・28 は `dependencies=(14,)`。行 4 (`ATAPI_ISO`、cd.mod) は C1 で消して欠番にする。
- 26 usbstor.mod はクラス + 常駐の Device の口。予約だけ: 27 usbaudio.mod (クラス + snd2 の登録)。
- 部品の組み方は、mod-build の共通の規則の表に行を足す。
- 常駐に置く物: iso9660.c・iso9660_media.c (PC-98 に 約 +5.2 KB、PowerMac は元から)、sys/dev/usb/usb_parts.c (新、読み手と渡し役)、usbp_* の機種の口、鍵盤の表の getter。
- 芯を常駐にしない理由: PC-98 の全部の機械に 約 16 KB が載る。部品なら OHCI の無い機械は USB の部品が 0 (今は 36 KB)。
- 分けない物の理由: HID の解析 (2,553 B) は鍵盤とマウスの両方が使う。ハブ (1,348 B) は列挙の内側の型を共有する。ISO9660 は部品にしても毎回載り、PowerMac と形が割れる。

## 4. 契約
```c
/* sys/include/usb_driver_contract.h (新)。sys/dev/usb/usb_core.h だけに依る。module_runtime を include しない */
struct usb_core_api {                                   /* usb.mod の init が埋める。常駐の usb_parts.c が 1 つ持つ */
    /* 常駐が直に呼ぶ 3 本 */
    int  (*hc_register)(struct usb_hc *);
    void (*service)(void);
    void (*class_register)(const struct usb_class *);   /* 芯の表 USB_CLASS_MAX 8、初期値 { &usb_hub_class } */
    /* 部品が名前で呼ぶ 8 本。常駐に同じ名前の 1 行の渡し役を置く。(1) は ohci.mod、(2)〜(8) はクラス */
    void (*hc_dead)(struct usb_hc *, u32 why);                       /* (1) usb_hc_dead。常駐も呼ぶ */
    int  (*xfer_setup)(struct usb_dev *, struct usb_iface *, const u8 *epd, u32 bufsize, struct usb_xfer *); /* (2) usb_xfer_setup */
    int  (*xfer_start)(struct usb_xfer *);                           /* (3) usb_xfer_start */
    void (*xfer_unsetup_begin)(struct usb_xfer *);                   /* (4) usb_xfer_unsetup_begin */
    int  (*ctrl_async)(struct usb_dev *, struct usb_iface *, const struct usb_setup *, struct usb_dma *,
                       u32 off, void (*done)(struct usb_ctrl_req *), void *ctx); /* (5) usb_ctrl_async */
    void (*ctrl_cancel_owner)(struct usb_dev *, struct usb_iface *); /* (6) usb_ctrl_cancel_owner */
    /* (7) hid_parse・(8) hid_read : 型は sys/dev/usb/hid_report.h の宣言のまま */
};
struct usb_hcd {                                        /* ohci.mod の init が埋める */
    const struct usb_hc_ops *ops; int (*isr)(void *hc);
    struct usb_hc *hc; u32 hc_max;                      /* 部品の static 3 個。起動の後に動かない */
};
int usb_module_init(struct usb_core_api *out);
int ohci_module_init(struct usb_hcd *out);
int usbkbd_module_init(const struct usb_class **out);   /* *out = &hid_kbd_class; return 0;  usbmouse・xgip も同じ形 */
int atapi_module_init(Device **out);                    /* ドライブが無ければ行を出して負 */

/* sys/dev/usb/usb_core.h: struct usb_hc_ops に 2 本 */
int  (*buf_alloc)(struct usb_hc *, u32 size, u32 align, struct usb_dma *);
void (*buf_free)(struct usb_hc *, struct usb_dma *);
/* 同: struct usb_class に 1 欄。attach の行の書式そのもの (引数は bus dev fn addr iface rc の 6 つ)。NULL なら出さない */
const char *log;

/* sys/dev/usb/usb_parts.h (新、常駐だけ、両機種) */
int usb_parts_load(const struct module_request *q, u32 n); /* 機種の表: [0] usb [1] ohci [2..] クラス。0 = usb と ohci が RUNNING */
int usb_parts_hc_start(struct usb_hc *hc);                 /* 0 = 動いた */
```
- `usb_dmamem_alloc/free` は usb_core.h の `static inline` で `hc->ops->buf_alloc/buf_free` を呼ぶ。芯とクラスの呼び手は変えない。`usb_dmamem_init` は ohci の中だけ。
- 芯とクラスの境目は今の `struct usb_class` のまま。クラスのソースは芯の関数を今の名前で呼び、常駐の渡し役 (`return core.xfer_start(x);` の形) を通る。渡し役と芯は同じ像に入れない (名前が重なる)。
- `log` に渡せる引数は 6 つまで (PC-98 の遅延ログ、sys/platform/pc98/usb_resident.c の `struct usb_log_event`)。
- usbp_* (DMA・MMIO・cfg・IRQ・時刻・遅延・log・入力) は常駐の機種の口。PC-98 の `usbp_log` は、常駐が service を呼ぶ前後で立てる旗 `in_service` を見て、遅延ログか直の表示かを選ぶ。
- 抜き差し: 抜くと芯が `detach` → `release` を呼び、クラスが置き場を返す。部品と登録は残り、挿し直しで同じクラスに合う。

## 5. 読む順と失敗の扱い
静止済みの EHCI があれば usb_shell_start の先頭で usb.mod に依存する ehci.mod を読む。読み込みに失敗しても OHCI を始める。OHCI が 1 台以上動いた後に、読み込めた EHCI を始める。
```text
part_start(r, entry, exports):  return entry(part_out) ? MODULE_INIT_FAILED : 0        // 表を埋めるだけ
part_load(q, out, h):  q を写し .start = part_start、part_out = out → module_load → module_start
                       → 行 "[usb] <名> rc=%d pair=%08x" → rc
usb_parts_load:  if part_load(usb, &core, &hu): return 失敗
                 ohci の dependencies = {hu};  if part_load(ohci, &hcd, &h): module_abort(hu); return 失敗
                 各クラス (dependencies = {hu}):  if !part_load(q, &cls, &h): core.class_register(cls)
hc_start(hc):    hc->ops = hcd.ops
                 hc->has_irq = !usbp_irq_attach(&hc->pci, hcd.isr, hc);  取れなければ "IRQ unavailable, polling"
                 if !hc->ops->start(hc):  if !core.hc_register(hc): return 0;  core.hc_dead(hc, USB_WHY_START)
                 if hc->has_irq: usbp_irq_detach(&hc->pci)
                 return -1
機種の体:        OHCI が在るか → usb_parts_load → 探して hc_start → 動いた HC が 1 つ以上なら tick (PC-98 は続けて service を 1 回)
```
- 形は sys/net/nic_module.c と同じ (`loading` の static 1 組、lifecycle は `.start` だけ、公開は RUNNING の後)。違いは 1 つ: NIC は失敗で部品を返すので attach を start の中で呼ぶ。USB は HC の失敗で部品を返さないので、HC の開始も RUNNING の後。
- 失敗の道は 3 つだけ: (1) 部品が読めない — usb なら USB なし、ohci なら usb.mod を返して USB なし、クラスならその機器だけ `unsupported class`。(2) HC 1 つの開始の失敗 (DMA・`hc_record` の確保) — `hc_dead` → IRQ を外す → 次の HC。(3) IRQ が取れない — 見回りで動く。
- 参照 (TICK・IRQ・DMA・REGISTRATION) は取らない。RUNNING の後に部品を返す道が無いため。HC が 1 つも動かなくても部品は残る。tick の登録の失敗は 1 行だけ。
- 読む条件: PC-98 は DMA の池が在り `pc98_usb_is_ohci` の機能が 1 つ以上在る時 (無ければ `[usb] no OHCI candidate` の 1 行)。PowerMac は `pm_usb_root_count` > 0 の時。
- 読む時点: PC-98 は今の `pc98_usb_boot`、PowerMac は今の `pm_usb_boot` の中 (対応表の登録の後、HC を探す前)。どちらも root の後。root の前に USB の鍵盤を使う場面は無い。
- ATAPI: 常駐の `atapi_module_load` が読み、RUNNING の後に `dev_register_cd` を呼ぶ。rc が `MODULE_INIT_FAILED` なら常駐は行を出さない (体が `[cd] no ATAPI drive` を出している。ページは返る)。ほかは `[atapi] module rc=%d pair=%08x`。PC-98 は今の `cd_module_load` の場所でいつも、PowerMac は今の条件 (`pm_root_unit == -1` で `pm_cd_bank` が在る) の時だけ。

## 6. 割り込みとの境目
- `ohci_isr` (今の sys/platform/pc98/usb_module.c の `usb_irq` を ohci_body.c へ) は `intr_collect` で要因を読んで `hc->isr_pending` に足すだけ。完了・列挙・キーの受け取りは 100 Hz の `usb_service`。割り込みから service を呼ぶ道は足さない。
- 常駐の口は両機種で同じ `usbp_irq_attach(const struct usb_pci_fn *, int (*isr)(void *), void *arg)` と `usbp_irq_detach` (sys/include/usb_platform.h)。PC-98 は今の `usb_resident_irq_attach/detach` をこの名前にし、handle の引数を外す。
- attach が 0 を返せば `has_irq = 1` で、`ohci_start` が MIE を立てる。ISR は割り込み禁止の中で呼ばれ、`USBP_IRQ_HANDLED` (装置の線は下ろし済み) か `USBP_IRQ_NONE` を返す。EOI はその後。
- 登録の枠は `&hc->pci` で引く (`struct usb_hc` は動かない)。外す時は、装置の割り込みを止める (`ohci_kill`・`ohci_start` の失敗の道が先に行う) → 線の登録を外す、の順。
- PowerMac の割り込みの段 (N11) は P2 の前でも後でもよい。前は `usbp_irq_attach` が -1 を返し見回りで動く。

| 機種の口 | PC-98 | PowerMac |
|---|---|---|
| 探す | `pci_get` + `pc98_usb_is_ohci` | device tree の USB の根 + class 0c0310 (`pm_usb_scan`) |
| 静める | 共通の `ohci_takeover` (sys/dev/usb/ohci_takeover.c)、早い段の EHCI の引き渡し | 共通の `ohci_takeover` |
| tick | `PC98_TICK_USB`。予算と idle の追い付きは共通の usb_shell.c | `PM_TICK_USB`。同じ usb_shell.c |

## 7. 媒体
| 媒体 | 変わる事 |
|---|---|
| PC-98 の起動 FD・MINIMAL | cd.mod 13,168 B → atapi.mod 約 5 KB。kernel に ISO9660 が増える。USB は今も後も無い |
| PC-98 の NORMAL・HDD の /boot | usb.mod 1 本 → 5 本 (usb・ohci・usbkbd・usbmouse・xgip) |
| PowerMac の MINIMAL | 6 本 (usb・ohci・usbkbd・usbstor・usbmouse・atapi)。hidpad と xgip は NORMAL |
| PowerMac の救済 FD・配布 CD の root | 導入に要る 4 本 (usb・ohci・usbkbd・atapi)。一覧は build/packages.yaml の `fdroot` と build/targets/ppc-powermac.mk |

- 荷物: PowerMac の MINIMAL は 118 → 133 項目 (USB・ATAPI 5、GEM 1、sqlite 1、音 8) で、上限 128 (userland/lib/rt/pkg.h の `PKG_MAX_ENTRIES`) を越える。N2 の C0 で自動で分ける。上限は変えない。
- tools/ppc/install_packages.py の `required` に /boot/usb.mod・ohci.mod・usbkbd.mod を足す (PowerMac は USB の鍵盤しか無い)。
- 名前は全部 8.3 に収まる。実機の /boot/cd.mod は新しい kernel が開かない。lan.mod と同じく、次の更新の後に消す。

## 8. 段
| 段 | 中身 | 前提 | 大きさ | 状態 (2026-12-23) |
|---|---|---|---|---|
| U1 (両機種) | クラスを登録の形に、DMA の区切りを OHCI へ。部品の数は同じ | nic S0 | 1 日 | 済み |
| U2a (PC-98) | usb.mod 1 本のまま、HC の開始を RUNNING の後へ、usbp_* を常駐へ、読む条件 | U1 | 1 日 | 済み |
| U2b (PC-98) | 契約と ohci.mod | U2a、mod-build M1、nic S4 | 1 日 | 済み |
| U3 (PC-98) | usbkbd.mod・usbmouse.mod・xgip.mod | U2b | 1 日 | 済み |
| C1 (PC-98) | ISO9660 を常駐へ、atapi.mod | mod-build M1、nic S4 (U と独立) | 1 日 | 済み |
| U4 | 文書 | U3・C1 | 半日 | 済み |
| P1 (PowerMac) | atapi.mod | C1、N2 の C0、mod-build M1 | 半日 | 済み |
| P2 (PowerMac) | usb・ohci・usbkbd・usbmouse を 1 段で | U3、N2 の C0、mod-build M1 | 1 日 | 済み |

全段の共通: 実装者は触った機種の `make all` と下の検査を回す。import の表は組んだ .o の `nm -u` から作り、`input_measure_*`・`tick_probe_*` が未定義に出たら止まって報告 (U103)。tests/registry.config_sources.toml は道具で作り直す。新しいソースを足す段は src_owner・build_sources・include_layers・link_layers・collection_contract・c_dialect・x86_pcat_common_compile も回す。部品を足す段は tools/module_schema.py (と生成物)・build/core.yaml・sys/include/config.h・build/sources/ownership.mk・tools/ci/replay も触る。

### U1
- 触る: sys/dev/usb の usb_core.h・usb_classes.c → usb_class.c・usb_enum.c・usb_hub.c・hid_kbd.c・hid_mouse.c・usb_dmamem.c → ohci_dmamem.c・ohci_init.c、sys/platform/pc98/usb_module.c、sys/platform/powermac/input_keymap_backend.c の `pm_usb_boot`、build/platform/pc98.mk と共通の一覧、試験の台 (tests/support/fixtures/input_policy の xgip.c・xusb.c・hid_enum.c・usb_clock.c、tests/input の xgip_host.py・input_work_hid.py、tests/system/ppc_dma_pool.py)、tests/registry.toml。
- やる事: `usb_class_register` と芯の表。機種の体が HC を始める前に xgip・鍵盤・マウスを登録する。EX_A6 は表を回し、行は `cls->log` が在る時だけ出す (鍵盤とマウスに今の HID の行の書式)。`usb_hc_ops` に `buf_alloc/buf_free`、`usb_dmamem_alloc/free` は inline。
- 消す: `usb_classes[]`、`USB_XGIP_PAD`、EX_A6 の `&hid_*_class` の比較。
- 検査: xgip_host (並びの固定を「登録されている」に)・input_work_hid・input_work_context・usb_stat・irq12_delivery・ppc_dma_pool・b04_boot_lifetime。
- 終わり: 両機種の起動の行と動きが今と同じ。

### U2a
- 触る: sys/platform/pc98 の usb_module.c・usb_module_runtime.c・usb_resident.{c,h}・usb_load.c、tools/prototypes/usb_imports.def、build/platform/pc98.mk。
- やる事: `usb_module_init` は `struct pc98_usb_core` を埋めるだけにし、RUNNING の後に常駐が HC を始める。usbp_* (入力の 3 本も) を常駐へ。`in_service`。§5 の読む条件。`usbp_irq_attach/detach` の名前にする。
- 消す: `pc98_usb_module_owner`、参照の取り返しと handle の引数、`usb_resident_tick_set` の外す枝、tick の失敗で全 HC を dead にする輪、HC が動かない時に部品を返す道。
- 検査: block_module_pairs・input_work_hid・usb_stat・irq12_delivery・pcm_boot_order・x86_pcat_common_compile。
- 終わり: OHCI の無い機械は usb.mod を読まない。在る機械は今と同じ。

### U2b
- 触る: sys/include/usb_driver_contract.h・sys/dev/usb の usb_parts.{c,h}・usb_core_body.c・ohci_body.c (新)、usb_module.c (消す)、usb_resident.{c,h}・usb_load.c、tools/prototypes の usb_imports.def と ohci_imports.def (新)、部品の表 (usb・ohci)。
- やる事: §4・§5 の形。渡し役は `usb_hc_dead` の 1 本。クラス 3 つはまだ usb.mod に同居し、`usb_module_init` が登録する。行は `[usb] usb rc=`・`[usb] ohci rc=`。ohci.mod は core.yaml の tags [programs]。
- 消す: `struct pc98_usb_core`、`pc98_usb_module_start`、`[BOOT] usb module rc=` の行。
- 検査: U2a と同じ + gfx2_layer_module_inputs・gfx2_r1_retired・v86_mouse_pack・kkc_link・awacs_boot・gfx2_sync_package・deploy_generation。
- 終わり: /boot に usb.mod と ohci.mod。鍵盤・マウス・パッドは今と同じ。ohci.mod を外した像は 1 行を出し USB なしで起動する。

### U3
- 触る: sys/dev/usb の usbkbd_body.c・usbmouse_body.c・xgip_body.c (新)・usb_parts.c・usb_core_body.c・hid_kbd_map.c、usb_load.c の表、鍵盤の表の getter (常駐)、sys/platform/powermac/usb_key_report.c、import の表 3 本 (新)、部品の表 (3 行)、tests/input/xgip_host.py、tests/support/fixtures/input_policy/work_edges.inc。
- やる事: 渡し役 +7 本。クラスの登録は常駐が RUNNING の後に行う。usbkbd は getter で表を読む。usb_key_report.c は常駐の `hid_jp_backend.compat_sc` を直に読む。
- 消す: usb.mod からクラス 3 つと hid_jp.c、`hid_kbd_sc` (製品の呼び手なし)、製品の pad2_map.c・pad2_table.S。
- 検査: U2b と同じ + xgip_host、input_work_hid の変異の目印。
- 終わり: /boot に 5 本。クラスを 1 本外した像は 1 行を出し、その機器だけ動かない。

### C1
- 触る: sys/dev/ata の cd_module.{c,h} → atapi_module.{c,h}・cd_body.{c,h} → atapi_body.{c,h}、sys/fs/isofs/iso9660.c、build/platform/pc98.mk、sys/conf/features/cd.mk、sys/platform/pc98/kernel_boot_memory.inc、sys/platform/powermac/ide_boot.c (名前だけ)、import の表 (改名)、部品の表 (行 20 を足し行 4 を消す)、build/packages.yaml の注、tools/ops/check_arm_compile.py。
- やる事: 常駐が `vfs_register_fs(&iso9660_ops)` を `atapi_module_load` の前に呼ぶ。§5 の ATAPI の形。atapi.mod は tags [core]。
- 消す: cd.mod、`SYS_CD_MOD`、`cd_module_abort`、`.detach`、`body_contains`、登録の参照、iso9660.c の `OS32_CD_MODULE` の枝。
- 検査: atapi_mount・atapi_mount_regress・pc98_loop_mount (+regress)・block_module_pairs・awacs_boot・input_exec_command・netcd_read_deadline・pcm_boot_order・pcm_route・gfx2_sync_package・gfx2_gf_detach・deploy_generation・ppc_ata_guest・ppc_netcd・ppc_hdd_install_7450。変異の目印は移った先へ。
- 終わり: ドライブの無い機械は ATAPI のページが返る。NETCD と loop に読み取り専用で装着した CD の .iso は、ATAPI 部品なしで読める。

### U4
- 触る: docs/decisions/usb/USB_DESIGN.md (ファイルの割り当て)・docs/05_drivers.md・docs/08_build.md・docs/design/drivers/ata/atapi.md・docs/decisions/realhw/RA266.md、スキル os32-realhw-update に cd.mod を消す時期の 1 行。検査は文書の検査と lint。

### P1・P2 (os32powerpc)
- P1 触る: sys/platform/powermac/ide_boot.c、常駐の一覧から ATAPI の静的の分、root の一覧 2 つ。
- P2 触る: `pm_usb_boot`・`pm_usb_scan` (`controllers[]` を `usb_hcd.hc` に、HC の開始を `usb_parts_hc_start` に)、部品の表、`C_PLATFORM_USB`、root の一覧 2 つ、install_packages.py の `required`。
- 検査: ppc_hdd_install_7450 (+7400・failure・reinstall・replace)・ppc_install_media・ppc_fd_media・ppc_fd_boot、P1 は ppc_ata_guest・ppc_netcd、P2 は ppc_usb_lan・ppc_usb_lanq・b04_boot_lifetime。
- 終わり: 静的な USB・ATAPI が kernel に残らない。起動の部品の行が PC-98 と同じ。

## 9. 受入 (PM、利用者の入口)
- NP21/W (OHCI なし): `[usb] no OHCI candidate` だけで USB の部品の行が無い。CD の像を付けて `ls /cd0`・cdinst、付けずに `[cd] no ATAPI drive` の行、NETCD の /cd0。
- 実機 Ra266 (U3・C1 の後に更新 1 回): `[usb]` の 5 行が rc=0。USB の鍵盤でシェルを打つ、GUI でマウス、パッドを起動の後に挿して使う、鍵盤を抜いて挿し直す、CD を読む。
- PowerMac (QEMU mac99 と実機、P1・P2 の後): RAM の root と HDD の root の両方で、ロゴの間に USB の鍵盤の Esc が効く。シェルを打つ、マウス、CD からの導入。**救済 FD・物理 CD の像で USB の鍵盤が打てる。**
- 両機種で同じ行: `[usb] <名> rc=`・芯の行・IRQ の行。PowerMac だけの行は無い。

## 10. 作らない物
起動の後の部品の読み込み・入れ替え、部品を降ろす事、クラスの登録を外す事、つながった機器を見て読む形、HC が死んだ後の戻し、HC が動かない時に部品を返す道、参照の数え、割り込みの中での処理、荷物の上限の引き上げ、部品が部品を直に import する仕組み。

## 11. 未確認
部品のファイルとページの実寸 (ohci.mod の 3 ページは見込み)、常駐の増減の実測、PowerMac の root と FD 像の空き、HDD の root から 4 本を読む時間 (Esc の受付が縮む分)、層の検査が sys/dev/usb/usb_parts.c を両機種の常駐に置く形を通すか。

## 12. 経緯
- 2026-12-23: U110・U111 を受けて起草し、3 者のレビューの採否で確定した。
- 起草からの主な変更: DMA の区切りを ohci.mod へ、渡し役を 8 本に、公開と HC の開始を RUNNING の後に、参照の数えを廃止、PowerMac の移行を 1 段に、U2 を 2 段に。
