# hdprep の対象ドライブの指定 (HDPREP-DRIVE)

> 状態: **受入待ち (2026-12-24)** — U35。段 1〜4b は main (9450feb4b)。段 5 は、2 台構成で番号を指定した成功 (両機種) だけが未確認 (台帳 HDPREP-2ND-DRIVE)。

ユーザーの原文 (2026-11-29): 「PC98も仕組み上マスター/スレーブで最大４台接続は出来ると思いますが」「もう少し言えば拡張カードでの扱いも含めたほうが良いと思います。」「拡張カードに関しては口だけ用意してスタブでとりあえず良いですが。」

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

1. 共通の純粋関数 hdprep_parse_args は引数列から int requested と unsigned long mb を返す。sys/include/hdprep_plan_contract.h に HDPREP_DRIVE_DEFAULT = -1 を定義。要求は DEFAULT、内蔵 0〜3、拡張 4〜2147483647 のいずれか。拡張は引数検証直後に専用の問い合わせへ分岐する。解決済み HdprepGeom.drive、HdprepPlan.drive は常に 0〜3。
2. sys/include/platform_install_boot.h の共通機種口に platform_hdprep_select(api, requested, &drive) を置く。platform_hdprep_check(api, drive, &geometry) はこの実番号だけを検査して返す。select は媒体への書込み・表読取り・予約をしない。ユーザーランド内部の口であり KAPI の変更は不要。
3. sys/include/hdprep_plan_contract.h の hdprep_plan(g, mb, out) は実番号を計画にコピーする。sys/include/inst_hdd_contract.h の describe/release は InstTarget.plan.drive で既に選択済みの相手を受け取る。install/cdinst の引数・消去判断・既定先は現状どおり。PowerMac の platform_install_identify/target は共有する選択関数に DEFAULT を渡す。PC-98 の installer は INST_DRIVE のまま（userland/system/inst_hdd.h、sys/platform/pc98/install_target.c）。installer の消去経路を hdprep から呼ばない。
4. 共通シェルは select 成功後、format と同じ ide_write_sectors(drive,0,0,NULL) で HD 書込み許可を照会する。vfs_devname("/") が選択した hdN なら BUSY。dev_mount_count(N) の負値は I/O。管理場所 /hd0 は選択番号にかかわらず固定する。
5. VFS の vfs_devname と checked umount の登録行検索を vfs_register_mount と同じ vfs_prefix_same に揃える（sys/fs/vfs.c）。管理場所の占有は登録行の装置名で判定する。完全一致の sys_is_mounted や親 mount へのパス解決で代用しない。/hd0/ を含め別装置がそこにあれば BUSY。対象の別名 mount が一つでもあれば BUSY。無関係な場所の別装置は外さない。
6. 管理場所が空で対象 mount 数 0、または管理場所が対象で対象 mount 数 1 のとき、媒体検査・計画に進む。後者は外す場所と装置名を示す。共通シェルの確認文に選択済み hdN と書込範囲を示し yes を取る。取消は umount・予約・書込み 0。yes 後に後者だけ sys_umount_checked("/hd0") を実行する。使用中は BUSY、sync 失敗は I/O。管理場所が空で対象 mount 数 0 を再確認してから probe・format_at・区画表更新・通常 mount（元 hdN、先 /hd0）・/hd0/.hdprep の書込／読戻し／削除・finish の順で進む。PC-98 の finish は成功を返す。
7. シングルタスクで checked umount の結果を再照会し、PowerMac は既存予約で範囲と復旧を管理する。

## 機種が引き受ける判定

