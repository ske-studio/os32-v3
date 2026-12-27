# userland/system/inst_hdd.c — 設計
> 状態: **現行 (2026-12-27)**

`userland/system/inst_hdd.c` は `install` と `cdinst` の確認と HDD の準備を共有する。
機種別の配置は `platform_install_layout.h`、起動域の入口は `sys/include/platform_install_boot.h` にある。

## 順序 (両インストーラ共通)

1. `inst_hdd_check` で対象と区画、使用状況を調べる。PC-98 は hd0、PowerMac は唯一の HDD を選び、以後は `plan.drive` を使う。起動資材と容量も確認する。
2. `inst_hdd_describe` で計画を示し、`y` を待つ。表の置換にはさらに `ERASE` を求める。
3. `inst_hdd_release` で対象を外す。`inst_hdd_prepare` が `ext2_format_at` で計画範囲を整形し、新規・置換なら `platform_hdprep_partition` で表を書いて読み戻す。作り直しでは表を残す。いずれも `/hd0` に載せる。
4. `platform_install_directory_boot` または `platform_install_package_boot` で起動域を書いて読み戻す。PC-98 はローダ (LBA 2〜17) の後に BIOS 幾何を入れた IPL (LBA 0)、PowerMac は HFS 全域。
5. ファイルを配置し `vfs_sync`。`cdinst -u` は最小構成と設定を先に置き、起動域を書いて同期してから `/hd0/usr` に別区画を載せ、残りを展開して再度同期する。

## マウントの検査

root、複数の mount、別の装置が `/hd0` を使っている場合は断る。対象が `/hd0` か `/hdN` の一方にだけ載っていればその場所を表示し、承認後に `sys_umount_checked` で外す。`dev_mount_count` が 0 にならなければ進まない。解除時は同期し得るため失敗時の表示は `Nothing was erased or formatted`。

## 区画表の置換と中断

`ERASE` は承認の入力。表を先に消さない。整形中に止まれば元の表が残り、置換の承認を取り直す。表の書込み中に止まって表が使えなければ再び置換する。表が完成していれば次は作り直しになる。書込み後の失敗は `INCOMPLETE` と理由を一度表示する。起動域の失敗は機種側が表示する。`-u` で最小構成の同期が済んだ後は再試行の案内を出す。

- `y` の後に `Type ERASE:` へ 1 行。`ERASE` (大文字 5 文字の完全一致) + 行末 (CR・LF・CRLF) だけが通る。
  空行・小文字・前後の空白・制御文字 (NUL・BS) を含む行・ESC・15 文字を超える行は `Not erased. Nothing was written.`。

## 鍵の読み方

- `inst_hdd_getkey`: kbd → serial の順に読み、0 以上はすべて入力 (受けた NUL = 0 も入力、入力なしは -1)。CR の直後の LF は
  同じ行末として捨てる (もう届いていても後から届いても)。cdinst の `[0-3]`・`y/N`、install の `y/N`、ERASE の行が同じ読み手を使う。
- `y` の後の最初の行末 1 つは `y` の行末として読み捨てる (ERASE の行の `skip_eol`)。2 つめの行末は空行 = 取り消し。
  cdinst の `[0-3]` の直後の `y/N` も同じ規則 (`inst_hdd_getkey_after_key`)。行末以外 (字・NUL・ESC) が先なら何も捨てない。

## PowerMac の導入媒体と完了条件

ディレクトリ導入は媒体起動時の `/` から製品ファイルを取り、`/cd0` から
`BOOT.HFS` と `PLAN.BIN` を読む。パッケージ導入では同じ組を `BOOT.PKG` から、
製品ファイルを選択したパッケージから読む。PowerMac の荷物は
PC-98 と同じ計画から作り、HDD 用の [起動ロゴ](../../../decisions/ppc/PPC_SPLASH_DESIGN.md#4-絵)
`/boot/splash.osri` を必ず収める。HDD 起動時は初期化を含めて表示から 8 秒まで見せ、Esc で打ち切れる。RAM root には絵を入れず待たない。マニュアルは NORMAL に収める。
確認前に HFS 全体を検査する。書込み時はローダと製品 ELF の両方に同じ区画番号と範囲をビッグエンディアンで記入し、全セクタを読み戻す。詳細は [PowerMac の HDD 導入](../../../decisions/ppc/PPC_HDD_INSTALL_DESIGN.md)。
