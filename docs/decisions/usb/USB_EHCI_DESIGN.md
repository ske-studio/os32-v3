# USB 2.0 のホスト EHCI と 64 KB の転送 — ehci.mod (TASK_USB_CLASSES の段 E0〜E3)

> 状態: **現行 (2026-12-30)** — E0〜E3 実装済み。実機 Ra266 で読み書きと速さを確認し (§8)、QEMU mac99 も合格。実機の PowerMac (G4) は未確認。段の状態は票 TASK_USB_CLASSES が持つ。
> 2026-12-30 に再レビューの採否とユーザーの決定で書き直した。前の版: `git show 2b4bf6452:docs/decisions/usb/USB_EHCI_DESIGN.md`。

**目的** (ユーザー 2026-12-30「ディスクの読み込みが遅い」): 内蔵 HDD の読みは約 2.9 MB/s が上限で、USB 2.0 の記憶装置でこれを超える。
**範囲**: EHCI の非同期の列 (control・bulk) と、記憶装置のデータを 64 KB の単位で行き先へ直に運ぶ道 (OHCI も同じ)。周期の列・TT/split は作らず、KAPI も利用者の入口も足さない。

ユーザーの決定 (2026-12-30):
- 「よい」(U196) — EHCI は Intel と契約を結ばず、FreeBSD の公開コード (BSD-2) を手本に作り、公開リポジトリに入れる。
- 「別に64kで揃えれば良くないか?」「これも合わす」— 運ぶ単位は 64 KB の定数 1 つ。窓・READ(10)/WRITE(10)・xfer・OHCI・EHCI・両機種が同じ値を使い、HC ごとの上限は作らない。
- 「現代のUSBメモリではその気遣いが逆に遅くならない？」— 窓は「続きの読みか」を見ない (§4)。
- 「実装と実行を先に。問題が出てから修正」— PowerMac も同じ道 1 本で作り、動かして確かめる。

芯は [USB_DESIGN](USB_DESIGN.md)・[USB_PARTS_DESIGN](USB_PARTS_DESIGN.md)、記憶装置のクラスは [USB_STORAGE_DESIGN](USB_STORAGE_DESIGN.md)。「境目 N」は票 TASK_USB_CLASSES の「設計どうしの境目」の N 番。
手本と資料 (文は写さず、リポジトリに入れない): `FB:` = FreeBSD f22d6599 `sys/dev/usb/controller/` (BSD-2。ファイル名の無い行番号は ehci.c)。「仕様」= EHCI 1.0 (Rev 1.0、2002-03-12)。「石」= NEC uPD720101 の利用者の手引き (2004-09) の EHCI のレジスタの章で、HCCPARAMS の 64 bit の欄は 0、park の欄は 1、USBCMD の park は既定で有効・回数 3。

## 1. 線引き
規則は 1 つ: **EHCI の根のポートに残すのは「高速で、端点が bulk だけの機器」。ほかは全部 OHCI。**

| カードの口に挿した物 | 行き先 | 速さ | 今との違い |
|---|---|---|---|
| USB メモリ・HDD・DVD・カードリーダ (高速、bulk だけ) | EHCI | 高速 | 速くなる |
| 鍵盤・マウス・パッド・SC-8820・全速の機器 | OHCI (低速は RESET の要求の時、全速は reset の後 PE=0 で渡す) | 今と同じ | 起動の時に 1 台あたり約 0.35〜0.4 秒遅れる |
| ハブ、割込み・iso の端点を持つ高速の機器 | OHCI (構成記述子を読んだ後に渡す) | 全速 | 使えるまで約 0.5 秒遅れる |
| ハブの下の全部 | OHCI (ハブごと) | 全速 | 無し (ハブ越しの USB メモリは全速のまま) |

- ハブを EHCI で動かさない理由: 割込みの端点が必須で (usb_hub.c の `hub_attach`)、下の低速・全速には TT/split が要る。
- 判定は芯の 1 か所 (usb_enum.c)。構成記述子の端点の型だけを見る。渡した口は、抜くと EHCI に戻る (仕様 §4.2.2)。
- 見せ方: 起動の記録に `[usb] B:D.F port=N: not bulk-only, moved to USB 1.1 (full speed)` (低速・全速の機器を渡す時は出さない)。速さは usb-stor の登録の行 (`speed=high`)。
- 実物: Ra266 のカードは I-O DATA 1394US2G-PCI (石は uPD720101)。0:13.0・0:13.1 が OHCI (1033:0035、3 口と 2 口)、0:13.2 が EHCI (1033:00e0、BAR0 は 256 B、irq 3 は 82557 と共有)。QuickSilver にも同じ石のカード。

## 2. データの通り道と単位
運ぶ単位は `USB_BULK_MAX` = 65,536 B の 1 つ (usb_core.h)。芯の `usb_xfer_setup_ext`・umass_bbb.c・scsi_cmd.c・usb_blkdev.c が同じ値を使う。HC ごとの値は無い。

| 通る物 | 道 | 装置との 1 回 | 写し |
|---|---|---|---|
| 64 KB 以上の読み (cp・cksum、ext2 のまとめ読み) | 行き先の頁の列 → READ(10) 1 回 → xfer 1 本 → EHCI は qTD 4 本、OHCI は TD 16 本 | 64 KB | 0 回 |
| 64 KB 未満の読み (FAT のクラスタ、ディレクトリ、FS の表、端数) | 窓 (64 KB の境の 1 区画) を読み、求められた分を写す | 64 KB (装置の終わりで切る) | 1 回 (窓 → 行き先) |
| 頁を引けない行き先の読み・書き | 窓を経由 | 64 KB | 1 回 |
| 書き | 元の頁の列 → WRITE(10) 1 回 | 64 KB まで | 0 回 |
| CBW・CSW・小さい命令のデータ、control | HC の頁の緩衝 | それぞれの長さ | 0 回 |

