# USB 2.0 のホスト EHCI — ehci.mod (TASK_USB_CLASSES の段 E0〜E5)

> 状態: **現行 (2026-12-24)** — 設計は確定、実装は未着手。E1 を始める 3 つの条件 (§10) のうち、仕様書は 2026-12-24 に手元に置いた。残りは Ra266 の HCCPARAMS の実機の読みと、仕様の実装の許諾の扱い (ユーザーの判断)。E0 は待たない。段の状態は票 TASK_USB_CLASSES が持つ。
> 出所: fable が起草し、Opus と sol がレビューした。確定 2026-12-24。

範囲は非同期の列 (control・bulk) だけで、周期の列・TT/split は作らず、KAPI も利用者の入口 (コマンド・文言) も足さない。芯は [USB_DESIGN](USB_DESIGN.md)・[USB_PARTS_DESIGN](USB_PARTS_DESIGN.md)、並ぶ設計は [USB_STORAGE_DESIGN](USB_STORAGE_DESIGN.md) (以下 usb-stor。段 B1 もここ)・[USB_AUDIO_DESIGN](USB_AUDIO_DESIGN.md)・[USB_MIDI_DESIGN](USB_MIDI_DESIGN.md)。「境目 N」は票 TASK_USB_CLASSES の「設計どうしの境目」の N 番。
手本 `FB:` = FreeBSD f22d6599 `sys/dev/usb/controller/` の ehci.c・ehci.h・ehcireg.h・ehci_pci.c と `sys/dev/usb/usb.h` (BSD-2)。ファイル名の無い行番号は ehci.c。
EHCI 1.0 の仕様書は、Intel が公開している PDF を E1 の前に PM が取って手元に置く (リポジトリには入れない)。それまで仕様の節を出所にした所は「仕様 (記憶)」。

