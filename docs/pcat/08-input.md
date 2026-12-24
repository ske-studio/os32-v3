# PC/AT のキーボードとマウス (8042・PS/2)

> 状態: **現行 (2026-12-25)** — 8042 と PS/2 のキーボード・マウスの手順、USB のレガシー代行の外し方、OS32 の入力の口への渡し方を持つ。未確認は [未] で示す。

## 要点

- キーボードもマウスも 8042 (0x60/0x64) の後ろに居る。PC-98 の 8251 とバスマウスのコードは使えず、新しいドライバが要る。
- キー番号は PC-98 と別物である。PS/2 の番号を **HID の usage に直し、今の USB キーボードと同じ `KM_MAP_HID` の道** に流すと、PC-98 の互換番号・日本語配列・キーの繰り返しがすべて今の表で動く。
- 入力源の由来は `INPUT_ORIGIN_USB` と同じ扱いにする。`NATIVE` にすると CapsLock とカナが機械式の前提で処理され、STOP の番号も合わない。
- BIOS は USB のキーボードを 8042 に見せかける事がある。OS32 が USB のコントローラを引き取った時に外れる。UHCI のドライバは今の OS32 に無いので、引き取り方に順序が要る。
- LED を点ける道は USB にも無い。CapsLock の表示を出すなら新しく作る。

## 3 機種の違い

| 項目 | PC-98 | PowerMac | PC/AT |
|---|---|---|---|
| キーボードの口 | µPD8251A、0x41/0x43、IRQ1 (`sys/platform/pc98/input/kbd.c`) | USB だけ (`sys/platform/powermac/input_boot.c`) | 8042、0x60/0x64、IRQ1。USB も可 |
| 1 打鍵の形 | 1 バイト。bit7 = 離した | HID の報告 | 1〜6 バイト。E0・E1 の前置き |
| CapsLock・カナ | 機械式。押し込んだ間は押したまま | 押すたびに切り替え | 押すたびに切り替え |
| 押し続け | キーボードが送り直す | ソフトで作る | キーボードが送り直す |
| 対応表 | `KM_MAP_EXACT` | `KM_MAP_HID` (`sys/input/keymaps/hid_jp.c`) | `KM_MAP_HID` を使う |
| STOP | 0x60 | HID 0x48 (Pause) | HID 0x48 (Pause) |
| マウス | バスマウス、IRQ13 (`mouse_hal.c`) | USB | PS/2、IRQ12。USB も可 |
| ホイール | なし (USB のマウスにはある) | USB | PS/2 の拡張 (4 バイト) |
| LED | 本体が自分で点ける | 出す道が無い | OS がコマンドで点ける |

## ハードウェアの事実

### 8042 のポートと状態

0x60 = データ、0x64 = 読むと状態・書くとコマンド [1][2]。

| 状態のビット | 意味 |
|---:|---|
| 0 | OBF。0x60 に読む物が在る |
| 1 | IBF。1 の間は 0x60・0x64 に書かない |
| 2 | 自己診断が済んだ |
| 3 | 最後の書きがコマンドだった |
| 5 | 読む物はマウス側 (AUX) から来た |
| 6 / 7 | 時間切れ / パリティ |

守る順序は 2 つ。書く前に IBF=0 を待つ。読む前に OBF=1 を見て、**0x60 を読む前に bit5 を控える** (読むと次の値に変わる)。

### 8042 のコマンド

| 値 | 働き | 返事 |
|---:|---|---|
| 0x20 / 0x60 | 設定のバイトを読む / 書く | 読みは 1 バイト |
| 0xA7 / 0xA8 | マウス側を止める / 開ける | なし |
| 0xA9 | マウス側の線の試験 | 0x00 で良 |
| 0xAA | 自己診断 | 0x55 で良 |
| 0xAB | キーボード側の線の試験 | 0x00 で良 |
| 0xAD / 0xAE | キーボード側を止める / 開ける | なし |
| 0xD3 | 次の 1 バイトをマウスから来た形で返す | そのバイト |
| 0xD4 | 次の 1 バイトをマウスへ送る | 装置の返事 |
| 0xFE | リセット線を短く下げる | なし |

設定のバイト: bit0 IRQ1 を出す、bit1 IRQ12 を出す、bit2 診断済みの印、bit4 キーボードの時計を止める、bit5 マウスの時計を止める、bit6 セット 2 をセット 1 に変換する [1][3]。

