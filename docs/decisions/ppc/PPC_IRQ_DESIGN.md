# N11 PowerMac の装置の割り込みを共通の irq.c で配る (確定設計)
> 出所: fable 起草、Opus・sol のレビュー、PM の採否 (2026-12-23 確定)
> 状態: **実装中 (2026-12-23)** — N11-1 の共通配送と MPIC 後端、N11-2 の OF からの OHCI 線番号採取、N11-3 の OHCI 登録まで実装。

読んだ木: `~/wt/os32-v3/irq-read` (27e59bc11)。手本: N = `~/os32-tmp/ref/netbsd/sys/arch`、O = `ref/openbsd/sys/arch/macppc`、F = `ref/freebsd/sys/powerpc`。
OF の実物: QEMU = 設計時の記録  `of-7400.txt`・`of-7450.txt` (2 つは同じ)、実機 3,3 = 設計時の記録  `G4-3,3.md` (PART3 の写し)。
設計時点ではビルド・検査は未実施。[未] = 実物で確かめていない、[推] = 記録からの推定。
**この段で USB の体感は変わらない。** PC-98 の OHCI の ISR は要因を集めるだけで、処理は次の 100 Hz の刻み (§1-1)。U111 は「PC-98 と同じ形」と読み、PowerMac も同じにする。

## 1. 実物の確認
### 1-1. PC-98 の口 (今)
| 事 | 実物 | 所在 |
|---|---|---|
| 登録・解除 | `irq_register(irq, fn, arg, flags)`・`irq_unregister`。irq_save の中で表を書き、最初の登録で unmask、最後の解除で mask | `sys/kern/irq/irq.c の irq_register・irq_unregister・irq_recount_locked` |
| 共有 | 全員が `IRQ_F_SHARED` の時だけ、1 線 4 件まで。2 件以上の線は 2 巡呼ぶ | `irq_math.c の irq_register_check・irq_dispatch_line` |
| 配る順 | claim → 全登録者を呼ぶ → 嵐の勘定 (受け手なしが 1 tick に 200 回超で線を mask) → **complete (EOI) は最後** | `irq.c の irq_dispatch` |
| 機種の境目 | topology・reserved・mask・unmask・claim・complete の 6 本。共通は PIC を知らない | `sys/include/platform_irq.h`、PC-98 の実装 `sys/platform/pc98/irq_policy.c`・`irq_complete.c` |
| 番号の幅 | `PLATFORM_IRQ_LINES`・`PLATFORM_IRQ_DYNAMIC_COUNT` (PC-98 は 16・10) と `dynamic_lines[]` | `sys/platform/pc98/platform_irq_limits.h`、`irq_policy.c の dynamic_lines` |
| ドライバの重さ | **OHCI の ISR は要因を集めて `isr_pending` に置くだけ** (status を読み、WDH を消し、RHSC を止める)。完了の走査・列挙・コールバックは 100 Hz の `usb_service` | `sys/dev/usb/ohci_body.c の ohci_isr`、`sys/dev/usb/ohci_done.c の ohci_intr_collect`、`usb_service.c の usb_service`、`usb_resident.c の usb_tick` |
| 同 (LAN) | 82557: SCB の要因を読んで ack・送信完了・`net_rx_schedule()`。tick も持つ | `e82557.c の irq_drain・e82557_irq`、`e82557_module.c の e82557_tick_entry`、`sys/net/nic_module.c の nic_slot_tick` |
| 契約 | ISR は有界・IF=0・入れ子なし。全登録者が tick の回収を持つ (IRQ は加速、tick が保証) | `sys/kern/irq/irq.h の ISR の契約` |