## 0. 実物の確認と、計画・票との食い違い
### 0-1. 実物
| 物 | 場所 | 事 |
|---|---|---|
| Ra266 のカード | RA266 §1-1、票 TASK_USB §0・§3 | I-O DATA 1394US2G-PCI。石は NEC uPD720101 (ユーザー「これのはず」、PCI の ID が合う)。0:13.0 OHCI 3 ポート・0:13.1 OHCI 2 ポート (1033:0035)、0:13.2 EHCI (1033:00e0)。BAR0 は OHCI 4 KB・EHCI 256 B。QuickSilver にも同じ石のカード。線は OHCI irq 6・10、**EHCI irq 3 は 82557 と共有** (票 TASK_PCI_IRQ_ROUTE §2) |
| EHCI の今 | sys/dev/usb/ehci_handoff.c の `take_ownership`・`ehci_early_quiesce`、ehci_quiesce.c の `ehci_quiesce`、sys/platform/pc98/usb_platform.c | 常駐 (PC-98 だけ)。早い段に BIOS から引き取り (FB:ehci_pci.c:552-595)、止めて HCRESET、CONFIGFLAG=0、USBINTR=0、BM を落とす。MEM は上げたまま。対象は 1033:00e0 だけ |
| 芯に残る OHCI | sys/dev/usb/usb_service.c の `usb_service` | UE・RHSC の判定と RHSC の許可の 3 か所 |
| HCD は 1 種 | sys/dev/usb/usb_parts.c の `usb_hcd`・`part_start`・`usb_parts_load`・`usb_parts_hc_start` | `usb_hcd` 1 つ、`part_start` の振り分けは `&usb_hcd` だけ、usb の handle は局所変数、順は 線 → start → 登録で、登録の失敗は `usb_hc_dead` |
| 根のポートの口 | usb_core.h の `enum usb_rh_op`・`struct usb_hc_ops`、usb_explore.c の `reset_port`・`alloc_device`・`usb_explore_step`、ohci_roothub.c の `ohci_rh_port` | 状態はハブの形 (bit 9 低速・bit 10 高速)。口は待たない。知らない op は `-USB_E_INVAL`。再 reset は ep0 を 8 に決め打ち |
| ハブ | sys/dev/usb/usb_hub.c の `hub_iface`・`hub_attach` | 割込み IN の xfer が作れないと attach が失敗する |
| xfer の約束 | usb_xfer.c の `usb_xfer_start`・`usb_xfer_notify`・`usb_xfer_stop`・`usb_xfer_unsetup_step`・`usb_xfer_service`、usb_req.c の `usb_req_kick` | 2 組を交互。取り消し・返却の前に「`ops->frame` が 2 進むまで」待つ (式は tests/registry.toml の変異 `early_notify`・`early_free` の目印)。control は常に `short_ok` |
| tick の予算 | sys/kern/irq/tick_budget.h、tick_budget.c、sys/platform/pc98/usb_resident.c | 枠 120 μs、USB の予約は 3 台 × 30 = 90 μs。「残り > 予約」の時だけ走る |
| DMA・キャッシュ | sys/include/memmap.h の `MEM_DMA_POOL_BASE`・`MEM_DMA_POOL_SIZE`、sys/kern/mm/dma_pool.h の `DMA_POOL_MAX_BYTES`、sys/platform/powermac/usb_boot.h、powermac/usb_platform.c | PC-98 は池 32 ページ (Ra266 で今 19)。PowerMac は専用 16 ページ・HC 3 台・キャッシュ禁止の面・BAR はページ整列だけ |
| 部品 | sys/conf/modules.mk、tools/module_schema.py、sys/dev/usb/ohci_body.c の `ohci_module_init` | 番号 22 は予約。行は今 23、上限 32。OHCI の置き場は 3 台。PowerMac の USB はまだ静的 |
| 道具 | HW_BASIC_DESIGN §2、build/core.yaml、QEMU 10.2.1 の `-device …,help` | シェルの `hw` (hwdev.mod、kdebug が動く像) が BAR の MMIO を読める。QEMU の pci-ohci に `masterbus`・`firstport`・`num-ports`、usb-kbd の `usb_version` の既定は 2 (動かしてはいない) |
### 0-2. 食い違い (7 件)
| # | 計画・票・依頼 | 実物 | この設計 |
|---|---|---|---|
| 1 | 依頼「高速のハブの下の低速・全速は動かない」 | ハブ自体が EHCI では動かない (割込みの端点が必須) | ハブは OHCI へ渡し、下は今と同じ全速で全部動く (**PM 決定**) |
| 2 | USB_DESIGN §4-9-2・§5-2: 枠表、PSE、3 ページ | 周期の転送を流さない | 枠表なし・PSE なし・2 ページ |
| 3 | USB_DESIGN §10: `usb_fake_ehci_min.c` と検査 F2・F3 | tests に EHCI を読む検査が 0 | E1 の偽 EHCI で持つ |
| 4 | 計画 E4「受け渡しは QEMU で試せない」 | pci-ohci に masterbus が在る | E4b・E5 の受入に入れる |
| 5 | 計画 E0「番号 22 の行」 | 行だけでは組む物が無い | 行・組み・配布は E5 で 1 回 |
| 6 | 計画は E の前提に PowerMac の P2 を書いていない | PowerMac の USB は静的 | E5b は P2 の後 |
| 7 | RA266.md §6 は同じカードを「ギガビット LAN + 1394 + USB 2.0」と書く | 起動ログに見えるのは USB の 3 機能だけ | 設計に効かない。文書は PM |
## 1. 線引き
規則は 1 つ: **EHCI の根のポートに残すのは「高速で、端点が bulk だけの機器」。ほかは全部、今までどおり OHCI。**
| カードの口に挿した物 | 行き先 | 速さ | 今との違い |
|---|---|---|---|
| USB メモリ・HDD・DVD・カードリーダ (高速、bulk だけ) | EHCI | 高速 | **速くなる** |
| 鍵盤・マウス・パッド・SC-8820・全速の音 | OHCI (低速は RESET の要求の時、全速は reset の後 PE=0 で PortOwner) | 今と同じ | 起動の時に 1 台あたり 約 0.35〜0.4 秒遅れる (探索の 300 ms + reset 50 ms) |
| ハブ、割込み・iso の端点を持つ高速の機器 | OHCI (構成記述子を読んだ後 PortOwner) | 全速 | 使えるまで 約 0.5 秒遅れる |
| ハブの下の全部 | OHCI (ハブごと) | 全速 | 無し。**ハブ越しの USB メモリは全速のまま** |
- 判定は芯が 1 か所 (usb_enum.c)。構成記述子の端点の型だけを見る。渡した口は、抜くと EHCI に戻る (仕様 (記憶) §4.2.2)。
- 見せ方 (PM 決定): 起動の記録の 1 行 `[usb] B:D.F port=N: not bulk-only, moved to USB 1.1 (full speed)`。低速・全速の機器を渡す時は行を出さない。速さは usb-stor の登録の行。
## 2. FreeBSD から変えた所 (D4 は欠番。低速の機器は FB どおり RESET の要求の時に渡す)
| # | FB | OS32 | 理由 |
|---|---|---|---|
| D1 | 周期の列を用意し PSE を立てる (ehci.c:255-260、:345-498) | 非同期だけ。`USBCMD = ITC_1 \| (FLS の今の値) \| ASE \| RS`。以後の USBCMD の書きは読んで足す | 割込み・iso を EHCI で流さない。DMA が 1 ページ減る |
| D2 | 割り込みで完了を拾う (:252、:1450-1516) | **USBINTR=0 のまま**。service が USBSTS を読む | 処理は service だけ (U111)。irq 3 は 82557 と共有。PowerMac は線が無い |
| D3 | TT/split (:1946-1953) | ハブと bulk でない機器を `ehci_disown` (:2984-2994 と同じ書き) で渡す。NetBSD の uhub.c「disowning」が近い手本 (BSD-2、手元に写し無し) | TT/split と EHCI の割込みを作らない |
| D5 | reset は口の中で眠る。根は 200 ms (:3324-3337、usb.h:116) | PR を立てて戻り、50 ms 後の STATUS で下ろす (規格値、usb.h:104) | 口は待たない約束 (ohci_roothub.c の頭の註) |
| D6 | 64 bit の欄を常に持つ (ehci.h:203-204) | HCCPARAMS の 64 bit が立つ HC は断る | 1 ページに 5 台分が入らない。値は E1 の前に実機で読む (§10) |
| D7 | 返す前に doorbell、4 ms、doorbell、4 ms (:3815-3848) | 時間でなく「doorbell が一巡した数」を数える (§5 の `ehci_frame`) | 10 ms の service と時間の刻みがずれても、外した後の doorbell が 1 回は一巡してから返る。usb_xfer.c の式は変えない |
| D8 | HSE は表示だけ (:1474-1481) | `usb_hc_dead` | OHCI の UE と同じ |
| D9 | 電源の後に待つ (:3226) | start では待たない | 探索が RESET の前に 300 ms 待つ |
| D10 | RS の後すぐ CONFIGFLAG=1 (:263) | start では立てず、登録が通った後の `ehci_online` で立てる | 登録の確保が失敗した時に、口が OHCI に残る |
## 3. 部品と読む順
- 部品 **ehci.mod**、番号 **22** (境目 8: usbstor 26・usbaudio 27・usbmidi 29・fatx 30)。`dependencies=(14,)`、上限は OHCI の行と同じ値、export は `initialize` の 1 口。常駐に残る物: ehci_handoff.c・ehci_quiesce.c、読み手 usb_parts.c。
```text
機種の体:  usb_parts_load(usb, ohci, クラス…)                 // 今のまま。usb の handle は static に残す
           EHCI の機能が在り、早い段の静止が通っている時だけ:
               usb_parts_load_hcd(&ehci の依頼, &usb_ehcd)    // 行 "[ehci] module rc=%d pair=%08x"。失敗は usb_ehcd を 0 にして続く
           OHCI の HC を全部始める → usb_ehcd.ops が在れば EHCI の HC を始める → tick を登録し service を 1 回
usb_parts_hc_start(hcd, hc):                                  // 順は今のまま (線 → start → 登録)。足すのは 3 つ
    hc->ops = hcd->ops;  線を取るのは hcd->isr が在る時だけ   // EHCI は NULL: 取らず、"IRQ unavailable" の行も出さない
    start → hc_register。失敗は今の道 (usb_hc_dead → kill)   // EHCI はここまで CONFIGFLAG=0 で、口は OHCI のまま
    登録が通った後、ops->online が在れば呼ぶ                  // EHCI: CONFIGFLAG=1。ここで初めて口が EHCI へ来る
```
- OHCI が先・EHCI が後: 口を渡した瞬間に OHCI が動いている。探索は最初の service まで走らないので 2 度列挙しない。
| 機械 | 読む部品 | 動き |
|---|---|---|
| OHCI + EHCI (Ra266・QuickSilver のカード) | usb・ohci・クラス・ehci | §1 |
| OHCI だけ (PowerMac の内蔵、mac99) | usb・ohci・クラス | 今と同じ。ehci.mod は読まない |
| EHCI の口に OHCI の companion が無い (QEMU の usb-ehci 単体) | 同上 + ehci | 高速の bulk の機器だけ動く |
| OHCI が 1 つも無い / USB なし (NP21/W) | 無し | 今と同じ `[usb] no OHCI candidate`。EHCI だけで立てる道は作らない |
- 失敗の道: (1) ehci.mod が読めない・登録の失敗・`ehci_start` の失敗 → CONFIGFLAG は 0 のままで全部の口が OHCI = 今の動き。(2) BM を上げた後の失敗 → `usb_hc_dead` (DMA は隔離、OHCI は続く)。(3) 早い段の静止が失敗 → 今と同じ。
## 4. 境目の宣言
```c
/* sys/dev/usb/usb_core.h */
enum { USB_HCI_ERR = 1u, USB_HCI_ROOT = 2u, USB_HCI_DONE = 4u };   /* 新設。intr_collect の戻り */
enum usb_rh_op { /* 今の 9 個 */ ..., USB_RH_DISOWN };              /* 新設、末尾。0 = 渡した。OHCI は今の default で -USB_E_INVAL */
#define USB_PORT_DISOWNED 31u                                      /* 新設。状態の bit: この口は companion の物 */
#define USB_RESET_DEADLINE_MS 500u                                 /* 新設。usb_explore.c の 50 を置き換える。成功の道の速さは同じ */
struct usb_hc_ops {
    /* 今の 12 本はそのまま。意味を 2 つ書き足す:
     *  intr_collect: W1C して USB_HCI_* を返す (OHCI: UE→ERR、RHSC→ROOT、ほか→DONE)
     *  frame: 単調な 16 bit の数。2 進めば、列から外した記述子を返してよい
     *         (OHCI: フレーム番号。EHCI: 一巡した doorbell の数) */
    void (*rh_idle)(struct usb_hc *);   /* 新設、NULL 可。探索が EX_X9 に着いた時。OHCI は RHSC の許可、EHCI は NULL */
    void (*online)(struct usb_hc *);    /* 新設、NULL 可。hc_register が通った後に 1 回。EHCI は CONFIGFLAG=1、OHCI は NULL */
};
/* sys/include/usb_driver_contract.h */
int ehci_module_init(struct usb_hcd *out);   /* 新設。.isr = NULL、.hc = static 1 個、.hc_max = 1 */
/* sys/dev/usb/usb_parts.h・usb_parts.c */
extern struct usb_hcd usb_ehcd;                                              /* 新設。読めていなければ全部 0 */
int usb_parts_load_hcd(const struct module_request *q, struct usb_hcd *out); /* 新設。usb が RUNNING の後。依存は static の usb_owner。
                                                                                負なら *out を 0 にして返す */
int usb_parts_hc_start(const struct usb_hcd *hcd, struct usb_hc *hc);        /* 引数を 1 つ足す。足す物は §3 */
/* part_start (usb_parts.c): part_out が &usb_hcd か &usb_ehcd なら HCD の initializer として呼ぶ */
/* sys/platform/pc98/usb_probe.h */
int pc98_usb_ehci_function(u32 index, const struct pci_dev *dev, struct usb_pci_fn *out); /* 新設。0 = 早い段で静止済み */
```
```c
/* sys/dev/usb/ehci_priv.h (新設)。装置の記録と CPU の影を分ける (ohci_priv.h と同じ決まり) */
struct ehci_qtd_hw { le32_t next, altnext, token, buf[5]; };            /* 32 B */
struct ehci_qh_hw  { le32_t link, endp, endphub, cur; struct ehci_qtd_hw ov; };  /* 48 B。64 B の区切りに置く */
struct ehci_qtd { struct ehci_qtd_hw *hw; u32 bus, len; u8 stage; };  struct ehci_qh { struct ehci_qh_hw *hw; u32 bus; struct ehci_qh *sw_next, *sw_prev; };
struct ehci_set { struct ehci_qh *qh; struct ehci_qtd *td; u8 ntd; struct usb_dma setup; };  /* td は control 3 個、bulk 1 個 */
struct ehci_xp  { struct ehci_set sets[USB_DMA_SETS]; u8 last; };   /* x->hcpriv。last = 今回使った最後の qTD の番号 */
struct ehci_mem {                                   /* hc->hcpriv。kmalloc */
    u32 op;                                         /* CAPLENGTH */
    struct ehci_qh head;                            /* 番兵 */
    u8 qh_used[31], qtd_used[64];                   /* ページ A: 64 B × 32 (番兵 + 31) と 32 B × 64 */
    struct { struct usb_dma dma; u8 used; } cfg[2], small[48];   /* ページ B: 512 B × 2 + 64 B × 48 = 4,096 B */
    u32 reset_ms[USB_RH_PORTS_MAX]; u8 reset[USB_RH_PORTS_MAX];  /* reset: 0 無し / 1 PR を立てた / 2 PR を下ろした */
    u16 c_reset, bells;                             /* bells = 一巡した doorbell の数 */
};
```
- 数: 機器 1 台 = ep0 (QH 2・qTD 6) + bulk IN・OUT (QH 4・qTD 4) + small 4 個 (SETUP 2、usb-stor の 64 B ×2)。5 台 = QH 30・qTD 50・small 20 + 探索 1。uPD720101 の 5 ポート全部に USB メモリを挿した形が入る。
- **bulk は 1 xfer = qTD 1 個・最大 16 KB** (境目 6)。`xfer_alloc` は `x->max_len` (usb-stor の B1 の欄。無い xfer は `buf.size`) が `USB_BULK_MAX` を超えれば `-USB_E_INVAL`、数は決めない。`xfer_enter` は `x->len` と `x->buf.bus` だけを見る。緩衝は「ページ整列か 1 ページに収まる」(B1 の約束) ので、qTD の番地 5 個に必ず収まる。
- 確保の失敗: `buf_alloc`・`xfer_alloc` は `-USB_E_NOMEM` (芯とクラスの今の道)。start の DMA の失敗は取った分を返して `-USB_E_NOMEM`。
- 再投入と返却: 完了した xfer の再投入は待たない (FB と同じ。もう 1 組へ切り替える、usb_xfer.c の `usb_xfer_start`)。取り消しの通知と `xfer_free` は `frame` が 2 進んだ後 (芯の今の式)。HC が dead の後は何も返さない。
- import (tools/prototypes/ehci_imports.def 新設): OHCI の 10 本 + `usbp_ms` + `ehci_quiesce`。
## 5. 手順 (手本の行)
| 口 | 中身 | 手本 |
|---|---|---|
| `ehci_start` | (1) HCCPARAMS bit 0 が立てば断る。N_PORTS (15 まで) (2) `ehci_quiesce` (常駐: 停止 → HCRESET → CF=0) (3) 2 ページを取り、番兵の QH を作って sync: `endp` = EPS 高速 \| H、`endphub` = Mult 1、`link` = 自分 \| QH、`cur` = 0、overlay は next・altnext = T、token = HALTED (4) BM を上げる (5) ASYNCLISTADDR、USBINTR=0、USBCMD (D1)、HCH が落ちるのを 100 × 7.8 ms まで待つ (6) `HC_RUNNING`、行 `[usb] ehci B:D.F ports=N hcs=%08x hcc=%08x`。**CONFIGFLAG には触らない** (0 のまま) | FB:280-343・:500-527・:227-278 |
| `ehci_online` | CONFIGFLAG=1 (D10)。PPC が立てば全ポートに PP | FB:263・:3358-3360 |
| `ehci_kill` | USBINTR=0、USBCMD=0、BM を落とす。待たない | FB:203-207 |
| `ehci_intr_collect` | USBSTS の HSE・PCD・INT・ERRINT・IAA を読み W1C。HSE→ERR、PCD→ROOT、ほか→DONE | FB:1463-1470 |
| `ehci_xfer_alloc` | control・bulk だけ (ほかは `-USB_E_INVAL`)。2 組: QH 1 + qTD (control 3・bulk 1)、control は SETUP の 8 B (small) | FB:3393-3637 |
| `ehci_xfer_enter` | qTD の token = ACTIVE \| PID \| CERR 3 \| 長さ \| toggle。**control、データ在り**: SETUP (toggle 0、next = DATA) → DATA (toggle 1、next = STATUS、**altnext = STATUS**) → STATUS (逆向き、0 B、toggle 1、next = T)。**データなし** (SET_ADDRESS など): SETUP (next = STATUS) → STATUS (IN)。DATA の qTD は使わない。書いていない altnext は T。**bulk**: DATA 1 個 (next・altnext = T、toggle は書かない)。**QH**: `endp` = 番地 \| 端点 \| EPS 高速 \| MPS \| NRL 8 (control は + DTC)、`endphub` = Mult 1 (ほかは 0)、`cur` = 0、overlay は next = 最初の qTD、altnext = T、token = 0 (bulk は `pipe.toggle` を bit 31)、buf 5 個 = 0。番兵の後ろへ繋ぐ (新しい QH を sync → 前の link を書いて sync) | FB:1545-1731・:1733-1993 (QH は :1914-1990)・:972-1000 |
| `ehci_scan` | 動いている xfer ごとに、まず今の組の QH を sync して overlay の token を読み、ACTIVE なら次の xfer へ (まだ)。ACTIVE でなければ qTD を順に: ACTIVE なら次の xfer へ (まだ。HC がまだ取り込んでいない時と、qTD の切れ目)。HALTED なら終わり = 失敗 (BABBLE・XACTERR・BUFERR → `USB_X_IO`、ほか → `USB_X_STALL`)。残りの長さ > 0 (short): bulk は終わり、control の DATA は STATUS へ進んで続きを見る (STATUS が ACTIVE なら「まだ」)。最後の qTD なら終わり。結果: 失敗が無く short を見たら `short_ok` で `USB_X_SHORT`、無ければ `USB_X_SHORT_NG`、どちらも無ければ `USB_X_OK`。`actual` は DATA の (長さ − 残り)。bulk の toggle を overlay から `pipe.toggle` へ。QH を列から外して `XS_CB_PENDING` | FB:1318-1379 (overlay を先に見るのは :1326-1332)・:1093-1188 (short は :1139-1148・:1364-1373)・:2147-2170、ohci_done.c の `check` の形 |
| `ehci_xfer_close` | QH を列から外す (前の link を書いて sync)。doorbell は鳴らさない (下の `frame` が鳴らす) | FB:1044-1066 |
| `ehci_frame` | USBCMD を読み、IAAD が 0 なら IAAD を足して書いて `bells++`。`bells` を返す。芯は外した後に frame を読む (usb_xfer.c の `usb_xfer_notify`・`usb_xfer_unsetup_step`) ので、数が 2 進んだ時には「外した後に鳴らした doorbell」が 1 回は一巡している | FB:2216-2230 (D7) |
| `ehci_rh_port` | 下の表 | FB:2997-3391 |

