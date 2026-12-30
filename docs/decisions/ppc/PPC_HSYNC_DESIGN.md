# PowerMac を HDD 起動のまま LAN の hsync で更新する（段 N4）

> 出所　PowerMac PM 確定設計 DESIGN.final.md（r2、2026-12-24）と同日の確定事項。
> 状態　確定。PowerMac3,3 で ext2 からの起動と再起動を確認した (2026-12-30)。§5 の受入一式の合否は出していない。

## 1. 同期の入口

前景は 1 本で協調切替。攻撃者、装置の故障は想定しない。KAPI と NVRAM を変えない。
`userland/system/hsync.c` は根を root_guard で確かめ、64 KiB の作業域を確保する。
man_load、man_gate で /host/.deploy/manifest.txt（format=2）を読み、機種、稼働根の世代、
man_kapi_gate の順に確かめる。新しい KAPI の時は boot だけを先に通す。
scan_protected_entities、inventory_room の後で sync_directory が列挙し、
sync_file がサイズと内容を比べる。replace_file は .hs~ に書き、sync、読戻し、
mtime、rename、sync の順で公開する。errors があれば終了値 1。boot と sys は再起動を案内する
(`hsync rescue` は boot の案内を出さない)。

## 2. 導入と起動の境界

APM の #1 は map、#2 は LBA 64 から 8 MiB の Apple_HFS、#3 は Apple_UNIX_SVR2 の ext2。
cdinst は /PPC/BOOT.PKG の HFS 像にある LOADER.ELF と PRODUCT.ELF の 20 バイトの plan を
埋めて書き、読み戻す。稼働中の生書きの門は維持する。起動域の更新もこの HFS 像を使う。
物理 CD の root に netcd.cfg は無い。CD 起動では既存 HDD の root を登録しない。

## 3. PC-98 との対応

|項目|PC-98|PowerMac|
|---|---|---|
|ext2 のカーネル|/boot/vmkernel.lz4|/boot/vmkernel.elf|
|初回|導入時から ext2|ext2 に無い間だけ HFS|
|復旧|救済の起動、または FD から hsync --root /hd0|救済の起動。使えなければ CD から入れ直す。HDD は作り直し|
|遠隔|シリアルの sfs run hsync|LAN の hsync|

PowerMac の CD からの hsync --root は段 C3 に送る。ローダの更新は両機種とも `install --stage2` で行う。

## 4. 設計

### 4-1. ローダとカーネル

