# USB のほかの種類の機器 (音・MIDI・大容量・MO・CD/DVD・EHCI)

> 状態: **実装中 (2026-12-30)** — 設計は 5 本とも確定 (下の表)。FAT の部品 (X1a〜X1c)・大容量 (B1・S1〜S5)・EHCI (E0〜E3) は実装済みで、S2〜S5 は両機種の受入待ち、EHCI は実機の PowerMac (G4) が未確認。MIDI・音は未着手。段 R1 (調べ) だけは設計が無い。
> 完了の基準: 音 (A1〜A4)・MIDI (M1〜M3)・FAT の部品 (X1)・USB メモリの読み書き (B1・S1〜S5)・EHCI (E0〜E3) が両機種の受入を通り、段 R1 の報告が出る。

ユーザー (2026-12-23)「他のクラスの汎用ドライバーの実装計画を立てておいてください。」「4はMOも含めて。ドライブがあります。個人的にはUSBメモリより5のほうが早いほうが良いが。」「MIDIはSC-8820があります。」。HID は [TASK_USB](TASK_USB.md)。
手本の略号: `FB:` = FreeBSD の sys/dev/usb (f22d6599、BSD-2)、`MP:` = NetBSD usr.bin/midiplay/midiplay.c 1.34 (BSD-2)、「網」= 行数・許諾の頭・該当の行だけを見た物 (2026-12-23)。大きさは全部見積もり。

| 設計 (中身の正典) | 段 | 状態 |
|---|---|---|
| [USB_MIDI_DESIGN](../../decisions/usb/USB_MIDI_DESIGN.md) | M1〜M3 | 確定、未着手。返事待ち無し |
| [USB_AUDIO_DESIGN](../../decisions/usb/USB_AUDIO_DESIGN.md) | A1〜A4 | 確定、未着手。返事待ち無し |
| [FAT_MODULE_DESIGN](../../decisions/fs/FAT_MODULE_DESIGN.md) | X1a〜X1c | 済み。X1a・X1b (2369e5d63) は NP21/W (req432) と Ra266、X1c (d2fcbcbd0) は QEMU の PowerMac (req434) で合格 |
| [USB_STORAGE_DESIGN](../../decisions/usb/USB_STORAGE_DESIGN.md) | B1・S1〜S5 | B1・S1〜S5 実装済み (S2〜S5 は両機種の受入待ち)。返事待ち無し |
| [USB_EHCI_DESIGN](../../decisions/usb/USB_EHCI_DESIGN.md) | E0・E0b・E0c・E1〜E3 | 実装済み。Ra266 で読み書きと速さを確認、QEMU mac99 合格、G4 は未確認 |

設計どうしの境目 (番号・順・共有の口) は §11。

