# sys/platform/powermac/ — 設計

> 状態: **現行 (2026-12-23)** — 出所: PowerPC の移植の確定設計 (PPC_KBOOT・PPC_REALHW_G4・PPC_LAN 3 本・PPC_P3・PPC_P5_REST・PPC_SHELL 4 本・PPC_FBCON・PPC_USB_KBD・PPC_RESET・PPC_HWOP_BACKEND・PCI_COMMON・ATA_HAL・PPC_KAPI の各段) の契約を今のソースと照らして要約
ソース: `sys/platform/powermac/`

PowerMac G4 と QEMU mac99 の機種の部分。CPU は [arch/ppc](../../arch/ppc/README.md)、部品の対応と OF ローダは [root_pair](root_pair.md)、実機の扱いと罠は `docs/decisions/ppc/PPC_NOTES.md`、装置の事実は [docs/ppc](../../../ppc/README.md)。

## 全体の決まり

- **x86 に揃える**。常駐シェル (owner 1)・起動ループ・部品・`/host`・KAPI は共通のソースを使い、ここには物理の違いだけを置く。x86 と同じ名前の実装を新しく作らない。
- 機種に無い KAPI は番号を残し、型ごとの不在を返す (取得 0・照会 0・操作 `OS32_ERR_NOSYS`)。一覧は `sdk/kapi_target_ppc.py` の `PROVIDER_GROUPS` の 1 か所。`sfs_begin/end` は link の像、生の ATA は IDE の像だけで提供する。
- 像の構成は `sys/conf/images/<IMAGE>.mk`。製品は `IMAGE=powermac`、`kboot-*` は診断・受入用。

## 起動の順

| 局面 | 所在 | する事 |
|---|---|---|
| OF の中 | `ppc_kernel_start` (kernel_boot.c) | CPU の判別、FB・ESCC・MPIC・GMAC・VIA・ATA・PCI の番地を木から採り、固定の窓に割り当てる計画だけを作る。止まる時は OF の画面に `FAIL:KB:<理由>` |
| 切り離し | `pm_kboot_detach` → `ppc_kernel_real_start` | `TAKEOVER` の後に `KB` の行 (PVR・HID0・FB の PA/stride/高さ・HPT・image_end・ESCC の状態と戻り値) を出し、以後は OF を呼ばない。ベクタの写し、segment、HPT、paging |
| 入口・1〜2 | `pm_boot_entry` → `kernel_start` | ログと起動時の画面、メモリと予約、実証、MPIC、時計、割り込み許可 |
| 3〜5 | devices → root_ready → display | root、設定、自己試験、LAN、子の mount、字形と端末、ロゴ、exec |
| 6〜8 | peripherals → finish → シェル | `pm_exec_boot`、USB、入力、fsck、/usr、サービス、`boot_splash_end`、共有ライブラリ、ログ保存、`shell_loop_run` |

- **シリアル (ESCC) は任意**。OF の stdin からは外に端子があるか判らないので 1 回だけ準備と送信完了待ちを試し、駄目なら以後触らずに起動を続ける。登録の後も送信が 1 度期限切れになれば送らない。
- シェルの像の FB の窓は 3 MiB (PowerMac3,3 の 1920×1200・8 bpp・1 行 2048 B で 0x258000 B)。
- 観測の印: 統一盤の物理 CD の起動カーネル (`physical-install-elfs`) と、`fd-media` に `PPC_RH_BAND=1` を付けた像だけ、上 128 行に段の数字を大きく出す (順は 3→4→5→6→7→8→9→1→A→B→C→D、[PPC_FB_BAND_DESIGN](../../../decisions/ppc/PPC_FB_BAND_DESIGN.md) §2)。製品には入らない。`boot cd:,\PPC\LOADER.ELF late` は、変換を切った状態で画面に書く 4〜8 だけを飛ばす (実機の G4 で未確認の書き方なので、最後の印が 3〜8 で 9 が出ない時の切り分けに使う)。
- 端末が開くまで、端末の文は起動時の画面へ 5x7 の ASCII で出る (rh_observe.c)。全画面が採れない時は上の帯の中に出る。
- 装置の窓 (I/G) は静的で、`ppc_boot_alias_plan` が窓どうしの重なりを、`ppc_boot_load_root` が RAM・像・HPT・ほかの窓との重なりを断る。GMAC・VIA・ATA・DAC は駄目ならその装置だけを外して続ける。窓を足す時は `slots[]` に足す。
- **allocator が RAM を持つ前に GMAC の bus master を止める** (`pci_boot_memory`)。ファームウェアの DMA が残ると RAM が壊れる。止まった事を読み戻せなければ起動を止める。
- root は、OF から HDD の引渡し (`pm_root_unit`) があればその区画の ext2、無ければ同梱の RAM root (`rd0`、ISO9660)。製品の像は HDD だけ。
  HDD 上の救済の像 `/boot/rescue.img` はルート入りで引渡し無し (kind=0) で起動し、`/` は読み取り専用の `rd0` (ISO9660)、`/tmp` は `rd1`。
  両方の起動で物理 HDD を hdN に登録する。子の mount では root を除き、導入時には対象の /hd0 か /hdN を確認後に外す。
  RAM root の上限は LZ4 圧縮後 1,024 KiB。`gfxdiag`・`lanbench` は
  HDD の荷物から導入する (`lanbench` は `/usr/bin`)。`IMAGE=powermac PPC_ROOT_DIAG=1` で組むと
  CD の RAM root にも入る。この場合は root から各 1 本を荷物に収める。
  HDD の荷物は PC-98 と同じ計画 (`build/packages.yaml` と `userland/deploy.yaml`) から作り、Minimal・Normal・Full の入り方も同じ。
  違いは、USB の部品 5 本 (usb・ohci・usbkbd・usbstor・usbmouse) が Minimal に入る事だけ (鍵盤が USB しか無い)。
  `cd0` は RAM root に使わない (CD の番号がずれる)。
