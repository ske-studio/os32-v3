# USB のほかの種類の機器 (音・MIDI・大容量・MO・CD/DVD・EHCI)

> 状態: **計画 (2026-12-24)** — 計画だけ。各段は設計 (ROLES §0 の流れ) から始める。
> 完了の基準: 音 (A1〜A4)・MIDI (M1〜M3)・FAT の部品 (X1)・USB メモリの読み書き (B1・S1〜S5)・EHCI (E0〜E5) が両機種の受入を通り、段 R1 の報告が出る。

ユーザー (2026-12-23)「他のクラスの汎用ドライバーの実装計画を立てておいてください。」「4はMOも含めて。ドライブがあります。個人的にはUSBメモリより5のほうが早いほうが良いが。」「MIDIはSC-8820があります。」。HID は [TASK_USB](TASK_USB.md)。
手本の略号: `FB:` = FreeBSD の sys/dev/usb (f22d6599、BSD-2)、`MP:` = NetBSD usr.bin/midiplay/midiplay.c 1.34 (BSD-2)、「網」= 行数・許諾の頭・該当の行だけを見た物 (2026-12-23)。大きさは全部見積もり。

## 0. 確かめた事
- isochronous は無い (sys/dev/usb/ohci_sched.c)。bulk は道が在るが使うクラスが無い。
- **起動 FD の FAT を読むのは 2 か所**: ローダが自前で読み (boot/boot_fat.asm・loader_fat_new.asm)、カーネルは root を `fd0` の `fat` で mount する (sys/platform/pc98/boot.c)。部品 (/boot/*.mod) はその後に読むので、**FD を読む FatFs は常駐から動かせない**。
- **PowerMac は FAT を持っていない**: `fatfs_init` を呼ぶのは PC-98 の boot.c:138 だけ。
- **OS32 の名前は UTF-8**: シェルの表示 (docs/07_shell.md)、HostDrv は UTF-8 を UTF-16 にして渡し BMP だけ (docs/06_filesystem.md)。今の FAT は 0x80 以上を「CP437 / SJIS のバイト」のまま通す (同 :100)。FAT の名前の規則と畳み方は「CP437・長い名前なし」に結ばれている (sys/fs/vfs_name_rules.inc、sys/fs/fat/fatfs_vfs.c の `#error`)。
- ユーザーランドの C ライブラリは newlib (build/mucom.mk の `-lc`)。アプリの x87 は使える (docs/09_exec.md)。64 bit の割り算の補助は在る (lib/divdi3.c)。
- QEMU 10.2.1 に USB の MIDI と SCSI の種類 07h の機器は無い → SC-8820 と MO は host の偽 HC と実機。
- 像を替えずに今できる確かめ: Ra266 に MO と SC-8820 を挿すと `unsupported class= subclass= protocol=` の行が出る (usb_enum.c)。

## 1. クラスの一覧
| クラス | 使い道 | 転送 | OS32 の口 | 手本・移植元 | 見積もり | 試せる機材 | 扱い |
|---|---|---|---|---|---|---|---|
| **MIDI** (Roland SC-8820、0582:0007) | 手持ちの SC-8820 で曲を鳴らす | 小さい bulk OUT。OHCI で足りる | 半分在る: `sndl_midi_*` (sdk/include/os32/sndl.h)、装置は Host MIDI だけ | NetBSD umidi.c 2,036 行・umidi_quirks.c 681 行 (網、BSD-2)、MP: 903 行 (§6) | クラス 200〜250 行、KAPI 2 本、ライブラリ 60 行、橋 200 行 | host の偽 OHCI、実機 | **作る (1 番、音と並列)** |
| **音・再生** (01、UAC1) | USB の DAC・スピーカ | isochronous OUT。OHCI で足りる | 在る: SndBackend (sys/hal/sound/snd2_int.h) | FreeBSD sound/usb/uaudio.c 6,426 行 (網、BSD-2)、FB:controller/ohci.c:1806-1980 | クラス 600 行、iso 250 行 | QEMU の usb-audio、実機 | **作る (1 番)** |
| **大容量** (08)。フラッシュ・HDD | USB メモリで PC と受け渡し | 制御 + bulk。OHCI で動く、速さは EHCI | 在る: Device (sys/hal/block/dev.h)。FS の側は §4 | FB:storage/umass.c 3,053 行、FB:usb_msctest.c 1,150 行 (BSD-2) | 680 行 + 書き 100 | QEMU の usb-storage、実機 | **作る (2 番)** |
| 同、**MO** (USB、手持ち) | 手持ちの MO を読み書き | 同上 | 在る (§5) | 同上 | + 60 行 | 実機 | **作る (4 番)** |
| 同、CD/DVD | 導入の媒体、DVD | DVD の映像は EHCI | 在る: `dev_register_cd` (dev.h)、ISO9660 は常駐 | + FB:usb_msctest.c | + 80 行 | QEMU | **作る (4 番)** |
| USB の LAN (ホスト側) | — | — | NicDriver は在る | — | — | — | 見送り (§7) |
| プリンタ・シリアル・UVC・PTP・CCID・録音・USB の FD・EHCI の TT/split | — | — | 無い (r2 §1) | r2 §1 | — | — | **今回は外す。R1 で精査** |

## 2. 土台で足りない物 (r2 と同じ。行 10 だけ §4 へ)
| # | 物 | 今の姿 | 見積もり | 待つ |
|---|---|---|---|---|
| 8 | クラスの表 8 → 12 | usb_internal.h | 1 行 | 全部 (M1 に入れる) |
| 5・6 | alt・512 B 超の構成記述子・複数の interface | usb_cfgparse.c、usb_enum.c | 160 行 | 音だけ |
| 4 | isochronous | 無い | 250 行 | 音だけ |
| 1・2 | 16 KB の bulk の緩衝、前景の待ち `usb_wait`、CLEAR_HALT | ohci_dmamem.c、dev.h、usb_service.c | 140 行 | 大容量だけ |
| 7 | 抜き挿し: 自動 mount はしない。Device を登録し利用者が `mount` | USB_PARTS_DESIGN §2、USB_DESIGN.md | S2 の中 | 大容量だけ |
| 10 | FAT と VFS の側 | §4 | §4 | 大容量だけ |
| 3 | EHCI | 静止だけ。usb_service.c、usb_parts.c | 1,060 行 (USB_DESIGN.md) | 速さ・DVD |
| 9 | 行は 32 まで (sys/kern/module/module_schema.h)。今 22 + 予約 4 + hid2 | usbmidi と FAT の部品で 2 つ使う。**残りは 約 2** | — | — |

## 3. 順
**MIDI・音・FAT の部品 (3 つ並列) → USB メモリの読み → EHCI と「書き・MO・CD/DVD」(並列) → R1**。
| 段 | 中身 | 前提 | 大きさ | 確かめ |
|---|---|---|---|---|
| M1 | 表 12。usbmidi クラスと usbmidi.mod。NetBSD umidi.c の手順を file:line で写す (§6) | 芯に触らない。hid2 と並列 | 1 日 | host の偽 OHCI で送った列を照合 |
| M2 | KAPI 2 本 (生の MIDI の出口)、libos32snd に装置 1「USB MIDI」、SysEx と A0・D0 を装置 1 では通す | M1 | 半日〜1 日 | `sndl_test` の midi。実機で SC-8820 が鳴る |
| M3 | midiplay の移植: 本体は変えず、橋 (ヘッダ 3 つと `/dev/music` の代わり) だけ書く | M2 | 1 日 | host_agent の偽 MIDI 出力で CI (装置 0)、実機は耳 |
| A1〜A4 | 音 (r2 と同じ: 土台 5・6 → isochronous OUT → 記述子と音量 → usbaudio.mod 27) | A1 は hid2 の後 | 4 日 | QEMU の usb-audio を wav へ。実機 |
| X1 | FAT・exFAT の部品 (§4): 同じ ff.c を別の設定で組む、ffunicode.c を足す、LBA の Device を読む diskio、VFS の橋、名前 `udN` と型 | USB に依らない。M・A と並列 | 1 日 | host の試験。loop の像 (exFAT・FAT32、長い名前、日本語、2048 B) を NP21/W と QEMU で `mount`・`ls`・`cat` |
| B1 | 土台 1・2 | A2 の後 (同じ ohci_sched.c・usb_xfer.c) | 1 日 | 偽 OHCI で 16 KB の bulk |
| S1 | BOT と SCSI 5 命令 (USB_DESIGN §4-10) | B1 | 1 日 | host の偽装置 |
| S2 | usbstor.mod (26): `udN` の登録・抜去、512 B の読み。X1 の FS で mount | S1・X1。PowerMac は部品化 P2 の後 | 1 日 | QEMU の usb-storage に exFAT と FAT32 の像。実機で USB メモリ |
| S3 | 書き (WRITE(10)・SYNCHRONIZE CACHE、FAT・exFAT とも)、取り外せる媒体、**MO の 512 B の媒体** | S2。書く媒体はユーザーに尋ねる (USB_DESIGN.md) | 1 日 | QEMU で書いてホストで照合。実機で MO 230 MB |
| S4 | 2048 B: CD/DVD と **MO の 640 MB・1.3 GB** | S3 | 1 日 | QEMU で ISO。実機で MO 640 MB |
| S5 | ext2 を USB の機器で (512 B だけ、sys/include/ext2_medium_contract.h) | S3 | 半日 | QEMU |
| E0〜E5 | EHCI (r1 と同じ) | E0 は B1 の後。S3〜S5 と並列 | 5〜5.5 日 | 偽 EHCI、QEMU の usb-ehci、実機で速さ |
| R1 | **調べだけ**: 外した物 (プリンタ・シリアル・UVC・PTP・CCID・録音・USB の FD・TT/split・EHCI の割込みと isochronous・ホスト側の NCM) のうち、戻す物を使い道・口・機材で精査 | E5 | 半日 | 報告 |

合計 約 19〜20 日: MIDI 2.5〜3、音 4、FAT の部品 1、USB メモリの読み 3、書き・MO・CD/DVD 2.5、EHCI 5〜5.5、R1 半日。並列は M ∥ A ∥ X1、E ∥ S3〜S5。

## 4. exFAT と長い名前 (大容量の読みの段から)
手段は今の FatFs R0.15 (sys/fs/fat/fatfs/ff.h) の `FF_FS_EXFAT=1` (`FF_USE_LFN` が要る)。ffunicode.c は木に無いので R0.15 の対の版を足す。FAT12/16/32 と exFAT を 1 回の mount で見分ける。
**(a) 置き方 — 2 案**
| | 案 1: 常駐の FatFs を替える | 案 2: 部品にもう 1 つ持つ (**推奨**) |
|---|---|---|
| 形 | FatFs は 1 つ。FD・HDD・USB の全部が長い名前と exFAT | 常駐の FatFs (8.3、FD と HDD) はそのまま。exFAT + 長い名前の FatFs を部品 (仮の名 fatx.mod) に入れ、USB の機器 (`udN`) と loop の像が使う |
| 常駐の増え | text 10,723 → 20,134 B の差 9.4 KB が製品の旗で 1 割強〜2 割増し = 約 10.4〜11.3 KB、表 1.3 KB、bss 1.1 KB。**合わせて 約 13〜14 KB** | 名前と型の行、同じ名前の FS へ回す直しで **数百 B** |
| 起動 FD | カーネルが増える分。圧縮の後の量は未測定 | **0** (部品は USB の部品と同じく FD に載せない) |
| 部品の大きさ | — | ff 約 22〜25 KB + 橋と diskio 約 4 KB + 表 (CP437 1.3 KB / CP932 48 KB) = **約 28〜30 KB か 約 76〜78 KB** (CP932 の時は行の上限を 131,072 に) |
| 触る既存の物 | FAT の名前の規則 (vfs_name_rules.inc)、畳み方と `#error` (fatfs_vfs.c)、FAT の今の検査 | 無し (常駐の FAT は不変) |
| PowerMac | FAT が無いので常駐に約 24 KB 足す (U104 に逆らう) | 同じ部品を読むだけ |
| 欠点 | CP932 の表は常駐に載せられない | PC-98 は FatFs が 2 つ。同じ FAT でも HDD・FD は 8.3、USB は長い名前 |

- 利用者の入口は両案とも `mount ud0 /u fat` (exFAT は自動)。案 2 は FS の登録が名前で最初に合った物を使う (sys/fs/vfs.c) ので、合った FS が断ったら同じ名前の次へ回す直しを入れる。常駐の FAT は HD・FD のほかを断っている (fatfs_vfs.c)。
- 案 2 の部品は「OHCI が在る機械で起動の時に読む」(USB の部品と同じ条件)。ff.c は 1 つのソースを 2 つの設定で組む。VFS の橋 fatfs_vfs.c (840 行) の共有の仕方は設計の段。

**(b)〜(f)**
| 点 | 扱い | 出所 |
|---|---|---|
| (b) 名前の文字コード | `FF_LFN_UNICODE=2` (UTF-8)。OS32 の名前が UTF-8 なのでそのまま合う。BMP の外の字を通すか断るか (HostDrv は断る) は設計の段 | §0 |
| (b) 8.3 の日本語名 (DOS・PC-98 で書いた媒体、CP932) | 今は生のバイトが出て UTF-8 の表示では化ける。CP932 の表 (48 KB) を入れると UTF-8 に直る。案 2 なら部品に入れられる → §9 の 3 | docs/06_filesystem.md、ffconf.h |
| (c) 4 GB 超のファイル | exFAT の大きさは 64 bit、OS32 は位置が `int` (sys/fs/vfs.h) で 2 GB−1、読みの offset と大きさが u32 (vfs.h)。**一覧には出し、大きさは 4 GB−1 で頭打ち、2 GB 以上は開く時に断る**。v4 の 64 bit の位置 (docs/tasks/v4/README.md の DVD の 2) が入れば外れる | — |
| (d) LBA | 32 bit のまま (`FF_LBA64=0`、ffconf.h)。512 B で 2 TB まで。GPT の媒体は対象外 (FatFs の GPT は LBA64 の時だけ、手元で未照合) | — |
| (e) 日付・属性 | 今と同じ口 (`get_fattime` fatfs_vfs.c、stat :392)。mtime を後から書く口は FAT に無い (:778-781) ので exFAT も持たない | — |
| (e) 書き込み | 読みは S2、書きは S3 で FAT と exFAT を同時に (FatFs は 1 つの設定で両方)。初期化 (mkfs) は部品では外す (`FF_USE_MKFS=0`) | ffconf.h |
| (f) 枠と複数の媒体 | 部品の `FF_VOLUMES` は 2 (`ud0`・`ud1`: MO から USB メモリへ写せる)。FatFs の本体は mount ごとに確保する (fatfs_vfs.c) ので bss は増えない。セクタは 512〜2048 B (`FF_MAX_SS=2048`、mount 1 つに窓 2 KB) | ff.h:173 |

## 5. MO (USB、手持ち)
- 運びと種類は r2 のまま: BOT + SCSI を基本、機種の確認が要る。subclass 05・02 なら + 約 20 行、CBI なら + 約 200 行。種類 07h と 00h は同じ扱いで `udN`。
- **FS は FAT と exFAT の両方**。exFAT のセクタ長は 512〜4096 B (PM が仕様で確かめ済み) なので、640 MB・1.3 GB の 2048 B の媒体も範囲内。FAT で書かれた手持ちの媒体も、同じ部品が FAT として読む (区画なしと MBR は FatFs が探す、fatfs/ff.c:3331)。
- **98 形式の区画は対象外** (読む所が IDE の幾何に結ばれている、fatfs_vfs.c)。2048 B の ext2 も作らない (sys/fs/ext2/ext2.h)。
- 入れ替え・書き込み禁止・排出は r2 §4 のまま (`media_check` dev.h、`DEV_BLOCK_WRITE_PROTECTED` dev.h、鍵を掛けず本体のボタン)。
- 常駐の FatFs の `FF_MAX_SS` は案 2 なら触らない (2048 B は部品の設定だけ)。
- 古い Windows が exFAT の MO を読めるかは**未確認**。

## 6. MIDI (Roland SC-8820、手持ち)
**機器**: 標準の MIDI クラスでない見込み。NetBSD umidi_quirks.c:235-248 (網、BSD-2) が interface 2・固定の端点 (OUT 1・IN 1)・ケーブル 0/1/4 の表で扱う (0582:0007、usbdevs:2991)。Linux `sound/usb/quirks-table.h:642-658` (GPL) は事実の照合だけに使い、同じだった。

**USB のクラス — umidi は手本、移植元にはならない**
| NetBSD umidi.c (2,036 行) の所 | 使い方 |
|---|---|
| 機器の表の 1 行 (umidi_quirks.c:235-248) | データとして 1 行を持つ |
| 固定の端点の割り当て :771、パケットの組み立て :1741、長さの表 :1647、送り :1681、完了 :1899 | **手順を file:line で写す** (USB の土台と同じやり方)。写す範囲は 約 350 行 |
| 管の口 `usbd_open_pipe` :689、ロック `mutex_enter` :460 ほか、上の層 `midi_attach_mi` :1433 | NetBSD のカーネルの口。OS32 の USB の芯 (FreeBSD の手順・協調切替) に無いので、`usb_xfer_setup/start` と KAPI の出口に置き換える |

そのまま組むには usbdi と midi(4) の層を丸ごと持ち込む事になる。置き換えた後は 200〜250 行で、r2 の見積もりと変わらない。変わるのは「自作」でなく「umidi の手順の写し」にする点。

**曲を鳴らすコマンド — NetBSD midiplay の移植が成り立つ見込み**
| MP: の行 | 頼っている物 | 橋で受けられるか |
|---|---|---|
| :186 `write(fd, ev, sizeof *ev)` | 出口はこの 1 か所。全部のイベントが `seq_event_t` で通る | ○ 橋が受けて、音の種別は `sndl_midi_short`、SysEx (:296-366、6 B ずつ) は `sndl_midi_long` へ |
| :592 `SEQ_MK_TIMING(WAIT_REL)`、:240・:516 TEMPO、:505・:518 `SEQUENCER_TMR_TIMEBASE` | **時刻はカーネルの sequencer 任せ** (midiplay は待たない) | ○ 橋が timebase とテンポを覚え、WAIT_REL の刻みを時間に直して待つ (整数) |
| :783 `open("/dev/music")`、:786 NRMIDIS、:792・:414 INFO、:697 SYNC | 装置の数と名前、終わりの同期 | ○ `sndl_midi_count/info/open/close` に対応 |
| :49 `<sys/midiio.h>` (SEQ_MK_* と seq_event_t) | NetBSD のヘッダ 780 行 (網、BSD-2) | ○ ヘッダをそのまま置く |
| :41 `<err.h>`、:34 `__RCSID`、:160 `getprogname` | BSD の小物。newlib に在るかは未確認 | ○ 無ければ橋のヘッダに 約 30 行 |
| :740 `getopt`、:737 `getenv`、:811 `fopen`・:386 `fread`、`realloc` | C ライブラリ | ○ newlib |
| :241・:517 `double` の式 2 つ | テンポの計算 | ○ アプリの x87 は使える |
| :505 `&(int){ticks}`、:86 `__VA_ARGS__` | C99 | ○ アプリは GNU11 で組む |

- 本体 903 行は変えずに済む見込み (`open`・`ioctl`・`write` は橋のヘッダで橋の関数へ向ける)。橋は 約 200 行。「ソースをいじらずコンパイルだけなら通ったら」「ラッパーはその限りでない」の形に収まる。**実際に組んではいない** (この依頼は読むだけ)。
- 気づき: テンポが整数の bpm になる (MP: :496-498 に本体の注記)。SMF の形式 0・1 と RMID を読む (:426-476)。A0・D0 も送る (:635・:651) ので、装置 1 では通す。
- 比べた相手: **tml.h** (531 行、zlib) は読むだけの部品で、鳴らす輪は自分で書く事になる。SysEx を捨てる (:310-312) ので GS の初期化が届かない。時刻に double を使う (:438・:454)。**libsmf** (BSD-2) は glib に頼る。→ どちらも midiplay に劣る。
- OS32 の側の口 (r2 と同じ、ユーザーが認めた): KAPI に生の MIDI の出口 2 本、libos32snd に装置 1。`sndl_midi_*` の形は変えない。
- シリアルでつなぐ道は r2 のまま (小さいが、本体の 1 本きりのシリアルを使い PowerMac に無い)。

## 7. USB の LAN — 見送り (r2 のまま)
Brain は OS32 の移植先。要るのは Brain の上の OS32 が USB の device 側 (CDC-NCM) になる事で、Brain への移植の計画の一部。ホスト側の NCM (PC-98・PowerMac と Brain を USB で直につなぐ) は R1 で見る。

## 8. DVD — 確定
DVD の再生の条件は「UDMA66 以上、SATA、**または USB 2.0 (EHCI) の DVD ドライブ**」。OHCI では映像に足りない (bulk の理論上限 1.19 MB/s、手元で未照合)。実効の速さは E5 で測る。v4 の票 (docs/tasks/v4/README.md) への反映は PM。

## 9. 決まった事 (ユーザー 2026-12-23)
| # | 決まり | 出所 |
|---|---|---|
| 1 | exFAT は**配布物では無効**。自分で組む時だけ有効にする旗 (既定オフ) で作る | 「ライセンスに問題がなければ入れて良い。」→ PM の調べで、特許が 2027〜2028 年まで残る見込み (第三者のまとめ、一次資料では未確認) が在り、問題なしと言えなかった。2028-04 の後に見直す |
| 2 | 長い名前は配布物に入れる | 特許は切れている (FatFs の作者の注) |
| 3 | FAT の部品 (fatx.mod) をもう 1 つ持つ。常駐の FatFs は不変 | PM (推奨どおり) |
| 4 | CP932 の表 (約 48 KB) を部品に入れる | 「入れる。」 |
| 5 | 2 GB 以上のファイルは一覧に出し、開く時に断る | PM (推奨どおり)。64 bit の位置は v4 |
| 6 | 外したクラスは、EHCI の後の段 R1 で戻す物を精査する | 「今回は良いがUSB2.0の後には対象に戻すものもある。精査はその時。」 |
| 7 | 曲を鳴らすコマンドは NetBSD の midiplay を移植する | 「作るなら小さいものではなく既製品でまず手本か移植を考えて」 |

## 10. 未確認
- midiplay を実際に組んでいない。newlib に err.h・getprogname が在るか、橋が待つ時計の刻み。
- FatFs: 製品の旗での大きさ、圧縮の後の FD の増え、FS の種類の登録が上限 8 (sys/fs/vfs.h) に収まるか、exFAT の日付の細かい欄、GPT の条件、ffunicode.c の対の版の入手。
- 古い Windows と exFAT の MO。MO ドライブの運び・subclass・種類、媒体の形式。SC-8820 の interface の class・端点の型・ケーブルの割り当て、シリアル端子。
- 網で見た手本は該当の行だけ。NetBSD・OpenBSD は版を固定していない。MO の容量とセクタ長・FS の bulk の上限は規格からの値。
- QEMU の usb-storage で取り外せる媒体・2048 B・CD を出せるか。CI と pc98emu の QEMU の版。
- OHCI の bulk が実機で通るか (M1 が最初の題材)。Ra266 の EHCI の実効の速さ。部品の実寸、DMA の池の残り、hid2 が使う番号。