**HCD の側 (PORTSC。書く時は変化の 3 bit を落とす、FB:ehcireg.h:159。戻りは 0 で、状態は `*st` に返す)**
| op | PO=0 の時 | PO=1 の時 |
|---|---|---|
| STATUS | `reset` 1 で 50 ms 過ぎていれば PR を下ろして 2 に。2 で PR が 0 に読めたら 0 に戻し、PE=1 → `c_reset` を立て高速 (bit 10)、PE=0 で CS=1 → **PO を立てて `DISOWNED` だけを返す** (FB:3347-3351)、PE=0 で CS=0 → `c_reset` だけ (空の口には PO を立てない)。ほかは CS・PE・OCA・PP と CSC・PEC・OCC・`c_reset` をハブの形へ。`reset` が 0 でない間は RESET (bit 4) を立てる (FB:3258-3281) | 変化の bit を W1C し、`DISOWNED` だけを返す |
| RESET | CS=1 で line が K (低速) → PO を立てて `DISOWNED` を返す (FB:3317-3321)。ほかは PE を落とし PR を立て、時刻を覚えて `reset` = 1 (FB:3324-3325) | 書かない。`DISOWNED` |
| CLEAR_* / SET_POWER | CLEAR_RESET は `c_reset` を消す。CLEAR_CONNECT・ENABLE_CHANGE・OVER_CURRENT は CSC・PEC・OCC を W1C (FB:3186-3197)。CLEAR_ENABLE は PE と PR を落とし `reset` = 0 (FB:3154-3155)。SET_POWER は PP (FB:3358-3360) | 書かない。`DISOWNED` |
| DISOWN | CS=1 なら PO を立てて 0 (FB:2984-2994)。CS=0 は `-USB_E_INVAL` | 0 |

