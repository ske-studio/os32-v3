# PowerMac の INDEX8 の実パレットの設計

> 出所: fable 起草、Opus・sol のレビュー、Opus の採否 (2026-12-20 の確定、2026-12-22 の補い・追記 A)。往復の版は PM の作業置き場にあり、この文書が正。
>
> 状態: **現行 (2026-12-22)** — QEMU の std VGA の書き手まで。G4 の nVidia・ATI の書き手は §8 の後の段。

ユーザー指示 (2026-12-22)「実パレットはPPCPM側で計画実装させて。約束だけこちらで取り決めて計画実装はあちらに」。

## 1. 利用者から見た約束

|#|約束|満たす所|
|---|---|---|
|1|口は gfx2 のまま。256 色の画面で借りるのは index 16〜255。KAPI・SDK の形は変えない|`query` の貸出の値は今と同じ|
|2|DAC の書き手がある機体では、アプリが入れた RGB888 をそのまま DAC へ書く。6 bit の DAC では下位 2 bit の切り捨てだけで、最近傍に寄せない。アプリの画面では 0〜15 は共通の既定色で始め、貸出には含めない|§4|
|3|書き手が無い機体では、固定の色表と最近傍のまま。口は失敗にしない|`map_color` の従来の道|
|4|アプリの画面に入る時は、両機種で同じ既定の 256 色の表から始める。書き手の無い表示と、起動直後・復帰後の CUI は起動時の色を使う|§5|
|5|コマンド・文言・操作は PC-98 と同じ。違いは色の物理精度だけ|[契約の AC-DISPLAY-2](../ARCH_COMPAT_CONTRACT.md)|
|6|色の受入は QEMU の画面の写しで照合する。画面の各成分の上位 6 bit と、入れた色の上位 6 bit が一致する事|§7|

DAC は表示面全体で 1 つなので、同じ index は端末の領域でも同じ色になる。色を変えると、次の present を待たずに見え方が変わる。PC-98 の PEGC と同じ。

## 2. 持ち主

|部品|状態|口|
|---|---|---|
|`sys/platform/powermac/rh_observe.c`|出力に使っている OF の node|`pm_rh_output_node`|
|`sys/platform/powermac/dac_window.c`|無し|`pm_dac_window` (OF の切離しの前)、`pm_pci_translate`|
|`sys/platform/powermac/kernel_boot.c`|DAC の窓の写像。`boot_devices.dac_va` (無い時は 0)|`ppc_boot_devices`|
|`sys/dev/video/of_fb/backend_of_fb.c`|今の画面の書き手と起動時の表|`of_fb_register_palette`・`of_fb_leave_palette`|
|`sys/platform/powermac/display_provider.c`|再 bind 用の控え、DAC の精度、std VGA の書き手|provider の enter・leave|

HAL には BAR も番地も出さない。書き手は常駐に置く (PM 決定。QEMU では必ず使い、命令は約 1 KiB)。

## 3. 窓の捕捉

- 出力の node と同じ node の PCI の function だけを採る。最初の VGA・固定の BDF・画面の番地からの逆算は使わない。
- 1234:1111 の BAR2 (memory32、レジスタ 0x18、4096 バイト) を `assigned-addresses` から採り、親の橋の `ranges` で CPU の物理番地にする。GMAC・MPIC・IDE・VIA の捕捉と同じ形。
- OF の `config-w@`・`config-l@` では確かめない。QEMU の OpenBIOS の PCI の node にこの口は無い (2026-12-22 の観測)。Memory Space Enable は BAR0 の画面と同じ bit で、画面に字が出ていれば立っている。手本: NetBSD sys/arch/macppc/dev/ofb.c の ofbattach、OpenBSD sys/arch/macppc/pci/vgafb.c の vgafb_mapregs。
- 1 ページを cache-inhibited・guarded で `PPC_BOOT_DAC_VA` に写像し、番地と属性を照合してから公開する。失敗しても起動は続け、固定の色表で動く。
- シェルを持つ構成 (sh・link-sh・powermac) だけに入る。
- 窓を採るのは、全画面の INDEX8 の捕捉が成功し、起動時の 256 色の表が全部できた時だけ。揃わない時は窓も登録も無く、色の口は従来どおり NOSYS を返す (約束 3 の「失敗にしない」は、表はできているが書き手が無い機体の事)。

## 4. 登録と色の書き込み