- DMA の池に記憶装置のデータの緩衝は無い。完了は前景が `usb_wait` で service を回して拾う (tick の 10 ms を待たない)。

## 3. 物理ページの列
### 3-1. 型と欄
```c
/* sys/include/usb_platform.h */
struct usb_dma { u32 bus; void *va; u32 size; const u32 *pages; };
#define USB_SG_PAGES 17u
int usbp_dma_pages(const void *va, u32 len, int to_mem, u32 *pages);
void *usbp_win_alloc(u32 bytes);
```
- `pages` が 0: 連続の緩衝 (`bus` から `size` バイトが物理で続く)。
- `pages` が 0 でない: `pages[i]` は i 番目の物理頁の番地 (4 KB 整列)、`bus` は**最初の頁の中の位置 (0〜4095)**、`size` は長さ、`va` は 0。頁の数は `(bus + size + 4095) / 4096`。列は呼び手の持ち物で、xfer が終わるまで変えない。
- 寸法: 64 KB が頁の途中から始まると 17 頁 (`USB_SG_PAGES`)、頁の頭からなら 16 頁。
- `struct usb_xfer` と `struct bbb_cmd` は `struct usb_dma` を値で運んでいる (`x->buf`、`cmd.data`) ので、欄はこの型が持つ。列を作るのは usb_blkdev.c だけで、置き場は部品に 1 つの `static u32 pages[USB_SG_PAGES]` (前景 1 本なので命令は同時に 1 つ)。
- 芯は列を検査しない (作る口が 1 つ)。`usb_xfer_start` の長さの検査は `size` を見て、`va` が 0 なので芯の `usbp_dma_sync` は呼ばれない。umass_bbb.c の `bbb_start` と scsi_cmd.c は「`va` と `pages` がともに 0」と向きの誤りを断る。

### 3-2. 番地を引く口 `usbp_dma_pages`
sys/dev/usb/usb_load.c から常駐の sys/kern/exec/dma_pages.c の `dma_pages_resolve` を呼ぶ。`va` から `len` バイトが載る頁を順に引いて `pages[]` に書く。`to_mem` は「装置がメモリへ書く」(読みの時 1)。戻りは 0 か負で、負の時の `pages[]` は使わない。割り込みを止めて全部を 1 回で引く (17 頁まで)。

| `va` の頁 | 引き方 |
|---|---|
| アプリの帯 (`MEM_APP_BAND_BASE` 〜 `MEM_APP_BAND_MAX_TOP`) | `caller_access_get_user` で今の呼び手を取り (1 回)、頁ごとに `caller_access_page(&c, va, to_mem, &pa)`。0 が返れば負 |
| それより下 (カーネル・常駐シェル・共有メモリの恒等の帯) | `pa = V2P(va)`。RAM の頁 (`pgalloc_range_has_ram`) でなければ負 |
| それより上 (lease の帯・装置の窓) | 負 |
| 引いた `pa` が 15〜16 MiB (`MEM_SYSTEM_SPACE_BASE` から) | 負 (`SYS16M` の 1 MB。§10) |

**アプリの写像の下で安全に呼べる根拠** (コードの道):
1. アプリの `read` は `wrap_sys_read` (sys/kapi/kapi_generated.c) が範囲を確かめ、アプリの写像 (CR3) のまま行き先の番地を渡す。FatFs (fatx_diskio.c の `disk_read`) と ext2 (ext2_file_read_run.inc) は、その番地をそのまま `dev_blk_read_lba` → `read_blocks` へ渡す。来る番地は、アプリの帯か、カーネルの恒等の帯 (FS の表・キャッシュ)。
2. `caller_access_page` → `as_access_page` (sys/kern/exec/access_walk.c) は CR3 を替えず、表 (PD・PT) を恒等の帯の番地で読む。恒等の帯は全部の写像で共有なので、アプリの写像の下で読める。先例は x87 の代行 (sys/arch/x86/kernel/x87_emu_memory.c)。
3. `as_access_page` は、表と頁の持ち主がそのアプリである事 (`pgalloc_page_owned`) と、頁が USER で書ける事まで見る。通った番地は RAM。
4. この口は割り込みを止めて呼ぶ約束 (redir_access.c の註) なので、`dma_pages_resolve` の中で止める。

**DMA の間に行き先の頁が返されない理由**:
- 番地を引いてから命令が終わるまで、前景は `read_blocks` の中の `usb_wait` に居て、システムコールから戻らない。アプリの頁を返すのは、そのアプリ自身の呼び出しと終了の回収で、どちらも前景が戻った後。
- CTRL+STOP の回収は、CPL=3 に割り込んだ IRQ の出口とシステムコールの入口・出口だけで走る。`usb_wait` が抜けるのは 3 通りだけ: (a) 完了。(b) 期限切れ・取り消し。芯は列から外した後、`ops->frame` が 2 進んでから通知する (usb_xfer.c の `usb_xfer_notify`・`usb_xfer_service`) ので、HC はもうその記述子を使わない。(c) HC の死。`kill` が BM を落とす (`ohci_kill`、EHCI は §6-5) ので、装置はメモリへ書けない。

