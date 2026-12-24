# PC-98: HDD の中の容量制限を、起動のたびに揮発で外す — 確定設計
> 状態: **現行 (2026-12-24)** — PC-98 の起動時の揮発解除。実機での解除と再起動は受入待ち。

2026-12-24。作成: claude-fable-5-2。木: 往復の版 (KAPI v112)。読んだだけで、組んでも回してもいない。[確] = 読んだ、[推] = 推測、[未] = 未確認。資料は 往復の版 (ATA-6 = `ata6/`、行番号は `txt/ata6.txt`)。

## 0 決定 (ユーザー 2026-12-24「いつも自動」) と形

- PC-98 は、検出した ATA の HDD (hd0〜hd3) の容量制限を**起動のたびに自動で、揮発で**外す。HDD に残る設定は書かない。隠れていた所は、ただの空きに見えてよい。
- PowerMac は今回は何も入れない (表示も)。機種の定数 `PLATFORM_IDE_HPA_LIFT` (PC-98 = 1、PowerMac = 0) で分ける。
- 入れない物: 区画表を読む方針、状態の列挙、新しい KAPI、fdisk の追加の文、段の分け、reboot の前に戻す hook (§6 で要否を決める)。
- 対象は実機 Ra266 の Maxtor 6L300R0 (語 60-61 = 100-103 = 16,514,063、82 = 7C6Bh、83 = 7F09h)。ジャンパか HPA かは問わない: 本来の大きさ > 今の総数なら外し、同じなら何も出さない。

## 1 仕様の根拠 (ATA-6。ATA-7 v1 §4.9・§6.50・§6.51 も同文)

| 規則 | 節 |
|---|---|
| SET MAX ADDRESS (F9h)・EXT (37h) は、直前に成功した READ NATIVE MAX (F8h)・EXT (27h) が要る。間に他の命令が入ると ABRT | §8.47.1.7・§8.48.1.7 |
| Sector Count bit 0 = 0 が揮発。電源投入かハードリセットで最後の不揮発の値に戻る。SRST では戻らない。Features は 00h | §6.15・§8.47.1.4 |
| Device は LBA ビット (bit 6) = 1 で出す | §8.32.4・§8.47.1.4・§8.48.1.4 |
| 28 bit で作った制限に 37h は ABRT、EXT で作った制限に F9h は ABRT | §6.20 (3746 行) |
| 137 GB 超の HDD の F8h は 268,435,454 を返す。語 60-61 の上限は 268,435,455 | §6.20 (3722〜3734 行) |
| F9h が通ると語 60-61 = 新しい LBA + 1、**LBA48 対応の HDD では語 100-103 も同じ値になる** | §8.47.1.8 (14167 行) |
| 37h は 268,435,455 以下の番地なら語 60-61 と 100-103 の両方を変える。超える番地では 60-61 を変えない | §6.20 (3736〜3740 行) |
| 失敗した SET MAX は総数を変えない。Locked・Frozen・native 超えは ABRT | §8.47.1.6・§8.47.1.8 |

手本 [確]: FreeBSD `camcontrol.c` ata_read_native_max()・atahpa_set_max() (非データ、features 0、lba = 総数 − 1、count = persist)、`ata-disk.c` ad_set_geometry() (総数 ≥ native なら何もしない。count = 1 の不揮発はここでは採らない)。NetBSD・OpenBSD の wd.c は外さない。GPL は写していない。

## 2 命令の列 — 1 関数 `static int ide_set_max(int drive, u32 last_lba)` (sys/dev/ata/ide_hpa.inc、ide.c が取り込む)

`last_lba` = `IDE_HPA_NATIVE` (0xFFFFFFFF) は「外す」、それ以外は「その LBA に置く」(§6 の hook 用。今回の呼び手は外すだけ)。Device Control (HOB・nIEN) には触らない。