### 1-2. PowerMac の今
| 事 | 実物 | 所在 |
|---|---|---|
| MPIC | 全 source を `MASK \| priority 1 \| vector=s` (edge・負極性)、宛先 CPU0、TPR 0。使っているのは自己 IPI の起動試験だけ。source は 128 まで、IPI の vector は 254 | `sys/platform/powermac/mpic.c の pm_mpic_init`、`mpic.h の PM_MPIC_MAX_SOURCES・PM_MPIC_IPI_VECTOR`、`ppc_kernel.c の platform_boot_machine・platform_boot_services` |
| 外部割り込み | 0x500 → `ppc_trap_dispatch` → `pm_mpic_external`: IACK → claim → IPI なら handler → complete (EOI)。**装置へは配らない** | `kernel_trap.c の ppc_trap_dispatch`、`mpic.c の pm_mpic_external` |
| 共通の irq.c | PowerPC ではコンパイルだけでリンクしていない (`C_COMMON_PC98_PENDING`) | `build/sources/common.mk の C_COMMON_PC98_PENDING`、`build/targets/ppc-powermac.mk の KB_PENDING_OBJ` |
| 線の数 | 仮の値 1・1 | `sys/platform/powermac/platform_irq_limits.h` |
| USB | `usbp_irq_attach` は常に -1。`has_irq` は 0 のまま、100 Hz の tick と前景の `pm_usb_poll` (10 ms) だけ。HC は 3 つまで | `usb_platform.c の usbp_irq_attach`、`usb_boot.c の pm_usb_scan・pm_usb_poll`、`usb_boot.h の PM_USB_CONTROLLERS` |
| LAN・音 | GEM は INTMASK を全部閉じて見回り。AWACS は `tick_pcm_set` の見回り (PPC_SOUND_DESIGN の K4) | `gem_ring.c の gem_ring_publish`、`lan_service.c の pm_lan_poll` |
| 刻み | DEC は物理 1 kHz、10 回に 1 回 `tick_dispatch` (100 Hz) | `kernel_dec.c の ppc_decrementer_interrupt` |
| OF | 起動の早い段だけ呼べる。PCI の機能は `pci_function()` が全部なめる。MPIC の節は木の走査の途中で決まる | `ofw.c の ofw_detach・call`、`pci_capture.inc の pci_function`、`kboot_capture.c の tree` |
| PCI の config の口 | root の bus の dev 11 未満は選べず、書きも成功と返す。共通の `pci.c` は host を 1 つしか引けない | `pci_config.c の selectable・pm_pci_access` |

### 1-3. 統合の判断 (POLICY_DEV §1)
1. 同じ役目は本線にある: `sys/kern/irq/irq.c` と `platform_irq.h`。PowerPC 用の別の配り手は作らない。
2. 機種に依る所は既にある 6 本の口の後ろに置く (MPIC = `mpic.c`)。足すのは機種の中の関数 `pm_mpic_line_add` 1 本で、共通の口は増やさない。
3. 向きは合う: tick が保証・IRQ が加速 (irq.h の契約)、DEC 1 kHz・論理 100 Hz はそのまま。PCI_IRQ_ROUTE_DESIGN 追記 1 P2-1 (G4 は line = source、32 以上が来る) と同じ向き。同設計の `pci_irq_platform.h` は木に無いので、この段はそれに依らない。

## 2. 線の番号
**出所は OF の interrupt-map だけ。** PCI の Interrupt Line (0x3C) は読まないし書かない — O は OF だけで解く (`O/pci/pci_machdep.c:154-187`)。N は 0x3C に書き直す (`N/macppc/pci/pci_machdep.c:306-309`) が、OS32 の今の config の口は書けない機能を成功と返し、host も 1 つしか引けない (§1-2) ので取らない。