**PC-98**　DEFAULT→0。N は OS32 の IDE バンク×2＋master(0)/slave(1)。hdd_geom_info(N) は 0〜3 の ATA 情報を DA と独立に取得する（sys/platform/pc98/boot_disk.c、bootinfo_geom.c 以下）。欠番・ATAPI は NO_HDD、指定先を振り替えない。
- 区画表の CHS と ATA 転送方式を別々に決める。0/1 は DA 80h/81h の有効な BIOS C/H/S、BX=512 を従来どおり要求する。通常 mount との一致条件は同じ表用 H/S を得ること。別の起動で BIOS 情報が得られず IDENTIFY に落ちた場合は H/S が変わり得る。hdprep 自体は IPL や起動ファイルを書かない。
- DA のない 2/3 は通常 mount の bootinfo_part_geom → pc98_disk_default_geom と同じ IDENTIFY の既定 heads/sectors を採る（bootinfo_geom.c、storage/ext2_medium_ide.c）。書き手は g_api->ide_get_info(N, &info) で起動時の drive_info[N] を読み、info.heads・info.sectors が各 1〜255、info.phys_sector_size が 512 であることを検査する。ライブ ide_identify の結果はこのキャッシュを更新しない。転送方式・現在 CHS は hdd_geom_info(N) から取る。全 unit で ATA 総数が正、実際の転送方式が LBA28 または有効な現在 CHS であること。既定 CHS のみで転送する装置は拒否。
- 表用 H/S の積を 1 シリンダとする。開始は LBA 1632 以上の最初の境界。上限は mount・format_at が見るキャッシュ総数、ATA 総数、65536×H×S、2^28、転送方式の上限（LBA28 なら 2^28、現在 CHS ならその積）の最小値。表の上限は 8×17 で 4.25 GiB、16×63 で 31.5 GiB、16×255 で約 127.5 GiB。起動用で BIOS 使用時だけ BIOS の C×H×S でも制限する。現行 install_plan.c と同じ切下げ・8 MiB 下限・終了シリンダ 16 bit を検査する。hdprep 用に幾何の出所を明示し、installer の BIOS 必須判定を緩めない。
- LBA 0 末尾 55AA または LBA 1 に使用項目があれば拒否。inst_build_pt と pc98pt_make_os32 で LBA 1 の第 0 項目を同じ H/S で符号化する。既存形式のまま、LBA 0 は保存。対象 N で表・探りを読戻し、通常 mount でも同じ開始・長さに戻ることを検証する。通常 mount は start = scyl × H × S、len = (ecyl + 1) × H × S − start と復号する。表の sector は 0 起点、現在 CHS の転送は ATA 層で 1 起点へ変換する（sys/fs/pc98pt.c、sys/dev/ata/ide_addr.c）。暗黙の format 2/3 は BIOS 幾何がなく NOPART。hdprep は検査済み範囲を ext2_format_at に明示し、区画探索を経ず範囲と転送可否を検査する。

**PowerMac**　DEFAULT のみ unit 0〜3 の HDD present を数え、0 台は NO_HDD、複数は AMBIGUOUS、1 台はその番号。指定時はその unit のみ。欠番・ATAPI/CD は NO_HDD、他の HDD への振替なし。ATA 検出と IDENTIFY は sys/dev/ata/ide.c、現自動選択は sys/platform/powermac/install_target.c。選択後の IDENTIFY 通信失敗は IO、512 B 以外は SECLEN。
マウント検査は物理 unit N に対応する hdN（起動ビューも同じ番号）。新規の長さは min(指定 MiB × 2048, min(容量, 2^28) − 開始 LBA)。既存 APM の root は指定内ならその長さを使う。g.drive、media.raw_unit、p.drive を一致させ、その unit の identity・容量・表 CRC と予約 handle で begin → format_at → APM 更新・rescan → 検証 → commit。開始後の失敗では自身の有効な handle を既存の abort 経路で終了する（同ファイル:24–63,86–123,155–199）。予約不能は BUSY。別 unit の表・view・mount を変更しない。

inspect と inspect_map は LBA 0、空媒体の LBA 1〜63、各 APM entry の read ごとに BUSY と IO を区別する。PowerMac の probe は install_begin であり、BUSY/FULL は予約拒否、I/O は書込み前の I/O 拒否とする。予約成功後、format_at の書込み試行からは INCOMPLETE を返す。PC-98 は probe の最初の書込み試行から INCOMPLETE/probe とする。
提供者は理由と失敗段を返し、既存の機種別エラー表示は共通シェルへ移す。COMMIT が失敗したら同じ handle で ABORT を一度試してからローカルの handle を消す。内部 restore 済みの STALE、復旧 I/O 失敗とも、元の finish 失敗を一度だけ表示して終了値 1。他段の失敗でも後始末が元の段を上書きしない（sys/kern/dev/install_management.c）。

## 拡張 HDD の問い合わせ（今版）

