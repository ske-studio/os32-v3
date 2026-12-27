# hdprep の対象ドライブの指定 (HDPREP-DRIVE)

## 利用者の書式

両機種とも `hdprep [DRIVE] [MB]`。DRIVE は format と共通で、内蔵は ASCII 1 字の 0〜3、拡張は hd4 以降（下記）。物理 HDD 全体を選ぶ操作なので lo0〜lo3、hd1、/hd1 は受け付けない。MB は従来の十進 MiB（8〜131072、先頭ゼロ可）。省略は置けるだけ。

| コマンド名に続く語 | 要求ドライブ | 容量 |
|---|---|---|
| なし | DEFAULT | 131072 |
| 有効な DRIVE 1 語 | 指定値 | 131072 |
| 上記以外の十進数 1 語で値が 8〜131072 | DEFAULT | 指定値 |
| DRIVE MB の 2 語 | 指定値 | 指定値 |

ドライブと容量の値域は交わらず曖昧さはない。`1` は hd1、`32` と `032` は既定 HDD に 32 MiB、`1 32` は hd1 に 32 MiB。`01` はどちらにも該当しない。空文字の明示、符号、接尾辞、順序逆転、余分な語は拒否。省略と空文字を argc で区別し、MB は hdprep_parse_mb の桁ごとの上限検査を使う（userland/shell/hdprep_plan.c）。

## 選択から書込みまで

`hdprep_parse_args` → `platform_hdprep_select` で実番号を得る。ゼロセクタの書込みで権限を照会する。
root、別装置が `/hd0` を占有、対象が複数箇所や許可以外の場所に載っている場合は断る。パス末尾の `/` は同一視する。
`platform_hdprep_check` と `hdprep_plan` で計画し、対象・範囲・解除先を表示する。
`yes` の後、対象が `/hd0` か `/hdN` にだけ載っていればそこを外して mount 数 0 を確かめる。
`ext2_format_at` → `platform_hdprep_partition` (書込みと読戻し) → `/hd0` で読み書きの確認。起動域は書かない。

## 機種が引き受ける判定

**PC-98**　DEFAULT→0。N は OS32 の IDE バンク×2＋master(0)/slave(1)。hdd_geom_info(N) は 0〜3 の ATA 情報を DA と独立に取得する（sys/platform/pc98/boot_disk.c、bootinfo_geom.c 以下）。欠番・ATAPI は NO_HDD、指定先を振り替えない。
- 区画表の CHS と ATA 転送方式を別々に決める。0/1 は DA 80h/81h の有効な BIOS C/H/S、BX=512 を従来どおり要求する。通常 mount との一致条件は同じ表用 H/S を得ること。別の起動で BIOS 情報が得られず IDENTIFY に落ちた場合は H/S が変わり得る。hdprep 自体は IPL や起動ファイルを書かない。
- DA のない 2/3 は通常 mount の bootinfo_part_geom → pc98_disk_default_geom と同じ IDENTIFY の既定 heads/sectors を採る（bootinfo_geom.c、storage/pc98_part.c）。書き手は g_api->ide_get_info(N, &info) で起動時の drive_info[N] を読み、info.heads・info.sectors が各 1〜255、info.phys_sector_size が 512 であることを検査する。ライブ ide_identify の結果はこのキャッシュを更新しない。転送方式・現在 CHS は hdd_geom_info(N) から取る。全 unit で ATA 総数が正、実際の転送方式が LBA28 または有効な現在 CHS であること。既定 CHS のみで転送する装置は拒否。
- 表用 H/S の積を 1 シリンダとする。開始は LBA 1632 以上の最初の境界。上限は mount・format_at が見るキャッシュ総数、ATA 総数、65536×H×S、2^28、転送方式の上限（LBA28 なら 2^28、現在 CHS ならその積）の最小値。表の上限は 8×17 で 4.25 GiB、16×63 で 31.5 GiB、16×255 で約 127.5 GiB。起動用で BIOS 使用時だけ BIOS の C×H×S でも制限する。現行 install_plan.c と同じ切下げ・8 MiB 下限・終了シリンダ 16 bit を検査する。hdprep 用に幾何の出所を明示し、installer の BIOS 必須判定を緩めない。
- LBA 0 末尾 55AA または LBA 1 に使用項目があれば拒否。inst_build_pt と pc98pt_make_os32 で LBA 1 の第 0 項目を同じ H/S で符号化する。既存形式のまま、LBA 0 は保存。対象 N で表を読戻し、通常 mount でも同じ開始・長さに戻ることを検証する。通常 mount は start = scyl × H × S、len = (ecyl + 1) × H × S − start と復号する。表の sector は 0 起点、現在 CHS の転送は ATA 層で 1 起点へ変換する（sys/fs/pc98pt.c、sys/dev/ata/ide_addr.c）。