### 3-3. 窓の置き場 `usbp_win_alloc`
普通のカーネルのメモリ (恒等写像、頁整列) を `pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, bytes / PAGE_SIZE, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE, pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &pfn)` で取り、`P2V(pfn * PAGE_SIZE)` を返す (先例は geforce_dma.c)。0 は失敗。`SYS16M` の 1 MB はこの口が避ける。返す口は作らない (窓は枠ごとに使い回す、§4)。**pgalloc は割り込みの上 (tick の service) から呼べないので、前景からだけ呼ぶ**。記述子 (ED・TD・QH・qTD) と 64 B の緩衝の置き場は今のまま DMA の池 (PowerMac はキャッシュを通さない面)。**直にするのはデータだけ**。

## 4. usb_blkdev の窓 (ユーザー 2026-12-30)
- **窓は機器 1 台に 1 つ**、`USB_BULK_MAX` (64 KB) の普通のメモリ。attach と `release` は tick の service からも走るので、そこでは取らず返さない。前景の `media` が `need_probe` の時に、その番号の枠にまだ無ければ取り (取れなければ `[usb] storage: no memory` の行と I/O エラー)、同じ番号の枠で使い回す。置き場は attach の `kmemset` で消えない `static u8 *win[USBSTOR_UNITS]`。`struct stor_unit` には `u32 win_lba, win_n;` を足す (`win_n` = 0 が空)。
- 以下 W = `USB_BULK_MAX / sect_size` (512 B なら 128、2048 B なら 32)。`carry(u, write, lba, n, mem)` は「`usbp_dma_pages` で列を作り、READ(10) か WRITE(10) を 1 回」の 1 本で、戻りは命令の結果か「引けない」。

**読み** (`count` が残る間、上から順に当てはめる。毎周の頭に、今ある `gone` の検査を残す。書きも同じ):
1. `lba` が窓の中 → `min(count, win_n − (lba − win_lba))` セクタを `kmemcpy` して進む。
2. 残りが W 以上 → `carry(読み, lba, W, 行き先)`。通れば W 進む。「引けない」なら 3 へ。
3. 窓を読む: `base = lba − lba % W`、`n = min(W, total_sects − base)`。`win_n = 0` にしてから `carry(読み, base, n, 窓)`、通れば `win_lba = base; win_n = n` として 1 へ。失敗は `transfer_result` の道で返る。窓で「引けない」が返ったら I/O エラー (§3-3 の取り方では起きない)。

これで、64 KB 未満の読みと 64 KB 以上の読みの端数は「その場所を含む 64 KB の境の区画」を窓に読み、境をまたぐ読みは窓 2 回になる。続きの読みかどうかは見ない。

**書き**:
1. 書く範囲が窓と重なる時は、命令の後で重なる分だけを元から窓へ写す (管理情報の読みと書きが交互に来ても 64 KB を読み直さない。Ra266 の ext2 へのコピーが 209 KB/s だったので 12-30 に変えた)。書きが失敗したら `win_n = 0`。
2. W ずつ `carry(書き, lba, n, 元)`。「引けない」時は、元を窓の緩衝へ写し、`win_n = 0` にして、窓から書く。
3. 書きは命令が戻ってから次へ進む (前景 1 本)。遅らせて書く物は無く、flush は [USB_STORAGE_DESIGN](USB_STORAGE_DESIGN.md) §5。

**捨てる時**: 上の書きの失敗のほか、`media` が容量を読み直す所 (`need_probe`) で `win_n = 0`。抜去・媒体の入れ替え・umount はどれも `need_probe` を立てるので、ここ 1 か所で足りる。

## 5. OHCI の 64 KB (TD の鎖)
control でない xfer は TD 1 本が頁を 2 つまでまたぐ。割込みの xfer は 1 頁に収まるので TD 1 本。

- **切り方** (ohci_sched.c の `ohci_xfer_enter`。FB:ohci.c:1240-1377): TD 1 本は `chunk = 4096 − 4096 % mps` バイトまで (bulk の mps は 8〜64 なので 4,096)。p バイト目の番地は、列が在れば `pages[(bus + p) >> 12] | ((bus + p) & 4095)`、無ければ `bus + p`。`cbp` = 最初のバイトの番地、`be` = 最後のバイトの番地。TD 1 本は頁を 2 つまでまたげる (OpenHCI 1.0a §4.3.1) ので、`be` は隣の頁でよく、2 つの頁は続いていなくてよい。途中の TD は mps の倍数になる。IN の最後の TD にだけ ROUND を立てる (今のまま)。
- **数** (`ohci_xfer_alloc`。FB:ohci.c:2341-2400): control は 3、ほかは `max(1, (max_len + chunk − 1) / chunk)`。64 KB は 16 本。mps が 0 なら `-USB_E_INVAL` 。
- **完了** (ohci_done.c の `check`。FB:ohci.c:799-889): 残り = `cbp` が 0 なら 0、そうでなければ `((be ^ cbp) & ~4095 ? 4096 : 0) + (be & 4095) − (cbp & 4095) + 1`。`actual += len − 残り`。残りが `len` を超えたら `USB_X_IO`。
- **short・stall・toggle・取り消し・期限切れ**:途中の TD が short なら HC が ED を止め (DataUnderrun)、`check` はそこで終わる。stall は `USB_X_STALL`。toggle は ED の `headp` から `pipe.toggle` へ。取り消しと期限切れは `ohci_xfer_close` で外して芯が 2 フレーム待ち、`actual` は 0。
- **置き場**: 記憶装置 1 台は 16 B の塊を 78 個使う (bulk IN・OUT が各 2 組 × (ED 1 + TD 16)、ep0 が 10)。HC の頁は 3 枚 (`USB_HC_DMA_MAX`)。塊は先頭の 174 個を `dma[0]`、残り 256 個を `dma[2]` の頭から切る。合わせて 430 個 (`USB_DMA_BLOCK_MAX`)。記憶装置 4 台と HID 8 台が入る。
- **メモリ**: DMA の池は OHCI 1 台につき 3 頁 (PC-98 の予約の式は sys/platform/pc98/kernel.c の `platform_boot_reserve`)。