両機種で内蔵番号 0〜3 は欠番も予約する。拡張は小文字 hd に正規十進の 4〜2147483647 を続ける。積算前に桁あふれを検査する。hd0〜hd3、hd04、符号、接尾辞、上限超過は usage (2)。裸の 4 は両コマンドで usage、32 と 032 は hdprep で容量、format では usage。format の lo0〜lo3 と任意の SECTORS は現行どおり。
両コマンドは引数全体の検証後、拡張名なら sys/include/platform_hd_drive.h のユーザーランド内部契約 `int platform_hd_drive_lookup(int number, HdDriveTarget *out)` を一度呼ぶ。number は拡張番号、out は成功 (0) 時だけ有効で、提供者の装置 ID と hdprep・format の操作能力を保持する。両機種の固定名提供者は対応表が空のスタブで、共有定数 HD_DRIVE_UNSUPPORTED を返す。KAPI 追加は不要。
`hdprep hd4 32` は `hdprep: refused: drive not supported`、`format hd4` は `format: refused: drive not supported` を一度表示して終了値 1。VFS・媒体・予約・確認入力の前に終了し、拡張番号を ATA/loop や DEFAULT に渡さない。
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
| root、別名 mount、別装置が管理場所を使用中、umount が BUSY、予約 BUSY/FULL/NOSPC | device busy (-17) or not enough slots or memory for the reservation | 1 |
| 表用の BIOS または IDENTIFY 幾何が無効・取得なし | drive geometry unavailable | 1 |
| セクタ長不適合 | sector size must be 512 bytes | 1 |
| 総数なし／アドレス方式不適合 | drive capacity unavailable ／ unsupported addressing mode | 1 |
| 空ディスク条件違反、既存表を利用不能 | disk layout is not usable | 1 |
| 計画が収まらない（切り下げ後に 8 MiB 未満、既存の root より小さい）／終了シリンダ超過 | partition does not fit: … ／ invalid partition or length | 1 |
| 読取・照会・予約の I/O 失敗 | I/O error (-1) | 1 |
| 書込み開始後の失敗（探り・読戻し・検証・終了を含む） | hdprep: INCOMPLETE: hdN: STEP failed | 1 |
| 完了 | hdprep: verified ext2 on hdN at LBA START (LENGTH sectors) | 0 |

STEP は両機種共通の段名 probe / format / partition / verify / finish。機種固有の幾何・配置は確認画面に出す。許可と BUSY の根拠は docs/manpages/format.1:12–16、docs/decisions/fs/EXT2_MEDIUM_RESOLVE_DESIGN.md。

## 実装段と受入

明示番号を受ける段 4b は main 9450feb。U35 の両機種共通の書式を配るため、tests/infra/ppc_install_media.py の verify は媒体内の format.1・hdprep.1 を docs/manpages/ の原本と照合する。段 5 の両機種受入は未確認。

各段は試験・文書を含む差分（追加＋削除）350 行以内、受入 10 項以内。各段で両提供者をビルド可能にし、公開書式の切替は提供者の準備後に行う。

| 段・担当 | 変更と検査 |
|---|---|
| 1 本線 | 要求値・理由・純粋解析、拡張問い合わせ契約・両機種のスタブ、固定名の選択口・両機種の既定経路を結線。既存シェルはまだ DEFAULT を渡す。ホスト表で省略、0〜3、8/256/131072、032、1 32、4/7/131073、01、lo0、空語、符号、巨大数、逆順、余分な語を検査。 |
| 2 本線 | PC-98 の実番号化と表の幾何。偽 KAPI で 0/1 の BIOS 回帰、2/3 の DA なし成功、H/S 不正、非 512、使用中の表を試験。hd2・hd3 それぞれでキャッシュ既定 H/S、ライブ IDENTIFY H/S、現在 CHS の三組を異ならせ、実際の表符号化と現行 mount の復号を通し、計画 start/len と全 I/O の unit を照合。表にライブ H/S または現在 CHS を使う各変異を RED にする。 |
| 3 PPC | §11（EXT2_MEDIUM_RESOLVE_DESIGN）の起動ビュー hdN＝物理 unit N を前提に、指定・自動選択、表読取りの理由変換、予約終了。2 HDD の明示、自動複数、0 台、ATAPI、root が hd1、各 read の BUSY、begin BUSY/FULL と IO、COMMIT 失敗で handle が残る枝・内部復旧済みの枝を試験。installer の既定選択も回帰確認。 |
| 4a 本線 | VFS の登録行照会・checked umount と末尾 / の回帰（約 50 行）。 |
| 4b 本線 | 両シェルコマンドの結線・表示 約 125 行、両 help/man と EXT2_MEDIUM_RESOLVE_DESIGN §10–11 の format 書式 約 35 行、偽提供者試験・変異 約 160 行、計 約 320 行。実コマンドで DEFAULT→3 と 1→1、容量、全操作の unit を捕捉。 |
| 5 本線・PPC | ext2_format_shell の打鍵と使い捨て像比較を流用。PC-98 は NP21/W 手動受入、PowerMac は mac99 と ppc_ata_guest。機種ごとに独立した ≤350 行の段とする。 |

