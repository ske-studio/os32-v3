# ディスクの初期化とインストールの作りを両機種で 1 本にする (揃える仕事の段 4+5)

> 状態: **確定 (2026-12-27)**
> ユーザー (2026-12-27): 「ゴールは「ソースが揃う」です」「この事の本質は手を入れないといけない物を減らすもしくは無くす事が目的です」「検査も前との比較をせず、増やさない」「ASTRAもソルも心配性なので増やしたがりますが、実効性の高いものだけ採用して」
> 承認済み (2026-12-27): PowerMac のインストールを PC-98 と同じ作りにし、途中で失敗した時に元の区画の表へ自動で戻す仕組み (予約) をやめる。

版: 45d1d8186 を `git show`・`git grep` で読んだだけ (ビルド・検査は回していない)。略した名前 (`pm/`・`98/`・ファイル名だけ) に付く行番号はこの版の物で、名前で探す。行数・時間は見込み。
前提: シングルタスク、前の版との互換は考えない (U152)、基準は PC-98 (U147)。装置の故障・わざと壊した入力・表の書込みの途中の停止は扱わない。
略: `98/` = sys/platform/pc98/、`pm/` = sys/platform/powermac/、表 = 区画の表。承認は U157。

## 0. 結論

- 両機種とも「検査 → 確認 → umount → `ext2_format_at` → 表を書いて読み戻す → mount → 起動域 → 展開 → sync」の 1 本。PowerMac の予約 (install_begin 〜 install_end、view、表の退避と照合) は丸ごと消す。
- 移さずに消す物: **ERASE で 0 を書く処理**、**hdprep の探り**、**PowerMac の起動の root の選び直し** (`pm_root_select`・`pm_apm_root`)、**cdinst -u の付け直し**。新しい口・定数・検査・変異は 0。
- hdN は両機種とも盤の全体の別名 (`dev_register_hdd`、sys/dev/ata/ide_device.c)。区画の開始は表から毎回引いて base に入れる。
- 機種に残るのは物理だけ: 表の形 (NEC の表と BIOS の幾何 / APM)、起動域の形 (IPL + ローダ / HFS)、起動できる盤の選び方。
- 段は 5 つ (§6)。消える行は約 1,900 (生成物・試験を除く)、試験の側で約 550、変異は 22 本減って 0 本増える。KAPI は 306 → 302 本、v120・ABI の世代 7。

## 1. 今の違い (入口ごと)

| 入口 | PC-98 | PowerMac | 後 |
|---|---|---|---|
| hdprep | 検査 → yes → umount → 探り → format_at → 表 → mount の確かめ | 探りの所が `install_begin`、表の後に `install_rescan`、最後に `install_end` | 探り・予約なしの同じ順 |
| install・cdinst | y (→ ERASE) → umount → ERASE なら LBA 0・1 を 0 → format_at → 表 → mount → 起動域 → 展開 | y (→ ERASE) → `install_begin(_replace)` → format → 表 → rescan → mount → 展開 → **umount** → 起動域 → `install_end` | 0 を書かない同じ順 |
| format hdNpM・N | 表の M 番 / 最初の OS32 の区画 | N は `platform_install_format_hd` (予約つき) | 共通の `ext2_format` |
| mount・fsck | 盤の全体 + 表の開始 | hdN は view (区画の中の相対)、hdNpM は盤の全体 | 盤の全体 + 表の開始 |
| 起動の `/` | `vfs_mount("/", "hdN")` | `pm_root_select` が選んで view を登録してから mount | `vfs_mount("/", "hdN")` だけ |
| fdisk・FAT の format | 生の 1 セクタの書込み | 同じ | 触らない |

## 2. 新しい 1 本の流れ

### 2-1. カーネル