**PowerMac**　DEFAULT のみ unit 0〜3 の HDD present を数え、0 台は NO_HDD、複数は AMBIGUOUS、1 台はその番号。指定時はその unit のみ。欠番・ATAPI/CD は NO_HDD、他の HDD への振替なし。ATA 検出と IDENTIFY は sys/dev/ata/ide.c、現自動選択は sys/platform/powermac/install_target.c。選択後の IDENTIFY 通信失敗は IO、512 B 以外は SECLEN。
空の盤は LBA 16448 から媒体末尾または 2^28 の手前までを指定容量で制限する。既存の APM は #3 の全長が指定内なら使い、計画で変更する #2・#3 だけを書いて読み戻す。

## 拡張 HDD の問い合わせ（今版）

両機種で内蔵番号 0〜3 は欠番も予約する。拡張は小文字 hd に正規十進の 4〜2147483647 を続ける。積算前に桁あふれを検査する。hd0〜hd3、hd04、符号、接尾辞、上限超過は usage (2)。裸の 4 は両コマンドで usage、32 と 032 は hdprep で容量、format では usage。format の lo0〜lo3 と任意の SECTORS は現行どおり。
両コマンドは引数全体の検証後、拡張名なら sys/include/platform_hd_drive.h のユーザーランド内部契約 `int platform_hd_drive_lookup(int number, HdDriveTarget *out)` を一度呼ぶ。number は拡張番号、out は成功 (0) 時だけ有効で、提供者の装置 ID と hdprep・format の操作能力を保持する。両機種の固定名提供者は対応表が空のスタブで、共有定数 HD_DRIVE_UNSUPPORTED を返す。KAPI 追加は不要。
`hdprep hd4 32` は `hdprep: refused: drive not supported`、`format hd4` は `format: refused: drive not supported` を一度表示して終了値 1。VFS・媒体・確認入力の前に終了し、拡張番号を ATA/loop や DEFAULT に渡さない。
将来の割当はコントローラ・ポートごとに固定し、空きや CD を詰めない。HPT370 の channel/master-slave や SCSI の adapter/target/LUN の対応表とカード実装は将来の対象とする。

## 共通表示と終了値

両提供者は取得元の戻り値をその呼出し境界で hdprep の理由に変換する。OS32_ERR_IO と HDPREP_E_NO_ATA 等の負値を裸で混在させない。共通シェルが各失敗を一度だけ表示する。下表の拒否理由には共通接頭辞 `hdprep: refused: ` を付ける。括弧内の format 相当値は表示の一部で、シェル終了値は右列（userland/shell/shell.h）。

| 条件 | 表示（usage・cancel・INCOMPLETE は全文） | 終了値 |
|---|---|---:|
| 書式不正、範囲外 | usage: hdprep [DRIVE] [MB] | 2 |
| yes 以外 | hdprep: cancelled. Nothing was written. | 2 |
| 不在、非 HDD | no HDD found | 1 |
| 自動選択で複数 | multiple HDDs found; specify a drive | 1 |
| 非対応の番号 | drive not supported | 1 |
| 書込み許可なし | disk write not allowed (-1) | 1 |
| root、別名 mount、別装置が管理場所を使用中、umount が BUSY | device busy (-17) | 1 |
| 表用の BIOS または IDENTIFY 幾何が無効・取得なし | drive geometry unavailable | 1 |
| セクタ長不適合 | sector size must be 512 bytes | 1 |
| 総数なし／アドレス方式不適合 | drive capacity unavailable ／ unsupported addressing mode | 1 |
| 空ディスク条件違反、既存表を利用不能 | disk layout is not usable | 1 |
| 計画が収まらない（切り下げ後に 8 MiB 未満、既存の root より小さい）／終了シリンダ超過 | partition does not fit: … ／ invalid partition or length | 1 |
| 読取・照会の I/O 失敗 | I/O error (-1) | 1 |
| 書込み開始後の失敗（読戻し・検証を含む） | hdprep: INCOMPLETE: hdN: STEP failed | 1 |
| 完了 | hdprep: verified ext2 on hdN at LBA START (LENGTH sectors) | 0 |

STEP は format / partition / verify。

## 実装段と受入

`hdprep_default` と `hdprep_pc98` で省略・明示指定、拒否・取消、選んだ番号と書込み先、整形から通常 mount までの順と失敗表示を確認する。

2 台目を指定した成功は両機種とも未確認 ([台帳](../../tasks/DEFERRED_TESTS.md) の HDPREP-2ND-DRIVE)。