## 6. EHCI
### 6-1. FreeBSD から変えた所
ハブと bulk でない機器を OHCI へ渡す事は §1、CONFIGFLAG を start の最後に立てる事は §6-5、`altnext` の番兵 (FB と同じ) は §6-4。

| # | FB | OS32 | 理由 |
|---|---|---|---|
| D1 | 周期の列を用意し PSE を立てる (:255-260、:345-498) | 非同期だけ。`USBCMD = ITC_1 \| ASE \| RS \| (読んだ値の FLS と park の bit 11・9:8)` | 割込み・iso を流さない。park は石の既定 (1 巡で 3 回) を残して bulk を速くする |
| D2 | 割り込みで完了を拾う (:252、:1450-1516) | USBINTR=0 のまま。service が USBSTS を読む | 処理は service だけ。irq 3 は共有 |
| D5 | reset は口の中で眠る。根は 200 ms (:3324-3337) | PR を立てて戻り、50 ms 後の STATUS で下ろす | 口は待たない約束 (ohci_roothub.c の頭の註) |
| D6 | 64 bit の欄を常に持つ (ehci.h:203-204) | HCCPARAMS の bit 0 が立つ HC は start で断る | 石は 0。記述子を 32 B・48 B に保つ |
| D7 | 返す前に doorbell と 4 ms を 2 回 (:3815-3848) | 時間でなく「一巡した doorbell の数」を数える (`ehci_frame`) | 芯の「frame が 2 進むまで待つ」式を変えない |
| D8 | HSE は表示だけ (:1474-1481)。電源の後に待つ (:3226) | HSE は `usb_hc_dead`。start では待たない | OHCI の UE と同じ。探索が RESET の前に 300 ms 待つ |

### 6-2. 芯と常駐の口 (E0)
```c
/* sys/dev/usb/usb_core.h */
enum { USB_HCI_ERR = 1u, USB_HCI_ROOT = 2u, USB_HCI_DONE = 4u };  /* intr_collect の戻り */
enum usb_rh_op { ..., USB_RH_DISOWN };                             /* 末尾。0 = 渡した。OHCI は -USB_E_INVAL */
#define USB_PORT_DISOWNED 31u          /* 状態の bit: この口は companion の物 */
#define USB_RESET_DEADLINE_MS 500u     /* usb_explore.c の reset の期限 */
struct usb_hc_ops {
    /* 次の 2 つを含む:
     *  intr_collect: W1C して USB_HCI_* を返す (OHCI: UE→ERR、RHSC→ROOT、ほか→DONE。ohci_isr は 0 でない事を「自分の割り込み」の印に使う)
     *  frame: 単調な 16 bit の数。2 進めば、列から外した記述子を返してよい */
    void (*rh_idle)(struct usb_hc *);  /* NULL 可。探索が EX_X9 に着いた時。OHCI は RHSC の許可 */
};
/* sys/include/usb_driver_contract.h */
int ehci_module_init(struct usb_hcd *out);   /* .isr = NULL、.hc = static 1 個、.hc_max = 1 */
/* sys/dev/usb/usb_parts.h */
extern struct usb_hcd usb_ehcd;              /* 読めていなければ全部 0 */
int usb_parts_load_hcd(const struct module_request *q, struct usb_hcd *out);  /* 負なら *out を 0 にして返す */
int usb_parts_hc_start(const struct usb_hcd *hcd, struct usb_hc *hc);
```
- `usb_parts_hc_start`: 順は線 → start → 登録。線を取るのは `hcd->isr` が在る時だけ (EHCI は `IRQ unavailable` の行も出さない)。
- usb_service.c: UE・RHSC の判定を `USB_HCI_ERR`・`USB_HCI_ROOT` に、RHSC の許可を `rh_idle` に替える。**`usb_class_tick` は、前に呼んだ時から `usbp_ms()` が変わった時だけ呼ぶ** (`usb_wait` が service を続けて回すため)。
- usb_explore.c: reset の期限は定数、再 reset の後の ep0 を `speed == USB_SPEED_HIGH ? 64 : 8` に。
- `USB_HC_SLOTS` (割り込みの枠と tick の予約 90 μs) は 3 のまま。EHCI は線を取らない。