- **共通 `sys/dev/block/ext2_medium_ide.c`** (98/storage/ext2_medium_ide.c:18-27・156-243 を移す)。名前 `ext2_dev_for`・`platform_ext2_resolve`・`ext2_medium_ide_ops` と式はそのまま。変えるのは次だけ。
  1. 番号なしの時の `ext2_find_partition_ex` の直呼びを、機種の口 `platform_part_resolve(unit, 0, …)` に替える。
  2. `find_part` は `(unsigned)drv > 255` を `EXT2_ERR_INVAL` で断る。届かなくなる `[EXT2] format: no BIOS geometry …` の枝 (:216-220) は消す。
  3. mount の成功の行は共通で `[EXT2] hd%d: partition LBA %u +%u` (番号なしの時)。幾何の出どころと旧い配置の案内は PC-98 の口が出す。
- **機種の口は 1 つ** (sys/include/platform_device.h、`platform_fat_part` の隣。両機種に今ある関数の引数を揃える):
  `int platform_part_resolve(int unit, unsigned number, int formatting, u32 *start, u32 *len, int *later);`
  number 1〜 = その番号の区画、0 = 最初の OS32 の区画。失敗の時は start・len に触らない。

  | 戻り値 | 意味 |
  |---|---|
  | `EXT2_OK` | start・len (盤の先頭からのセクタ) を入れた |
  | `EXT2_ERR_IO` | 盤が無い・表が読めない |
  | `EXT2_ERR_NOPART` | 表が無い・OS32 の区画でない・OS32 の区画が無い・(PC-98) 番号なしで書くのに BIOS の幾何が無い |
  | `EXT2_ERR_NOTFOUND` / `_FAT` / `_INVAL` | その番号が空 / FAT の区画 / 範囲が盤の外 (今のまま) |

  PC-98 = 98/storage/pc98_part.c (今の :29-143。使われていない `ext2_find_partition_src` は消す。`ext2_find_partition` は試験だけが呼ぶので消し、試験を新しい口に向ける)。PowerMac = pm/apm.c:93 (number 0 は最初の Apple_UNIX_SVR2。**番号なしで書く時 (formatting かつ number 0) は、#2 が Apple_HFS で最初の Apple_UNIX_SVR2 が #3 の時だけ通す** = 今の pm/install_backend.c:302-307 の決まりを 1 行残す。この型は Linux も使い、`format N` は確認を取らないため)。
- **resolve の順** (今の PC-98 のまま): loop・USB → 番号つきは `ext2_dev_for` が無ければ `EXT2_ERR_IO` → `platform_part_resolve(unit, 番号, 0, …)`。番号なしは 0〜3 の外と盤なしが `EXT2_ERR_IO` → `platform_part_resolve(unit, 0, 0, …)`。
- **format**: `ext2_format`・`ext2_format_at` (sys/fs/ext2/ext2_fmt.c) は今の PC-98 の道だけ。下限は両機種 `EXT2_FMT_MIN_LBA` = 18。
- **PowerMac の `pm_ide_boot`** (pm/ide_boot.c:25): `ide_detect_devices()` → 見つかった盤を全部 `dev_register_hdd` → `ext2_medium_register(EXT2_MEDIUM_HD, &ext2_medium_ide_ops)` (98/boot.c:135・173 と同じ)。**今の `pm_format_register()` を消すだけだと HD の ops が空になり、全部の format が止まる。**
- **PowerMac の起動の `/`**: `pm_root_select`・`pm_apm_root`・`pm_partition_*`・`pm_media_disks` を消し、pm/root_boot.c:51 は `vfs_mount("/", "hd" + pm_root_unit, "ext2")` だけにする。
  - 計画との照合を失っても害は無い: インストーラの計画の root はいつも #3 で、#1 は表・#2 は Apple_HFS (pm/install_target.c:76-90・200)。だから最初の Apple_UNIX_SVR2 は必ず #3。計画の番号・開始・長さの突き合わせは `pm_validate_product` (pm/product_boot.c:17) に残り、ext2 の magic は `ext2_mount` が見る。
  - apm.c の `boot` の引数・`#if PM_PRODUCT_BOOT`・magic の読み (:41-45・54・68-76) も消え、HDD 用に組み直す一覧 (build/ppc-install-boot.mk) から apm.o と partition_view.o が外れる。
  - `pm_root_unit` が負の時は名前が解けず mount が負を返す。止まる行は pm/ppc_kernel.c:581 の `HDD root hd%d mount/path rc=%d` の 1 本になる (:573-578 の `select` の行は消す)。`pm_root_partition` も消す (pm/ide_tree.c:72・142。番号の文字の検査は残す)。
  - 開発用の `os32-root=…:N` で最初でない区画を指した時は、最初の区画が載るようになる。使っている試験・手順は無い。

### 2-2. userland (両機種とも同じ関数が同じ順で動く)

- **hdprep** (userland/shell/cmd_hdprep.c): 選ぶ → 使用中の検査 → `platform_hdprep_check` → `hdprep_plan` → 表示 → yes → umount → `ext2_format_at` → `platform_hdprep_partition` → mount の確かめ。探り (`platform_hdprep_probe`・`HDPREP_E_PROBE`・`probe_lba`) は消す。`end_cyl` は `start + len - 1` から出し (98/install_target.c:570-571)、表示 (98/install_hdprep.c:119-121) から probe を外す。
- **install・cdinst** (userland/system/inst_hdd.c): `inst_hdd_check` → 媒体 → 表示 → y (→ ERASE) → `inst_hdd_release` → `inst_hdd_prepare` → 起動域 → 展開 → sync。
  - **`inst_hdd_release` は共通の 1 本**: `t->umount` があれば `sys_umount_checked` → 失敗なら今の 2 行 → `dev_mount_count(t->plan.drive)` が 0 でなければ断る。それだけ (98/install_target.c:425-440・642-671 を移して縮める)。
  - **`inst_hdd_prepare`** の表の所は、`t->mode == INST_MODE_RECREATE` なら飛ばし、ほかは `platform_hdprep_partition` → 失敗なら `inst_hdd_incomplete(M_INST_TABLE)`。
  - `INST_DRIVE`・`INST_DEV` は `t->plan.drive` とその名前に替える (`--stage2` の分は PC-98 の hd0 専用なので残す)。入れ先の `/hd0` は変えない。
- **外す相手** (install・cdinst・hdprep で同じ決まり): その盤のマウントが 1 つで、それが `/hd0` か `/<装置の名前>` に載っている時、載っている方を外す。`InstTarget.umount_hd0` の旗を外す prefix (`char umount[5]`、空 = 無し) に替える。PowerMac でも起動の時に `/hdN` へ自動で載るようになり、唯一の盤が hd1〜3 の事があるため (pm/ide_tree.c:170)。hdprep は cmd_hdprep.c:169-174・191-197 を同じ決まりにする。
- **ERASE は承認の打鍵だけになる**: 0 を書かず、そのまま format → 新しい表 (丸ごと置き換え) に進む。害が無い事: `ext2_format_at` は表を読まない。PC-98 の `inst_build_pt` は 512 バイトを 0 にしてから 1 項目を書き (98/install_plan.c:94)、PowerMac の新しい表は項目数 3 で、後ろに残る旧い項目は数の外。format で止まったら旧い表のまま → 次も ERASE を聞かれて通る。表の後で止まったら PC-98 は LBA 0 に 55AA が残っていても OS32 の項目があるので「作り直し」(98/install_disk.c:45-67)、PowerMac も「作り直し」。
  文は「区画表を置き換える」に直す (`inst_erase_first`・`inst_erase_hint`・`inst_erase_after`)。`ih_erased`・`ih_pt_written`・`InstTarget.erased` は消す。
- **PowerMac の `platform_install_target`** は mode を入れる (今の表の #2・#3 を使う = `INST_MODE_RECREATE`、空・置き換え = `INST_MODE_EMPTY`)。`inspect` の :168 の `dev_mount_count` の早い拒否を消す (使用中は共通の `ih_check_mounts` と release だけが見る)。残すと、ほかの OS の盤が自動で載った時に ERASE へ進めない。read_table:45 と target_refused:296・300 の BUSY の枝も消す。表の CRC・シリアル・`kept` 以外の照合の欄も消す。
- **PowerMac の `platform_hdprep_partition`** (:271) は、書いたセクタを 1 つずつ読み戻して比べる。`platform_install_package_boot` の先頭の sync と umount (:499-502) を消す (HFS は mount 中の区画の外なので書ける)。
- **cdinst -u** (cdinst.c:965-976): root を外して番号つきで載せ直す所を消し、`/hd0` に載せたまま `/hd0/usr` を載せる。載せ直しの理由は「PowerMac の hdN が読むだけ」(:968) で、それが無くなる。
- **文言**: 共通の関数が出す文の `hd0` は装置の名前 (`%s`) に。消す 14 個: inst_erased・inst_erase_fail・inst_partial・inst_zero・inst_changed・inst_clear・inst_partition・inst_busy・inst_already_mounted・inst_pm_incomplete・inst_reservation・inst_reserve_fail・inst_reserve・inst_apm。

### 2-3. 機種が書く口 (後)

`platform_part_resolve`・`platform_fat_part` (表の形)、`platform_hdprep_select`・`_check`・`_describe`・`hdprep_plan`・`platform_hdprep_partition`・`platform_format_info` (起動できる盤・置き方)、`platform_install_identify`・`_target`・`_check_media`・`inst_hdd_describe` (表の分類)、`platform_install_directory_boot`・`_package_boot`・`platform_boot_paths/entries` (起動域)。全部今ある物で、新設は無い。
消える口: `platform_hdprep_probe`・`platform_install_partition`・機種ごとの `inst_hdd_release`・`inst_hdd_incomplete`、`pm_hdprep_finish`・`pm_install_finish`、`platform_install_medium()`・`platform_install_format_hd()`・`platform_ext2_physical()`・`platform_ext2_vfs_mount()`、マクロ `PLATFORM_HDPREP_FINISH`・`PLATFORM_INSTALL_FINISH`・`PLATFORM_INSTALL_FORMAT_HD`・`PLATFORM_INSTALL_VIEW_WRITE_AUTH`・`PLATFORM_BOOT_AFTER_FILES`。

## 3. 書く先の盤・開始・長さを決める所 (後の形。決める所は各 1 つ)

| 書く物 | 盤を決める所 | 開始・長さを決める所 | 書く直前の関門 |
|---|---|---|---|
| ext2 (hdprep) | `platform_hdprep_select` (PC-98: 引数か hd0。PowerMac: 引数か唯一の盤) | `hdprep_plan` (PC-98: 98/install_plan.c:49、LBA 1632 以上の最初のシリンダ境界から。PowerMac: pm/install_target.c:184、空の盤は 16448 から、今の表があれば #3 の開始と全長) | `ext2_format_at` (ext2_fmt.c:356-380): 盤がある・開始 ≥ 18・盤の中・ATA で指せる範囲・mount 中の区画と重ならない。1 つでも外れたら 1 バイトも書かない |
| ext2 (install・cdinst) | PC-98 は `INST_DRIVE` = 0 (98/install_target.c:521)、PowerMac は `platform_hdprep_select_default` = 唯一の盤 (2 台以上は断る)。後は `t->plan.drive` だけを使う | 新規・ERASE = `hdprep_plan`。作り直し = 今の表の OS32 の項目 (PC-98: `pc98pt_find_os32`、98/install_target.c:565。PowerMac: `inspect_map` の #3、pm/install_target.c:89) | 同上。その前に y (→ ERASE)、umount、mount の数 0 |
| 表 | `plan.drive` | PC-98: LBA 1 の 1 セクタ (`inst_build_pt`)。PowerMac: 新規・ERASE は LBA 0 (DDR) と 1〜3、今の表への hdprep は `table_writes` の立った #2・#3 の LBA だけ。作り直しは書かない | 書いたセクタを読み戻して比べる |
| 起動域 | `plan.drive` | PC-98: LBA 2〜17 (ローダ) と LBA 0 (IPL)、固定。PowerMac: 計画の #2 (HFS) の開始から 16,384 セクタ (pm/install_target.c:503・522) | 大きさの検査 (`platform_install_check_media`)、KAPI の書込みの許可と `vfs_part_busy`、読み戻し |
| ext2 (`format hdNpM`・`format N`) | 名前・番号の盤 (userland/shell/cmd_sys.c の `format_partition`・`cmd_format`) | `platform_part_resolve(unit, 番号か 0, 1, …)` = 表の値 | `vfs_part_busy`・`range_ok`。番号つきは yes を取る。PowerMac の番号なしは §2-1 の 1 行 |
| ファイル (mount の後) | 名前 hdN の unit | `platform_part_resolve(unit, 番号か 0, 0, …)` を mount の時に 1 回 → `Ext2Ctx` の base_lba・part_len | — |
| fdisk・FAT の format・`--stage2` | 今のまま | 今のまま | 今のまま |

今と変わる所: (1) PC-98 の ERASE が LBA 0・1 に 0 を書かない、hdprep が最後の 1 セクタを先に書かない。(2) PowerMac の hdN の base が 0 から表の開始になり、足し算が view から ext2 へ移る (盤の上の番地は同じ)。(3) PowerMac で書く LBA は変わらない。`dev_blk_write("hdN")` で区画の相対に書く呼び手は無い。
**ほかの OS の盤 (PowerMac)**: 作り直しに入るのは #2 がちょうど 16,384 セクタの Apple_HFS、#3 が Apple_UNIX_SVR2 の表だけ (pm/install_target.c:80-90)。Mac OS・Linux・BSD の普通の並びは外れて ERASE の道に入る。確認の画面は今も #1〜#3 の番号・型・開始・長さと「HFS を全部上書き」「root のデータは消える」を出す (:222-226・354)。足さない。

## 4. 途中で止まった時 (両機種で同じ文)

| 止まった所 | 画面 | 盤に残る物 | もう一度打つと |
|---|---|---|---|
| 検査・確認まで | `Refused: … Nothing was written.` / `hdprep: refused …` | 何も書いていない | そのまま通る |
| umount | `Refused: umount %s failed (rc=…)` + `Nothing was erased or formatted.` | umount の sync だけ | 開いているファイルを閉じてもう一度 |
| format | `INCOMPLETE: ext2_format_at failed (partition table not written)` + 「再起動して入れ直す」 | 予定域の中だけ。表は元のまま | 同じ判定で通る (ERASE の盤はもう一度 ERASE) |
| 表 | `INCOMPLETE: partition table write/readback failed` + 同上 | 表が途中 | 使えない表と見えたら ERASE で入れ直す。hdprep は断る |
| mount・起動域・展開・sync | `INCOMPLETE: <段> (rc=…)` + 同上 | 表と ext2 はできている | 作り直しとして通る (ERASE は要らない) |

PowerMac で変わる事: 元の表には戻らず、次は「作り直し」になる。区画の中の旧データは今も戻らない (format が表より先)。

## 5. 消えるファイルと行、KAPI

| 物 | 行 |
|---|---|
| sys/kern/dev/install_management.c、sys/include/install_management.h・install_access.h・install_medium.h | 716 + 12 + 41 + 45 |
| pm/install_backend.c・.h、pm/partition_view.c、両機種の platform_install_management.h・platform_ext2.h (resolve の宣言は ext2_priv.h へ) | 375 + 15 + 188 + 26 + 25 |
| 共通の分岐: vfs.c・vfs.h・vfs_fd.c:110、sys/hal/block/dev.c、sys/dev/ide/device_ide.c、sys/dev/ata/ide_request.inc、ext2_fmt.c、ext2_super.c・ext2_super_block_io.inc、device_fs.c、idle_work.c、exec.c:2・exec_finish.inc:208、`ext2_format_range` | 約 −200 |
| 98/storage/ext2_medium_ide.c 243 → 共通 約 105 + pc98_part.c 約 110、pm/apm.c・root_boot.c・ide_boot.c・ppc_kernel.c 約 −55 | 約 −80 |
| pm/install_target.c 約 −130、98/install_target.c 約 −150、98/install_hdprep.c・install_plan.c −17、inst_hdd.c +45、cmd_hdprep.c −8、install.c・cdinst.c −35 | 約 −295 |
| sdk/rust/os32api/src/install.rs、os32_kapi_shared.h:35-57、文言 14 個 | 約 −95 |

PowerMac の計画の型 (boot_hfs・root の開始・長さ、空の盤か、table_writes) は公開ヘッダから pm/install_apm.h へ移し、使う欄だけにする。

**KAPI** (前の世代上げ 57db3662c と同じ形、[ABI]、os32-kapi-add、KAPI_SPEC §3-1・§3-4):
1. sdk/kapi.json: `install_begin`・`install_rescan`・`install_end`・`install_begin_replace` (0 始まりの 98〜101) と includes の install_management.h を消す。`version` 120、`kapi_abi` 7、`crt_kapi_symbol` を `os32_kapi_v120` に。**`min_api` の行は消す** (57db3662c にも無く、無い時は `version` と同じ = 120)。`shlib_protocol`・`os32x_format`・`memory_layout` は変えない。
2. `KAPI_VERSION` 120。手で直す名前: sdk/crt/crt0_c.c、userland/rust/libos32gui/src/cfgro.rs、docs/KAPI_SPEC.md:724、docs/INDEX.md の件数。`hd0_root_lba` は今のまま PowerMac では NOSYS。`ide_flush` は PowerMac でも flush する (KAPI_SPEC の行を直す)。
3. sdk/kapi_rust_gen.py、sdk/rust/os32api/src/lib.rs の install、tools/hwdev_layout.json を外す。`gen_kapi.py`・`kapi_rust_gen.py`・`kapi_sync.py --write-table` で生成し、hwdev の契約を作り直す。
4. コミットの本文は**口・欄ごとに 1 行** `KAPI-Break: KernelAPI.<名前> <理由>`。消した 4 本、`InstallPlanV1`・`InstallPlanPartitionV1` とその欄、`ide_flush` から後ろの位置が動いた全部、`crt_kapi_symbol`。名前は消す前の sdk/kapi.json の `api` の 98 番から後ろ (消す 4 + 動く 204) を並べて作る (検査 `kapi_abi` は最初の 1 件で止まり、一覧は出さない)。
5. `make clean` → 両機種の `make all`。カーネル・部品・.shlib・アプリは同じビルドで配る。os32-userland は消す口を使っていない (組み直しだけ)。
   os32-userland は世代番号の固定照合を廃止し、SDK の世代をそのまま使う。世代の食い違いはカーネルが拒否する。

## 6. 段 (各段の後に両機種が起動し、install できる)

| 段 | 直し方 | 触るファイル | 読む節 | 見込み |
|---|---|---|---|---|
| 1 | 媒体の口を共通の形へ。PC-98 だけが共通のファイルを組む (PowerMac は partition_view.c に同じ名前の関数があるので、段 3 まで一覧に入れない)。PowerMac は `platform_part_resolve` の引数と number 0 だけ合わせ、動きは今のまま | 98/storage/ext2_medium_ide.c → sys/dev/block/ext2_medium_ide.c + 98/storage/pc98_part.c、pm/apm.c・apm.h・**partition_view.c:68**・install_backend.c:241、platform_device.h、ext2_priv.h:335-343、build/platform/pc98.mk・ownership.mk ほか順の一覧、試験のパス | §2-1 | 半日 |
| 2 | install の共通化 (PC-98 だけが使う)。ERASE の 0 書き・探りを PC-98 から消し、release・incomplete・表の呼び方・外す相手を inst_hdd.c と cmd_hdprep.c の 1 本に、文言を直す。PowerMac は今の release・incomplete・partition・probe を使い続けるので、その 4 か所だけ `#ifndef PLATFORM_INSTALL_FINISH` / `#ifdef PLATFORM_HDPREP_FINISH` で囲む (段 3 で外す)。**先に ppc_hdd_install_failure を消す** | 98/install_target.c・install_hdprep.c・install_plan.c・platform_install_layout.h、pm/install_target.c:367 (旗の名前だけ)、inst_hdd.c・inst_hdd.h、cmd_hdprep.c、inst_target.h、inst_hdd_contract.h、platform_install_boot.h、build/programs.mk (install・cdinst に install_hdprep.o)、assets/i18n | §2-2・§3・§4 | 1 日 |
| 3 | **PowerMac を切り替える** (カーネルと userland を同じ段で)。`pm_ide_boot` で全盤の登録と `ext2_medium_ide_ops` の登録、root は mount だけ、予約の供給元と呼び出しを消す。pm/platform_install_management.h は PC-98 と同じ中身 (`platform_install_medium()` が NULL)。cdinst -u の付け直しは両機種とも消す | pm/ide_boot.c・.h・ide_tree.c・root_boot.c・apm.c・.h・ppc_kernel.c:573-578・661・install_target.c・platform_install_layout.h・platform_install_management.h・platform_ext2.h、pm/partition_view.c と install_backend.c・.h を消す、build/platform/powermac.mk・ppc-install-boot.mk:4-5・sources/common.mk (共通の 1 本)、段 2 の囲み、install.c:751-766・cdinst.c:910-976、PowerMac の試験 | §2-1・§2-2・§3 | 1 日 |
| 4 | 死んだ予約を共通から消し、KAPI を破る | §5 の表の 1〜3・6 行目、sdk/kapi.json と生成物、ext2_medium_contract.h、install_apm.h、build/sources/common.mk・ownership.mk:347・380・kdebug.mk:107・ppc.mk:40、試験の代役、KAPI_SPEC | §5 | 半日〜1 日 |
| 5 | PowerMac も起動域を mount の直後に書き、`PLATFORM_BOOT_AFTER_FILES` を消す (cdinst の `usr_dev` の条件は残す = -u は最小構成の後)。起動域の失敗は PC-98 と同じく pm の `platform_install_package_boot` の中で `inst_hdd_incomplete` を 1 回出す (文は install.c の `boot_verify` を inst の側へ移して使う)。文書を畳む | install.c:667・734-740、cdinst.c:249・259・268・904、pm/install_target.c、両方の platform_install_layout.h。文書: KAPI_SPEC (導入管理・全体置換の節)、decisions/ppc の PPC_HDD_INSTALL・PPC_ROOT_MOUNT_ALIGN_X86 §5・PPC_HSYNC:60、decisions/fs の EXT2_MEDIUM_RESOLVE・BLOCK_HAL_SEPARATION・HDPREP_DRIVE、BOOT_FLOW_DESIGN:46・109・110、design/userland/system/inst_hdd.md、design/platform/powermac/README.md:29、manpages の install.1・cdinst.1 | §2-2・§4 | 半日 |

- 段 3 が 1 日に収まる根拠: 起動の計画の照合・HDD 用の apm.o・ERASE の定数・探りの移しが無くなり、カーネルの側はほぼ削除と登録の 4 行。試験 1 本と共通の側は段 2 で済む。供給元と利用者は分けられない (供給元を外すと `install_begin` が NOSYS、残すと `ext2_format_at` が予約の持ち主しか通さない)。
- 段 3 は PowerMac の起動の順の仕事 (wt/boot-1) と同じ ppc_kernel.c・root_boot.c・ide_boot.c を触る。その票の後に出す。`pm_media_disks()` の呼び出しは 1 行消えるだけ。
- 実装者への注意: 移す所は式・順を変えない。共通のファイルに `apm.h`・`pc98pt.h`・`bootinfo.h`・`#if PM_PRODUCT_BOOT` を持ち込まない。

### 段ごとの検査 (足さない。消す・付け替える・合わせるだけ) と確かめ方

| 段 | 消える検査・変異 | 付け替え・合わせる物 |
|---|---|---|
| 1 | なし | ext2_medium_select_host: パス、255 を越える番号の期待を INVAL に、変異 ext2_format_bad_range を pc98_part.c へ。hdprep_pc98.c:11・154 を `platform_part_resolve(unit, 0, 0, …)` に。ext2_free_run・ext2_mount_features のパス |
| 2 | **検査 ppc_hdd_install_failure** (L4、変異 abort_skips_table_write)。変異 hdprep_probe_unit_zero・hdprep_probe_refused | install_replace: rewrite_kept_pt を inst_hdd.c へ、pc98.json・pc98_cdinst.json の文。hdprep_pc98 の探りの回数。hdprep の変異の目印 (前後の文が変わる物) |
| 3 | install_replace 6 本 (installer_repeat_commit_failure・view_offset_twice・view_write_before_admission・restore_public_write・reject_duplicate_types・mounted_reserve_claims_no_write)。hdprep_default 9 本 (_pm_begin_inval・_pm_commit_abort・_pm_rescan_consumed・_pm_cleanup_stage・_pm_format_abort・_pm_busy_read・_pm_installer_busy・_pm_installer_busy_message・_reserve_before_umount)。ppc_ata_guest 2 本 (ata_mount_hd0_only・ata_owned_raw_error)。ext2_format_shell 1 本 (ppc_fmt_deny_approved) | installer_ignore_partition を inst_hdd.c へ、installed_view_double_lba を apm.c の開始へ (失敗の文と tests/support/ppc_hdd_install.py は `HDD root hd0 mount/path rc=`)、ppc_fmt_ignore_root_cap・_group_cap を ext2_fmt.c:217・351 へ。代役: management.c・powermac_reserve.txt・replace.inc を消す。fd_refusal.c・powermac.c は共通の道に、ppc_ata の read.inc・write.inc は公開の名前・盤の全体の容量・絶対の LBA に。ext2_format_shell は自動で載った盤を先に外す (hd0-mounted は hd1、hd1-alias は `/alias` の前に hd1、hd1-root は hd0)。registry.toml の `pm_media_disks` の行 |
| 4 | vfs_mount_route の install_exact_root | nosys.c は**消さず** `ide_flush` の許可の試験だけ残す (変異 flush_denied が使う)。代役から予約の名前を外す (fsck_root_gate・vfs_large_fd・input_policy ほか)。kapi_abi・kapi_sync は版と世代で通す |
| 5 | なし | ppc_hdd_install の画面の順、PowerMac の台本の文 |

変異: 消す 22 (1 + 2 + 18 + 1)、付け替え 6、足す 0。変異が 0 本になる検査は無い。一覧は各段で tests/registry.toml を直し `python3 -B -m tools.ci.config_sources` で作り直す。
確かめ方: 段 1・2 = PC-98 の `make all`、両機種が組める事、触った検査。段 3 = 両機種の `make all`、ppc_hdd_install_7400・7450・replace・reinstall、ppc_ata_guest、ext2_format_shell。段 4 = `make clean` → 両機種の `make all`。
受入 (段 3 と 5 の後、両機種で同じ手順): 空の盤に hdprep → install → HDD から起動、入れ直し、ほかの表の盤に ERASE で入れる、cdinst -u、`format hdNpM`、fsck。実機の HDD は [D2] の個別承認で、時期は PM が決める。

## 7. 手を入れる所の前後

| 物 | 今 | 後 |
|---|---|---|
| 同じ役目のソース (媒体の口 / format の流れ / install の release・incomplete・表) | 2 本ずつ | 1 本ずつ |
| hdprep の探り・ERASE の 0 書き・起動の root の選び直し | 2 本 + 1 本 + 1 本 | 0 |
| PowerMac だけの予約・view | 8 ファイル約 1,400 行 + KAPI 4 口 | 0 |
| 共通の中で予約の名前に触る行 (install_management.c の外) | 13 ファイル 87 行 | 0 |
| 機種で切り替えるマクロ | 5 種 | 0 (新しい定数も 0) |
| HDD の起動の像だけ別に組む物 (`HD_SPECIAL`) | 6 | 4 |
| 検査・変異 | — | 検査 −1、変異 −22 |

## 8. ユーザーに聞く物

無い。U147 で決まる変化: PowerMac でも起動の時に OS32 の区画のある盤が `/hdN` に載る、`format` の前に umount が要る、起動域は展開の前に書く。

## 9. 確かめていない事

- 何も組んでいない。行・時間は読みだけ。ほかの OS の APM の並びは一般の知識で、実物の盤や資料では見ていない。
- 試験の代役 (hdprep_default.c・install_replace/powermac.c・ppc_ata/write.inc) で予約に依らない部分がどれだけ残るか。消す変異の数は 1〜2 本ずれ得る。
- G4 の実機の HDD の unit の番号。wt/boot-1 の今の形。