| 順 | する事 | 待ち・誤り |
|---|---|---|
| 1 | `ide_select_drive` → `ide_wait_bsy(IDE_IO_TIMEOUT_MS)` → Device に `IDE_DRVHEAD_BASE \| IDE_DRVHEAD_LBA \| スレーブ` を書く → F8h → `ide_pio_settle` → `ide_pio_finish(IDE_IO_TIMEOUT_MS)` | 失敗 (ERR・期限) → 何もせず戻る (HPA 非対応と同じ扱い) |
| 2 | LBA Low・Mid・High と Device の下 4 bit を読み R とする。狙い T = `last_lba` が NATIVE なら min(R, 0FFFFFFEh)、でなければ `last_lba` | — |
| 3 | **外す時、今の総数 (drive_geom.total) ≥ T + 1 なら戻る** (F9h も 37h も出さない) | §4 (a) |
| 4 | Features 0、Count 0、LBA 3 本、Device (上と同じ + T の bit 27:24) → F9h → settle → finish。**手順 1 との間に I/O を 1 つも挟まない** (kprintf・表の読み・`ide_multiple_prepare` も) | OK → 6 へ |
| 5 | F9h が**完了して ERR、Error レジスタの ABRT (bit 2) が 1、BSY も DRQ も 0** の時だけ: Device → 27h → finish (戻りの値は読まない) → Features・Count・LBA 3 本を「上位、下位」の順に 2 回ずつ書く (Low: T の bit 31:24 → 7:0、Mid: 0 → 15:8、High: 0 → 23:16、Features と Count は 0 → 0) → Device (LBA ビットだけ、番地の bit は 0) → 37h → finish | 期限・ABRT 以外の ERR・27h の失敗では切り替えない。37h の失敗 → 「断られた」 |
| 6 | `ide_identify(drive, &drive_info[drive])` で取り直す (drive_geom と MULTIPLE の状態も既存の道で揃う)。総数が増えていれば「外した」、増えていなければ「断られた」 | 取り直しの失敗 → 「断られた」、総数は前の値 |

- T を R から決めるので 27h の戻り (HOB の読み) は要らない: R が 0FFFFFFEh 未満なら 28 と 48 の native は同じ、0FFFFFFEh なら 48 の native はそれ以上 [確: §6.15]。0FFFFFFFh を返す HDD も min で 0FFFFFFEh になる。
- 事前の検査は「語 82 bit 10 = 1」だけ。`ide_identify` が語 82 を `IdeGeom.w82` に覚える (+2 行)。番地は LBA で出すので、既に持っている方式が LBA28 (`ide_addr_mode_of`) の HDD に限る。

## 3 置き場とファイルごとの変更

`ide_detect_devices()` (sys/dev/ata/ide_device.c) の輪の中、`dev_bind_raw_disk(i, d)` の直後:
`if (!hpa_boot_done && ide_hpa_lift(i)) { ide_get_info(i, &info); d->total_sects = info.total_sectors; d->cyls = info.cylinders; }`。輪の後に `hpa_boot_done = 1`。
これは `ide_init()` (IDENTIFY と SET MULTIPLE) の後、`dev_register_hdd`・根の mount (pc98 kernel.c の platform_boot_machine) の前 [確: boot.c pc98_boot_disk]。KAPI の `ide_init` (install_target.c の platform_install_identify・stage2_target) による再検出は `hpa_boot_done` で素通りし、IDENTIFY が返す今の値 (外れたまま) を使う。

| ファイル | 中身 | 行 |
|---|---|---|
| `sys/dev/ata/ide_hpa.inc` (新)、`ide.c` | `ide_set_max`、`ide_hpa_lift(drive)` (検査 → `ide_set_max(drive, IDE_HPA_NATIVE)` → 起動の記録の 1 行、戻り 1 = 外した)、取り込み。機種の定数 `PLATFORM_IDE_HPA_LIFT` は `ide_hpa_lift` の中で見る (ide.c は ide_bus.h を取り込み済み) | +62 |
| `sys/dev/ata/ide.h` | F8h・F9h・27h・37h、ABRT、語 82 の番号と bit、`IdeGeom.w82`、宣言 | +12 |
| `sys/dev/ata/ide_device.c` | 上の 1 文と `hpa_boot_done` | +7 |
| `sys/platform/pc98/platform_ide_bus.h`・`sys/platform/powermac/platform_ide_bus.h`、検査の偽バス 2 つ | `#define PLATFORM_IDE_HPA_LIFT 1` / `0` | +4 |
| `sys/platform/pc98/fdisk_backend.c` platform_fdisk_add の `if (fat) {` の中、32 MiB の下限の隣 | `if (fat && start + length > t->bios) return -1;` (§4 (f)) | +1 |
| `docs/manpages/ide.1`・`fdisk.1`、`docs/05_drivers.md`、RA266.md | 1 行ずつと、§5 の手順 | +14 |
| 検査 `tests/support/fixtures/ata_hpa/` (新) と登録 | §7 | +230 |
| `userland/diag/hw/hpa_read.hwb`・`hpa_try.hwb` (検査用の像だけ) | 実機の回 1・2 | +70 |

- 製品 約 90 行、検査 約 230 行、台本 約 70 行。像: 核 約 +0.9 KB (lz4 の後 約 +0.6 KB)、シェル 約 +0.2 KB [推]。起動 FD の空き 約 80 → 約 79 KB (下限 64 KB)。

## 4 (a)〜(f) の扱い

