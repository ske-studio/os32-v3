# PowerMac のハードウェア — QuickSilver 調査の基礎

> 上位: docs/ppc/README.md

この文書は macppc の BSD ドライバから確認した装置の発見方法をまとめる。
[未] QuickSilver 個体の OF tree、基板改版、装置番号と外部への配線。
Apple の QuickSilver Developer Note が未入手なので、一般の G4 対応コードを
そのまま QuickSilver 固有の仕様とはしない。

## ホストブリッジと macio

NetBSD は `uni-north` 等の compatible に照合する
(N/sys/arch/macppc/pci/uninorth.c:73)。
UniNorth の reg、bus-range、ranges を読み、PCI の I/O 窓とメモリ窓を作る
(同 :110、同 :121、同 :145)。
このドライバでは PCI bus_space の属性が little-endian。
CPU の big-endian と PCI のレジスタ順序は別に扱う。

macio のドライバは Apple の KeyLargo を含む PCI ID に照合する
(N/sys/arch/macppc/dev/obio.c:140)。
PCI 装置に対応する OF ノードを探し、assigned-addresses の基底と子の reg を扱う
(同 :192、同 :219、同 :294)。
機種固有の番地を定数として写すより、これらの属性の意味を確認する必要がある。

| 装置 | BSD の発見・設定の根拠 |
|---|---|
| OpenPIC / MPIC | macio 子の compatible に照合し、assigned-addresses の基底 + 子の reg を PIC 番地にする。N/sys/arch/macppc/macppc/interrupts.c:73、同 :91 |
| ESCC | `escc` 名に照合し、macio 基底と reg を使い、ch-a の割込みを読む。N/sys/arch/macppc/dev/zs.c:203、同 :239。N/sys/arch/macppc/dev/zs.c:979–995、O/sys/arch/macppc/dev/zs.c:1001–1017 の stdin の選択から外部端子の有無は判別できない。OS32 は準備・送信完了待ち失敗時も起動を続ける |
| ATA | ata/ide 名や `keylargo-ata` compatible に照合。N/sys/arch/macppc/dev/wdc_obio.c:91 |
| PMU と ADB | `via-pmu` に照合し、adb 子にアクセス口を渡す。N/sys/arch/macppc/dev/pmu.c:252、同 :358 |
| USB 入力 | OF コンソール側には USB keyboard の ihandle を取得する経路がある。N/sys/arch/powerpc/oea/ofw_consinit.c:316 |

[未] Cuda/PMU の QuickSilver への適用区分、USB ホストコントローラと入力の配線、
ESCC の実配線・クロック・電源。PMU 内部の ADB 経路が存在しても外部 ADB 端子の証拠ではない。

### Screamer のメモリ地図 (PowerMac3,3)

[音の設計 §2・§3](../decisions/ppc/PPC_SOUND_DESIGN.md) の条件が揃うと、制御 (物理 0x80014000) と出力 DBDMA (物理 0x80008800) を仮想 0xFE3C9000 と 0xFE3CA000 の各 1 頁に非キャッシュで写す。DBDMA の先頭は頁内の +0x800。
DMA 予約の先頭 0x7E0000–0x7E4FFF は先頭 1 頁が命令表、後続 4 頁が標本リングで、非キャッシュの恒等写像。USB は 0x7F0000 から。

## 割込みと初期化の順序

NetBSD の割込み初期化は PIC 共通層 → 対応コントローラの探索と設定 →
外部割込みハンドラの導入という順
(N/sys/arch/macppc/macppc/interrupts.c:138、同 :168)。
OpenPIC の共通処理は IRQ をマスクし、宛先や spurious vector を設定する
(N/sys/arch/powerpc/pic/pic_openpic.c:99)。
装置 IRQ と CPU 例外オフセット 0x500 は違う番号体系である。