**芯の側 (DISOWNED の全分岐)**
| 場所 | 起きる時 | 動き |
|---|---|---|
| `reset_port` の RESET・STATUS の後 (usb_explore.c) | 低速 (RESET の戻り)、全速 (reset の後 PE=0) | `!e->hub` で状態に `DISOWNED` が在れば -2。呼び手は**行を出さず** `reset_phase = 0`、`EX_ERR` へ。`EX_ERR` は子が在れば返し、CLEAR_ENABLE は HCD が書かない、次のポートへ |
| usb_enum.c の構成記述子を読んだ後 | 根のポート・高速・端点に bulk でない物が在る | `rh_port(DISOWN)` が 0 なら §1 の行を出して `EX_ERR` (抜かれた時と同じ道で子を返す) |
| P0・R0B・R2B・A6 の STATUS | PO=1 の口を見回った時 | 接続の bit が無いので、今の式のまま P0 か R0B で次のポートへ (直し無し)。PO を立てるのは上の 2 か所だけで、どちらも `EX_ERR` を通るので、PO=1 の口に子は残らない |
| 渡した口から抜く | PO が 0 に戻る | 次に挿した時の CSC を今の P0 の道で拾う |
- 芯のほかの直し (E0): usb_service.c の UE・RHSC の判定を `USB_HCI_ERR`・`USB_HCI_ROOT` に、RHSC の許可を `rh_idle` に。usb_explore.c の reset の期限を定数に、再 reset の後の ep0 の大きさを `speed == USB_SPEED_HIGH ? 64 : 8` に。
## 6. BIOS からの引き取り・共有 IRQ・DMA・キャッシュ
- **引き取り**: 今の早い段のまま。`ehci_start` はやり直さず、「quiet」と出た機能だけを始める。PowerMac は同じ `ehci_early_quiesce` を `pm_usb_scan` から呼ぶ (OF は EHCI を使わない見込み)。
- **共有 IRQ**: EHCI は線を取らない (D2)。USBINTR は早い段から 0 のままで、irq 3 に EHCI は 1 度も出ない。`USB_HC_SLOTS` (割り込みの枠と tick の予約 90 μs) は **3 のまま変えない**。ポートの変化は service が USBSTS の PCD を読む。
- **DMA**: PC-98 は EHCI 2 ページ。Ra266 は 19 → 21、大容量の 16 KB と音の 2 ページを足して 27 / 32。qTD の番地はページ単位で、池の割当は 64 KB をまたがない ([HW2])。PowerMac は専用 16 ページで、mac99 は OHCI 2 + EHCI 2 + usb-stor 4 = 8、QuickSilver は HC 5 台で 10 + 4、音の 2 を入れて 16 (残り 0)。機種ごとの表は [USB_AUDIO_DESIGN](USB_AUDIO_DESIGN.md) の大きさの節。
- **キャッシュ (PowerMac)**: QH・qTD・緩衝は全部 `usbp_dma_alloc` の面 (キャッシュ禁止)。装置の欄は `dma_le32_put/get`、レジスタは `mmio_rd32_le/wr32_le`。列に繋ぐ前・doorbell の前・状態を読む前に `usbp_dma_sync`。足す仕組みは無い。
## 7. 挿し替え
| 操作 | 起きる事 |
|---|---|
| USB メモリを直に挿す | PCD → 探索 → 300 ms → reset 50 ms → 高速 → 列挙 → クラス |
| 転送の途中で抜く | qTD が XactErr で止まるか期限切れ → `USB_X_IO` / `USB_X_TIMEOUT`。探索が子を返す (外す → doorbell の数が 2 進む → 返す) |
| reset の途中で抜く | PE=0・CS=0 → PO は立てず、今と同じ `reset failed` の 1 行 |
| ハブを抜いて同じ口に USB メモリ | 高速で上がる (E5 の実機の確かめ。戻らない石でも全速で動くだけ) |
## 8. 触るファイルと行数・大きさ (全部見積もり)
| 置き場 | ファイル | 行 |
|---|---|---|
| ehci.mod (新設) | sys/dev/usb/ ehci_regs.h 70・ehci_priv.h 60・ehci_dmamem.c 100・ehci_init.c 140・ehci_sched.c 150・ehci_done.c 100・ehci_unlink.c 40・ehci_roothub.c 120・ehci_body.c 20 | 800 |
| 芯 (usb.mod)・ohci.mod | usb_core.h +13、usb_service.c ±8、usb_explore.c +10、usb_enum.c +22。ohci_done.c +4、ohci_init.c +6 (`rh_idle`)、E5b で ohci_body.c の置き場 3 → 4 | +63 |
| 常駐 (共通) | usb_parts.c +30、usb_parts.h +3、usb_driver_contract.h +1 | +34 |
| 常駐 (PC-98) | usb_load.c +20、usb_platform.c +25、usb_resident.c +20、usb_probe.h +2、config.h +1 | +68 |
| 常駐 (PowerMac、E5b) | usb_boot.c +30、usb_boot.h 2、usb_platform.c +10 (BAR のページの中の位置)、常駐の一覧に静止の 2 本、root の一覧 2 つ | +45 |
| 組み・表 | sys/conf/modules.mk +5、tools/module_schema.py +8 と生成物、tools/prototypes/ehci_imports.def 新 70、build/core.yaml +2、build/sources/ownership.mk、tools/ci/replay、tests/registry.config_sources.toml | — |
- 部品: text 約 7 KB + bss 約 0.8 KB = **3 ページ**、ファイル 約 11 KB。EHCI の無い機械は 0。常駐: PC-98 約 +0.7 KB、PowerMac 約 +1.8 KB。usb.mod 約 +0.3 KB。起動 FD: 部品は載らない。カーネルの 約 0.7 KB (圧縮前)。
## 9. 検査
| 段 | 触る既存の検査 | 新しい検査 (失敗の名前) | 変異 (2 本まで) |
|---|---|---|---|
| E0 | input_work_hid・input_work_context・xgip_host・usb_stat・irq12_delivery・b04_boot_lifetime・ppc_usb_lan・ppc_usb_lanq・ppc_dma_pool・block_module_pairs・x86_pcat_common_compile (結果が変わらない事。偽 HC の `intr_collect` の戻りだけ合わせる) | — | — |
| E1 | include_layers・link_layers・src_owner・build_sources・c_dialect・collection_contract | **ehci_host** (偽 EHCI = レジスタの箱と、ASYNCLISTADDR から QH・qTD を辿って台本の機器に流す解釈器。IAAD は次の一巡で落とす。約 350 行): 「ehci start order」「ehci quiesce clears CF」(F2)「ehci halt before reset」(F3)「ehci 64-bit refused」「ehci start DMA failure」「ehci CONFIGFLAG only at online」 | `ehci_quiesce` の呼び出しを消す → start order / 64 bit の断りを消す → 64-bit refused |
| E2 | — | 「ehci control with data」「ehci control without data」「ehci bulk 16K」「ehci bulk over 16K refused」「ehci descriptor exhaustion」(5 台目まで入り 6 台目で断る) | STATUS の向きを逆に → control with data / データなしで SETUP の next を DATA に → control without data |
| E3 | — | 「ehci short bulk」「ehci short control」「ehci stall」「ehci timeout」「ehci restart after completion」(待たずにもう 1 組で通る)「ehci free waits for doorbell」(完了済みの xfer を返す時も)「ehci two unlinks」 | `actual` から残りを引かない → short bulk / IAAD が立っていても数を進める → free waits for doorbell |
| E4 | — | 根のポートだけ (口を直に呼ぶ): 「ehci port status map」「ehci reset holds 50 ms」「ehci full-speed handover」(A12)「ehci low-speed handover at reset」「ehci no handover on empty port」「ehci owned port ignores writes」 | PE=0 の後の PO の書きを消す → full-speed handover / CS=1 の条件を消す → no handover on empty port |
| E4b | input_work_hid (列挙に 1 枝足すだけで結果は同じ) | 「ehci high-speed enumerate」「ehci re-reset keeps ep0 64」(最初の記述子だけ失敗 → 再 reset で成功)「ehci hub handover」「ehci handover returns child」「ehci port returns after unplug」「ehci slow service reset」(service が 100 ms 空いても reset が通る) | usb_enum.c の DISOWN の条件を消す → hub handover / 再 reset の ep0 を 8 に戻す → re-reset keeps ep0 64 |
| E5a | block_module_pairs・deploy_generation・gfx2_sync_package・pcm_boot_order・third_party_licenses | **ehci_load_gate** (偽の `pci_get` で読み手を host に組む): 「ehci skipped without controller」「ehci started after ohci」「register failure keeps CONFIGFLAG 0」「usb tick still runs」 | EHCI の機能が無くても読む → skipped without controller |
| E5b | ppc_usb_lan・ppc_usb_lanq・ppc_dma_pool・ppc_hdd_install_7450・ppc_fd_media | **ppc_usb_ehci** (QEMU mac99): 「ehci high-speed device」「keyboard through companion (usb_version=1)」「keyboard handed over (usb_version=2)」 | PowerMac の読む条件を外す |
## 10. 段分けと受入
| 段 | 中身 | 前提 | 大きさ | 並列 |
|---|---|---|---|---|
| E0 | §4 の芯の口、usb_parts の HCD 2 種と `online`、ep0 の 64、期限 500。動きは変わらない | B1 の後。usb-audio の A1 と直列 (境目 10) | 半日 | — |
| E1 | ehci_regs・priv・dmamem・init・body、偽 EHCI | E0、**下の 3 つの条件** | 1 日 | — |
| E2 | ehci_sched (alloc・enter) | E1 | 1 日 | E4 と並列 |
| E3 | ehci_done・ehci_unlink・frame | E2 | 1 日 | E4 と並列 |
| E4 | ehci_roothub (根のポートだけ) | E1 | 半日〜1 日 | E2・E3 と並列 |
| E4b | 芯の DISOWN の呼び出し、列挙と受け渡しの検査 | E3・E4 | 半日 | — |
| E5a | PC-98 の結線: 行 22・組み・配布・読む順・実機 | E4b。速さの受入は usb-stor の S2 の後 | 半日〜1 日 | E5b と並列 |
| E5b | PowerMac の結線 (os32powerpc): EHCI を探す (class 0c0320)、常駐に静止の 2 本、`usbp_mmio_map` が 256 B の BAR をページの中の位置つきで写す (今は整列だけ、powermac/usb_platform.c)、OHCI の置き場 3 → 4 と EHCI 1 (ohci_body.c の `ohci_module_init`)、MMIO の窓 5 | E4b、部品化 P2 | 1 日 | E5a と並列 |
- **E1 を始める条件** (E0 はこの 3 つを待たない): (a) Ra266 の HCCPARAMS の bit 0 が 0 (下の `hw` の読み) (b) EHCI 1.0 の仕様書が手元に在る — 済み (2026-12-24、Rev 1.0・2002-03-12、Internet Archive に残る Intel の配布物。リポジトリには入れない) (c) 仕様の実装の許諾の原文を確かめ、扱いをユーザーが決めた。
- **(a) 実機で 1 回読む** (像は替えない、製品に入れない、読むだけ。ノートに頼む = os32-realhw-check)。道具は今在るシェルの `hw` (hwdev.mod。行の書き方は HW_BASIC_DESIGN §2 に従う):
```text
hw device d = bdf 0:13.2          # 起動の行 "[usb] 0:13.2 EHCI quiet" の番号
hw window v = bar d 0
hw mmioread32 v + 0 -> cap        # 下位 8 bit = CAPLENGTH
hw mmioread32 v + 4 -> hcs        # N_PORTS [3:0]、PPC [4]、N_PCC [11:8]、N_CC [15:12]
hw mmioread32 v + 8 -> hcc        # bit 0 = 64 bit
```
  記録に残る `op=mmioread32 addr= val=` の 3 行を RA266.md に写す。**hcc の bit 0 が 0 なら D6 のまま進む。1 なら E1 を止めて PM へ** (記述子が 52 B・68 B になり §4 のページの割りを作り直す)。`hw` が今の像で使えない時は、その旨を返してもらう (別の道具は作らない)。