### 6-3. 記述子と置き場 (E1)
```c
/* sys/dev/usb/ehci_priv.h (新設)。装置の記録と CPU の影を分ける (ohci_priv.h と同じ決まり) */
struct ehci_qtd_hw { le32_t next, altnext, token, buf[5]; };                       /* 32 B */
struct ehci_qh_hw  { le32_t link, endp, endphub, cur; struct ehci_qtd_hw ov; };    /* 48 B。64 B の区切りに置く */
struct ehci_qtd { struct ehci_qtd_hw *hw; u32 bus, len; };
struct ehci_qh  { struct ehci_qh_hw *hw; u32 bus; struct ehci_qh *sw_next, *sw_prev; };
struct ehci_set { struct ehci_qh *qh; struct ehci_qtd *td; u8 ntd; struct usb_dma setup; };
struct ehci_xp  { struct ehci_set sets[USB_DMA_SETS]; u8 used; };   /* used = 今回使った qTD の数 */
```
- DMA は池の 3 頁 (`hc->dma[0..2]`、1 頁ずつ。64 KB の境は池が守る)。**頁 A**: QH 64 B × 32 (番兵 1 + 31)。**頁 B**: 512 B × 2 と 64 B × 48 (`buf_alloc` の緩衝)。**頁 C**: qTD 32 B × 128 (番兵 1 + 127)。
- 装置の欄は `dma_le32_put/get`、レジスタは `mmio_rd32_le/wr32_le`。列に繋ぐ前と状態を読む前に `usbp_dma_sync` (OHCI と同じ)。
- 数: 機器 1 台 = ep0 (QH 2・qTD 6) + bulk IN・OUT (QH 4・qTD 16) + 64 B 4 個。5 台で QH 30・qTD 110・64 B 20 個。uPD720101 の 5 口全部に USB メモリを挿した形が入る。
- `ehci_xfer_alloc`: control と bulk だけ (ほかは `-USB_E_INVAL`)。2 組。qTD は control 3、bulk は `max(1, (max_len + 16383) / 16384)` (64 KB で 4)。足りなければ取った分を返して `-USB_E_NOMEM`。

### 6-4. qTD の作り方と完了 (E1)
**bulk** (`ehci_xfer_enter`。FB:1545-1731、仕様 §3.5・§4.10.6):
- 切り方: 16,384 B ごとに 1 本、最大 4 本 (長さ 0 は 0 B の 1 本)。16,384 は 4,096 の倍数なので、頁の中の位置はどの qTD も同じ (`bus & 4095`)。`buf[0]` = 頁の番地 + 頁の中の位置、`buf[1..]` = 続く頁の番地。1 本が使う頁は 5 つまでで、5 つ目は次の qTD の 1 つ目と同じ頁。列が無い緩衝 (CBW・CSW) は `bus` から頁を数える。使わない `buf` は 0。
- token = ACTIVE | PID | CERR 3 | 長さ。toggle は qTD に書かない (QH の DTC = 0。HC が overlay で進める)。
- `next` = 次の qTD、最後は T。**`altnext` は全部、番兵の qTD** (頁 C の 0 番。token = HALTED、`next`・`altnext` = T)。IN が short で終わると HC は `altnext` へ進み、番兵は ACTIVE でないので列がそこで止まる (仕様 §3.5.2・§4.10.2)。T にすると HC は `next` へ進み、残りの qTD が次の転送 (CSW) を食う。
- QH: `endp` = 番地 | 端点 | EPS 高速 | MPS | NRL 8、`endphub` = Mult 1、`cur` = 0。overlay は `next` = 最初の qTD、`altnext` = T、token = `pipe.toggle` を bit 31 に、`buf` = 0。番兵の QH の後ろへ繋ぐ (新しい QH を sync → 前の `link` を書いて sync。仕様 §4.8.1)。

**control** (FB:1733-1993): SETUP (toggle 0) → DATA (toggle 1、**`altnext` = STATUS**) → STATUS (逆向き、0 B、toggle 1、`next` = T)。データなしは SETUP → STATUS (IN) で DATA を使わない。QH は bulk と同じで DTC を足す。ほかの `altnext` は番兵。

**完了** (`ehci_scan`。FB:1318-1379・:1093-1188):
1. 今の組の QH を sync し、overlay の token が ACTIVE なら「まだ」。
2. qTD を使った順に見る。ACTIVE なら「まだ」(HC が次へ移る途中)。
3. 残り = token の長さの欄。局所変数の合計に `len − 残り` を足す (control は DATA だけ)。**`x->actual` へ入れるのは、終わりと決まった時だけ** (「まだ」で戻る時に足すと、次の scan で二重になる)。
4. HALTED なら終わり: CERR = 0・BABBLE・BUFERR のどれかで `USB_X_IO`、ほかは `USB_X_STALL` (XACTERR は再試行で直った後も残りうるので見ない)。
5. 残り > 0 (short): bulk は終わり。control の DATA は STATUS へ進んで続きを見る。
6. 最後の qTD なら終わり。結果は、short を見て `short_ok` なら `USB_X_SHORT`、`short_ok` でなければ `USB_X_SHORT_NG`、どちらも無ければ `USB_X_OK`。
7. bulk の toggle を overlay の bit 31 から `pipe.toggle` へ。QH を列から外して `XS_CB_PENDING`。

- **stall の後**: QH は外れている。次の enter が overlay を書き直すので HALTED は残らない。CLEAR_HALT はクラスが行う (`pipe.toggle = 0`)。
- **期限切れ・取り消し**: 芯が `xfer_close` を呼ぶ。`ehci_xfer_close` は QH を列から外すだけ (前の `link` を書いて sync。仕様 §4.8.2)。`actual` は数えない (0)。
- **`ehci_frame`** (D7): USBCMD を読み、IAAD が 0 なら、**USBSTS の IAA を W1C してから** IAAD を足して書き、数を 1 進める。数を返す。芯は外した後に frame を読むので、2 進んだ時には、外した後の doorbell が 1 回は一巡している。
- **`ehci_intr_collect`** (FB:1463-1470): USBSTS の HSE・PCD・INT・ERRINT を読んで W1C。HSE → ERR、PCD → ROOT、ほか → DONE。