**資料の食い違い**: 資料では 0xA9・0xAB は普通の試験だが [1][2]、NetBSD はソースの注記で、この試験で誤る・固まる石が在るとして、線の試験に頼らず、AUX の有無を 0xD3 で判定する [3]。0x64 に 0xD3、0x60 に 0x5A を書き、**AUX の側から何か返れば在る**とする。値の一致は求めない (0xFE を返す古い石がある)。分かるのは 8042 に AUX の口が在るかで、マウスがつながっているかは装置のリセットの返事で決める。OS32 は後者に従う。

### 始め方

1. 0xAD と 0xA7 で両方を止める
2. OBF が 0 になるまで 0x60 を読み捨てる
3. 0x20 で設定を読む。bit0・bit1 を落とし、bit6 (変換) を立てて 0x60 で書き戻す。1 の後なので、この値の bit4・bit5 は 1 (止め) になっている
4. 0xAA で自己診断し、0x55 を確かめる。設定が初期値に戻る石があるので、3 の値をもう一度書く [未]
5. 0xA8 と 0xD3 で AUX の有無を調べる
6. 0xAE でキーボード側を開け、装置を初期化する (次の節)
7. 設定の bit0 を立てて **bit4 を落とし**、AUX が在れば bit1 を立てて **bit5 を落とし**、0x60 で書く。3 の値に bit0・1 を足すだけだと、5 と 6 で開けた口がまた止まる [1]。その後 PIC の IRQ1・IRQ2 (カスケード)・IRQ12 を開ける

FreeBSD の待ちは、8042 の側が 20 µs、データの側が 7 µs。キーボードのリセットは、0xFA の後の結果を 200 ms ごとに 5 回まで見る [4]。

**割り込みの線**: PIIX3・PIIX4 は IRQ1 と (マウスの設定の時の) IRQ12 を南橋の中で覚え、0x60 を読むと消す [10][15]。IRQ12 をマウス用にする設定 (X-Bus の選択レジスタの bit4) と、0x60/0x64 を外へ通す設定 (同 bit1) は BIOS が済ませている前提に立つ。割り込みを受けたら、使わない値でも 0x60 を必ず読む。

8042 が無い機種の見分け: 状態が 0xFF のまま、または 0xAA の返事が無い。ACPI 2.0 の FADT には 8042 の有無のビット (IA-PC Boot Architecture Flags の bit1) が在る [5] が、1.0 の表には無いので頼らない。

### キーボードのコマンド

0x60 に直接書き、返事を待つ。返事は 0xFA = 受けた、0xFE = もう一度送れ [4][6]。

| 値 | 働き |
|---:|---|
| 0xED + 1 バイト | LED。bit0 ScrollLock、bit1 NumLock、bit2 CapsLock [7] |
| 0xF0 + 1 バイト | スキャンコードのセットを選ぶ |
| 0xF2 | 種類を返す |
| 0xF3 + 1 バイト | 押し続けの速さと始まるまでの時間 |
| 0xF4 / 0xF5 | 送り始め / 止め |
| 0xFF | リセット。0xFA の後、300〜500 ms で 0xAA (良) [6] |

- 電源を入れた時のセットは 2 [6]。8042 の変換を効かせると、読める値はセット 1 になる。
- NetBSD は「セット 2 を頼み、変換を効かせる」形で、セットの指定に失敗しても先へ進む [7]。0xF0 で固まるキーボードがあるため、OS32 では **0xF0 を送らず、変換だけを効かせる** のが最小になる。

### セット 1 の読み方

| 受けた物 | 意味 |
|---|---|
| 0x01〜0x7F | 押した |
| 0x81〜0xFF | 離した (下の返事の値を除く) |
| E0 xx | 拡張のキー |
| E0 2A・E0 AA・E0 36・E0 B6 | 偽のシフト。捨てる [6][7] |
| E1 1D 45 E1 9D C5 | Pause。離した印は来ない [6][8] |
| E0 46 E0 C6 | Ctrl + Pause [6][8] |
| 0xFA・0xFE・0xAA・0xEE | コマンドの返事か、つなぎ直しの印 |

**0xAA は左シフトを離した値と同じ**である。キーボードを差し直した時の合図とは区別が付かない。OS32 は左シフトの離しとして扱い、差し直しの検出はしない。

Pause には離した印が無いので、押したと離したを続けて作る。

### セット 1 → HID の usage

全部の表は Microsoft の対応表 [8] に在る。形だけを示す。