mainbus は CPU 列挙後に `pic_finish_setup()` を呼び、OF バスとルート直下を列挙する
(N/sys/arch/macppc/macppc/mainbus.c:89、同 :116、同 :126)。
UniNorth は PCI 窓を準備し、macio の obio は子を OF の peer 順に config_found する
(N/sys/arch/macppc/pci/uninorth.c:145、N/sys/arch/macppc/dev/obio.c:275)。
装置全体の attach 順が全機種で固定だとはしない。

macio 子の割込みはまず `AAPL,interrupts`、無ければ `interrupts` を読む
(N/sys/arch/macppc/dev/obio.c:296)。
PCI は `interrupt-map` とセル数を読み、親 PIC を引く
(N/sys/arch/powerpc/pci/pci_machdep_ofw.c:221)。
PIC ノードの `interrupt-parent` を調べる処理もある (同 :118)。
[未] 一般 binding の interrupt-map-mask、複数段の親、極性・edge/level の完全な解釈。
QuickSilver の IRQ 一覧は実機 tree と照合して作り、QEMU の番号で埋めない。

## OF の画面

stdout の ihandle を package に変換して画面ノードを識別する
(N/sys/arch/powerpc/powerpc/ofw_machdep.c:174)。
NetBSD の rascons は width/height/linebytes/depth/address を読み、無ければ
一部を OF の interpret 等で補う
(N/sys/arch/powerpc/oea/ofw_rascons.c:234)。
linebytes は行のバイト数で、width × depth / 8 と常に等しいとはしない。
`ofb` の表示領域サイズは stride × height をページに丸める
(N/sys/arch/macppc/dev/ofb.c:202)。PowerMac3,3 の OF 記録は 1920×1200、8 bpp、linebytes 2048。OS32 のシェル像は 3 MiB の窓で全画面を扱う。
[未] QuickSilver の装着 GPU ごとの物理/仮想番地の対応、色順序、パレット、
MMU 切替後の FB 継続利用。OF の address を無条件に物理番地とみなさない。

## Apple MDD 資料で照合できた範囲

APPLE-MDD Architecture は PowerMac3,6 を U2 memory controller/bus bridge と
KeyLargo の構成として記す。U2 の仕様・帯域・DDR 構成を QuickSilver の UniNorth に
そのまま移さない。UniNorth の発見は前述の BSD を正とする。
**MDD の資料による [推]**: KeyLargo 系で内蔵装置・DMA・割込みを分けて調べる方針は
QuickSilver 調査にも使えるが、各装置の接続・速度・番地は実機で確認する。

| MDD の確認事項 | 根拠と QuickSilver への限界 |
|---|---|
| MPIC は KeyLargo 内にあり、内蔵・専用外部 pin・U2 serial stream の割込みを受ける | APPLE-MDD Architecture / Interrupt Support。BSD の OpenPIC 発見と矛盾しないが IRQ 配線表にはしない |
| KeyLargo の ATA/66 と EIDE は DB-DMA 対応 | 同 / Ultra ATA/66 Interface、Enhanced IDE Interface。MDD の別 ATA/100 経路と分ける |
| KeyLargo 内蔵の 2 USB root hub は MDD では未接続、USB は PCI controller を使う | 同 / USB Interface、PCI USB Controller。BSD の USB 入力対応は内蔵 hub の接続証拠にならない |
| USB register set は OHCI、USB 1.1 | 同 / PCI USB Controller。QuickSilver の controller identity と配線は [未] |
| AGP カードと ADC/DVI の表示経路 | APPLE-MDD Input-Output Devices / Graphics Cards。OF の FB address や pixel format は規定しない |

MDD の USB 記述と一般の KeyLargo 機能一覧の差は搭載機能と実配線の違い。
どちらも記し、QuickSilver の USB 経路は [未] とする。
ESCC は今回の Apple 資料から実配線・クロック・電源制御を確定できず、BSD の発見方法まで。
Cuda/PMU・外部 ADB の有無も QuickSilver の tree と基板資料が必要。
MDD の GPU 出力仕様から OF の FB を物理番地と認定しない。