- 並列の設計との境目 (票 TASK_USB_CLASSES の「設計どうしの境目」)。**usb-stor**: 境目 6 (1 xfer 16 KB、alloc は `max_len`、enter は `len`)。`usb_wait` は service を回すだけで EHCI の直しは無い。登録の行に速さ (`d->speed`)。CLEAR_HALT の `pipe.toggle = 0` は EHCI でもそのまま効く。16 KB は池から (境目 9)。
  **usb-audio**: iso は OHCI だけで、高速の音の機器は §1 の規則で OHCI へ。OHCI のページ B の空きは A1 の物 (境目 9)、EHCI は自分の 2 ページだけ。**usb-midi**: SC-8820 は全速で OHCI。クラスの表は 8 のまま (境目 7)。**fat-mod**: 重ならない。
- 受入 (利用者の入口。両機種で同じ手順):
  1. 起動の行に `[ehci] module rc=0` と `[usb] ehci B:D.F ports=N`。鍵盤・マウス・パッドが今までどおり動く。
  2. USB メモリを直に挿す → `lsblk` → `mount /u ud0 fat` → `time cksum /u/<数 MB のファイル>` → 全速の上限 (1.19 MB/s) を超える。値を記録する。抜く → `umount` で `ud0` が消える (**IAAD が実機で落ちる事の確かめを兼ねる**。消えなければ E5a を止める)。
  3. 同じ USB メモリをハブ越しに → 同じ手順で読める (遅い)。起動の記録に §1 の行。
  4. ハブを抜き、同じ口に USB メモリ → 2 と同じ速さ。鍵盤を抜いて挿し直す → 打てる。
  - PC-98: 実機 Ra266。NP21/W は `[usb] no OHCI candidate` のままで変わらない事。
  - PowerMac: QEMU mac99 (`-device usb-ehci,id=e` に usb-storage、`-device pci-ohci,masterbus=e.0,firstport=0,num-ports=3`、鍵盤は `usb-kbd,usb_version=1` と既定の 2 本) と実機 QuickSilver。 usb-stor の S2 の前は、2 を「高速で列挙され `unsupported class=08` の行が出る」で代える。