両機種で既定と 32 の成功、明示 1 32 の確認・表・ext2 読戻し・非対象像の全体一致を確認する。PC-98 の hd1 成功は FD 起動、/hd0 を空け、hd0 を非対象像にする。2/3 は各位置の使い捨て像を明示 umount 後に通常 mount し、書込み計画と復号した開始 LBA・長さの両方を照合。PowerMac は HDD 2 台で省略拒否と明示成功を確認する。
両機種で別装置を /hd0/ に登録し、対象 N が未 mount でも BUSY・umount/予約/媒体書込み 0・両像不変を確認。root、別名 mount、許可なしも書込み 0。対象だけが /hd0 または /hd0/ にある場合は取消で mount 維持、yes なら checked umount 後に成功。解除の BUSY・sync 失敗は probe 前で止まる。
変異は「32 を drive に渡す」「指定を DEFAULT に落とす」「探りを 0 に固定」「mount 数を無視」「管理場所を完全一致に戻す」。PPC は「APM を別 unit に書く」「COMMIT 失敗時の ABORT を省く」を加え、書込先記録・非対象像の全体比較、同じ handle の ABORT 回数（1 回）と復旧成功時の予約再取得でそれぞれ RED を確認する。変更した登録検査を --mutate で実行し、include_layers・link_layers・ppc_common_compile を確認する。

ホストと両製品シェルで hd4、hd12、hd2147483647、hd2147483648、hd04、裸の 4/32、通常の HD/loop を両コマンドで照合する。偽提供者で正しい拡張番号の問い合わせ 1 回、他操作 0。スタブを飛ばして usage を返す変異と、DEFAULT に落とす変異を検出する。
両製品シェルで拒否文言・終了値、書込み前拒否時の媒体不変、途中失敗時の元の段・表示 1 回・非対象像不変を観測する。PC-98 は probe 書込み失敗、PowerMac は unit 1 起動の root 拒否、begin 拒否と format/finish 失敗を区別する。復旧 I/O 失敗時は再取得を合否条件に含めない。
各段の見積もりが 350 行または受入 10 項を超えたら、VFS、シェル書式と拒否、媒体操作、機種別ゲスト受入の契約ごとに分ける。

## ユーザー／PM に諮る点

確認後の自動 umount を将来 format と揃えて廃止するかは別決裁とする。今版は手順 6 を採用する。カードの実装再開と具体的な番号枠の割当は対応機器を決める時点で諮る。

## PM の最終反映 (r3 のレビューの P2・P3)

- **PowerMac の begin の戻り値の写し**: BUSY/FULL・IO のほか、計画・媒体の識別の不一致の INVAL、提供者の不在の NOSYS、失効の STALE を返し得る。EXT2_MEDIUM_RESOLVE_DESIGN §11.2 の変換に揃え、INVAL は `invalid partition or length`、NOSPC は `insufficient space`、NOSYS/STALE は `I/O error (-1)` とし、どれも開始前の拒否で終了値 1。段 3 に INVAL の偽の戻り値の試験を足す (`sys/kern/dev/install_management.c`)。
- **インストーラーとの共有**: PowerMac の `platform_install_identify` は `platform_hdprep_check` に委ね、install・cdinst の release・partition も hdprep の提供者と処理を共有する。hdprep の表示をシェルへ集める時も、媒体の判定と予約は共有のまま、インストーラー自身の拒否の理由と後始末を残す。段 3 で既定の選択に加え、install の inspect の拒否、install・cdinst の予約・区画の失敗を回帰で確かめる (`sys/platform/powermac/install_target.c`、`userland/system/install.c`、`userland/system/cdinst.c`)。
- **拡張 HDD のスタブの置き場**: `format` は共通のコマンドで、PowerMac の常駐シェルは `install_target.c` を FEATURE_IDE で取り込むので、スタブは IDE の有無から独立した機種別のファイルに置き、両機種のシェルのソースの集合に入れる。新しく置くなら段 1 で所有とコンパイルの集合を登録し、段 4b で該当の構成のリンクと `format hd4` を確かめる (`build/ppc-user.mk`、`build/programs.mk`)。
- **段の大きさと割り振り**: 段 3・4b・機種別の 5 は、本文の追加の条件も含めて受入の項目を数え、10 項目か 350 行を超えるなら依頼の前に分ける。旧い format の書式が残る EXT2_MEDIUM_RESOLVE_DESIGN §10–11 と help/man の更新、`src_owner`・`build_sources`、変える登録の検査の sources・mutations を担当の段に割り振る。通常の `format 2`・`format 3` の暗黙の入口の NOPART も、通常の mount と対で回帰を確かめる。

## 段 3 の実装で設計者が決めたこと

- begin の INVAL には専用の HDPREP_E_INVAL を使い、媒体の計画不一致を終了シリンダ超過と区別する。
- installer は inspect の読取り BUSY を “the installation disk is busy” (-17) とし、マウント確認での拒否と区別する。

## 段 3 の取り込みで PM が決めたこと

- PC-98 と共通の ATA PIO は 1 セクタ 256 ワードを転送し、対象の PowerMac の ATA HDD は 512 B 論理セクタを使う。非 512 B の HDD は起動時の IDENTIFY (word 106) で IDE_ERR_RANGE として raw disk に登録せず、明示選択は NO_HDD とする。提供者の SECLEN 分岐は、成功した IDENTIFY が返す値の検査として残す。