- OF の `/memory` の `reg` は空の DIMM を大きさ 0 で並べる。像の直後に OF が持つ 32 KiB は 64 KiB までの隙間として窓から外す。

## PCI と物理の窓

- 共通の `pci_init` の列挙に、機種は `pci_config_*` (pci_backend.c) で答える。root は 1 つ (UniNorth の最初の対応 bridge)、**BAR の大きさは測らない** (`pci_config_bar_measure` = 0、割り当ては OF のまま)。
- 別の root の装置は、この共通の列挙 (`lspci`) に入らない。USB は別で、`usb_tree.c` が OF の木から UniNorth の root を全部集め、`usbp_hc_next` が root ごとに OHCI を探して使う。G4 の USB と GMAC は別の root にあり、実機で USB の鍵盤を認識した (2026-12-29)。
- PCI 構成データの読みの間に machine check (0x200) が届いたら、一度だけ回復して空き (全ビット 1) として返す。条件は RI=1、原因が TEA か MCP (パリティの類が混ざれば停止)、SRR0 が load から resume の手前まで。選択は必ず解除し、解除に失敗した橋は隔離する。選択レジスタ・書き込み・HWB の MMIO の 0x200 は停止する。回復した回数は USB 探索の後の `[pci] empty slots by machine check: N` (記録) と、CD・救済 FD では画面にも出す。同じ slot の再読も数える。G4 実機では 0 (2026-12-29)。
- `hw` の操作 (HW_OP) は、OF が割り当てた BAR の中の登録済みのレジスタだけを、2 ページの一時窓 `PPC_HWB_WINDOW_VA` で読む (hwb_resource.c・hwb_window.c)。窓は使うたびに元へ戻し、戻せなければ以後使わない。

## LAN

- `pm_cd_boot` は netcd の登録の後に、CD のバンクと窓がある時だけ `/boot/atapi.mod` を読む。CD・救済 FD・HDD のどの起動でも同じ。ISO9660 は常駐する。
- HDD と像のどちらでも LOOP 有効時に fat を登録し、最初の `mount /m lo0 fat` で [fatx.mod](../../../decisions/fs/FAT_MODULE_DESIGN.md) を読む。HDD と試験用 sh に収録し、導入用の root (配布 CD・救済 FD) と C-GUI では部品がないため mount は IO になる。
- シェル像は root の処理後に装置を確認して [/boot/gem.mod](../../../decisions/ppc/PPC_GEM_MODULE_DESIGN.md) を読む。 root の前に機種の枠を登録し、起動成功時だけ 2 秒間直接 poll してから `pm_link_enable_lan` でその枠に渡す。媒体 root が無いと LAN を止めて媒体待ちに入る。部品だけが無い場合は LAN を止めてシェルへ進む。HDD 選択・mount の停止条件は変わらない。
- 起動初期からのログは 64 × 256 B の輪に保存し、接続後に先頭から送る。