## 11. 未決
ユーザーの判断が要る物は 1 つ: 仕様の実装の許諾の扱い (§10 の条件 (c))。高速のハブを OHCI へ渡す事と、見せ方 (起動の記録の 1 行) は PM 決定。条件つきが 1 つ: 実機の読みで 64 bit が立っていた時だけ、§4 の割りを作り直す (PM へ)。
## 12. 作らない物・未確認
- **作らない**: 周期の列、TT/split、EHCI の割り込み、64 bit の記述子、bulk の複数 qTD (16 KB 超)、低速の早渡し、IAA の状態 bit を待つ形、bulk を積んだ後の IAAD (FB:2221-2229・:2250 は割り込みを促す手当て。割り込みを使わないので要らない)、OHCI が無い機械で EHCI だけを立てる道、companion が UHCI のカードの案内、HC が死んだ後に口を OHCI へ戻す事、suspend・resume・テストモード・表示灯、usbstat (kdebug) に EHCI を数えさせる直し、測定・計数。
- **未確認**:
  - 仕様書が来るまで: PortOwner が抜去で戻る事 (§4.2.2)、PO を立てた口の PORTSC の読め方、PSE なしで ASE だけ、IAAD が一巡で落ちる条件 (番兵だけの列でも落ちるか)。E1 の前に仕様で確かめ、実機は受入 2。
  - NetBSD の disown の行 (手元に写し無し)。uPD720101 の HCSPARAMS・HCCPARAMS (§10 の読みで埋まる)。 根の reset 50 ms で実機の機器が上がるか (FB は 200 ms。落ちる機器が出たら 200 に)。
  - QEMU の「usb-ehci + pci-ohci の masterbus」が mac99 で組めるか、usb-kbd が既定で高速に上がるか。QEMU の usb-hub は全速だけなので、ハブの受け渡しは偽 EHCI と実機だけ。
  - PowerMac: QuickSilver の内蔵 OHCI の数、MMIO の窓に 5 台分の空きが在るか、キャッシュ禁止の面から 16 KB を写す速さ。
  - tick の中の EHCI の scan が予約 90 μs の内に収まるか (測るのは kdebug の側)。部品の実寸。RA266.md §6 の記述と、起動ログに USB の 3 機能しか見えない事の関係。
