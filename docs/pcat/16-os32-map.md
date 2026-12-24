# PC/AT の実装の地図

> 状態: **現行 (2026-12-25)** — PC/AT を足す時に、OS32 のどの口を共有し、どの口を書くかと、ビルド・SDK・配布の変更点、段の順の案を持つ。未確認は [未] で示す。

## 要点

- CPU の層 (`sys/arch/x86/`) と共通の層はそのまま使う。仕事は `sys/platform/pcat/` に「機種の口」を揃える事と、x86 = PC-98 と決めている選択を分ける事の 2 つ。
- 形の手本は PowerMac が多い。固定のテキスト VRAM・FDD・V86 を持たず、線形 FB と部品の読み込みで動いているため。
- 値だけで済む口は少ない (8259 の初期化の番地、8254 の周波数)。割り込みの入口と予約の表、IDE のチャネルの選び方は、同じ種類の装置でも組み直す。装置が違う口 (シリアル、キーボード、RTC) は新しく書く。
- 今のビルドで `PLATFORM=pcat` は検査専用で、製品としては断られる。段 1 の最初の仕事は、選択器と SDK の表への登録になる。
- 2026-11-23 の見積り (CUI 1,260〜2,300 行、GUI まで 1,510〜2,800 行) の後に、部品の分割と区画のコマンドが main に入った。装置の駆動は減り、機種の後端 (fdisk・導入) が増えた。

判定の語: **共有** = 今のソースのまま、**値** = 番地・個数だけ変える、**組み直し** = 装置の手順は同じだが、選び方・表・入口を書き直す、**PM の形** = PowerMac の実装を手本に書く、**新規** = 装置が違うので新しく書く、**無し** = 作らない (不在の提供者にする)。

## 3 機種の違い

|項目|PC-98|PowerMac|PC/AT|
|---|---|---|---|
|入口|`sys/arch/x86/kernel/kentry.asm` → `kernel_main`|`of_loader_entry.S` → `ppc_kernel_start`|`kentry.asm` の形で Multiboot 1 の入口を足す|
|起動の順|`sys/kern/init/kernel_start.h` の `kernel_start`|同じ|同じ|
|像の定義|`sys/conf/images/pc98.mk` (USB の部品は別の道、`FEATURE_PC98_PENDING = 1`)|`powermac.mk` (`FEATURE_PC98_PENDING = 0`)|`powermac.mk` の形|
|既定の機能|全部入 (`DEFAULT_FEATURE_VALUE = 1`)|切 (0)、EXEC に連動して入れる|0 から始める|
|SDK|`x86-pc98`|`ppc-powermac`|`x86-pcat` (未登録)|

## 機種の口 (`sys/include/platform_*.h`)

|ヘッダ|主な関数|判定|中身|
|---|---|---|---|
|`platform_boot.h`|`platform_boot_capture`・`_irq_controller`・`_clock_detect`・`_irq_start`|PM の形|MBI・E820 の写しを取る。残りは 8259・8254 の初期化|
|`platform_device.h`|`platform_ide_*`・`platform_loop_*`・`platform_pci_*`・`platform_disk_geometry_get`・`platform_block_busy`・`platform_ext2_format`・`_format_at`・`platform_serialfs_session_begin`・`_end`・`platform_kcg_*`・`platform_np2_*`|共有|`sys/dev/{ide,loop,pci,kcg}/device_*.c` と `sys/kern/dev/device_fs.c`。`platform_np2_*` は無し|
|`platform_display.h`|`platform_display_kcg_code`|PM の形|KCG の番号は無い|
|`platform_emergency.h`|`platform_boot_puts`・`platform_fault_cell`|新規|COM1 と VGA テキストか線形 FB|
|`platform_fdisk.h`|`platform_fdisk_open`・`_add`・`_delete`・`_write`|新規|MBR の表 (見積りの後に増えた口)|
|`platform_hd_drive.h`|`platform_hd_drive_lookup`|共有の形|両機種とも 8 行。`hd_partition_number` は共通|
|`platform_host.h`|`platform_host_open` ほか|共有|`sys/kern/dev/device_host.c`。使えない時は PM の `host_unavailable.c`|
|`platform_install_boot.h`|`platform_hdprep_*`・`platform_install_*`|後で新規|CUI の段では使わない|
|`platform_irq.h`|`platform_irq_mask`・`_unmask`・`_claim`・`_complete`・`_eoi_master` ほか|組み直し|8259 への書き方は `pic.c`・`irq_complete.c` の形。`irq_policy.c` の動的な線と予約の表は PC-98 の配線と 86 音源の都合なので、新しく書く|
|`platform_memory.h`|`platform_memory_probe_high`|新規|E820 の表から。`platform_memory_desc.h` も|
|`platform_module_pair.h`|`platform_module_pair`|PM の形|像と部品の対の値の渡し方|
|`platform_splash.h`|`platform_splash_*` 9 本|無し (最初)|PC-98 の実ラスタの絵。GUI の段で考える|
|`platform_sys.h`|`platform_reset`・`platform_buzzer_on`・`_off`|新規|8042 か CF9h の再起動、8254 と 61h|
|`platform_timer.h`|`platform_clock_read`・`platform_timer_program`・`_sample`|値 + 新規|8254 は値、時計は CMOS の RTC|
|`platform_usb_stat.h`|`platform_usb_stat_view`|共有の形|数え方は `usb_resident.c` の形|