- 登録するのは起動時の最初の bind の直後だけ。登録で起動時の表の 256 色を送る。二重の登録は BUSY。
- 画面への入場・再入場と GUI の子の初期化では、書き手があれば DAC とカーネルの表に共通の 256 色を入れ、0〜15 は 4 bit の控えにも写す。0〜15 は `gfx2_px_default_color`、16〜231 は R が外側、B が内側の 6×6×6 色 (0〜255 を 51 刻み)、232〜255 は 8〜238 を 10 刻みにした灰色。PEGC は 0〜15 に現在の控えを使う。CUI では入場の後に §5 の戻しを行う。
- 書き手が無ければ起動時の表をカーネルと控えに写し、表示には固定の表を使う。
- 書き手がある時、`map_color` は色を書き手へ渡して終わる。最近傍・index の写し替え・画素の再転送は通らない。v1 と V2 の入口はどちらもここを通る。
- `GfxMode.dac_bits` は 0 のまま。論理の色は丸めず、精度の扱いは書き手の中だけに置く。
- 能力の申告は広げない。`palette_entries` は書き手があっても 0 のまま。

|手順|BAR2 から|手本|
|---|---|---|
|index|+0x408|NetBSD sys/dev/ic/vgareg.h の VGA_DAC_ADDRW、順序は sys/dev/pci/machfb.c の mach64_putpalreg|
|R・G・B|+0x409 へ 3 回|同じ関数|
|mask|書かない。OF が置いた値を使う|手本は毎回 0xff を書く。差として記録|
|精度|+0x508 の bit5 が 0 なら 6 bit、1 なら 8 bit|BSD に手本なし。QEMU の公開資料 standard-vga と観測 (0x01 = 6 bit)|

## 5. 戻し

- leave・終了で書き手があれば 0〜255 を起動時の表に戻す。CUI は 0 と 255 を使い、前景が 0 の機体では起動色の並びが逆になるため、両端とも戻す。
- 端末を開く時は、起動直後も画面から復帰する時も、入場の後に DAC の 0〜255 を起動時の表に戻す。書き手が無い時は DAC に触らない。
- GUI の子から戻る時は、共通コードが親の 0〜255 を送る。

## 6. kdebug の帯

帯 (画面の上 64 行、FD 観測像は 128 行) は `PM_RH_BAND` の時だけにある。DAC を共有するので、帯の字の色も貸出の書き換えで変わりうる。製品の利用者から見える差は無い。

## 7. 検査

|検査|見る物|
|---|---|
|`ppc_dac_window` (host)|出力の node だけを採る、2 段の ranges、BAR2 欠け・別の ID・長さ・space の違いは 0|
|`gfx2_of_dac` (host)|DAC への書き込みの列と回数、6・8 bit、再 bind、全色の復帰、前景の両方向で再入場時の DAC とカーネルの表と控え、灰色 256 段の最近色が灰色 31 色、書き手なしの起動色、端末の開始と復帰で前景の両方向の全起動色、書き手なしの無書き込み|
|`gfx2_pegc_draw` (host)|PEGC の初期 DAC とカーネルの表が従来の全 256 色に一致する事|
|`ppc_palette_dac` (QEMU、週次専用)|16 色の縦縞と、`assets/pc98splash.png` を 240 色に減らした写真を出し、画面の写しと色表を上位 6 bit で比べる。写真は 99% 以上の一致と、固定の色表の最近色と違う色が 64 以上画面に出ている事。返した後の画面の色が元に戻る事|

QEMU が 6 bit を 8 bit に広げる式は観測だけでは決まらないので、下位 2 bit は比べない。imgview が入るまでは、受入の媒体にだけ載せる `userland/diag/powermac/paldac.c` で画面に出す。

## 8. 後の段 (G4 の nVidia・ATI)

- ユーザーの指示 (2026-12-20)「既存のGeforceと同じ様にモジュール化」のとおり、書き手は部品にする。出力の PCI ID に合う部品だけを root のマウントの後に読み、型付きの登録口へ渡す。
- 起動の後の登録では、今の論理の 256 色を全部送り、index の写しを恒等に戻して全面を再転送する。この経路は今は無い。
- 部品が無い・合わない・失敗した時は固定の色表のまま。FD の rescue には載せない。
- nVidia の手本は sys/dev/video/geforce/display/gamma.c の番地の計算と byte 書き、ATI は NetBSD sys/dev/pci/radeonfb.c の radeonfb_init_palette の bank の選び。