### 6-5. 起動と停止 (E1)
| 口 | 中身 | 手本 |
|---|---|---|
| `ehci_start` | (1) HCCPARAMS bit 0 が立てば断る。N_PORTS (15 まで) (2) `ehci_quiesce` (常駐: 停止 → HCRESET → CF=0) (3) 3 頁を取り、番兵の qTD と番兵の QH を作って sync。QH は `endp` = EPS 高速 \| H、`endphub` = Mult 1、`link` = 自分 \| QH、`cur` = 0、overlay は `next`・`altnext` = T、token = HALTED (4) BM を上げる (5) ASYNCLISTADDR、USBINTR=0、USBCMD (D1)、HCH が落ちるのを 100 × 7.8 ms まで待つ (6) `HC_RUNNING`、行 `[usb] ehci B:D.F ports=N hcs=%08x hcc=%08x`。(7) CONFIGFLAG=1、PPC が立てば全ポートに PP (最後。OHCI はもう動いている)。失敗は取った頁を返して負 | FB:280-343・:500-527・:227-278、仕様 §4.1 |
| `ehci_kill` | USBINTR=0、USBCMD=0、BM を落とす。待たない | FB:203-207 |

失敗の道: ehci.mod が読めない・`ehci_start` の失敗 → CONFIGFLAG は 0 のままで、全部の口が OHCI。BM を上げた後の失敗は `usb_hc_dead`。

### 6-6. 根のポートと受け渡し (E2)
`ehci_rh_port` (FB:2997-3391、仕様 §2.3.9・§4.2)。PORTSC を書く時は変化の 3 bit を落とす。戻りは 0 で、状態は `*st` にハブの形で返す。`reset` は口ごとの 0 (無し)・1 (PR を立てた)・2 (下ろした)。

| op | PO=0 の時 | PO=1 の時 |
|---|---|---|
| STATUS | `reset` 1 で 50 ms 過ぎていれば PR を下ろして 2。2 で PR が 0 に読めたら 0 に戻し、PE=1 なら reset の変化と高速 (bit 10)、PE=0 で CS=1 なら **PO を立てて `DISOWNED` だけを返す** (FB:3347-3351)、PE=0 で CS=0 なら reset の変化だけ。ほかは CS・PE・OCA・PP と変化の bit を返す。**PE=1 なら、いつも高速 (bit 10) を返す** (芯は reset の後に読み直した状態で速さを決める)。`reset` が 0 でない間は RESET (bit 4) を立てる | 変化の bit を W1C し、`DISOWNED` だけを返す |
| RESET | CS=1 で line が K (低速) → PO を立てて `DISOWNED` (FB:3317-3321)。ほかは PE を落とし PR を立て、時刻を覚えて `reset` = 1 | 書かない。`DISOWNED` |
| CLEAR_*・SET_POWER | CLEAR_RESET は reset の変化を消す。CLEAR_CONNECT・ENABLE_CHANGE・OVER_CURRENT は W1C。CLEAR_ENABLE は PE と PR を落とし `reset` = 0。SET_POWER は PP | 書かない。`DISOWNED` |
| DISOWN | CS=1 なら PO を立てて 0 (FB:2984-2994)。CS=0 は `-USB_E_INVAL` | 0 |

芯の側 (`DISOWNED` の全分岐):

| 場所 | 起きる時 | 動き |
|---|---|---|
| usb_explore.c の `reset_port` | 低速 (RESET の戻り)、全速 (reset の後 PE=0) | 根のポートで状態に `DISOWNED` が在れば、行を出さずに `EX_ERR` へ。子が在れば返し、次のポートへ |
| usb_enum.c、構成記述子の長さが分かった後と、読んだ後 | 根のポート・高速で、全長が読む緩衝 (512 B) を超える、または端点に bulk でない物が在る | `rh_port(DISOWN)` が 0 なら §1 の行を出して `EX_ERR` (抜かれた時と同じ道) |
| 見回りの STATUS | PO=1 の口 | 接続の bit が無いので、次のポートへ。PO を立てる上の 2 か所は `EX_ERR` を通るので子は残らない。抜くと PO が 0 に戻り、次の変化を見回りで拾う |

## 7. 部品と両機種の結線 (E3)
- 部品 **ehci.mod**、番号 **22** (境目 8)。`dependencies=(14,)`、export は `initialize` の 1 口。両機種に配る。import は ohci.mod と同じ物に `usbp_ms` と `ehci_quiesce` を足す。常駐に残るのは ehci_handoff.c・ehci_quiesce.c と読み手 (usb_parts.c・usb_load.c・usb_shell.c)。
- 機種の口は 1 つ: `int usbp_ehci_next(u32 *cur, struct usb_hc *hc);` (usb_platform.h)。0 = 早い段の静止が通った EHCI の機能を `hc->pci` に入れた。PC-98 は `pc98_usb_early_quiesce` が「quiet」と出した機能を覚えて返す。PowerMac は class 0c0320 の機能を探し、その場で `ehci_early_quiesce` を呼んで通った物を返す。
- 順 (usb_shell.c の `usb_shell_start`、両機種で同じ):
  1. 頭で `usbp_ehci_next`。0 なら `usb_parts_load_hcd` で ehci.mod を読む (行 `[ehci] module rc=%d`)。読めなければ `usb_ehcd` は 0 のままで続く。
  2. OHCI の HC を全部始める。
  3. OHCI が 1 台でも動いていて `usb_ehcd.ops` が在れば BAR を写し、`usb_parts_hc_start(&usb_ehcd, …)`。OHCI が先なので、口を渡した瞬間に OHCI が動いている。
  4. tick を登録し service を 1 回。