## 固定名のヘッダ (`sys/platform/<機種>/`)

|ヘッダ|判定|中身|
|---|---|---|
|`platform_io.h`|共有 (移す)|IN・OUT は CPU の命令。PC-98 の版は `pc98.h` と 5Fh の待ちを含むので、命令の部分と待ちを分ける|
|`platform_pic.h`|値|20h・21h・A0h・A1h、カスケード IR2|
|`platform_irq_gates.h`|組み直し|今の入口は IRQ4 が 8251 のシリアル、12 が音源、13 がマウスの専用で、`isr_stub.asm` の共通のスタブは 3・5・6・8〜11・14・15 だけ。PC/AT は 4・7・12 の共通のスタブが要り、2 はカスケード、13 は FPU の予約。割り当ては [03-interrupts](03-interrupts.md)|
|`platform_irq_limits.h`|組み直し|16 本。動的な線の数は、上の表を決めてから合わせる|
|`platform_ide_bus.h`・`platform_ide_ports.h`|組み直し|PC-98 の `ide_bus_select` は `IDE_BANK1` に書いて同じ窓を切り替える。PC/AT は切り替えの口が無いので、選んだチャネルの基点 (1F0h・3F6h か 170h・376h) を覚え、全部の読み書きをそこへ向ける。形は PM の `ide_window`。間隔は 1、`PLATFORM_IDE_HPA_LIFT` は 0 から|
|`platform_atapi_bus.h`|組み直し|PC-98 の `atapi_pio_send_cdb` は `IDE_DATA` へ直に書く。PM と同じく `ide_bus_data_write` で選んだチャネルへ送る|
|`platform_kernel_entry.h`・`platform_boot_layout.h`|新規|MBI を受ける引数、読み込みの番地|
|`platform_memory_desc.h`|新規|E820 の領域と予約|
|`platform_console.h`・`platform_kprintf.h`|PM の形|文字を COM と画面へ流す。診断の書式の置き場|
|`platform_display_fallback.h`・`platform_gfx_init.h`|PM の形|線形 FB の後端 (`display_provider.c`)|
|`platform_bootgfx.h`|PM の形|選択肢は空から|
|`platform_ime_render.h`|PM の形|`ime_display.c`。PC-98 のテキスト VRAM の描画は使わない|
|`platform_input_caps.h`|値|PC-98 と同じ 2 つの値から|
|`platform_ext2.h`|PM の形|MBR の区画の始まりを足す解決|
|`platform_install_layout.h`・`platform_install_management.h`|無しから|`PLATFORM_HAS_INSTALL_TARGET 0` の形が PM に在る|
|`platform_osri.h`|PM の形|PCM が無い時は 0|
|`platform_link_inline.h`|PC-98 の形|`tick_count` と割り込み禁止。tick の枠の番号だけ機種の物|
|`platform_ledger.h`・`platform_usb_identity.h`・`platform_build_info.h`|共有の形|空か 1 行の定義|
|`platform_ver.h`・`platform_mem_stat.h`|PM の形|`ver_backend.c` は PC/AT の表示の行|
|`platform_hwb.h`・`_hwb_pci.h`・`_hwb_session.h`|PC-98 の形|kdebug を入れる段で足す|
|`platform_hwb_addr.h`|済み|検査専用の 8 行が `sys/platform/pcat/` に在る|
|`platform_paging_window.h`|共有の形|PC-98 と同じ kdebug の窓。中身は空|
|`platform_fault_screen.h`|値|80×25、属性は VGA の色|
|`platform_fm_probe.h`・`platform_v86_isr.h`|無し|FM の実物と V86 の割り込み|
|PM だけの物 (`platform_handoff_layout.h`・`_kboot_layout.h`・`_kernel_takeover.h`・`_of_layout.h`・`_ppc_memmap.h`・`_trap_sink.h`・`_machcfg.h`)|無し|Open Firmware と PowerPC の物|