## 0. 確かめた事
- isochronous は無い (sys/dev/usb/ohci_sched.c)。bulk は大容量のクラスが使う (umass_bbb.c)。実機の bulk は未確認。
- **起動 FD の FAT を読むのは 2 か所**: ローダが自前で読み (boot/boot_fat.asm・loader_fat_new.asm)、カーネルは root を `fd0` の `fat` で mount する (sys/platform/pc98/boot.c)。部品 (/boot/*.mod) はその後に読むので、**FD を読む FatFs は常駐から動かせない**。
- 常駐の FatFs は PC-98 だけ (`fatfs_init` を呼ぶのは PC-98 の boot.c)。loop の FAT は両機種とも部品 fatx.mod が読む。
- **OS32 の名前は UTF-8**: シェルの表示 (docs/07_shell.md)、HostDrv は UTF-8 を UTF-16 にして渡し BMP だけ (docs/06_filesystem.md)。今の FAT は 0x80 以上を「CP437 / SJIS のバイト」のまま通す (同じ文書)。FAT の名前の規則と畳み方は「CP437・長い名前なし」に結ばれている (sys/fs/vfs_name_rules.inc、sys/fs/fat/fatfs_vfs.c の `#error`)。
- ユーザーランドの C ライブラリは newlib (build/mucom.mk の `-lc`)。アプリの x87 は使える (docs/09_exec.md)。64 bit の割り算の補助は在る (lib/divdi3.c)。
- QEMU 10.2.1 に USB の MIDI と SCSI の種類 07h の機器は無い → SC-8820 と MO は host の偽 HC と実機。
- 像を替えずに今できる確かめ: Ra266 に SC-8820 を挿すと `unsupported class= subclass= protocol=` の行が出る (usb_enum.c)。MO は、BOT (class 08・protocol 50) で subclass 02・05・06 なら大容量として受ける (usb_blkdev.c)。それ以外 (CBI など) は `unsupported` の行が出る。手持ちの MO がどちらかは現物で未確認 (USB_STORAGE_DESIGN §8)。

## 1. クラスの一覧
| クラス | 使い道 | 転送 | OS32 の口 | 手本・移植元 | 見積もり | 試せる機材 | 扱い |
|---|---|---|---|---|---|---|---|
| **MIDI** (Roland SC-8820、0582:0007) | 手持ちの SC-8820 で曲を鳴らす | 小さい bulk OUT。OHCI で足りる | 半分在る: `sndl_midi_*` (sdk/include/os32/sndl.h)、装置は Host MIDI だけ | NetBSD umidi.c 2,036 行・umidi_quirks.c 681 行 (網、BSD-2)、MP: 903 行 (§6) | クラス 200〜250 行、KAPI 2 本、ライブラリ 60 行、橋 200 行 | host の偽 OHCI、実機 | **作る (1 番、音と並列)** |
| **音・再生** (01、UAC1) | USB の DAC・スピーカ | isochronous OUT。OHCI で足りる | 在る: SndBackend (sys/hal/sound/snd2_int.h) | FreeBSD sound/usb/uaudio.c 6,426 行 (網、BSD-2)、FB:controller/ohci.c:1806-1980 | クラス 600 行、iso 約 140 行 | QEMU の usb-audio、実機 | **作る (1 番)** |
| **大容量** (08)。フラッシュ・HDD | USB メモリで PC と受け渡し | 制御 + bulk。OHCI で動く、速さは EHCI | 在る: Device (sys/hal/block/dev.h)。FS の側は §4 | FB:storage/umass.c 3,053 行、FB:usb_msctest.c 1,150 行 (BSD-2) | 680 行 + 書き 100 | QEMU の usb-storage、実機 | **実装済み、受入待ち** |
| 同、**MO** (USB、手持ち) | 手持ちの MO を読み書き | 同上 | 在る (§5) | 同上 | + 60 行 | 実機 | **実装済み、受入待ち** |
| 同、CD/DVD | 導入の媒体、DVD | DVD の映像は EHCI | 在る: `dev_register_cd` (dev.h)、ISO9660 は常駐 | + FB:usb_msctest.c | + 80 行 | QEMU | **実装済み、受入待ち** |
| USB の LAN (ホスト側) | — | — | NicDriver は在る | — | — | — | 見送り (§7) |
| プリンタ・シリアル・UVC・PTP・CCID・録音・USB の FD・EHCI の TT/split | — | — | 無い | — | — | — | **今回は外す。R1 で精査** |

## 2. 土台で足りない物
| 物 | 今の姿 | 直し | 設計 |
|---|---|---|---|
| クラスの表 | 8 (usb_internal.h)、stor を足して今 6 | **8 のまま** (midi・audio を足してちょうど) | §11 の 7 |
| alt・512 B 超の構成記述子・複数の interface | usb_cfgparse.c、usb_enum.c | 音だけが待つ | USB_AUDIO_DESIGN §2 (A1) |
| isochronous | 無い | 約 140 行。音だけが待つ | USB_AUDIO_DESIGN §3 (A2) |
| bulk の緩衝、前景の待ち `usb_wait`、CLEAR_HALT | 実装済み (usb_parts.c・umass_bbb.c・usb_blkdev.c) | 無し (外部緩衝の口は音の A3 も使う) | USB_STORAGE_DESIGN §2 (B1) |
| 抜き挿し | 自動 mount はしない。Device を登録し利用者が `mount` | S2 の中 | USB_STORAGE_DESIGN §4 |
| FAT と VFS の側 | §4 | X1 | FAT_MODULE_DESIGN |
| EHCI と 64 KB の転送 | 実装済み (部品 ehci.mod、記憶装置は行き先へ直に DMA) | 無し | USB_EHCI_DESIGN |
| 部品の行 | 上限 32 (sys/kern/module/module_schema.h)、今 28 | 音・MIDI の 2 本を足して 30 | §11 の 8 |

## 3. 順
初めの案は MIDI・音・FAT の部品 → USB メモリの読み → EHCI と「書き・MO・CD/DVD」→ R1 だった。FAT の部品・大容量・EHCI は実装済みなので、**残りの実装は MIDI・音、最後に R1**。大容量は受入が残る。段の中身・検査・受入は各設計が持つ。
| 段 | 中身 | 前提 | 大きさ | 確かめ |
|---|---|---|---|---|
| M1 | usbmidi クラスと usbmidi.mod、カーネルの生の MIDI の出口の登録の口 | 無し (独立) | 1 日 | host の検査、実機の行 |
| M2 | KAPI 2 本、libos32snd の装置 1〜4 | M1 | 1 日 | `sndl_test midi 1`、実機で SC-8820 が鳴る |
| M3 | midiplay の移植 (本体は無修正、橋だけ書く) | 無し (M1・M2 と並列) | 1 日 | host_agent の偽 MIDI 出力で CI (装置 0)、実機は耳 |
| A1〜A4 | 芯の土台 → isochronous OUT → 記述子とクラス → usbaudio.mod と既定の出口 | A2 は B1 と直列 (同じ ohci_sched.c、順は問わない)、A3 は B1 の外部緩衝の口 | 4 日 | QEMU の usb-audio を wav へ。実機 |
| X1a〜X1c | VFS の直しと FAT の橋の分け → fatx.mod (PC-98) → PowerMac | USB に依らない。X1a は S2 より先 | 約 2.5 日 | host の試験。loop の FAT32 の像を両機種で `mount /m lo0 fat` |
| B1 | 実装済み。64 KB の bulk、`usb_wait`、CLEAR_HALT | 無し (X1a・M1 と並列) | 1 日 | host の偽 OHCI |
| S1 | BOT と SCSI (実装済み) | B1 | 1 日 | host の偽装置 |
| S2 | usbstor.mod: `udN` の登録・抜去、512 B の読み (実装済み) | S1・X1a。PowerMac は部品化 P2 の後 | 1 日 | QEMU の usb-storage に FAT32 の像。実機で USB メモリ `mount /u ud0 fat` |
| S3 | 書き、flush、取り外せる媒体、**MO の 512 B の媒体** (実装済み) | S2。書く媒体の現物 (§9) | 1〜1.5 日 | QEMU で書いてホストで照合。実機は USB メモリ |
| S4 | 2048 B: CD/DVD と **MO の 640 MB・1.3 GB** (実装済み) | S3 | 半日〜1 日 | QEMU で ISO。実機で MO 640 MB |
| S5 | ext2 を USB の機器で (512 B だけ、区画なしの全体、format 対応済み) | S3 | 半日 | QEMU |
| E0〜E3 | 実装済み。EHCI と 64 KB の転送 | — | — | Ra266 と QEMU mac99 で確認、G4 は未確認 (USB_EHCI_DESIGN §8) |
| R1 | **調べだけ**: 外した物 (プリンタ・シリアル・UVC・PTP・CCID・録音・USB の FD・TT/split・EHCI の割込みと isochronous・ホスト側の NCM) のうち、戻す物を使い道・口・機材で精査 | E3 | 半日 | 報告 |

合計は設計の見積もりの和で 約 21〜23 日。並列は M ∥ A ∥ X1、E ∥ S3〜S5。

## 4. FAT の部品と長い名前 (大容量の読みの段から)
中身は [FAT_MODULE_DESIGN](../../decisions/fs/FAT_MODULE_DESIGN.md)。要点だけ:
- 今の FatFs R0.15 の同じ ff.c を別の設定で組み、対の ffunicode.c を足して部品 fatx.mod にする。常駐の FatFs (8.3、FD と HDD) は不変。常駐を替える案は採らない: 常駐が 約 13〜14 KB 増え、起動 FD にも効き、CP932 の表は常駐に載せられない。
- 部品は loop (`loN`) と USB (`udN`、**2 台**) を受け持ち、**最初の mount で読む** (OHCI の有無に依らない)。利用者の入口は `mount /u ud0 fat` (引数は `PREFIX DEV FS`)。部品の置き場は USB の部品と同じく起動 FD に載せない。
- 名前は UTF-8。DOS・PC-98 で書いた 8.3 の日本語名は CP932 の表 (約 59 KB の見積もり、実物は未確認) で直す。部品は 約 82〜90 KB の見込み。
- exFAT は旗 1 の組みだけ (§9 の 1)。2 GB 以上のファイルは一覧に出し、開く時に断る。GPT・mkfs・mtime を書く口は無い。

## 5. MO (USB、手持ち)
中身は [USB_STORAGE_DESIGN](../../decisions/usb/USB_STORAGE_DESIGN.md) §5・§6・§8。要点だけ:
- 運びは BOT + SCSI。機種の確認が要る。subclass 02・05 は CDB の長さだけの違いで対応済みの設計、**CBI は設計の外** (約 200 行の別の段)。種類 07h と 00h は同じ扱いで `udN`。
- 配布物の FS は FAT。640 MB・1.3 GB の 2048 B の媒体は S4。FAT で書かれた手持ちの媒体は、区画なしと MBR を FatFs が探す。exFAT は旗 1 の組みだけ (§9 の 1)。
- **98 形式の区画は対象外** (読む所が IDE の幾何に結ばれている、fatfs_vfs.c)。2048 B の ext2 も作らない (sys/fs/ext2/ext2.h)。
- 入れ替えは `umount` → 本体のボタン → `mount`。鍵を掛けず、排出の命令は作らない。
- 古い Windows が exFAT の MO を読めるかは**未確認**。

## 6. MIDI (Roland SC-8820、手持ち)
中身は [USB_MIDI_DESIGN](../../decisions/usb/USB_MIDI_DESIGN.md)。要点だけ:
- SC-8820 は標準の MIDI クラスでない見込みで、機器の表 1 行 (interface 2、OUT は端点の記述子の 0 番目、ケーブル 0・1) で扱う。標準の MIDI クラスも同じクラスで受ける。
- クラスは NetBSD umidi.c の手順を写し、バイト列を切る所だけ USB-IF の規格の表 4-1 から自前で書く (umidi.c には無い)。
- 曲を鳴らすコマンドは NetBSD midiplay の移植。本体は無修正で構文検査を通った (リンクと実行は未確認)。橋はヘッダ 4 つと midiio.h の写し。
- 比べて採らなかった物: **tml.h** (zlib) は読むだけの部品で、SysEx を捨てる (GS の初期化が届かない) うえ時刻に double を使う。**libsmf** (BSD-2) は glib に頼る。
- 口: KAPI に生の MIDI の出口 2 本、libos32snd に装置 1〜4。`sndl_midi_*` の形は変えない。シリアルでつなぐ道は作らない (本体の 1 本きりのシリアルを使い、PowerMac に無い)。

## 7. USB の LAN — 見送り
Brain は OS32 の移植先。要るのは Brain の上の OS32 が USB の device 側 (CDC-NCM) になる事で、Brain への移植の計画の一部。ホスト側の NCM (PC-98・PowerMac と Brain を USB で直につなぐ) は R1 で見る。

## 8. DVD — 確定
DVD の再生の条件は「UDMA66 以上、SATA、**または USB 2.0 (EHCI) の DVD ドライブ**」。OHCI では映像に足りない (bulk の理論上限 1.19 MB/s、手元で未照合)。EHCI の実測は USB_EHCI_DESIGN §8。v4 の票 (docs/tasks/v4/README.md) への反映は PM。

## 9. 決まった事 (ユーザー 2026-12-23)
| # | 決まり | 出所 |
|---|---|---|
| 1 | exFAT は**配布物では無効**。自分で組む時だけ有効にする旗 (既定オフ) で作る | 「ライセンスに問題がなければ入れて良い。」→ PM の調べで、特許が 2027〜2028 年まで残る見込み (第三者のまとめ、一次資料では未確認) が在り、問題なしと言えなかった。2028-04 の後に見直す |
| 2 | 長い名前は配布物に入れる | 特許は切れている (FatFs の作者の注) |
| 3 | FAT の部品 (fatx.mod) をもう 1 つ持つ。常駐の FatFs は不変 | PM (推奨どおり) |
| 4 | CP932 の表 (約 59 KB の見積もり) を部品に入れる | 「入れる。」 |
| 5 | 2 GB 以上のファイルは一覧に出し、開く時に断る | PM (推奨どおり)。64 bit の位置は v4 |
| 6 | 外したクラスは、EHCI の後の段 R1 で戻す物を精査する | 「今回は良いがUSB2.0の後には対象に戻すものもある。精査はその時。」 |
| 7 | 曲を鳴らすコマンドは NetBSD の midiplay を移植する | 「作るなら小さいものではなく既製品でまず手本か移植を考えて」 |

**ユーザー 2026-12-24** (設計の問いへ。DECISIONS U114)

| 問い | 決まり | 設計 |
|---|---|---|
| 実機の受入で上書きしてよい媒体 | 空の USB メモリ 1 本と MO 640 MB 1 枚。MO 230 MB は無いので、512 B の MO は実機で見ない | USB_STORAGE_DESIGN §12 |
| 内蔵と USB の音が両方在る時の出口 | PCM は USB、FM と ADPCM のチップは本体 | USB_AUDIO_DESIGN §6 |
| EHCI 1.0 の仕様書 | Internet Archive から取得済み | USB_EHCI_DESIGN の冒頭 |

**残る条件**: 無い。EHCI の E1 の 3 つの条件は済み: (a) HCCPARAMS の 64 bit の欄は、石 (uPD720101) の手引きで 0 と分かった (実機の読みは要らない)。(b) EHCI 1.0 の仕様書は手元に在る。(c) 許諾の扱いは、ユーザー 2026-12-30「よい」— Intel と契約を結ばず、FreeBSD の公開コード (BSD-2) を手本に作り、公開リポジトリに入れる (DECISIONS U196)。

**ユーザー 2026-12-30** (EHCI の再レビューの後): 「別に64kで揃えれば良くないか?」「これも合わす」— 運ぶ単位は 64 KB の 1 つ (§11 の 6)。「現代のUSBメモリではその気遣いが逆に遅くならない？」— 先読みの窓は続きの読みかどうかを見ない。「実装と実行を先に。問題が出てから修正」— PowerMac も同じ道で作り、動かして確かめる。中身は USB_EHCI_DESIGN。

## 10. 未確認
各設計の「未確認」の節が持つ。設計をまたぐ物だけ:
- MO ドライブの運び・subclass・種類、媒体の形式。SC-8820 の interface の class・端点の型・ケーブルの割り当て。
- 部品の実寸、DMA の池の残り。実機の PowerMac の EHCI。
- QEMU の usb-storage で取り外せる媒体・2048 B・CD を出せるか。CI と pc98emu の QEMU の版。
- S5 の残り。OS32 の fsck で USB の ext2 を修復する機能は未対応。現状はホストの e2fsck を使う。
- 古い Windows と exFAT の MO。exFAT の特許の年 (一次資料では未確認)。

## 11. 設計どうしの境目 (PM 決定、2026-12-24)
5 本の設計はこの表に合わせてある。設計の「境目 N」はこの番号。
1. `udN` は 2 台 (名前の行 `ud` も 2)。`FF_VOLUMES` は 4 (loop と合計)。
2. mount の順: dev_find → dev_media_check (世代を先に取る、負なら失敗) → f_mount → 取った世代を覚える。disk_initialize が大きさ 0 を断る前にこれが済んでいる。ext2・ISO と同じ順。
3. 抜去・入れ替え: usb-stor の形に揃える。mount 中に抜くと `udN` は残り I/O はエラー、`umount` で消える。挿し直した機器は空いている番号へ。入れ替えは umount まで STALE。fat の自動の復帰 (resource_refresh・live) は作らない。umount の後の mount は 1 回目で通る (UNMOUNTED で確かめ直しを立てる)。
4. flush: FAT の CTRL_SYNC は何もしない。装置の flush は、書いた FD を閉じる時に 1 回・`vfs_sync`・umount。「コマンドが戻れば抜いてよい」を守る。write ごとには出さない。閉じる時の口は vfs.c の `vfs_ctx_flush` (USB_STORAGE_DESIGN §5) で、fat の側の直しは無い。
5. reboot: `sys_reboot` の頭で `vfs_sync` を 1 回呼び、その後に今の hook (装置の flush)。HDD も同じ道。失敗しても reboot は続ける (文を 1 行)。usb-stor の段 S3 に入れる。
6. bulk は 1 xfer = 最大 64 KB (`USB_BULK_MAX` の 1 つ。usb_blkdev の窓・READ(10)/WRITE(10)・OHCI・EHCI・両機種が同じ値で、HC ごとの上限は無い)。xfer_alloc は max_len、enter は実際の len。EHCI は qTD 4 本まで、OHCI は TD 16 本まで。データは物理頁の列で行き先へ直に DMA する。
7. クラスの表は 8 のまま (stor を足して今 6、残りは midi・audio)。
8. 部品の番号: ehci 22・usbstor 26・usbaudio 27・hidpad 28 (在る)・usbmidi 29・fatx 30。
9. ページ: OHCI は HC ごとに 3 頁 (頁 B の空き 2,048 B は usb-audio の A1、3 頁目は TD)。EHCI は自分の 3 頁 (64 B の緩衝は 48 個)。usb-stor のデータは DMA の池を使わず、機器ごとに 64 KB の窓を普通のメモリに持つ。
10. 入れる順: fat の X1a と B1 (芯の口) → S1・S2 → S3 (書き)。E0 は B1 の後、usb-audio の A1 と E0 は直列。M1 は独立。
11. exFAT は旗 1 の組みでだけ、ホストの試験で読み書きと 64 bit の大きさの頭打ちを見る (配布の組みには exFAT が無い事の検査はそのまま)。
12. 確保の失敗: done の中の start が負でも必ず終わりの状態に移り、前景の待ちが抜ける。