| セット 1 | usage | 覚え書き |
|---|---|---|
| 01 / 02〜0B / 0C / 0D | 29 / 1E〜27 / 2D / 2E | ESC、1〜0、-、= |
| 0E / 0F / 1C / 39 | 2A / 2B / 28 / 2C | BS、TAB、Enter、Space |
| 10〜19 | 14 1A 08 15 17 1C 18 0C 12 13 | Q〜P |
| 1E〜26 | 04 16 07 09 0A 0B 0D 0E 0F | A〜L |
| 2C〜32 | 1D 1B 06 19 05 11 10 | Z〜M |
| 1A 1B 27 28 29 2B 33 34 35 | 2F 30 33 34 35 32 36 37 38 | 記号。2B は日本語配列で `]` |
| 3B〜44、57、58 | 3A〜43、44、45 | F1〜F12 |
| 1D 2A 36 38 3A | E0 E1 E5 E2 39 | Ctrl、Shift 2 つ、Alt、Caps |
| 45 46 37 4A 4E 53 | 53 47 55 56 57 63 | NumLock、ScrollLock、テンキーの記号 |
| 47〜49、4B〜4D、4F〜52 | 5F〜61、5C〜5E、59〜5B と 62 | テンキーの数字 |
| 54 | 46 | Alt + PrintScreen |
| E0 1C・1D・35・37・38 | 58・E4・54・46・E6 | テンキー Enter、右 Ctrl、/、PrtSc、右 Alt |
| E0 47・48・49・4B・4D | 4A・52・4B・50・4F | Home、上、PgUp、左、右 |
| E0 4F・50・51・52・53 | 4D・51・4E・49・4C | End、下、PgDn、Ins、Del |
| E0 5B・5C・5D | E3・E7・65 | Windows 2 つ、App |

### 日本語 106/109 のキー

| キー | セット 1 | セット 2 | usage | 今の PC-98 の互換番号 (`hid_jp_compat_sc`) |
|---|---:|---:|---:|---|
| 半角/全角 | 29 | 0E | 35 | なし (0xFF) |
| ろ (`\ _`) | 73 | 51 | 87 | 0x33 |
| カタカナ/ひらがな | 70 | 13 | 88 | 0x72 カナ |
| ¥ | 7D | 6A | 89 | 0x0D |
| 変換 | 79 | 64 | 8A | 0x35 XFER |
| 無変換 | 7B | 67 | 8B | 0x51 NFER |