## 共通の契約 (`*_contract.h`)

|契約|判定|注|
|---|---|---|
|`type`・`user_read`・`exec_caller`・`exec_wait`・`ktime`・`probe`・`recover`・`av`|共有|機種の物を含まない|
|`pci`・`pci_dev`・`pci_decode`・`pci_bind`・`pci_hwb`|共有|`sys/dev/pci/`|
|`pci_config`|共有 (移す)|[12-pci-usb-lan](12-pci-usb-lan.md)|
|`usb_driver`・`usb_stat`|共有 + 分離|契約は共有で、UHCI の部品の入口を足す。常駐の側の `usb_resident.c` は `PC98_USB_HCS` (HC の数) と `PC98_TICK_USB` を使うので、PC/AT の値を持つ版が要る|
|`nic_driver`|共有|`nic_module.c`・`nic_irq.c`|
|`lan`|共有 + 分離|`e82557_module.c` は PC-98 の `tick_order.h` を引き、`PC98_TICK_E82557` と `PC98_TICK_COUNT` を使う。枠の番号を機種が渡す形に直す|
|`ide`・`atapi`|共有|`sys/dev/ata/`。チャネルの選び方は `platform_ide_bus.h`・`platform_atapi_bus.h`|
|`loop`|共有|losetup の像|
|`ext2_medium`|PM の形|MBR の区画の媒体。PC-98 は `storage/ext2_medium_ide.c`|
|`dma`|共有 + 新規|池と 64 KiB の検査は共有。8237 の表は [06-dma](06-dma.md)|
|`serial`|新規|今の `sys/dev/char/serial.c` は PC-98 の 8251。16550 の実装は [07-serial](07-serial.md)|
|`kbd`|新規|今は `sys/platform/pc98/input/kbd.c`。8042 の実装か USB だけの形 (PM の `input_boot.c`)|
|`mouse_pointer`|共有 + 新規|`sys/hal/input/mouse_pointer.c` に後端を登録する|
|`gfx_present`|PM の形|`display_provider.c`。plane の表示は無し|
|`kcg`|PM の形|文字の絵はフォントのファイルから。`sys/platform/powermac/kcg.c`|
|`machcfg`|PM の形|`platform_machcfg_seed` だけ機種|
|`ver_backend`|PM の形|表示の行|
|`font_fault`|共有|x86 の例外の入口 (`isr_handlers.c`) に在る|
|`kdebug_resident`・`kdebug_window`・`recover_window`・`hwb`|共有|x86 の窓は `sys/arch/x86/kdebug/`。CUI の後|
|`hwdev` (生成)|無しから|共通の宣言は残る|
|`osri_view`|共有|256 色と 16・32 bpp の道|
|`snd_wake` (`sys/hal/sound/`)|無し (最初)|実体の `snd_wake_tick.c` は `sys/conf/features/fm.mk` が組む。FM の実物の起床に使う|
|`snd_gap`|無し (最初)|実体は `sys/kern/kdebug/snd_gap.c`。x86-pc98 の診断の像だけが組む|
|`soft_opna`・`opna_module`|共有|組む条件だけ PC-98 から外す。[14-sound](14-sound.md)|
|`pcm`|無し|CS4231 の口。新しい音は `SndBackend` で足す|
|`fm`|無し|FM の実物|
|`fdc`|無し|FD は範囲の外から始める。媒体の番号は 0|
|`geforce`・`gf5_result`・`gf_command`・`gf_foundation`・`gfinit`・`tri_command`|無し (最初)|PC-98 の診断とカード。GeForce の x86 の版は後の候補|
|`v86`|無し|`sys/kern/exec/legacy_guest_absent.c`|
|`hdprep_plan`・`inst_hdd`|後で新規|導入の段|
|`sqlite_format`・`sqlite_stack`|共有|SQLite の部品|
|`arch_type` (`sys/arch/x86/`)|共有|CPU の型|

## 機種の置き場の役割ごとの判定