- 装置の核は `sys/dev/net/gem/` (手本は OpenBSD・FreeBSD の gem、PHY は表に在る ID だけ)、段取りは `lan_service.c` の `pm_lan_poll` の状態 0〜6 (OFF・RESETTING・PREPARE・PUBLISH・PHY_WAIT・RUNNING・QUARANTINED)。印は `[lan] state= link=` と `[lan] off code=`。
- RUNNING になると共通の NIC の口 (`nic_gem.c`) に結び、link・SFS・rshell は PC-98 と同じ共通のコードが使う。進めるのは前景 (`idle_work`) で、DEC の tick は頼むだけ。
- **GEM の受信は RX_COMPLETION の手前までしか読まない** (実機は descriptor を書き終える前に OWN が落ちて見える)。リンクの直後 2 秒は送らない (実機の BCM5411 で消える)。片側だけの reset の時間切れは数えて進み、全体の reset の時間切れだけ隔離する。
- DMA は descriptor の 64 KiB を I/G、buffer を cache 同期で扱う。UniNorth の DMA の窓は先頭 16 MiB。
- `/host` は 1 つの SFS の要求を 1 本の期限で運ぶ (hostfs_link_io.c)。同じ電文の再送で新しい link の要求を作らない。割り込みの中と EE=0 では待たない。

## 画面・入力

- Normal 以上の HDD では起動時に /sys/lib/libos32gui.shlib を読み、`os32gui` または system.cfg の `GUI=1` で /bin/gshell.bin を起動する。Start → CUI mode で戻る。CD・Minimal は CUI。[製品 GUI の受入](../../tools/ppc_gui_accept.md) を参照。


- 文字端末は共通の `sys/kern/console/fbcon.c` を OF の画面と同じ形の 8 bpp に出す。Rage 128 が OF の画面を引き取れば文字端末も Rage 128、引き取れなければ `of_fb`。製品は画面の先頭から ([観測帯](../../../decisions/ppc/PPC_FB_BAND_DESIGN.md) を持つのは kdebug の観測像だけ)。色 (前景・背景の番号) は切り離し前に OF の CLUT から決める。字は root の KCG1 (`SYS_FB_FONT`) と Unicode の表、どちらかが無ければ端末だけを止めて起動は続ける。
  - fbcon は PC-98 属性の上位 3 ビット (緑・赤・青) から文字色を選ぶ。OF の RGB332 番号は赤 0xe0、緑 0x1c、青 0x03 の論理和で、前景が 255 以外なら 255 から引く。GUI から戻る時もこの 8 色を復元する。CLUT が無ければ全色を前景番号にし、反転時は文字色と地色を入れ替える。
- 表示の提供者は `display_provider.c` の表 1 つ。GUI から CUI に戻る時は `display_provider_console_return` が端末を結び直す。shutdown を忘れたアプリの後も自動で CUI に戻す。
- USB は OHCI (3 台まで) と EHCI (1 台、ehci.mod。OHCI が 1 台でも動く時だけ。[USB_EHCI_DESIGN](../../../decisions/usb/USB_EHCI_DESIGN.md))。対応表の登録後、USB の根があれば usb・ohci・xgip・usbkbd・usbstor (26)・usbmouse・hidpad の順に読み込みを試みる。導入用の root (配布 CD・救済 FD) は usb・ohci・usbkbd だけを載せる。試験像の usbstor は fatx.mod のある root に収め、C-GUI 試験像は root の容量制限で usbstor・hidpad・対応表の許諾文を省く。一般の HID と Xbox のパッドは HDD の in2_test で調べる。対応表の許諾文は /sys/licenses/padmap/ に入る。全 OHCI を静めてから 1 台ずつ IRQ を登録して開始する。EHCI は割込みを使わない。割り込みでは要因だけを集め、100 Hz の tick で `usb_service` を呼び、syscall の中では `pm_usb_poll` が 10 ms ごとに進める。IRQ が取れなくても見回りで動く。VIA と重なる BAR の OHCI は使わない。打鍵は共通の in2 に入る。カナの変換は未実装 (`docs/tasks/v3/V3_PLAN.md` §9 の PPC-USB-KANA)。

## 再起動と時計

`platform_reset` は VIA の先の PMU か Cuda に再起動を頼む (system.c)。RTC も同じ装置 (1904 年起点の秒)。VIA の窓は装置の写しと重なれば使わない。

## 残り

- PC-98 の FD 起動を共通の RAM root に替える段は未着手 (やるかはユーザーに聞く、V3_PLAN §9 の PC98-FD-RAMROOT)。決まっている事 (ユーザー決定 2026-11-12): root を別置きの RAM へ運ぶ (案 B)、kernel は ISO の中に 1 回だけ持つ、1 MB より上への転送は PM の往復、FD の中身は今は削らない。
- ATA の選択の後の待ちは Alt Status を 4 回読む (`IDE_SEL_SETTLE`、PC-98 と同じ回数)。G4 でも 400 ns になるとは仮定しない。G4 で選択・コマンド・DRQ の後の settle と、停止したディスクの起動時の BSY・DRQ を測り、足りなければ値を添えて PM へ (V3_PLAN §9 の PPC-G4-ATA-SETTLE)。
- G4 の実機の受入は台帳 PPC-LINK-G4 ほか。QEMU の合格を実機の合格に数えない。