セットと usage は [8]。半角/全角は英語配列の `` ` `` と同じ番号で、配列の表が `Zenkaku_Hankaku` と読む。usage 94 (Lang5、セット 1 の 76) は F24 と同じ番号になるが [8]、106/109 では使わない。

英語配列のキーボードをつないだ時は記号が日本語配列の位置で入る。配列の切り替えは USB と同じ問題で、この章では扱わない。

### PS/2 のマウス

0x64 に 0xD4 を書いてから 0x60 へ 1 バイト書く。**0xD4 は次の 1 バイトにしか効かない** [1] ので、コマンドにも引数にも毎回前に付け、そのたびに 0xFA を待つ [4][9]。例えば 0xF3 の 200 は「0xD4、0xF3、0xFA を待つ、0xD4、200、0xFA を待つ」になる。

| 値 | 働き |
|---:|---|
| 0xFF | リセット。FA、AA、00 の順に返る |
| 0xF2 | 種類。0 = 3 バイト、3 = ホイール、4 = 5 ボタン |
| 0xF3 + 1 バイト | 1 秒の報告の回数 |
| 0xE8 + 1 バイト | 細かさ |
| 0xF4 / 0xF5 | 報告を始める / 止める |

**ホイールの起こし方**: 0xF3 で決まった 3 つの値を順に送り、**そのたびに 0xF2 で種類を読み直す**。200・200・80 の後に 4 なら 5 ボタン、200・100・80 の後に 3 ならホイール。どちらも 4 バイトの形になる。NetBSD は 5 ボタンを先に試し、違えばホイール、それも違えば 3 バイトとする [9]。

| バイト | 中身 |
|---|---|
| 1 | bit0 左、bit1 右、bit2 中、bit3 常に 1、bit4 X の符号、bit5 Y の符号、bit6・7 あふれ |
| 2 / 3 | X / Y の動き。Y は上が正 |
| 4 | ホイール。種類 3 は符号付き 8 bit、種類 4 は下位 4 bit が動きで bit4・5 が追加のボタン |

- 画面の Y は下が正なので符号を反す。
- 1 バイト目の bit3 が 0 なら、組の頭がずれている。捨てて合わせ直す。NetBSD は間が 40 ms 以上空いた時も頭から数え直す [9]。

### USB のレガシー代行 (BIOS)

BIOS は USB のキーボードを、SMI を使って 0x60/0x64 の読み書きに見せる事がある。この間は PS/2 のドライバで USB のキーボードが使えるが、BIOS と OS が同じ USB コントローラを持つ事になる。

| 種類 | 外し方 | 今の OS32 |
|---|---|---|
| UHCI | PCI 設定 0xC0 (LEGSUP) に 0x2000 を書く [10][11][15]。捕まえと SMI は止まるが、bit13 は割り込みを PIRQD へ通す側なので、割り込みは別に USBINTR へ 0 を書いて止める [11] | ドライバが無い |
| OHCI | HcControl の IR が 1 なら HcCommandStatus の OCR を立て、IR が落ちるのを待つ | `sys/dev/usb/ohci_init.c` に在る |
| EHCI | 拡張機能の USBLEGSUP の持ち主のビット | `sys/dev/usb/ehci_handoff.c` の `take_ownership` に在る |

**資料の食い違い**: PIIX3・PIIX4 では LEGSUP の下位のビットが 0x60/0x64 の捕まえと SMI の許可、bit13 が USB の割り込みを PIRQD へ通す許可で、どれも書ける。初期値は 0x2000 [10][15]。VT8235 の資料は、一覧では読み書き、詳細では 0x2000 固定の読むだけと、中で割れている [12]。0x2000 を書く手順はどちらでも通るが、VT8235 で代行がそれで外れるかは分からない [未]。USB の側の手順は [12-pci-usb-lan](12-pci-usb-lan.md) が持つ。

**順序の規則**:

- ドライバの無い USB コントローラは引き取らない。引き取ると、BIOS が見せていた USB のキーボードが黙る。
- EHCI を引き取ると、低速・全速の装置は相棒の UHCI に回る。UHCI のドライバが無い間は、USB のキーボードだけの機械で操作ができなくなる。
- 8042 の初期化 (0xAA やキーボードのリセット) は代行の側にも届く。返事が実物と違う事があり得るので、失敗を致命的にしない。

## OS32 で要る実装

| 要る物 | 今ある口 | 使い回せる物 | 新しく書く物 |
|---|---|---|---|
| 8042 の扱い | なし | なし | `sys/dev/input/` に 1 本。待ち・コマンド・AUX の判定・IRQ1 と IRQ12 の受け |
| セット 1 → usage | `sys/hal/input/usb_input.c` の usage の渡し方 | 形 | 128 件と E0 の表、E1 の扱い。純関数にしてホストで試す |
| 入力源の登録 | `input_src_register`、`km_source_bind(src, gen, KM_MAP_HID)` | そのまま | 呼ぶ所だけ |
| キーの入口 | `input_capture_key(KmKey)` | そのまま | 押し直しの判定 (下) |
| STOP | `input_stop_check(INPUT_ORIGIN_USB, 0x48…)` | そのまま | なし |
| 入力の束ね | `input_policy` の登録、`InputOps` | PowerMac の `input_boot.c`・`input_keymap_backend.c` が手本 | PC/AT の束ねの 1 本 |
| ポインタ | `PointerOps`、`MousePointerBackend`、`usb_input_mouse`・`usb_input_wheel` の流れ | そのまま | 3・4 バイトの組み立て |
| 割り込みの入口 | `isr_stub.asm`、`irq_policy.c` | IRQ1 は同じ番号 | IRQ12 は PC-98 では音源の固定の入口。機種で分ける |
| LED | なし | なし | CapsLock の状態が変わった時に 0xED。入れるかは後で決める |

- **押し続け**: キーボードは押している間、同じ押しの値を送り直す。前と同じキーが押されたままなら `KmKey.repeat` を 1 にして渡す。ドライバの作る周期と二重にならないよう、どちらか片方にする。周期を作るのは入力の層ではなく装置のドライバである (USB は `hid_kbd.c` の `kbd_tick` が `repeat = 1` を送り、`input_work_register` の側は届いた repeat を処理するだけ)。だからキーボードの送り直しを捨てるなら、PS/2 のドライバにも `kbd_tick` に当たる周期を作らないと、繰り返しそのものが無くなる。速さを USB と揃えたい時だけそうし、最初は送り直しをそのまま渡す。
- **USB と PS/2 の併用**: 入力源は 2 本登録され、`kbd_merge.c` が束ねる。
- **由来の名前**: `INPUT_ORIGIN_USB` は「切り替え式のロックと HID の番号」の意味で使われている。PS/2 も使うなら、意味に合う名前に直すか、同じ扱いの値を足す。
- 規模の見積り: 手元の見積り (2026-11-23、推定) では USB のキーボードとマウスの載せで新規 100〜190 行、変更 60〜130 行。8042 と PS/2 の分の見積りは無い。

**範囲外**: タッチパッドの独自の形、8042 の多重化 (AUX を 4 本にする拡張)、セット 3 は最初の的で要らない。

## 確かめ方

| 確かめる事 | QEMU の pc | 実機 |
|---|---|---|
| キーと番号 | PS/2 のキーボードとマウスが在る [13]。モニタの `sendkey` で打てる [14] | 109 キーボードで全キー。特に半角/全角・変換・無変換・ろ・¥ |
| 偽のシフト・Pause | ホスト試験と `sendkey` | NumLock を入れて矢印 + Shift |
| ホイール | できる | 向きが USB と同じかを見る |
| USB との併用 | `-device usb-kbd` は PS/2 のキーボードに優先する [16] ので同時の試験は別に組む | PS/2 と USB を両方つなぐ |
| レガシー代行 | 実機の BIOS の動きは分からない | 要る。USB のキーボードだけで起動し、引き取りの前後を見る |

## 未確認

- [未] VT8235 の UHCI で、レガシー代行を外す正しい場所。
- [未] 0xAA の後に設定のバイトが初期値に戻るか (石による)。
- [未] PS/2 のホイールの正の向きと、`INPUT_EVENT_WHEEL` (HID の向き) が一致するか。
- [未] QEMU の `sendkey` で日本語のキー (変換・無変換・ろ・¥) をすべて送れるか。

## 出典

1. VIA, *VT82C42 Keyboard Controller* (1995-11-22 の仮の資料) — 状態、コマンド、設定のバイト。手元だけ
2. VIA, *VT8235 V-Link Client South Bridge*, rev 1.22 (2002-10-24) — Port 60/64、Table 8。手元だけ
3. NetBSD src 39e07532 `sys/dev/ic/i8042reg.h`、`sys/dev/ic/pckbc.c` — https://github.com/NetBSD/src
4. FreeBSD release/14.3.0 `sys/dev/atkbdc/atkbdcreg.h`、`atkbdc.c`、`atkbd.c`、`psm.c` — https://github.com/freebsd/freebsd-src
5. *ACPI Specification* 2.0 (2000-07-27) — §5.2.8.3。https://uefi.org/ (Internet Archive の写し)
6. Microsoft, *Keyboard Scan Code Specification*, rev 1.3a (2000-03-16) — 表、Note 1〜5、リセットの時間。https://download.microsoft.com/download/1/6/1/161ba512-40e2-4cc9-843a-923143f3456c/scancode.doc
7. NetBSD src 39e07532 `sys/dev/pckbport/pckbd.c` (`pckbd_led_encode`、`pckbd_set_xtscancode`、`pckbd_decode`)
8. Microsoft, *USB HID to PS/2 Scan Code Translation Table* (2004-04-02) — https://download.microsoft.com/download/1/6/1/161ba512-40e2-4cc9-843a-923143f3456c/translate.pdf
9. NetBSD src 39e07532 `sys/dev/pckbport/pms.c`、`pmsreg.h`
10. Intel, *82371AB (PIIX4)*, 注文番号 290562 — §6.1.12 LEGSUP、§4.2.7.1 (0x60 の読み)。http://www.intel.com/Assets/PDF/datasheet/290562.pdf (Internet Archive の写し)
11. FreeBSD release/14.3.0 `sys/dev/usb/controller/uhci_pci.c` (`uhci_pci_take_controller`、`uhci_pci_attach`)、`sys/dev/pci/pci.c` (`uhci_early_takeover`)
12. [2] の UHCI の PCI 設定 C0〜C1
13. QEMU, *i440fx PC* — https://www.qemu.org/docs/master/system/i386/pc.html
14. QEMU, *Monitor* の `sendkey` — https://www.qemu.org/docs/master/system/monitor.html
15. Intel, *82371FB (PIIX) and 82371SB (PIIX3)*, 290550-002 (1997-04) — §2.4.14 (LEGSUP)、X-Bus の選択レジスタ、0x60 の読み。QEMU の pc の南橋。https://web.archive.org/web/2012id_/http://download.intel.com/design/intarch/datashts/29055002.pdf
16. QEMU, *USB emulation* の `usb-kbd` — https://www.qemu.org/docs/master/system/devices/usb.html