|役割|PC-98|PowerMac|PC/AT|
|---|---|---|---|
|起動の入口と局面|`kernel.c`・`boot.c`|`ppc_kernel.c`・`boot.c`|新規。局面の順は `kernel_start` の順|
|起動の情報|`bootinfo_*.c`|`kboot_capture.c`|新規 (MBI)|
|メモリ|`memory.c`|`memory.c`|新規 (E820)|
|割り込み|`pic.c`・`irq_*.c`、`isr_stub.asm` の入口|`mpic.c`|組み直し。8259 の番地は値、入口・予約の表・ELCR・IRQ7 の偽の検査は新しい|
|8254・TSC|`pit*.c`・`tsc_*.c`・`clock_source.c`・`time/cpu_calibrate.c`・`sysclk.c`|—|共有へ寄せ、入力の周波数を値にする|
|画面|`video/`・`gfx_*.c`・`display.c`|`display_provider.c`・`display.c`・`console_*.c`|PM の形|
|テキスト|`console.c`・`tvram_private.h`|`console_text.c`|VGA テキストは最初の診断だけ|
|キーボード・マウス|`input/`|`input_usb.c`・`input_boot.c`|新規 (8042) と PM の形 (USB)|
|キー配列|`input_keymap.c` (`pc98_jp`・`hid_jp`)|`hid_jp`|`hid_jp` + 8042 の表|
|IDE|`platform_ide_bus.h`・`platform_ide_ports.h`|`ide_tree.c`・`ide_boot.c`|組み直し (チャネルごとの基点)|
|区画と root|`boot_disk.c`・`storage/`|`apm.c`・`partition_view.c`・`root_boot.c`|MBR の読み手は新規、root の登録は PM の形|
|PCI|`pci_config.c`・`pci_mmio.c`・`pci_resources.c`|`pci_*.c`|PC-98 の形|
|USB|`usb_*.c`|`usb_*.c`|PC-98 の形。候補の条件を広げる|
|部品の対と読み込み|`module_pair.c`・`usb_load.c`|同じ名前|PM の形|
|導入|`install_*.c`|`install_*.c`|CUI の後|
|V86・DOS|`legacy/`|—|無し|
|kdebug|`kdebug/`|`hwb_*.c`|CUI の後|

## ハードウェアの事実

番地・手順は各章が持つ。この章に独自の事実は無い。

## OS32 で要る実装

### ビルドの選び方

|場所|今|PC/AT で変える事|
|---|---|---|
|`build/select.mk`|`PLATFORM` は pc98・powermac だけ|pcat を足す|
|`sys/conf/images/`|像 5 種|`pcat.mk` を足す (`IMAGE_TARGET = x86-pcat`)|
|`build/platform/`|`pc98.mk`・`powermac.mk`|`pcat.mk` に機種のソースの一覧|
|`build/targets/x86-pcat.mk`|検査専用の `common-compile` だけ|製品の目標を別に足す。検査は [pcat.md](../design/build/pcat.md) の手順で期待を変える|
|`sys/conf/features/*.mk`|LAN・PCM・X87・CD などが x86-pc98 以外を断る|LAN・X87・CD の条件を広げる。V86・FM・PC98_DEVICES はそのまま|
|機能の依存|LAN・PCM・CD が `PC98_DEVICES` を要る|依存を外す。`e82557.mod` に PC-98 の装置は要らない|
|`build/sources/hooks.mk`|`HOOK_ime` は ppc だけ別の条件|CPU でなく像の機能で決める|
|`sys/conf/modules.mk`|`MOD_<名>_ON` に機種の名前|使う部品に pcat を足す。fep・kcg・opna の条件も|
|`build/sources/ownership.mk`|ファイル・置き場の持ち主|`sys/platform/pcat/` と新しい装置。[ownership](../design/build/ownership.md)|

### 層の規則

[check_layers](../design/tools/check_layers.md) の R1〜R7 は違反 0 件。PC/AT で当たりやすい所:

- `sys/arch/x86/kernel/isr_stub.asm` は PC-98 の専用の入口 (IRQ2・4・12・13) と V86 への反射を持つ。CPU の層に残す形と機種の入口を先に分ける。
- R6: x86 で組めても、`sys/platform/pc98/` のヘッダを読む物は使えない。装置の駆動が `tick_order.h` を引く `e82557_module.c` と `lgy98_module.c` が最初に当たる。
- R7: `sys/arch/x86/` から PC-98 の名前を引かない。固定名のヘッダだけを通す。
- 2 機種の x86 で同じになる物 (IN・OUT、設定空間、8254 の式) は、写しを作らず CPU か装置の置き場へ移す。先に PC-98 で移して生成物が変わらない事を見てから使う。

### KAPI と SDK

|場所|変える事|
|---|---|
|`sdk/target_profile.py` の `PROFILES`|`x86-pcat` を足す。`_X86_SDK` がそのまま使える (呼び出しの形・リンク台本は x86-pc98 と同じ)|
|`sdk/gen_kapi.py` の `KAPI_PROVIDERS`|`x86-pcat` の提供者 `pcat`|
|不在の口|`sdk/kapi_target_ppc.py` の `absent_providers` の形で、FM・KCG・V86・FD の口を「無い」を返す関数にする|
|番号の並び|全機種で同じ。PC/AT のためだけに `sdk/kapi.json` は変えない|
|アプリ|x86 の形なので、PC-98 の装置を直に触らない `.bin` は同じ物が動く見込み [未]|