- **(a) 縮めない**: 手順 3 で足りる。制限の無い 137 GB 超の HDD は語 60-61 = 268,435,455、F8h = 268,435,454 → T + 1 = 今の総数 → 命令を出さない。137 GB 以下で制限の無い HDD も R + 1 = 総数。EXT で 128 GiB より上に制限を置いた HDD も 60-61 は 268,435,455 で同じ。**F9h は LBA48 の HDD の語 100-103 を 60-61 と同じ値に書き換える** [確: §8.47.1.8]。だから制限の無い 300 GB に F9h を出すと 100-103 が 586 M → 268 M に縮む — 手順 3 がこの 1 通りを止める。Ra266 (100-103 = 16,514,063) は F9h でも 37h でも 268,435,455 に増える。
- **(b)** 切り替えは手順 5 の条件だけ。**(c)** Device Control は書かない (同じ線のもう 1 台にも届くため)。
- **(d) install_target.c**: コードは変えない。更新の本人確認 (`stage2_sectors`、platform_install_stage2) は、同じ起動の preview が出す `sectors=` を写して打つので 268,435,455 どうしで合う。`stage2_hdd_layout` は表の全項目を総数で確かめる → 外した総数なら後ろの区画も通る [確]。**前に採った控え (stage2.id、16,514,063 で記録) は新しい核では復元を断る** (`stage2_backup` が総数ごと比べる) → 新しい核に替えた後の最初の更新で控えを採り直す (更新のたびに採る今の流れのまま。古い stage2.bin・stage2.id はホストの側で退ける)。古い控えを戻す時は、外さない版の起動 FD から。install の画面の大きさは 131071 MB と出る。
- **(e) pc98pt_disk_kind**: 今使えている HDD の判定は変わらない。`IPL1` が在る (OS32 の IPL は持つ [確: boot/boot_hdd.asm の boot_main 直前])・55AA が無い HDD は総数を見ずに PC-98 と決まる。変わるのは「IBM PC の表の項目が、制限より後ろまで伸びている HDD」だけで、今は PC-98 扱い (fdisk は読み取りだけ、FAT は付かない) → IBM PC と正しく判定される。
- **(f) 上限**: 起動用は `pc98_partition_limit(g, 1)` = BIOS の C×H×S で頭打ち (hdprep・installer・fdisk の `t->bios`) [確]、変えない。BIOS の幾何は核の前にローダが採るので外しても同じ。FAT は今は「総数 ≒ BIOS の範囲」で偶然守られているだけで、外した後は `n` で大きさを打つと越えられる → §3 の 1 行で BIOS の範囲までに。起動用でない OS32 の区画は min(総数, 65,536×H×S) = Ra266 で 66,060,288 まで (今の式のまま)。

## 5 利用者から見える物と手順

| 所 | 文 (日本語は msg に対で) |
|---|---|
| 起動の記録 (外した) | `[ide] hd0: 16514063 -> 268435455 sectors (drive limit lifted until power off)` |
| 起動の記録 (断られた) | `[ide] hd0: drive limit kept at 16514063 sectors (err=04)` |
| man ide.1・fdisk.1 | 「HDD の中の容量制限は起動のたびに外れ、電源を切ると戻る。起動用と FAT の区画は BIOS の範囲まで」 |

- `ide 0` には行を足さない (総数と起動の記録で分かる。利用者から見える文は両機種で同じ)。外せなかった起動では、後ろの区画は使えず `d` も断られる (man に 1 行)。
- lsblk・fdisk・df は総数が増えるだけで文は変えない (fdisk は確定設計 §4 の例 `BIOS sees …; the table reaches …`・`(free, beyond BIOS)` のまま)。HPA の無い HDD は何も出ない。
- 外せない時: 総数は前のまま、根は BIOS の範囲の中なので今までどおり起動する。
- **クリーンインストールの順** (fdisk 段 4 = I1 が入るまで): FD 起動 → `hdprep 0 64` → install → HDD から起動 → fdisk で FAT (BIOS の範囲の中) と後ろの OS32 (66,060,288 まで) → format → `mount --usr`。先に 3 区画を作ると installer が全消去の確認へ進む [確: sol の指摘、inst_classify]。

## 6 reboot の前に戻す hook — 入れない (2026-12-24 の実機で決めた)

**結果**: Ra266 で、外したままの `reboot` と電源の入れ直しはどちらも普通に起動し、総数は 16,514,063 に戻った。hook は要らない。`last_lba` の引数は次に触る時に消す。電源を入れ直した直後は F9h が ABRT になり 37h で通る (§1 の表の「EXT で作った制限に F9h は ABRT」の形)。記録は [RA266](../realhw/RA266.md)。下は決める前の手順。