- ehci_quiesce.c と ehci_handoff.c は両機種の組み (build/sources/common.mk)。PowerMac も、静止の前に BAR の写像と MEM_ENABLE を済ませる (PC-98 の `quiesce_function` と同じ順)。
- PowerMac に `usbp_cfg_write8` を足す (ehci_handoff.c が使う。pci_config.c の `pm_pci_access` に幅 1 を渡す)。
- `usb_parts_load_hcd` に渡す usb.mod の handle は `static` に持つ。
- PowerMac の `usbp_mmio_map`: 256 B の BAR を頁の中の位置つきで写す (窓の枠は `USB_HC_SLOTS + 1` 個)。
- OHCI が 1 つも無い機械 (NP21/W) は `[usb] no OHCI candidate`。EHCI の無い機械は ehci.mod を読まない。

## 8. 段と受入
| 段 | 中身 | 触るファイル | この段が読む節 | 大きさ |
|---|---|---|---|---|
| E0 | 芯の口。動きは変わらない | sys/dev/usb の usb_core.h・usb_service.c・usb_explore.c・usb_parts.c・usb_parts.h・usb_shell.c・ohci_done.c・ohci_init.c、sys/include/usb_driver_contract.h | §6-2。USB_DESIGN §4-4-1 | 半日 |
| E0b | 頁の列の欄と OHCI の 64 KB | sys/include/usb_platform.h (欄)、sys/dev/usb の usb_core.h・ohci_priv.h・ohci_dmamem.c・ohci_sched.c・ohci_done.c・usb_blkdev.c (定数だけ) | §2・§3-1・§5。FB:ohci.c:799-889・:1240-1377・:2341-2400、OpenHCI 1.0a §4.3.1 | 1 日 |
| E0c | 番地を引く口、usb_blkdev の窓と直の DMA | sys/include/usb_platform.h (口 3 つ)、sys/dev/usb の usb_load.c・usb_blkdev.c・umass_bbb.c・umass_bbb.h・scsi_cmd.c、tools/prototypes/usbstor_imports.def | §3・§4 | 半日〜1 日 |
| E1 | EHCI の起動・列・完了・取り消しと検査 ehci_host | sys/dev/usb の ehci_regs.h・ehci_priv.h・ehci_dmamem.c・ehci_init.c・ehci_sched.c・ehci_done.c・ehci_unlink.c・ehci_body.c (全部新設)、tests の ehci_host と台、tests/registry.toml | §6-1・§6-3〜§6-5。仕様 §2.2〜§2.3、§3.5、§3.6、§4.1、§4.8.1〜§4.8.2、§4.10。FB:227-343・:500-527・:1093-1188・:1318-1379・:1545-1993・:2216-2230。石の HCCPARAMS・USBCMD の表 | 2 日 |
| E2 | 根のポートと OHCI への受け渡し | sys/dev/usb の ehci_roothub.c (新設)・usb_explore.c・usb_enum.c | §1・§6-6。仕様 §2.3.9・§4.2。FB:2984-3391 | 1 日 |
| E3 | 両機種の結線と受入 | sys/conf/modules.mk、tools/module_schema.py と生成物、tools/prototypes/ehci_imports.def (新設)、sys/include/usb_platform.h、sys/dev/usb の usb_load.c・usb_parts.c・usb_shell.c、sys/platform/pc98 の usb_platform.c・usb_probe.h、sys/platform/powermac の usb_platform.c・kernel_boot.c、build/core.yaml、build/sources/ownership.mk、第三者の許諾の一覧 | §7。USB_PARTS_DESIGN の読む順の節 | 1 日 |

- 順は表のとおり。E0 と usb-audio の A1 は直列 (境目 10)。

**受入** (利用者の入口。両機種で同じ手順。媒体は FAT32 の USB メモリに数十 MB のファイル 1 つ、ホストで cksum を取っておく):
1. 挿す → `lsblk` に `ud0` → `mount /u ud0 fat` → `ls /u`。
2. `time cksum /u/<ファイル>` → ホストの値と同じ。時間を記録する。
3. `time cp /u/<ファイル> /tmp/x` → `cksum /tmp/x` が同じ値。PowerMac の試験像は /tmp が小さいので、媒体の中のコピーで見る。
4. `cp /tmp/x /u/y` → `umount /u` → 抜いてホストで `y` の cksum が同じ値。

| 段 | 見る事 |
|---|---|
| E0 | 鍵盤・マウス・パッド・USB メモリが今までどおり動く (起動の行が変わらない) |
| E0b・E0c | OHCI の口で 1〜4 が通る |
| E3 | 起動の行に `[ehci] module rc=0` と `[usb] ehci B:D.F ports=N`。カードの口で 1〜4 が通り、登録の行が `speed=high`、**2 の速さが 2.9 MB/s を超える**。抜く → `umount` で `ud0` が消える (IAAD が実機で落ちる事の確かめを兼ねる)。同じ USB メモリをハブ越しに → 1〜2 が通り (遅い)、§1 の行が出る。ハブを抜いて同じ口に USB メモリ → 高速に戻る。鍵盤を抜いて挿し直す → 打てる |