### コマンド・導入・配布の荷物

- コマンドは `userland/` を共有する。シェルのコマンド・表示・エラーの文は全機種で同じにする ([POLICY_DEV](../POLICY_DEV.md) §10)。
- 使えない物: `v86` は載せない (口は `legacy_guest_absent.c` が `OS32_ERR_NOSYS` を返す)。`gfxdiag` と FM の実物の診断は入れない。
- 機種の側のソースを読むコマンド: `fdisk` (`fdisk_backend.c`)、`install`・`inst_hdd` (`install_target.c` ほか)、`format`・`mount` の `hd0pN` の解決 (`platform_ext2_resolve`)。段 3 は `hd0p1` を mount できる所まで、書く側は後。
- 荷物の表は `build/core.yaml`・`build/packages.yaml`・`userland/deploy.yaml`。どの行も PC-98 の像の前提で、`boot:` の `loader_hdd.bin` と PC-98 の許諾の束を PC/AT の物に替える仕組みが要る。PowerMac の側は `build/ppc-*.json` と `build/ppc-install-boot.mk` の別の道を使う。
- 更新は LAN の hsync をそのまま使う。

### 段の順の案

行数は手元の見積り (2026-11-23、HEAD 13a584d9) の値で、その後の変化を入れ直していない。

|段|中身|新しい行|直す行|終わりの印 (QEMU)|見積りの後の変化|
|---|---|---:|---:|---|---|
|1|像、Multiboot 1、最初の COM|180〜320|100〜180|COM1 に機種名|選択器の条件が増えた|
|2|E820、8259・8254、COM の双方向、RTC|220〜380|180〜320|tick が進み COM で往復|`sysclk.c`・`cpu_calibrate.c` は機種の側へ移った。共有に戻す判断が要る|
|3|IDE、MBR、ext2、シェル|140〜250|100〜180|COM から `/bin/sh.bin`、作成と再起動の後の読み戻し|減: 64 bit の VFS、4 KiB ブロック、fsck が共通で使える。増: `platform_fdisk_*`・`hd_drive`|
|4|PCI と 82557|90〜170|90〜180|相手との送受信|減: 部品の共通の口 (`nic_module.c`) が在る。有効な IRQ が必須|
|5|USB の入力 (OHCI)|100〜190|60〜130|QMP の打鍵でシェル|減: USB の部品が両機種で共通。HID の一般のパッドも付く|
|小計|CUI|730〜1,310|530〜990||1,260〜2,300 行|
|6|線形 FB と GUI|150〜310|100〜190|色・矩形・ポインタ|減: 解像度の選び方と Settings。増: 日本語入力の描画の口|

見積りに入っていない仕事: UHCI、8042、音、導入と fdisk の書き込み、BIOS から起動するローダ、実機の LAN、配布の荷物。
実機を先に見据えるなら、段 5 の前か並びで 8042 を作る。QEMU も候補の実機も PS/2 を持ち、UHCI より小さい。

## 確かめ方

- 段ごとに PC-98 と PowerMac の `make all` を通し、分けただけの変更では PC-98 の生成物が変わらない事を見る。
- 検査専用の `x86_pcat_common_compile` が、共通のソースから PC-98 への依存を拾う。段 1 の前に今の診断の一覧を読めば、直す所の順が決まる。
- 受入は利用者の入口 (シェルと GUI) を通し、ほかの 2 機種と同じ手順を使う。QEMU の引数は [15-machines](15-machines.md)。

## 未確認

1. 見積りの行数を今の main で数え直していない。
2. PC-98 用に組んだ `.bin` が PC/AT でそのまま動く範囲。
3. `platform_module_pair` を Multiboot の像でどう渡すか。
4. `x86_pcat_common_compile` の今の診断の一覧 (この調べでは検査を走らせていない)。
5. 荷物の表を 3 機種で共有するか、PowerMac のように分けるか。

## 出典

1. OS32 のソース (d9ab83b7a、2026-12-25): `sys/include/`・`sys/platform/`・`sys/conf/`・`build/`・`sdk/`。
2. 「OS32 を QEMU pc (i440FX) に載せる実装量」(2026-11-23、手元だけ)。場所は今のソースで確かめ直した。
3. [pcat.md](../design/build/pcat.md)、[select.md](../design/build/select.md)、[ownership.md](../design/build/ownership.md)、[check_layers.md](../design/tools/check_layers.md)。