- 心配: `reboot` (PC-98 は 0F0h = CPU のリセット) が IDE の RESET- を引かなければ、HDD は外れたまま BIOS に渡る [未]。
- 回 2 で 1 回足す試し: 台本で外す → **戻さずに `reboot`**。見る物は 3 つ: (1) BIOS が HDD を認めて IPL まで進むか、(2) 起動の記録の `[hdd] bios da=…` の C/H/S が前と同じか (C が増えても不合格: 起動用の上限が冷たい起動の BIOS より広がる)、(3) `[hdd] ata0 … total=` が 16,514,063 に戻っているか。止まったら電源の入れ直しで戻る。リセットボタンでも同じ 3 つを見る。
- 判定: (1) 通る かつ (2) 同じ → hook は入れない ((3) が外れたままでも、手順 3 が何も出さずそのまま使う)。どちらかが駄目 → hook を足す。リセットボタンだけ駄目な時は hook では救えないので、RA266.md に「止まったら電源を入れ直す」を書く。
- 足す時の差分 (約 25 行、ide_device.c と ide_hpa.inc): 外した時に元の総数を `hpa_stored[drive]` に覚え、最初の 1 回だけ `sys_register_reboot`。hook は外した HDD ごとに `ide_install_flush` → `ide_set_max(drive, hpa_stored − 1)` (手順 3 は外す時だけなので通る)。hook の後に HDD へ書く物は無い [確: Opus]。模型に 1 件 (E7h → F8h → F9h か 27h → 37h、総数が元)。

## 7 検査

- **ホストの模型** `ata_hpa`: 偽の ide_bus (レジスタごとの読み書き、37h の 2 回書き) の上で、本物の `ide_detect_devices` → `ide_init` → `ide_hpa_lift` を通す。模型は「直前が同じ組の READ NATIVE MAX でない SET MAX」「Device の LBA ビット 0」「Count bit 0 = 1」「混用」「native 超え」を ABRT にし、書かれたレジスタと Device Control の書きを全部記録する。
  1. 28 bit で付いた 40 GB: F8h → F9h、`Device.total_sects` が native + 1。 2. EXT で付いた 300 GB (Ra266 の形): F8h → F9h ABRT → 27h → 37h、語 60-61 = 100-103 = 268,435,455。
  3. 制限の無い 300 GB: F8h だけ、語 100-103 が変わらない。 4. 制限の無い 40 GB: F8h だけ。 5. 語 82 bit 10 = 0 (NP21/W・QEMU の形): F8h も出ず、I/O の列が今と同じ。
  6. F9h が期限・ABRT でない ERR: 27h・37h を出さず、総数は元。 7. 凍結 (F9h も 37h も ABRT): 「断られた」、以後の読み書きは通る。
  8. 2 回目の `ide_detect_devices` (KAPI の再検出): HPA の命令 0、総数は外れたまま。 9. スレーブと、同じ線の 2 台: DEV ビットが合う。 10. 定数 0 の組み: 命令 0。
  - 全件で Count = 0・Features = 0・Device Control の書き 0。変異 2 本: Count を 1 にする (1 が落ちる)、手順 3 を外す (3 が落ちる)。
- **エミュレータ**: NP21/W は語 82 = 4200h、QEMU は bit 10 = 0 で、どちらも SET MAX を持たない [確: ideio.c 129 行、dl/qemu-ide-core core.c 198 行] → 1 命令も足されない。受入は「今と同じに起動し `ide 0` に行が足されない事」と、fdisk の FAT の 1 行 (16×63 で BIOS より大きい NHD)。
- **実機 Ra266** (ノートに頼む。全部の回で HDD の中の設定は書かない。戻し方は電源の入れ直し):
  1. 回 1 読みだけ (今の像 + `hpa_read.hwb`): F8h・27h の戻り。native が 16,514,062 と同じなら外せない HDD で、ここで終わり。
  2. **ユーザーの確認** [D2]。
  3. 回 2 揮発 (**HDD 起動**: 起動 FD には kdebug.bin が無い。`hpa_lift.hwb`・`hpa_back.hwb`): 外す (F9h か 37h のどちらが通ったか) → `ide 0` → リセットボタン → §6 の 3 つ → 外す → 戻さずに `reboot` → §6 の 3 つ → 外す → 電源断 → 16,514,063。
  4. 回 3 (この設計の像): 起動の記録の 1 行・`ide 0`・lsblk → §5 の順で後ろの区画 → format → 書いて読む → `reboot` → 電源断 → 後ろが付く事、更新の控えの採り直し (§4 (d))。

## 8 確定 (2026-12-24、fable r2 → Opus「書き込めば確定してよい」、PM が反映)

- 反映: 定数は `ide_hpa_lift` の中 / `ide 0` の行・`HddGeom.ata_limit`・`drive_hpa[]` を削る (KAPI に触らない) / FAT の 1 行の置き場 / 出典の節 / 回 2 は HDD 起動。
- 未決 1 は解決: ユーザー 2026-12-24「一時的に外して良い」(揮発の SET MAX の実機の試し)。native > 16,514,062 の時だけ行う。「戻さずに `reboot`」と電源断は、ユーザーが電源を入れ直せる時に行う。
- 実装は回 1 (native の読み) の値で、外せる HDD と分かってから始める。