| 機体 | PIC | OHCI の source | 確かさ |
|---|---|---|---|
| QEMU mac99 (7400・7450 とも同じ) | mac-io@c/interrupt-controller@40000 (phandle fff64b20、#address-cells 0・#interrupt-cells 2) | usb@d は `interrupts = 1` (pin)、`interrupt-parent` は無い。親 `/pci@f2000000` が #interrupt-cells 1、mask = `00fff800 0 0 7`、map 2 行 (各 7 セル): `00006800 0 0 1 → fff64b20 0x1c 1`、`00007800 0 0 1 → fff64b20 0x1e 1`。**usb = 0x1c、ethernet = 0x1e、どちらも level** | 実物 (of-7450.txt:30-37・:52) |
| 実機 3,3 (7400) | mac-io@7/interrupt-controller@40000 (phandle ff9054a8、open-pic、#address-cells 0・#interrupt-cells 2) | usb@8 (reg 00014000)・usb@9 (reg 00014800) は pci-bridge@d (bus 1) の下、`interrupts = 1`、`interrupt-parent` は無い。橋が #interrupt-cells 1、mask = `0000f800 0 0 0` (**pin は落ちる**。reg の bus の桁も落ちる)、map 7 行 (各 7 セル、感度は全部 1): 1000→34・1800→35・2000→36・4000→1b・4800→1c・5000→3f・5800→3a。**usb@8 = 0x1b、usb@9 = 0x1c**。ethernet@f (reg 00007800) は host `/pci@f4000000` の map (7000→28・7800→29、mask 同じ) で **0x29**。どれも map 1 段で PIC に届く | 実物 (G4-3,3.md) |
| 実機 3,1・7450/7455 の機体 | 同じ KeyLargo の open-pic (N `macppc/macppc/interrupts.c:126-128`) | [未] | 木の記録なし |

- 番号は機体で違う (usb は mac99 が 0x1c、3,3 が 0x1b と 0x1c。ethernet は 0x1e と 0x29)。**定数で書かない** (docs/ppc/powermac.md「割込みと初期化の順序」)。
- mac99 の host の節は PIC を指す `interrupt-parent` を持つが、子 usb@d の値 1 は pin であって source ではない。子の `interrupts` をそのまま source と読む道は作らない (O `:174-181` はそう読む。外れ)。
- 解き方 (`pci_function()` から呼ぶ。OF を切る前。対象は載せる装置の機能だけ = この段は class 0x0c0310):
  1. 機能の `interrupts` が 4 バイトで値が 1〜4 でなければ「無し」。値を pin とする。
  2. 機能から先祖へ上り、**最初に `interrupt-map` を持つ節**で 1 回だけ引く。照合に使う番地は「その節の直下の子 (上ってきた道の上の節) の `reg` の先頭 3 セル」。pin は変えない。上るのは `PM_KBOOT_ANCESTORS` まで。
  3. その節の #interrupt-cells が 1 でない、`interrupt-map-mask` が 16 バイトでない、のどちらかなら「無し」。
  4. 行を頭から順に読む。1 行 = 子の番地 3 + 子の割り込み 1 + 親の phandle 1 + 親の番地 (親の節の #address-cells、無ければ 0) + 親の割り込み (親の節の #interrupt-cells)。**幅は行ごとに親の節から引く** (O `:344-392`、N `pci_machdep.c:428-477`)。行が property の長さをはみ出したら「無し」。
  5. 番地 3 セルと pin を、**両側に mask を当てて**比べ (`(x & mask[i]) == (行[i] & mask[i])`)、一致した最初の行を取る (3,3 は pin の mask が 0、mac99 は 7)。親の割り込みの 1 セル目を source、行の phandle を pic として置く。一致が無ければ「無し」。
  6. 採取の終わりに 1 回、pic が実際に初期化する MPIC の節 (`info.mpic` の葉) と同じかを照らし、違う行は「無し」にする (N `interrupts.c:204-232` の照合に当たる)。行の親が別の nexus の機体は「無し」になる (2 段の map は解かない。mac99 も 3,3 も 1 段で PIC に届く)。
- 「無し」の装置は今までどおり見回りだけで動く (`[usb] … IRQ unavailable, polling`)。
- 感度は常に level・負極性 (PCI の線。N `powerpc/pci/pci_machdep_common.c:128` が IST_LEVEL 固定、mac99 と 3,3 の map も全部 1)。map の感度のセルは読まない。
- map の読みは専用の置き場 (1024 バイト) と、`pci_incomplete` を立てない読み手で行う。今の `pci_property` は 512 バイトを超えると PCI の採取ごと不完全にするため (`pci_capture.inc の pci_property`)。長すぎる map は「無し」。
```c
/* sys/platform/powermac/pci_capture.h */
#define PM_IRQ_ROWS 8
struct pm_irq_row { int host, pic; u32 bdf; u8 source; };   /* host = host bridge の節、bdf = reg の先頭セルの bus/dev/fn */
struct pm_irq_boot { unsigned count; struct pm_irq_row row[PM_IRQ_ROWS]; };   /* pm_kboot_info.irq に置く */
/* 起動の後。host = usb_pci_fn.root->host_id。無ければ 0xFF */
u8 pm_irq_pci(int host, u32 bus, u32 dev, u32 fn);
```
- `lspci` の IRQ の欄は後の段に送る: 共通の `pci.c` は欄を config の 0x3C から読み、機種が埋める口が無く、host も 1 つしか引けない。共通を広げずに正しい番号を出す形が無い。

## 3. MPIC
| 手順 | 書く物 | 手本 (どの関数が・どの順で) | 今の mpic.c |
|---|---|---|---|
| 初期化 | TPR=15 → 全 source に MASK・vector・宛先 CPU0 → 8259 passthrough 止め → spurious=255 → IACK/EOI で掃き出し → TPR=0 | N `powerpc/pic/pic_openpic.c:95-119`、F `powerpc/openpic.c:182-219`、O `dev/openpic.c:245-296` | そのまま (`mpic.c の pm_mpic_init`) |
| 優先度 | 全 source 1、TPR 0 のまま | N は IPL から 1〜15 (`pic_openpic.c:143,159`)、F は一律 8 (`:191`) | 変えない。外れ: IPL ごとに分けない — EE=0 で 1 件ずつ受けるので段が要らない |
| 感度・極性 | 使う線だけ、登録の前に 1 回 `MASK \| 0x00400000 (level) \| priority 1 \| vector`。極性は負 | N `opic_establish_irq` `pic_openpic.c:141-167`、O `openpic_gen_enable_irq` `:572-585`、F の初期値 `:187-192` (全部 level・負)。ビットは N `powerpc/include/openpicreg.h:83-90` | 足す (`pm_mpic_line_add`) |
| mask・unmask | `SRC_VECTOR` を読んで MASK を立てる・落とす | F `openpic_mask`・`openpic_unmask` `:367-401`、N `:169-192` | 足す |
| 受け取り | `IACK` を読む。255 なら何もしない (EOI も送らない) | F `openpic_dispatch` `:301-306`、N `powerpc/pic/intr.c:611-617` | そのまま。外れ: 手本は 255 が出るまで回す。OS32 は 1 例外 1 件 (残りは rfi の直後にもう一度上がる) |
| EOI | **ハンドラの後**に `EOI = 0` | F は filter の後 (`powerpc/intr_machdep.c:312-316`)、N は `intr_deliver` (`intr.c:646`) の後に `pic_ack_irq` (`:655`) | `platform_irq_complete` を irq.c が最後に呼ぶ (`irq.c の irq_dispatch`) |

- **レベルの線で、装置の要因を下げる前に EOI すると**: in-service が外れた時に線がまだ下がっているので、MPIC が同じ source をすぐもう一度出し、次の 0x500 は受け手なしになる。O はこの順 (`dev/openpic.c:660-661`) だが TPR を上げて同じ線を止めている。OS32 は TPR を動かさないので取らない。
- **PC-98 の irq.c の順と合う**: ハンドラ → 嵐の mask → complete。irq.c の順は変えない。
- ハンドラが要因を下げずに帰るとレベルの線は鳴り続ける。`IRQ_DEFERRED` は「装置の側を mask して返す」契約なので線は下がる。誰も受けない時は、今ある嵐の勘定 (`irq.c の irq_dispatch`、201 回目で mask) が線を閉じ、登録者は tick で動き続ける。足す物は無い。
- MPIC の内蔵 timer は使っていない (刻みは DEC)。

## 4. 共通の irq.c に PowerPC の後端をつなぐ形
状態の持ち主: 登録の表 `irq_lines[]` = 共通。線の一覧・MPIC の番地・処理中の印 `active` = `mpic.c`。source の表 = 起動の採取 (`pm_kboot_info.irq`)。
```c
/* sys/platform/powermac/platform_irq_limits.h */
#define PLATFORM_IRQ_LINES 128         /* = PM_MPIC_MAX_SOURCES (mpic.h の PM_MPIC_MAX_SOURCES) */
#define PLATFORM_IRQ_DYNAMIC_COUNT 8   /* USB 3 (PM_USB_CONTROLLERS) + GEM 1 + 音 3 (制御・出力・入力) = 7 */

/* sys/platform/powermac/mpic.c — platform_irq.h の残り 4 本 */
static unsigned dynamic_lines[PLATFORM_IRQ_DYNAMIC_COUNT];
static struct irq_topology topology = { PLATFORM_IRQ_LINES, 0, dynamic_lines };
const struct irq_topology *platform_irq_topology(void) { return &topology; }
int  platform_irq_reserved(unsigned line) { return irq_dyn_index_in(&topology, line) < 0; }
void platform_irq_mask(unsigned line)   { write_reg(SRC_VECTOR(line), read_reg(SRC_VECTOR(line)) | MASK); }
void platform_irq_unmask(unsigned line) { write_reg(SRC_VECTOR(line), read_reg(SRC_VECTOR(line)) & ~MASK); }

/* sys/platform/powermac/mpic.h — 前景・EE=0・その線の登録の前。mask のまま level を書き、一覧の末尾に足す。
 * 既に在る source は 0 (何もしない)。負 = source が sources 以上か、9 本目。 */
int pm_mpic_line_add(unsigned source);

void pm_mpic_external(struct ppc_frame *frame)
{
    if (!ready) return;
    unsigned token = read_reg(IACK) & 255U;
    if (token == PM_MPIC_SPURIOUS) return;                     /* 255: EOI しない */
    if (token == PM_MPIC_IPI_VECTOR) {                         /* 254: 今のまま、ここで claim と complete */
        struct irq_claim claim;
        if (platform_irq_claim(token, &claim) > 0) {
            if (ipi_handler) ipi_handler(frame);
            platform_irq_complete(&claim);
        } else write_reg(EOI, 0);
        return;
    }
    if (token >= sources) { write_reg(EOI, 0); return; }       /* 知らない vector は 1 回 EOI */
    irq_dispatch(token);   /* claim していない token を渡す。中で claim (active=1) → 登録者 → 嵐 → complete (EOI) */
}
```
- `platform_irq_claim`・`platform_irq_complete` は今の形のまま (line = token、deliver = 1、needs_finish = 1)。一覧に無い source は mask のままなので来ない。来た時は irq.c が受け手なしとして数えて EOI する。
- 線を足すのは**実際に起動する装置だけ** (§7 の `pm_usb_scan` の 2 巡目)。採れただけで起動しない装置は枠を取らない。同じ source は 1 つ。`irq_topology_check()` は `pm_mpic_init` の直後 (`ppc_kernel.c の platform_boot_machine`) に 1 回 (PC-98 の `boot_irq.c の platform_boot_irq_controller` と同じ位置)。
- **番号の幅**: 共通の側は `PLATFORM_IRQ_LINES` と `dynamic_lines[]` で既に吸収している (irq_math.c の irq_dyn_index_in・irq_dyn_index)。irq.c に機種の分岐は足さない。直すのは 1 か所: `irq.c の isr_unexpected_report` の `static u16 reported` と `(u16)(1u << irq)` (16 以上で毎回表示、32 以上は未定義のシフト) を `static u32 reported[(IRQ_LINE_MAX + 31) / 32]` と `irq >> 5`・`irq & 31` にする。
- **PC-98 のバイト**: 動きは同じ。差の範囲 (命令と BSS の並び) は N11-1 で `build_compare` の実測を書く。
- リンク: `sys/kern/irq/irq.c`・`irq_math.c` を `C_COMMON_PC98_PENDING` から PowerMac の像に入る一覧へ移す。

## 5. 例外の入口
結論: **入口のアセンブリは変えない**。DEC が今通っている道をそのまま使う。
| 事 | 今の作り | 装置の割り込みで要る事 |
|---|---|---|
| stack (カーネルから) | `ppc_kernel_trap_stack` 16 KiB、busy の 1 語。入れ子は fatal (`kernel_vectors.S の ppc_kernel_trap_stack`) | 同じ。**ISR は EE を立てない** |
| stack (ユーザー状態 PR=1 から) | `ppc_exec_kernel_sp` の stack (`kernel_vectors.S の ppc_exec_kernel_sp`)、戻りは `.Lrestore_user` (`kernel_vectors.S の .Lrestore_user`) | 同じ。0x500 は PR の判定より先に配られる (`kernel_trap.c の ppc_trap_dispatch`) ので前景のアプリを殺さない |
| 保存するレジスタ | r0〜r31・LR・CR・CTR・XER・SRR0/1 を全部 | 足さない |
| FP | カーネルと部品は `-msoft-float`。例外で MSR[FP] は 0。`sqlite_engine_run` の区間は EE=1 で FP を使うが、ISR は FPR に触らず rfi で SRR1 の FP が戻る | FPR は保存しない。**ISR と ISR から呼ぶ部品のコードは整数だけ** (`kernel_fp.h の ppc_kernel_fp_begin`)。破れば 0x800 で止まる |
| MSR | 入口で IR・DR・RI を立て、EE は 0 のまま C へ | 同じ |
| NAP からの復帰 | 0x500 と DEC で SRR1 の POW を消す (`kernel_trap.c の ppc_trap_dispatch`)。7400 は nap の前に dssall | 足さない |
| 100 Hz との重なり | 外部と DEC は別の例外で、どちらも EE=0 で最後まで走る。遅れた DEC は `kernel_dec.c の ppc_decrementer_interrupt` が数え直す | 足さない。`usb_service` と ISR は入れ子にならないので `isr_pending` に鍵は要らない |
| 禁止区間 | `irq_save` = `ppc_irq_save`。その間に上がった線は MPIC が持ち、restore の直後に入る | 足さない |
| 深さ | 0x500 の間 `kctx_irq_depth` が 1 (`kernel_trap.c の ppc_trap_dispatch`) | ISR の中の `irq_register` は `IRQ_ERR_CTX` (PC-98 と同じ) |

## 6. 載せる装置
| 装置 | 判定 | 理由・PC-98 の対応 |
|---|---|---|
| OHCI | **載せる (N11-3)** | PC-98 と同じ形。OHCI は `OHCI_WATCH` の 4 要因だけを許し (`ohci_init.c の ohci_start`)、ISR が status に書き戻すので線は下がる |
| GEM (LAN) | **載せる (N11-4)** | PC-98 の 82557 と同じ形。`GEM_STATUS` を読むと消えるのは bit 0〜6 だけ (O `sys/dev/ic/gemreg.h:45-58`)。中身は GEM の部品化の設計で書く。口は §7 の 2 本と `pm_irq_pci`・`pm_mpic_line_add` で足りる |
| 音 (DBDMA) | 後の段 (実機で音が鳴った後) | QEMU に davbus が無く実機 3,3 でしか確かめられない。macio の子は map でなく `interrupts` 直書きで、解きも別 |
| IDE/ATAPI | **載せない** | PC-98 も割り込みを使わない (`irq_register` の使い手に `sys/dev/ata` は無い)。同じ形 = 見回り |
| ESCC | **載せない** | PowerMac の ESCC は起動ログと前景の受信。PC-98 の IRQ4 は RS-232C の KAPI の受信で役目が違う |

共有の線: 3,3 の map は 7 行とも別々の source (内蔵とスロットは分かれている)。スロットのカードの OHCI 2 つは 1 本を分け合う [推] ので、登録は PC-98 と同じ `IRQ_F_SHARED`。EHCI は手当てしない — 記録のある機体 (mac99・3,3) に無く、挿したカードの EHCI が鳴れば嵐の勘定が線を閉じて OHCI は見回りで動く。

## 7. 部品 (.mod) から登録・解除する口
**PC-98 と同じ名前・同じ型・同じ import**。PowerMac だけの口は作らない。
```c
/* sys/kern/irq/irq.h。import の行は tools/prototypes/geforce_imports.def の irq_register・irq_unregister と同じ (context normal、irq false) */
int irq_register(unsigned int irq, irq_handler_fn fn, void *arg, unsigned int flags);   /* flags = IRQ_F_SHARED */
int irq_unregister(unsigned int irq, irq_handler_fn fn, void *arg);
typedef int (*irq_handler_fn)(unsigned int irq, void *arg);   /* IRQ_NONE / IRQ_HANDLED / IRQ_DEFERRED */
/* 線の番号: PC-98 と同じ欄 (sys/include/usb_platform.h)。PC-98 は pci_dev.irq_line、PowerMac は pm_irq_pci()。0xFF = 無し */
struct usb_pci_fn { u8 bus, dev, fn, irq; /* ... */ };
```
- 部品の持ち主の参照 (`MODULE_REF_IRQ`) は USB では取らない (usb-split の確定設計。RUNNING の後に USB の部品を返す道が無い)。包みは両機種とも `usbp_irq_attach`・`usbp_irq_detach`。
- usb-split までのつなぎ (今の PowerMac の USB は常駐): `usbp_irq_attach` (`usb_platform.c の usbp_irq_attach`) を PC-98 の `sys/platform/pc98/usb_resident.c の usbp_irq_attach` と同じ形にする。枠は **f のポインタ**で引く (共有の線では番号で区別できない。`&hc->pci` は静的な `controllers[]` の中)。
```c
static struct pm_usb_irq { const struct usb_pci_fn *f; int (*isr)(void *); void *arg; } irqs[PM_USB_CONTROLLERS];
static int dispatch(unsigned irq, void *arg)   /* usb_resident.c の dispatch と同じ */
{ struct pm_usb_irq *s = arg; (void)irq; return s->isr(s->arg) == USBP_IRQ_HANDLED ? IRQ_HANDLED : IRQ_NONE; }
int  usbp_irq_attach(const struct usb_pci_fn *f, int (*isr)(void *), void *arg);  /* f->irq==0xFF・線を足せない・登録失敗は -1 */
void usbp_irq_detach(const struct usb_pci_fn *f);   /* f の枠を引き、irq_unregister(f->irq, dispatch, 枠) して空ける */
```
- `pm_usb_scan` は 2 巡にする (`usb_boot.c の pm_usb_scan`):
  - 1 巡目: 全部の OHCI を見つけ、map し、takeover (全要因を禁止して reset、`usb_boot.c の takeover`) まで。**線を開く前に、同じ線に居るかもしれない全 OHCI を黙らせる**。
  - 2 巡目 (1 台ずつ): `hc->pci.irq = pm_irq_pci(...)` → `usbp_irq_attach` (中で `pm_mpic_line_add` → `irq_register`) → `hc->has_irq` = 成功。失敗は PC-98 と同じ文 `[usb] %u:%u.%u IRQ unavailable, polling` を出して**見回りで続行** → `start` (中で `has_irq` なら MIE、`ohci_init.c の ohci_start`) → `usb_hc_register`。
  - `start` か `usb_hc_register` が失敗した時は、`has_irq` なら `usbp_irq_detach` してから、今の扱い (DEAD なら枠を進める、そうでなければ枠を使い回す) に入る。装置は `start` の失敗の道・`usb_hc_dead` が先に止めている。
  - 割り込みの関数の本体は `sys/dev/usb/ohci_body.c の ohci_isr` と同じ。
- **外す時の順** (レベルの線なので 1 を先に): (1) irq_save の中で装置の側の割り込みを止める (`INTERRUPT_DISABLE = ALL`) → (2) `irq_unregister` → (3) tick を外す → (4) 装置を止めて (HC の reset) から DMA を返す。

## 8. 受け入れ
100 Hz の見回りが残り、ISR は要因を集めるだけなので、**キーが打てる事は割り込みの証拠にならない**。今ある状態を外から読む。製品の常駐とドライバに数える処理は足さない。
- QEMU (7400 と 7455、USB キーボード付き、-icount 無し): `ppc_vm.py` の `vm.word` で `irq_lines` の先頭の行の `tick_stamp` と `irq_unexpected` を、一定の時間を空けて 2 回読む。合格の線は 2 つ:
  1. `tick_stamp` が進んでいる (配られている。周期の転送でも割り込みは来るので、打鍵は要らない)。
  2. `irq_unexpected` が 2 回の読みの間で増え続けていない。
- 対照: `platform_irq_unmask` を空にした変異で 1 が落ちる。
- 起動ログに `IRQ unavailable, polling`・`[isr] unclaimed`・`[irq] storm` が出ない。打鍵が届く事は今ある入力の場合で別に見る。
- 実機 G4: U41 に従い QEMU の後。持越し台帳に 1 行 (N11-RH: 3,3 で usb の線 0x1b・0x1c が配られる事)。実機で読む口 (kdebug の 1 行) はその段で足す。

## 9. ファイルと段
| 段 | 中身 | 触る物 | 大きさ |
|---|---|---|---|
| N11-1 | 共通の irq.c を像に入れ、MPIC の後端をつなぐ (§4)。線は 0 本のまま | `platform_irq_limits.h`、`mpic.c`・`mpic.h`、`ppc_kernel.c`、`irq.c` (reported)、`common.mk`、`ownership.mk` | 1 日 |
| N11-2 | OF の map から source を採る (§2) | `pci_capture.h`・`pci_capture.inc`、`kboot_info.h`、`kboot_capture.c` (終わりの照合)、新 `sys/platform/powermac/irq_boot.c` (`pm_irq_pci`) | 1 日 |
| N11-3 | OHCI を載せる (§7、実装済み)、受け入れ (§8) | `usb_platform.c`、`usb_boot.c` | 1 日 |
| N11-4 | GEM を載せる | GEM の部品化の設計に従う | 1 日 |

- OF の実物の確認 (旧 N11-0) は QEMU・実機 3,3 とも済み (§2 の表)。
- 試験 (新しい登録検査は足さない。今ある `ppc_g4_boot` に実行体を 2 つ足す。変異は段に 2 本):
  - N11-1 (実行体 A = `irq.c` + `irq_math.c` + `mpic.c` と `PM_MPIC_HOST_TEST` の偽のバス): 線 40 と 100 の登録・配り、共有 2 件、IPI 254、255、範囲外の vector、書き込みの列が level → unmask → IACK → ハンドラ → EOI、受け手なしの表示が線ごとに 1 回。変異: EOI をハンドラの前に動かす / `reported` を u16 に戻す。
  - N11-2 (実行体 B = 採取と OF の模型): mac99 の実物の 2 行と mask `fff800 0 0 7` (usb@d → 0x1c)、3,3 の実物の橋の 7 行と mask `f800 0 0 0` (bus 1 の usb@8 → 0x1b・usb@9 → 0x1c)、親の番地のセルがある行が混ざる map、長さが合わない map、PIC でない親、map 無し、pin が 0。変異: mask を当てない / 親の番地のセルを飛ばさない。
  - N11-3: 週次の `ppc_usb_lan` に §8 の 2 本。変異: `platform_irq_unmask` を空に / `usbp_irq_attach` を -1 に。
- 完了条件: 実装者は触った機種の `make all`、`ppc_g4_boot` を `--mutate` 付き、`tests.infra.ci lint`。`build_sources`・`link_layers`・`include_layers`・`ppc_common_compile` は CI に任せる (U98)。週次の検査 (`ppc_usb_lan`・`ppc_media_build`・`ppc_boot`) は PR の本文に書く。追従させる表 (ROLES §4-3): 新しいソースの所属と像の一覧、irq.c・irq_math.c のコンパイルする構成、`mpic.c`・`usb_platform.c` を取り込む試験の土台の stub、週次の差し込み先 (`sites.py`)。KAPI は変えない。
- 大きさの見積もり (測っていない): 常駐の text +約 3.5 KB。bss +約 1.8 KB (`irq_lines` 8 行 544、map の置き場 1024、`pm_irq_boot` 132、`reported` 16、一覧 32、USB の枠 36)。段ごとに実測を書く。
- 大きさの実測 (製品の PPCKERN.ELF): 段 2 で text +1,640 B・rodata +64 B、data と bss は増減なし (map の置き場 1,024 B と表 132 B は、整列の空きに収まる)。呼び手の無い `pm_irq_pci`・`pm_mpic_line_add` は、段 3 まで像に入らない。
- 前後: N11-1・2 は USB・LAN・音のソースに触らないので usb-split・nic-split・PR #38 と並べられる。N11-3 は usb-split の PowerMac の段とぶつかる (`usb_boot.c`・`usb_platform.c`) が、どちらが先でも口は同じ。N11-4 は GEM の部品化の後。

## 10. 未決
無し。

## 危ない点
- `irq.c の isr_unexpected_report` の `u16 reported`: PowerMac を載せる前に直す (N11-1)。
- 実機 3,1 と 7450/7455 の機体は OF の木の記録が無い。map の形が違えば「無し」になり、黙って見回りに落ちる (起動ログの `IRQ unavailable, polling` で分かる)。
- 部品を外す順を PC-98 のエッジの感覚で書くと (§7 の 1 を後にすると) レベルの線で鳴り続ける。