- PC-98 は実機 Ra266 (NP21/W は `[usb] no OHCI candidate` のまま)。PowerMac は QEMU mac99 (`-device usb-ehci,id=e -device usb-storage,bus=e.0`。鍵盤とマウスは内蔵の OHCI に付ける) と実機 QuickSilver。

**実測** (Ra266、2026-12-30、618f241、uPD720101、KIOXIA 31 GB。上の段は udread で装置を直に読んだ値):

| 項目 | USB 1.1 (OHCI) | USB 2.0 (EHCI) |
|---|---|---|
| 装置の読み、64 KB ずつ | 約 933 KB/s | 約 22.5 MB/s |
| 装置の読み、4 KB ずつ | 約 902 KB/s | 約 13.6 MB/s |
| 22.5 MB のファイルの `cksum` | 25.88 秒 | 2.93 秒 |
| 同じファイルの `cp` HDD → USB (USB 2.0 の右は `cp` が 1 MiB ずつ書く版) | 105.59 秒 | 19.64 → 12.61 秒 |
| USB の中の `cp` (同上) | 未計測 | 14.12〜14.96 → 4.89〜4.97 秒 |
| 同じファイルの `cp` USB → HDD | 35.00 秒 | 12.15 秒 |

中身は全部一致した。PCI のキャッシュ行の長さ (0Ch、BIOS の値は 00h) を 32 バイトにしても読みは同じ約 22.7 MB/s だったので、今は設定しない。この値が USB メモリの上限の可能性があり、もっと速い装置 (USB 3.0 の SATA SSD) で測り直して決める。待ち時間 (0Dh) は BIOS の 60h のまま。QEMU mac99 は `speed=high` で mount・読み書きの照合が合格。実機の PowerMac は未確認。

## 9. 検査
新しい登録検査は **ehci_host の 1 本・5 個・変異 2 本だけ** (E1)。偽 EHCI は、レジスタの箱と、ASYNCLISTADDR から QH・qTD を辿って台本の機器に流す解釈器 (IAAD は次の一巡で落とす)。

| 名前 | 入力 → 観測 |
|---|---|
| ehci start order | start → 静止・3 頁・番兵・BM・USBCMD (park を残す) の順。CONFIGFLAG は最後に 1 |
| ehci control with data | 18 B の IN の要求 → SETUP・DATA・STATUS の toggle と向き、DATA の `altnext` が STATUS、short で `USB_X_SHORT` |
| ehci bulk 64K pages | 頁の途中から始まる 64 KB の列 → qTD 4 本・頁 17 個が列どおり、`actual` = 65,536。1 本目が済み 2 本目が ACTIVE の時に scan を 1 回はさむ |
| ehci short bulk | 2 本目の途中で short → 番兵で止まり、`actual` が残りを引いた値、後ろの qTD に手が付かない。stall → `USB_X_STALL` |
| ehci free waits for doorbell | 取り消しと期限切れ → 通知と返却は、外した後の doorbell の一巡の後。IAA を消してから IAAD |

変異: (1) `altnext` を T にする → ehci short bulk。(2) IAAD が立っていても数を進める → ehci free waits for doorbell。
- ほかの段は検査を足さず、今ある検査 (usb_bulk_host・usbstor_bbb_host・usbstor_blk_host・input_work_hid・xgip_host・usb_stat など、触った物) の期待・台・変異の目印を合わせる。根のポートと受け渡しは E3 の受入で見る。

## 10. 作らない物・未確認
- **作らない**: 周期の列、TT/split、EHCI の割り込み、64 bit の記述子、HC ごとの転送の上限、池へ戻る予備の道、続きの読みの判定、遅らせて書く仕組み、OHCI が無い機械で EHCI だけを立てる道、HC が死んだ後に口を OHCI へ戻す事、suspend・resume、測定・計数。
- **扱わない**: 起動の時に EHCI の HC の登録用のメモリが取れなかった場合、取ったポートは USB 1.1 の側へ返さない (その起動では EHCI の口の USB が使えない。起動の初めにメモリが無い機械は対象の外)。
- **未確認** (実装を止めない。動かして見る):
  - 実機の PowerMac で直の DMA の中身が合う事。化ける時に手当てする。
  - 窓を 2 つに増やすか、全速 (OHCI、64 KB で約 60 ms) で単位を下げるかは、実機で一覧 (`ls`) とコピーの時間を見てから決める。
  - `SYS16M` で足した 1 MB が PCI の装置から RAM に見えるか (今は引かず、窓を通す)。
  - 実機で: PortOwner が抜去で戻る事、番兵だけの列で IAAD が落ちるか、park の効き。
  - tick の中の EHCI の scan が予約 90 μs に収まるか。部品の実寸、池とヒープの増えの実数。
  - PowerMac で、低速・全速の機器を EHCI の口から付き添いの OHCI へ渡す道。QEMU 10.2.1 は `pci-ohci,masterbus=e.0` を断る (`doesn't support companion controllers`) ので、実機で見る。QuickSilver の内蔵 OHCI の数と MMIO の窓の空き。
