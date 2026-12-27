# PowerMac の導入媒体と HDD root

## 1. x86 と起動順を揃える

導入媒体は `pm_root_boot` が同梱の rd0 (ISO9660) を `/` に載せる。ATA の探索と hdN の登録は子の mount の前に行う。HDD 起動は OF のパスから `pm_root_unit` を決め、先に `pm_ide_boot` で物理ディスクを登録して hdN の ext2 を `/` に載せる。いずれも `kernel_mount_children` から root を除き、残りの HDD を子として載せる。

## 2. 共通 FEP と配備

製品は /etc・/tmp・/db を ext2 上に置く。SQLite・FEP の部品、辞書、設定は共通の配備表に従う。

## 3. 共通 ext2 と区画の境目

`platform_ext2_resolve` が hdN と `platform_part_resolve` の返した開始・長さを ext2 に渡す。APM の無番号 mount は最初の Apple_UNIX_SVR2 を選ぶ。ext2 が物理開始を一度加える。詳細は [媒体の解決](../fs/EXT2_MEDIUM_RESOLVE_DESIGN.md)。

## 4. 共通 hdprep

[対象の選択と整形](../fs/HDPREP_DRIVE_DESIGN.md) に従う。新規と既存 APM の配置は `install_target.c` が決める。

## 5. 共通 install と排他

書込み権限と mount を確認し、対象が `/hd0` か `/hdN` にだけ載っていれば承認後に外す。整形 → 必要な表の書込み・検読 → `/hd0` に mount → HFS の書込み・検読 → 展開 → 同期。`cdinst -u` の順と失敗後の扱いは [共通手順](../../design/userland/system/inst_hdd.md) に従う。

## 6. 起動資材と受入

BOOT.HFS は 512 バイト単位の区画全体で、先頭に APM を含まない。
区画長はこのファイル長を 512 で割った値。OF で開く二つのファイルは
区画直下の `\LOADER.ELF` と `\PRODUCT.ELF`。ローダは一つの製品 PT_LOAD を
claim し、その中の先頭 + 256 に 296 バイトの引渡しを置く。
導入時に記入するローダの `pm_loader_plan` と製品の `pm_expected_plan` は
BE32 の起動区画番号、root 区画番号、root 開始 sector、root 長、root 型（3 = Apple_UNIX_SVR2）の順。
配布時は両方ともゼロで、導入前のテンプレートを直接起動すると停止する。

[HDD 導入と初回起動](PPC_HDD_INSTALL_DESIGN.md) に従い、HDD だけから製品が起動し、root を二重に載せず、導入済みの設定が読めることを確かめる。