`sys/platform/powermac/of_loader.c` の select_file が plan とブート区画を確かめ、
powermac_boot が盤全体を :0 で開く。of_loader_ext2.c の ext2_load は LE の ext2 で
/boot/vmkernel.elf を探す。無い時と、OF が :0 を開けない時 (1 行表示する) は HFS の `\PRODUCT.ELF`。盤全体を開ければ、起動中の印がある時、
読み込みの異常や ELF の不正の時は、ext2 の /boot/rescue.img を一度試す。通常の ELF が無い時は先に HFS を試す。
盤全体が開けない時は HFS だけ。救済も失敗すれば停止する。古いローダ用の警告は出さない。
救済の起動は引渡し無し (kind=0) で、根は像に入った rd0 ([起動の順](../../design/platform/powermac/README.md#起動の順))。

位置は root_start × 512 + block × 1024。区画の中に収まることを見てから 64 ビットの
上位、下位を seek に渡す。単一・二重間接を覚え、連続ブロックをまとめて claim した域に
一巡で読み、同時に CRC32 を計算する。of_loader_elf.c の read_at と load_image が
メモリまたは OF ファイルから BE の ELF を検査し、LOAD に写す。作業域は release する。
HDD ローダの全長は 128 KiB 以下、常駐は 64 KiB 未満。

|+256 の handoff|version|kind|長さ|plan|
|---|---|---|---|---|
|HFS|1|1|296|pm_expected_plan と一致|
|ext2|2|2|312|pm_expected_plan は全欄 0、引渡しの plan を使う|

path はどちらも 256 バイト（最長 255 文字）。v2 は v1 と同じ並びに image_crc、
image_size、予約 2 語を足す。LOAD の下限は 256 + 引渡しの長さ。
`sys/arch/ppc/kernel_entry.S` の ppc_kernel_entry は引数の長さとヘッダを照合する。
`sys/platform/powermac/product_boot.c` の pm_validate_product は両方を受け続ける。
pm_boot_plan が返す計画を引渡しと照合する。root の開始と長さは mount 時に
apm.c の platform_part_resolve が実際の APM から得る。v2 のみ boot_common に CRC とサイズを
渡し、boot_image_info と ver の Image CRC に使う。v1 は crc_valid=0。
組の印 pm_distribution_pair は root 入りの CD カーネル由来で、起動した像の CRC と別。

### 4-2. 機種の門

`sys/platform/pc98/platform_hsync.h` と `sys/platform/powermac/platform_hsync.h` が
カーネル、VK32、LAN 部品、FD/CD、sfs の有無を決める。
`userland/system/hsync.c` の source_machine_gate は man_gate 直後に /host/sys/shell.bin の
flags を arch_exec_image_accept で確かめる。--root でも異機種は machine_mismatch、0 件、終了値 1。
ヘッダが読めない、不正な場合は従来どおり稼働根の running_generation_gate が
shell_header_unconfirmed で断る。別根では sys の無い木も使える。
判定したヘッダを世代照合にも渡し、同じファイルを開き直さない。

### 4-3. /boot の順

以下は通常の更新 (`hsync`・`hsync boot`) の順。/boot/rescue.img は入らず、`hsync rescue` がその 1 本だけを同期する
([救済の起動](../../03_disk.md#hdd-から救済用のシステムを起動する))。
sync_directory は同期先の根直下の boot だけ、部品 → LAN → カーネルの順に置き換え、失敗したら以降を書かない。
控えは作らない。
PC-98 の LAN は e82557.mod と lgy98.mod の両方を同じ巡に置く。PowerMac は gem.mod。

|場面|打ち直した結果|
|---|---|
|a 部品の途中で切れた|同じ部品を飛ばし、残りを更新|
|b 全部書けた後、未再起動で同じ木|同じ内容を飛ばして正常終了|
|c 未再起動で別の新しい木|新しい木で置き換える|
|d rename 後の sync 前後で切れた|一時ファイルは sync・読戻し済み。旧版なら a、新版なら b。残る .hs~ は掃除|

#### PC-98 で変わる場面

|場面|表示・結果|
|---|---|
|boot の 1 件が失敗|FAIL、終了値 1。以降を書かず SKIP ＜根＞/boot reason=boot_incomplete remaining=件数|
|列挙順|通常の部品、LAN、カーネル。-n、-v も同じ順|
|同じカーネル|判定なし|
|別機種|稼働根、別根とも machine_mismatch で拒否|
|boot 以外|今までどおり|

### 4-4. 配布木

`tools/hostdrv_deploy.py` の do_sync は既定 pc98。--machine powermac は hostdrv-powermac/
に同一ビルドの {out}/hdd/PRODUCT.ELF、{bound} の部品、シェル、名札を置く。
verify_powermac がビルド ID と全 KMOD の PAIR_CRC を照合する。CI は PowerMac の
成果物に hostdrv-powermac.tar.gz を同梱する。ELF は荷物に入れない。
PowerMac の HDD では hsync は NORMAL だけに入れる。救済の像の根にも /sbin/hsync.bin を収める。PC-98 は救済 FD の base を保つ。

### 4-5. ローダの入れ替えと復旧

PowerMac では /host の配布木と同じビルドの ISO を用意し、配布側で
`--allow-write stage2.bin --allow-write stage2.id` を指定する。生書きは前景の
`/sbin/install.bin` から行う。`--stage2` がない盤だけ先に `hsync sbin` を実行する。
新しい KAPI が必要と表示されたら、通常の更新を先に済ませる。
前の更新の `stage2.bin` と `stage2.id` が /host に残っていれば、組で別名にして空ける。

1. `losetup /host/g4.iso 0` → `mount /cd0 lo0 iso9660` で BOOT.PKG を見えるようにする。
2. `hsync boot` で /boot のカーネルと部品を先に揃える。これで起動域の書き込みが途中で止まっても組が合う。
3. `install --stage2 hdN write /cd0/PPC/BOOT.PKG` で対象を確認する。hdN は起動した HDD に置き換える。
4. 同じ命令に `--confirm 旧CRC32 新CRC32 シリアル 総セクタ数` を表示どおりに付け、照合完了後に再起動する。

2 と 3 の順は逆にしない。導入した直後の盤で 3 だけをして再起動すると、新しい PRODUCT.ELF と古い /boot の部品の組が合わず、
LAN・USB の鍵盤・SQLite が読めない（QEMU で確認）。int-1228l より前のローダが入った盤は、この手順を使わず cdinst で入れ直す
（2026-12-28、その版のローダは実機で `/boot/vmkernel.elf` を読む所で止まった）。直したローダは HDD から起動し、
2026-12-30 にこの手順で HFS のローダを 51f64a2 に替えた。

OF がディスク全体を開けない機体と、まだ一度も `hsync` を通していない盤には、/boot と同じビルドの像だけを使う。
PC-98 は [ビルド手順](../../08_build.md#救済-fd-での第二段の更新と復元) を参照。

書き込みが途中で止まると HDD から起動できない。網から導入用の像で起動し、控えのある /host を接続して
`install --stage2 hdN restore` → `y` → 再起動の順で戻す。復元が止まったら同じ命令を繰り返す。
控えは最初の更新前の版で、上書きしない。`stage2.id` がない場合は退避中に止まっており、HDD は元のまま。
残った退避ファイルを別名にして更新をやり直す。

## 5. 受入

1. 7450 と 7400 で CD から導入し、HDD の v1 起動を確認。対の部品と ELF を cp で置き、
   v2 起動、ver の CRC、部品の組と rc を確認。代役で 255 文字、二重間接、4 GiB 超、
   短読と不正 ELF、解放を検査。HFS への切替と plan 選択を外す変異を使う。
2. A から B へ hsync -n boot、hsync boot、reboot、ver、hsync、hsync sys、reboot、
   ver、SERVICES_READY、mem。A に戻す時は BACKUP を確かめる。
3. 両機種とも部品を 1 件書いた時に配布を止め、非 0 と SKIP を確認。再開後は同じ木で
   打ち直し、上表の a〜d と異機種拒否を確認。機種と事前判定を外す変異を使う。
4. §4-5 の再導入。PC-98 は NP21/W、PowerMac は QEMU で確認する。

## 6. 確定事項

CD の作成は N4 を待たない。bless、tbxi、TFTP、dest_kind への変更は範囲外。
mac99 7450 と mac99,via=pmu 7400 では 20 GiB の盤の :0 と :3 で 4.5 GiB の位置を確認済み。
PowerMac3,3 (Apple OF 3.4f1) で ext2 からの起動と再起動を確認した (2026-12-30)。64 ビット seek の境界と読出し時間は未確認。
