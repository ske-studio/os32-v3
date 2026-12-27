# 記憶装置 HAL の分離

## PC-98 の登録と FAT の転送

`dev_init` が登録表を初期化し、PC-98 は fd0、fd1、loop の順に登録する。FDC の提供者が媒体の幾何、トラック転送、書込み保護と媒体世代を扱う。FAT の読取りキャッシュは `dev_media_check` で世代を調べ、照会失敗時はキャッシュを捨ててエラーを返す。

## 媒体の寿命と ISO・loop

- sys/dev/block/loop_dev.c の Device.ioctl に照会 DEV_BLOCK_BACKING_STALE を実装。現在の backing FD が失効している場合のみ 1、健全なら 0。VFS は対象 mount の登録名で Device を引き、sync が負かつ照会が 1 の時だけ従来の警告と破棄を行う。照会なし・検索不能・照会失敗は元の sync エラーを返し mount を維持。通常の busy/root の先行判定も残す。
- ISO は dev_media_check が STALE または NOMEDIUM を返すか世代が変わると、その mount の FD を失効させ媒体情報を捨てる。ほかの照会エラーではキャッシュを捨てる。再認識は PVD の読取り前後で世代を照合する。

## 物理 HDD と IDE

両機種とも `ide_detect_devices` が ATA の物理親を unit に結び、`dev_register_hdd` が hdN を登録する。公開側の読取りは符号付き LBA、物理親の複数セクタ転送は `blk_read_u32` と `blk_write_u32` を使う。hdN の LBA は盤頭から数える。

`sys/dev/ide/device_ide.c` は単発の読み書きを親の ioctl に、複数の要求を親の転送口に渡す。`DEV_BLOCK_IDENTIFY` は `ide_identify` で IdeInfo を取得し、`DEV_BLOCK_INFO` はキャッシュを返す。範囲の照会、幾何、flush の対応確認と実行も物理親が受ける。ATA の転送方式、コマンドごとの分割と完了判定は `sys/dev/ata/` が持つ。

## 区画と導入

機種は `platform_part_resolve` と `platform_fat_part` で表を解釈し、ファイルシステムは区画開始を一度加える。[ext2 の媒体解決](EXT2_MEDIUM_RESOLVE_DESIGN.md) と [hdprep](HDPREP_DRIVE_DESIGN.md) は同じ物理 unit を使う。起動域と区画表は [導入手順](../../design/userland/system/inst_hdd.md) に従い物理 LBA で書く。
