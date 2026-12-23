# 記憶装置 HAL の分離　第一波 E

> 名前の注 (2026-12-23): cd.mod は atapi.mod に、sys/dev/ata/cd_body.c は atapi_body.c に、cd_imports.def は atapi_imports.def になり、ISO9660 は常駐に移った ([USB_PARTS_DESIGN](../usb/USB_PARTS_DESIGN.md) の段 C1)。下は当時の名前のまま。

確定 2026-12-03、往復 3 回 (sol)。ユーザー決定は案 A。ライブ IDENTIFY が成功したら従来どおり転送の幾何を更新する。

- PM 判断・取り込み 2。生 CD の公開戻り値を保ち、ISO の読取りだけで提供者のエラーを変換する。Device を持つ CD・LAN の private ABI を更新し、通常版と R1 を再梱包する。旧世代は entry 前に拒否し、公開 KAPI 版は保つ。
- PM 判断・取り込み 3。公開 hdN の通常読取りは -9、旧 IDE 入口と物理親は -4 を保つ。件数 0 の入口ごとの差も維持する。

基準は main 60a0f74d4。第二波で以下の三段を順に取り込む。各段で両機種を組める状態にする。
完了の基準は、対象装置が Device の操作を提供し、共通の登録・転送に装置固有参照が 0、対象 FS・公開 IDE 入口・PowerMac の区画と導入から低水準ドライバへの直接呼出しが 0、下記の振る舞い試験が通ること。PLAN §4 の V86 音、時計等の固定名の口、PowerMac の音は対象外。

POLICY_DEV §1 の統合判断。両機種とも ATA と VFS が既存で、共用するのは物理 Device の転送・照会と予約管理。ARCH_COMPAT_CONTRACT §9 の PC-98 区画表／IPL と APM／HFS の物理差は機種側に置き、既定の ext2 root・導入計画に合わせる。同契約の AC-KAPI-1 に従い、公開名・意味・振る舞いと各機種の既存 ABI を保つ。明示番号を両シェルで指定した結果・拒否理由・終了値は docs/decisions/fs/HDPREP_DRIVE_DESIGN.md の段4b・5で照合する。完了時は FAT の HDD 幾何・present と ext2 の範囲照会、PC-98 の boot_disk_ops が通常 mount と HDPREP/KAPI に返す ATA 幾何・転送方式、起動時の APM 読取りも物理 Device 経由とする。

## 実物の確認

| 対象 | 根拠と設計に効く点 |
|---|---|
| 登録と初期化 | sys/dev/base/dev.c が FDC の記述子・転送・幾何・登録を持つ。:106–173 は IDE の記述子・登録も持つ。sys/platform/pc98/boot.c に媒体設定→登録→loop の順序がある。 |
| 転送 | sys/hal/block/dev.h に CHS、符号付き LBA、u32 読取、媒体照会が既存。sys/dev/base/dev.c は u32 読取を優先し、CHS は sector 1 起点。:254–275 は install の予約を確認してから装置へ渡す。 |
| FAT | sys/fs/fat/fatfs_vfs_read_cache.inc は読取り開始時の FDC 世代を保存。sys/dev/block/fat_diskio.c ではトラック読取・時間・幾何・書込保護を一緒に扱う。 |
| 食い違い① | 「fdc_* 13 種」は直接呼出しの数と一致しない。上記 diskio の実行式で異なる関数は track_init、track_slot、track_init_sector、sector_slot、read_sectors、read_sector_geom、media_gen、track_invalidate、track_read、get_geom、write_sector の 11 種（各 fdc_ 接頭辞）。fdc_init はコメント。 |
| 食い違い② | ISO の atapi_media_gen 直呼びは既に提供者 sys/dev/ata/cd_body.c にある。sys/fs/isofs/iso9660.h はコメント。残りは iso9660.c と iso9660_media.c の容量・誤り・世代・再試行の分岐。 |
| loop | sys/fs/vfs.c で sync 失敗時だけ backing FD の失効を照会。sys/dev/block/loop_dev.c が FD を返す。世代変更一般と区別する必要がある。 |
| 公開 IDE | sdk/kapi.json:446–475,558–571,1228–1232 → sys/dev/ide/device_ide.c → ATA。単発と複数の処理、予約は sys/dev/ata/ide_request.inc。書込許可照会は cnt=0,buf=NULL で許可を先に見る。 |
| 生媒体と区画 | sys/platform/powermac/partition_view.c は hdN を区画として登録し開始 LBA を足す。install_backend.c は物理 unit、ライブ識別、表の保存・検証、flush を使う。PC-98 の区画読取は sys/platform/pc98/storage/ext2_medium_ide.c。 |

## 取り込み 1　PC-98 の登録と FAT の転送

- 共通の dev_init は登録表の初期化だけを行う。PC-98 の boot.c で直後に新設の FDC 提供者を呼び、fd0、fd1、loop の順を守る。PowerMac は現行の loop_boot.c で loop を直接登録する。ここに dev_init を足すと登録表を消すので既存順を保つ。
- sys/dev/block/fdc_device.c（新設、移設主体約 150 行）に二台の記述子と diskio のトラック処理を置く。DMA 領域・トラックキャッシュは現在と同じ個数。Device の bus_id でドライブを選び、通常の Device 読書は従来の CHS callback とその戻り値を維持する。FatFs の読取りだけ新設 ioctl DEV_BLOCK_READ_AHEAD（引数は {u32 lba,count; void *dst;}、0 成功）で要求全体をトラック処理に渡す。初期化前の通常読取は最初から CHS 一回／sector、先読み・キャッシュ準備は 0 回。FatFs の最初の初期化で既存 slot を一度結線し、各初期化で無効化、最初の読取りで fill。選択変更は NOINIT、次の初期化で保護状態も解除。書込みは共通の CHS 経路を使い、保護の既存値には提供者と diskio が共有する中立名を付ける。通常利用者への数値を保つ。
- fdc.c の媒体設定成功時と登録直前に同じ幾何更新を使う。fdc_media_gen を記述子の media_check で返す。FatFs の初期化時だけ ioctl の新設命令 DEV_BLOCK_RESET_READ_CACHE を呼び、従来のトラック無効化を行う。その他の装置では任意の操作。
- fat_diskio.c（約 110 行を移す）は選択時に fdN を記録し初期化時に解決、未登録は STA_NOINIT。LBA の読書、現在の sect_size/total_sects を使い、保護時の STA_PROTECT と RES_WRPRT、未初期化の RES_NOTRDY を維持。HDD の SASI 換算は同ファイル:221–245,290–313 に残す。
- FAT ファイルキャッシュは mount に対応する fdN の dev_media_check を毎回読取り前に呼ぶ。失敗時はキャッシュを捨て読取エラー。成功時の世代差だけで全 slot を無効化する。読取中に世代が変われば次回に反映する。
- IDE 記述子と dev_register_hdd の実体も sys/dev/ata/ide_device.c（新設、約 80 行移動）へ。登録表、名前検索、CHS 換算と管理転送を sys/hal/block/dev.c に移す。新設ファイルと旧パスの除去は同段で common.mk・order.mk・ownership.mk と両像のオブジェクト集合に反映する。共有一覧の取り込みは PM。
- 境界（新設）は次の通り。登録失敗は起動側に返す。二台目の失敗は一台目を unregister して -1。pc98_boot_dev_fs は void のまま、登録結果を既存の NG 表示に含め、FDC の失敗を記録して loop・FS・他媒体の起動を続ける。dev.h の dev_register_hdd 宣言も ATA 提供者契約へ移す。

```c
int fdc_register_devices(void);  /* 0 成功、-1 登録失敗 */
```

## 取り込み 2　媒体の寿命と ISO・loop

- sys/dev/block/loop_dev.c に既存 Device.ioctl の照会 DEV_BLOCK_BACKING_STALE（新設）を実装。現在の backing FD が失効している場合のみ 1、健全なら 0。VFS は対象 mount の登録名で Device を引き、sync が負かつ照会が 1 の時だけ従来の警告と破棄を行う。照会なし・検索不能・照会失敗は元の sync エラーを返し mount を維持。通常の busy/root の先行判定も残す。
- ISO の世代には「キャッシュだけ古い」と「開いている FD も古い」の二つがある。dev.h に任意の属性を末尾追加（新設）。ATAPI 提供者だけが前者を指定。固定媒体の既定は従来通り generation=0。netcd の STALE/HOSTDOWN の区別と旧 FD の永久失効を保持する。
- iso9660.c と iso9660_media.c は共通の ISO セクタ読取ヘルパーを使い、sect_size による換算・桁あふれを一か所で確認。既知容量の場合は終端超過を拒否。ATAPI は起動時の容量取得の成否にかかわらず capacity_unverified=1 とし、私的戻り値は cd_body.c で IO に変換する。既知容量を信用できるかは提供者が決める。iso9660.h の先読み上限は現値を ISO 側のバッファ上限として定義する。
- 世代の用途は FD 世代を返す時と読取再試行を決める時の双方で使用。ATAPI のリセット時はキャッシュを落とし再試行は従来の一回、netcd の媒体差替えは PVD 再取得。明示 refresh の前後で世代が違えば STALE。

```c
/* 新設、Device 末尾。未指定の既存初期化子は両方 0 */
unsigned cache_generation_only : 1;
unsigned capacity_unverified : 1;
```

CD 部品の対は段1・2・3で毎回更新する。段1は登録宣言の移動だけでも、生成器が dev.h の全文をハッシュするため値が変わる。段2は cd_body.c 内蔵の Device の大きさ、段3は末尾の操作が変わる。各段の dev.h 変更後に tools/prototypes/cd_imports.def:3–8 の契約入力から tools/gen_sqlite_imports.py で import metadata とロード側の期待値を再生成する。生成された ABI ハッシュを直前の段の値と比較し、差を確認する。通常像と R1 各々の vmkernel を指定して cd.mod を再生成する（build/cd-module.mk）。両対のロード・登録・CD 読取を確認し、旧世代を混ぜると module_image.c の照合で entry 実行前に拒否されること、同世代の別像も pair CRC で拒否されることを試す。PowerMac の組込み cd_body も各段で再リンクする。前景一つでも古い部品から末尾を読めるため必要。

## 取り込み 3　物理 HDD・PowerMac の導入・旧 IDE KAPI

物理 unit の記述子は ATA 提供者が検出成功時に所有し、欠番は空のまま。PC-98 はこの記述子を hdN として公開する。PowerMac の hdN は既存の区画 view のまま、親への参照を持つ。物理 unit の lookup は公開名・登録順に依存しない。新しいコントローラや番号割当は増やさない。

```c
/* 新設のカーネル内部契約。unit 0..3 の欠番は NULL */
Device *dev_raw_disk(unsigned unit);
int dev_bind_raw_disk(unsigned unit, Device *dev); /* 0 成功、重複/範囲外 -1 */
```

### 転送の境界

単位は物理親の 512 B 転送 LBA。sys/kern/dev/install_management.c の handled が分岐を所有する。既存の管理判定を一度だけ実行する。前景一つでも format の途中失敗から同じ予約の復旧へ入るため、非管理操作の入口が必要になる。

| 発行元 | 呼出し列・検証・完了 |
|---|---|
| 公開 raw | dev_blk_* → 親と unit を同定（physical=lba）→ install_raw_io。handled=1 は管理側の結果で完了。0 は install_transfer_allowed の後に親 callback、最後に install_complete。許可範囲外は通常 Device では STALE。管理媒体なしは直接親へ。 |
| 通常 view | dev_blk_* → resolve で current・相対範囲を確認し、通常経路用の書込判定結果を返し、 first+offset を一回算出（書込方向は呼出し側から渡す）。install_view_io に physical を渡す。handled=0 は許可範囲を確認し、通常書込みで ordinary_rc が非零なら pin を解放してその値を返す。それ以外は**同じ physical と物理親**を非管理転送へ渡し complete。元の view callback に相対／絶対 LBA を再投入しない。 |
| 予約済み raw/view | 通常 view の writable を使わず、所有者・権限・世代・範囲を既存の管理側で検証。handled=1 の内部で admit → transfer → install_medium.read/write → 親の非管理操作。view は上で算出済みの physical を渡す。失敗・復旧は現行管理側で complete と状態遷移を行う。 |
| 表退避・復旧・flush | 管理者の inspect／restore → install_backend → unit の物理親 → 下表の照会／非管理転送。表 LBA は最初から絶対。公開 dev_blk_*・install_admit を再度呼ばない。 |

resolve の宣言は sys/include/install_medium.h と PowerMac の install_backend.h を揃える。新しい形は以下。戻り値は 1 が解決成功、0 が対象外、負がエラー。ordinary_rc は提供者が設定する通常転送用の結果。PowerMac view は書込みかつ writable=0 なら IDE_ERR_RANGE、それ以外は 0 を格納する。予約側へ進めるよう resolve 自体は成功を返す。共通 HAL は提供者の値をそのまま返せる。

```c
int (*resolve)(struct _Device *dev, u32 lba, u32 count, int writing,
               u32 *unit, u32 *physical, u32 *generation,
               struct _Device **parent, int *ordinary_rc);
```

partition_view.c の実装と install_backend.c の登録、install_replace の management.c の代役を一緒に更新。dev.c は実際の方向を渡し、通常書込み時だけ ordinary_rc を使う。install_management.c の install_sync_pin (:481) は照会として 0、install_dirty_begin (:659) は 1、install_dirty_transfer (:701) は src の有無を渡す。この三者は従来どおり unit・physical・generation で予約を扱い、通常転送用の出力で判定しない。出力は呼出しの間だけ保持する。

物理親は blk_read_u32 と末尾新設の blk_write_u32(Device *,u32,int,const void *) を提供し、旧 signed callback は範囲確認後のみ使う。親 callback は ide_request 相当の非管理処理を使う。予約済み単発の読取りは従来の ide_install_read と同じ単発操作。install_backend の変換（BUSY、IO、INVAL 等）と original handle の後始末は既存の担当に残す。

### 両枝で共有する物理親の ioctl（新設）

dev.h の int ioctl(Device *,int,void *) を使う。命令と引数の宣言は本線の内部契約ヘッダで一元化。公開 IDE 固有型を必要とする命令は互換アダプタ用。通常の FAT は geometry の中立型だけを読む。

| 命令 | 引数型・内容 | 戻り値 |
|---|---|---|
| DEV_BLOCK_GEOMETRY | struct platform_disk_geometry * 出力（起動時） | 0 または旧 get_info エラー |
| DEV_BLOCK_INFO | IdeInfo * 出力（キャッシュ） | ide_get_info の値 |
| DEV_BLOCK_IDENTIFY | struct dev_identify *（新設、IdeInfo info と char serial[IDE_SERIAL_LEN]） | ライブ IDENTIFY の値。成功時のみ結果を使用 |
| DEV_BLOCK_RANGE | struct dev_range *（新設、u32 lba,count） | 有効 1、無効 0。未対応・照会不能は呼出し側で無効扱い |
| DEV_BLOCK_FLUSH | NULL | 0 または元の ATA エラー |
| DEV_BLOCK_READ_ONE / DEV_BLOCK_WRITE_ONE | struct dev_one *（新設、u32 lba、void *dst、const void *src の該当側） | ide_read_one / ide_write_one 相当の値。非管理操作。必要な予約判定を済ませた通常単発、管理内部の単発 read が親に発行 |

旧 KAPI アダプタは drive を現行どおりマスクし、管理媒体ありなら unit で install_raw_io を先に実行。handled=1（予約拒否・管理済み転送を含む）は返値をそのまま返す。handled=0 で許可外なら complete → IDE_ERR_RANGE。通常 Device の STALE を一律変換しない。許可後は欠番なら IDE_ERR_NO_DRIVE、単発は ONE、複数は count=1 でも blk_*_u32。各出口で通常の pin を一度解放。幾何未確定は単発 NO_DRIVE、複数 RANGE。アドレス超過は RANGE、PIO 失敗は元の ATA 値。u32 count の int 表現域超過は許可・欠番確認後、複数の ATA 範囲超過として拒否。ホストで読書の各入口と旧期待値、拒否時の媒体コマンド 0 件、PIO 故障時の実行回数を照合する。

- KAPI 公開名・型・番号・ABI は維持。sys/dev/ide/device_ide.c の旧入口を段3で切り替える。init はコントローラ検出と物理登録、present は物理表、identify と get_info は上記の別命令、読書は物理 Device。既存 IDE の drive マスクと戻り値を旧入口で再現する。PC-98 boot.c と PowerMac ide_boot.c は同じ検出→物理表更新を一度行い、前者はその後 hdN を公開、後者はその後 install と APM/view を結線する。再検出では固定の記述子を再利用し消えた unit の raw binding と PC-98 の公開名を解除。present・raw lookup・公開名の重複を欠番→出現→消失で照合する。公開ライブ identify は欠番にもプローブする現行動作を保つため、検出用の固定 unit 記述子で発行し、成功だけでは present を変更しない。
- sdk/kapi.json の公開仕様・wrapper 本体は現状で切替可能なため変更不要。権限拒否→ゼロ件成功→ユーザーバッファ検証→媒体アクセスの順を維持する。別領域との生成の競合はない。
- 本線は共通契約・PC-98 と KAPI、os32powerpc は install_backend.c・partition_view.c・起動時の親登録と PowerMac の受入を担当。境界の宣言を先にレビューし、両方の結線を一緒に取り込む。

段3で fatfs_vfs.c・fat_diskio.c の present/geometry と ext2_medium_ide.c の範囲を物理表・上表の命令に結ぶ。PowerMac の pm_root_select（sys/platform/powermac/ide_boot.c）は物理親の INFO で phys_sector_size が 512 B と確認し、total_sectors を区画登録に渡す。apm.c の DDR・APM・superblock 読取りも新設の公開 raw 単発入口 dev_raw_read_one(unsigned unit,u32 lba,void *dst) から行う。旧単発 read と管理判定を共用し、通常分岐では親の READ_ONE を選ぶ。通常の dev_blk_* は count=1 でも複数用 callback を選ぶ。APM の解釈は PowerMac に残す。install_backend.c の format_device は容量を確認して dev_raw_disk(unit) を返し、private raw 配列と raw_read/raw_write を廃止する。ext2 の range_ok は同じ親の DEV_BLOCK_RANGE に結ぶ。partition_view.c の view_read/view_write とその登録を廃止し、公開 view の転送を上記の resolve・親転送に一本化する。

sys/platform/pc98/boot_disk.c は BIOS DA の割当てを維持する。default_geom は物理親の INFO の既定 H/S、report_ata と fill_ata は新設 ioctl DEV_BLOCK_ATA_GEOM（出力 struct dev_ata_geom、既定・現在の C/H/S、w49、w53、総数、選択済み addr_mode。成功 0、失敗時は従来の未取得扱い）を使う。PM 決定 A（2026-12-03）。ATA 提供者は起動時の IdeInfo・present と、unit ごとの転送用 IdeGeom を別に持つ。ライブ IDENTIFY は成功時に drive_geom を更新し、失敗時は直前の値を保持する（sys/dev/ata/ide.c）。INFO と present はいずれでも保持する。以後の単発・複数転送のアドレス選択、RANGE、report_ata と fill_ata は転送用の値を使い、fill_ata の present 条件も維持する。単一媒体でも区画表の幾何と実転送の方式は別に必要。段3の偽媒体では hd0/1 の BIOS 表用 H/S と hd2/3 の DA なしを試し、各 hd2/3 でキャッシュ既定・ライブ・現在の三組を異ならせる。通常 mount の復号と表の符号化で start/len、全 I/O の unit と現在 CHS／LBA28 の転送選択を照合。ライブまたは現在の H/S を表に使う各変異を RED にする。同じ unit で照会前→異なる容量・アドレス方式を返す IDENTIFY 成功→IDENTIFY 失敗の順に、毎回 INFO・present・表の既定 H/S が同じことを確認する。境界 LBA の可否、転送方式と ATA 報告は成功直後に新値となり、失敗後も新値を保持する。転送幾何を起動時に固定する変異と失敗時に消す変異を個別に落とす。

## HDPREP-DRIVE と機種別の受入

選択・書込許可・予約・復旧の正典は docs/decisions/fs/HDPREP_DRIVE_DESIGN.md。「32」は容量、明示番号・欠番・書き込む物理 unit の意味を維持する。未着手の HDPREP シェル変更は同票で扱う。段3着手時に両枝の install_target・管理媒体の変更を照合する。

| 操作 | PC-98 | PowerMac |
|---|---|---|
| hdprep の省略と明示 | 従来の既定を維持して省略は 0、明示は指定 unit。BIOS/IDENTIFY と PC-98 区画表 | 誤った物理媒体の選択を避ける既定で、省略は唯一の HDD、複数は指定を要求。明示は同じ番号の物理媒体、DDR/APM |
| format・mount・読戻し | 使い捨て像で指定先を通常 mount し開始・長さ・内容を照合 | 同じシェル手順。hdN の区画先頭と物理 LBA 0 を異なる内容にして両方照合 |
| 拒否と取消 | root・別名 mount・許可なしは書込 0。取消は mount 維持 | 同じ表示・終了値。予約後の失敗は同じ handle で abort、他 unit の像はバイト一致 |
| 拡張名 | hd4 の未対応は既存の固定名照会へ | 同じ照会と拒否。物理 ATA の配列に渡さない |

HDPREP 4a → HAL 段2 の順を PM に推奨。vfs_umount_checked_internal の登録行と末尾 / を引き継ぐ。明示 unit・予約後失敗は HDPREP 段2（PC-98）・3（PPC）の提供者で検査し、段4b で共通シェルの同一引数・同じ拒否理由の文言と終了値、段5 で両ゲストと非対象像を照合する。HAL 段3単独は既存入口と管理 API で受入可能。

## n-1b　既存検査の入力・固定と追加する検査

| 段 | 既存検査で維持・追従するもの | 追加する host 試験と RED にする変異 |
|---|---|---|
| 1 | input_exec_command（FAT が入力、tests/registry.toml:3238–3243）と pc98_loop_mount は tests/fs/pc98_loop_mount.py の旧 dev.c 直指定と fixtures/loop_mount/devices.S の FDC 代役を更新。ext2_format_shell・同 more のビルド入力の旧パスも追従。ppc_common_compile と両像の map で共通オブジェクトから FDC/ATA 参照 0 を確認。 | 2HD・1.44 MB の容量と末尾 CHS、複数 sector の読取回数・内容、ドライブ切替、他経路書込み後のキャッシュ更新、保護時の結果を確認。固定幾何、世代一定、単発への分解を個別に検出。 |
| 2 | pc98_loop_mount の keep_stale_loop / discard_live_loop を新照会の判定へ移す。ppc_netcd・netcd_read_deadline は世代・回復時の利用者動作を維持。input_exec_command の ISO 中断変異は中断経路に残す。 | 同じ世代変化で ATAPI 相当は読直し一回・FD 維持、netcd 相当は旧 FD 失効。未知容量、PVD の読取中の差替え、sync 失敗時の健全・失効・照会不能の三例。世代用途反転・再試行無制限化・無条件破棄を検出。 |
| 3 | ext2_medium_select_host（tests/registry.toml:2917–2922）の単独リンク列（tests/fs/ext2_medium_select_host.py）と fixtures/ext2_medium_select/medium.c の present・geometry・range 代役を物理 lookup・親 ioctl に更新。登録 sources と変異先を追従し、--mutate で HDD と loop の選択、未接続 loop の HDD I/O 0、範囲拒否の既存期待を照合。ppc_ata_guest の ata_read_lba / ata_write_count / ata_owned_raw_error、ext2_format_shell の ppc_fmt_* の変異先を実際の担当関数へ追従。tests/fs/install_replace.py の偽 ATA を親 Device に置換し、install_replace、ppc_hdd_install_{7400,7450,replace,failure,reinstall}、ppc_install_media を回す。hdprep_args/default/pc98、kapi_sync・kapi_abi は契約の回帰。 | 物理 0 と view 0 の読取り、view の境界越え、単発と複数、予約中の raw 拒否・許可範囲、同じ handle の復旧と flush の失敗、許可照会時の転送 0 を検証。親を hdN で引く、二重加算、予約迂回、cached と live の交換で RED。 |

各取り込みの追加受入（前景の偽媒体に操作を記録する）。
- 段1は初期化前 Device→FatFs 初期化→同一 LBA 二回→別ドライブ選択の順に CHS 回数・fill・内容と保護エラー値を検査する。FDC 登録の二台目失敗で登録残り 0 と起動 NG を確認。旧 dev.c を含む build/sources/common.mk の C_COMMON_EXEC を移設に追従させ、PowerMac の像はこの共通集合を使い、FDC を含めずリンク。段1の HAL 担当は通常・R1 それぞれで新しい対を生成し、ロード・登録・読取りを確認する。段1直前の部品と新しい像、および新しい部品と直前の像の混在は entry 前に拒否されることを確認する。
- 段2は起動時に容量取得済みの小 CD を大 CD に交換して旧終端の先を読む。VFS の mountpoint と登録名を異ならせ、健全／失効の loop を逆順に登録する。別名または末尾 / 付きで checked umount し、登録名の取り違え変異を RED にする。通常・R1 の CD 対の照合も同段で実施。
- 段3は tests/support/ppc_fixture.py のソース列と PowerMac 製品一覧の両方に親提供者を追加。両機種で登録順と再検出、FAT 幾何と ext2 の上限、APM 読出先を照合。予約中の view 失敗で復旧を起こし、親に届く物理 LBA 列・退避表の復元内容・公開管理入口の再入 0 回を記録。親を公開口に戻す変異と offset 二重加算を別々に RED にする。段2の cd.mod を段3の像に与える負例も実施。

段3の転送試験は rescan 直後の writable=0 の view で、VIEW の所有者による予約済み書込み成功（親に一回）と通常書込みの RANGE（親に零回）を対にする。writable を予約判定の前に移す変異を落とす。通常 raw 複数入口の count=1、旧単発 read/write、APM 単発、予約側の単発 read と write を別々に発行し、偽親が受けた操作を順に複数用、ONE、READ_ONE、READ_ONE と複数用 write に照合する。幾何未確定時の旧単発・複数の返値も対にする。単発の選択は前景一つでも入口で異なる ATA 処理と返値を保つために必要。

| 取り込み | 契約・提供者・呼出し側の担当と検査 |
|---|---|
| 1 | 本線 HAL 担当は dev.h・共通登録と層検査、装置担当は FDC/ATA 提供者・PC-98 boot と登録失敗試験、FAT 担当は diskio・VFS キャッシュと段1の host/変異。PowerMac 担当は共通集合経由のリンクと loop 起動。 |
| 2 | 本線 HAL/CD 担当は属性・cd_body・通常/R1 のハッシュとロード、FS 担当は ISO・loop・VFS と段2の host/変異。PowerMac 担当は組込み CD と netcd の受入。 |
| 3 | 本線 HAL/ATA 担当は親・ioctl 契約、ATA 提供者、旧 KAPI、通常/R1 の部品照合と単発試験。管理担当は resolve 宣言と管理側利用者・予約試験、PC-98 担当は boot_disk・FAT/ext2 と幾何試験。os32powerpc は resolve 実装、install_backend・view・APM・起動、fixture と段3の PPC 検査。両枝の完了検査は各機種で (1) 提供者の登録と操作の到達を偽媒体で確認、(2) 共通 HAL の装置固有参照 0 をソース・オブジェクトで確認、(3) 対象 FS・公開 IDE 入口・区画・導入からの低水準直呼び 0 を呼出し元別に確認する。両枝は同じ宣言を先に照合し、PM が各段の共有一覧・登録検査と両像のリンク結果をまとめる。 |

各段で tests/registry.toml の sources・mutations と host の明示リンク列を同時に更新し、変更登録は --mutate。src_owner・build_sources・include_layers・link_layers、両機種 make all を最終差分で実行。PC-98 は NP21/W で FD 起動・読書と保護 FD、両機種で HDD 起動・loop mount/umount・CD の読取を確認。導入検査は使い捨て像で行う。
像の概算は既存コード移設主体。32 bit の属性・関数ポインタで Device あたり段2～3計約 8 B、物理参照表 16 B、トラック用データ領域の増分 0。コード増は両カーネル各 1～2 KiB を仮置きし、実装段の map と圧縮 FD の空きで確認する。MINIMAL と kdebug のリンクにも旧位置参照がないことを確認する。

## 未決

ユーザー判断待ち 0 件。推奨は三段を記載順に取り込み、物理媒体と区画の双方を観測できる段3で旧 IDE 入口を切り替えること。実像のリンク、容量、ゲストの受入は実装段で測る。

## r1 レビュー対応

| 指摘 | 直した所 | 採らなかった理由 |
|---|---|---|
| P1-1 旧 IDE 値 | 段3で予約・許可範囲・欠番・単発と複数の順と期待値を固定 | 全件採用 |
| P1-2 予約境界 | 段3の呼出し列表・ioctl 表・復旧の変異 | 全件採用 |
| P2-1 幾何・登録・APM | 段1で登録宣言を移し、段3で物理照会と APM 読取りを結線 | 全件採用 |
| P2-2 FDC の二入口 | 段1で既存 CHS と FatFs 先読みの初期化・切替・失敗時を規定 | 全件採用 |
| P2-3 ATAPI 容量 | 段2の常時属性と小→大交換試験 | 全件採用 |
| P2-4 部品 ABI | 段2・3の private ABI 更新、通常・R1 対のロードと混在拒否 | 全件採用 |
| P2-5 HDPREP | 機種別表、4a との順序、シェル受入の担当段 | 全件採用 |
| P2-6 段別検査 | n-1b の明示入力・登録順・登録名変異と各段の両像リンク | 全件採用 |
| P3-1 統合判断 | 冒頭の互換契約と段1の PowerMac loop 起動経路 | 全件採用 |

## r2 レビュー対応

| 指摘 | 直した所 | 採らなかった理由 |
|---|---|---|
| P1-1 予約中の view | 段3の転送表と resolve で writable の適用を通常書込みに限定。rescan 後の成功・通常拒否と先行判定変異を追加 | 全件採用 |
| P1-2 単発 I/O | ONE の発行条件と APM の公開単発入口を指定。通常 raw、旧単発、管理側の操作を個別に照合 | 全件採用 |
| P2-1 CD ABI | 段2・3で契約ハッシュを再生成し、前段との差、通常/R1 の対と混在拒否を確認 | 全件採用 |
| P2-2 担当と入力 | 段別担当表、段1の input_exec_command と共通ソース集合、resolve の全利用側と代役を記載 | 全件採用 |
| P2-3 幾何 | boot_disk_ops の物理照会と BIOS DA の担当を明記。段3で三組の幾何と両機能の区画位置を照合 | 全件採用 |

## 第3回レビューの指摘と確定稿の対応

| 指摘 | 反映先と受入 |
|---|---|
| P1-1 ライブ IDENTIFY | 段3で PM 決定 A を採用。成功・失敗の前後で起動時 INFO・present と転送幾何・ATA 報告を個別に照合する。 |
| P2-1 CD 部品 | 段1から各段で通常・R1 の対を再生成し、ロード・読取りと直前世代の混在拒否を確認する。 |
| P2-2 HAL と PowerMac | 段3の resolve が通常書込拒否値を渡す。private raw・range hook・view callback・root 幾何を物理親へ移し、提供者登録・共通参照・上位直呼びを両枝で検査する。 |
| P2-3 ext2 の独立検査 | n-1b の段3で ext2_medium_select_host のリンク入力・代役・変異を追従し、HDD と loop を照合する。 |
| P3-1 参照と互換契約 | 段3の PC-98 boot_disk のパスを訂正。冒頭の統合判断を AC-KAPI-1 と HDPREP 段4b・5の両機種受入に結び付けた。 |

## 取り込み 2 の追記

確定設計の「取り込み 2」、本文の段順、n-1b の段 2 とその追加受入を以下に置き換える。

### 段の範囲と実装箇所

1. **生 CD と ISO の戻り値（PM 決定）。** 公開 KAPI の dev_blk_read → dev_blk_read_lba → cd_read は提供者の値を返す。sys/hal/block/dev.h の Device 末尾に cache_generation_only、capacity_unverified（各 unsigned 1 bit）、任意の int (*iso_read_error)(int rc) を追加する。未指定はすべて 0。sys/dev/ata/cd_body.c は両属性を常時 1 に設定する。変換関数は HOSTDOWN・STALE をそのまま、それ以外の読取失敗を VFS_ERR_IO とする。呼ぶのは ISO の共通読取で転送が失敗した時だけ。
2. **通常読取と PVD。** sys/fs/isofs/iso9660.c の iso_read_device を同ディレクトリの iso9660_media.h に宣言し、iso9660_media.c の media_read もこの実体に統合する。既存の input_policy/list_scan.c は iso9660.c を直接取り込み、dev_blk_read_lba の代役内で中断するため、この配置なら同じ経路を試せる。
   - 2048 B を正の sect_size で割り切れること、換算後の開始・末尾 LBA が u32、件数が int に収まることを確認する。既存 HAL が u32／signed callback を選ぶ。容量を信用する装置は転送範囲と PVD の volume の双方を total_sects で制限する。capacity_unverified はこの二つの容量照合だけを省く。PVD の形式・root 範囲検査は全媒体に適用する。
   - ATAPI の起動時 total_sects（空なら 0）は自動 mount 判定に残す。小 CD の mount を解除してから大 CD に交換し、再 mount で新 PVD を取得する。mount 中のキャッシュ専用世代差では PVD を保持する。netcd は media_check が取得した容量、固定媒体は登録容量を使う。iso9660.h は ISO_RA_SECTORS を現値 16 とし、atapi_contract.h への依存を外す。
3. **媒体世代。** iso9660_media.c の resource_check は cache_generation_only の世代差でキャッシュを落とし FD 世代に 0 を返す。その他の世代差または媒体照会の STALE は旧 FD を永久失効させ、次のパスアクセスで PVD を再取得する。HOSTDOWN はキャッシュを落として返す。media_check 未指定の固定媒体は世代 0。
   - 推奨は iso9660.c の既存の再試行単位を保つこと。パス解決・範囲読取はキャッシュ専用世代の変化で各ループ最大 2 試行、連続変化は IO。列挙中の同属性の STALE は IO とし、既に呼んだ列挙 callback を再実行しない。「明示 refresh」は公開済み mount で vfs_resource_prepare が pending 時に呼ぶ既存の内部 hook を指す。旧 FD を失効させ、1 回の呼出しで PVD を 1 回読む。読取前後の世代差では STALE を返し、pending を保持する。未確定の PVD は公開せず、次のパスアクセスで再取得する。初回 mount は全媒体で STALE の時だけ、その mount 内で一度再試行する（iso9660.c）。
4. **checked umount と HDPREP（段順の修正）。** 段 2 は基点の mountpoint 完全一致を受入条件とする。たとえば /media に lo1 を登録したら /media でその行を選ぶ。/media/ は sync 前に NOTFOUND。末尾 / を同一視して登録行を探す変更は HDPREP 4a に残す。段 2 は 4a に先行できる。
   - sys/fs/vfs.c は管理可視性・busy・root の先行判定を保ち、sync が負の時だけ dev_find(mounts[i].dev_name) で対象を引く。dev.h の既存命令列末尾に DEV_BLOCK_BACKING_STALE を追加。ioctl(dev, DEV_BLOCK_BACKING_STALE, NULL) が厳密に 1 の時だけ既存の警告・FD 無効化・破棄へ進む。0、未登録、操作なし、照会失敗では元の sync 値を返し mount を保持する。
   - sys/dev/block/loop_dev.c は self->priv のスロットの現 backing FD を vfs_fd_is_stale で照会する。未接続で失効扱いにしない。他命令は未対応を返す。loop_dev_get_fd は PC-98 の v86_bios_fdd_read.inc に現利用者があり、契約と実体を残す。
5. **部品の世代（PM 決定）。** (当時の形。今は netcd.c は常駐、LAN の部品は e82557.mod と lgy98.mod。) CD と LAN の private ABI を更新する。lan.mod 内の sys/dev/block/netcd.c も静的 Device を resident に登録する。tools/prototypes/lan_imports.def の contracts に sys/hal/block/dev.h を加える。build/lan-module.mk の依存と import 個別の source は既にあり、これだけでは構造体本文はハッシュされない。
   - cd_imports.def は既に dev.h を含む。既存の gen_sqlite_imports.py と build/{cd,lan}-module.mk で各 import metadata と resident の期待値を再生成し、各部品の新ハッシュを段 1 の同部品と比較する。通常・R1 それぞれの vmkernel で CD/LAN を梱包する。公開 KAPI の版・型・番号・戻り値は維持する。PowerMac の組込み CD・netcd は同じ Device 宣言で再リンクする。

### n-1b　実装段の検査と担当

| 担当・入力 | 受入と落とす変異 |
|---|---|
| HAL/CD・ISO の host 偽媒体 | 同じ私的エラーを生の dev_blk_read と ISO の通常／PVD 読取に注入し、生は元値、ISO は IO、変換なしでは元値、STALE/HOSTDOWN は別々に照合する。生側への変換移動・PVD だけの変換漏れを落とす。512/2048 B 換算、件数・末尾の桁あふれ、既知容量超過で転送 0。容量不明での読取を確認する。交換試験は、小 CD で起動時の容量を取得して mount → umount → 大 CD に交換 → 再 mount の順とする。Device の total_sects が小 CD の値のままであること、再 mount が取得した PVD の volume が大 CD の値であること、および旧終端より先に置いたファイルの既知の内容が読めることを照合する。 |
| FS の世代試験 | 同一の世代変化を ATAPI 相当と netcd 相当に注入し、再読回数・キャッシュ内容・旧 FD の結果を照合。両媒体で、最初の PVD 読取中に一度だけ交換し、以後は安定させる。同じ注入を二つの入口で比較する。初回 mount は PVD を計 2 回読んで成功し、新 PVD を公開する。公開済み mount は旧 FD を開いてから pending 経路を通し、最初のパスは PVD 取得 1 回で STALE、pending 維持、未確定 PVD の公開 0 回。次のパスは追加 1 回で新 PVD を取得して成功し、回復後も旧 FD は STALE を返す。連続変化を有限回注入し、余分な試行を回数で検出。世代用途反転、再試行上限除去、列挙の重複通知を検出する。 |
| FS の pc98_loop_mount | tests/support/fixtures/loop_mount と tests/fs/pc98_loop_mount.py を使い、健全・失効の二台を逆順に登録。装置名と異なる mountpoint で完全一致の checked umount を呼び、sync 失敗時の戻り値・警告・mount 残存を照合。未登録・ioctl なし・負の照会、sync 成功／先行拒否で照会 0、末尾 / 不一致で sync 0 も確認。keep_stale_loop／discard_live_loop を新判定に移し、登録名を prefix や別行に替える変異を落とす。 |
| HAL/CD・LAN の部品照合 | 通常・R1 各々で新 CD/LAN をロードし、登録と CD 読取・LAN 側 netcd 登録を対応構成で確認。部品ごとに段 1→段 2、段 2→段 1 の混在は MODULE_ABI_MISMATCH、同世代の通常↔R1 は MODULE_PAIR_MISMATCH、いずれも entry 0 回。module_image.c の別判定を照合する。 |
| 段 3 の LAN 部品照合 | 段 3 で dev.h を変更したら、通常・R1 の各構成で LAN の import metadata と resident の期待値を再生成し、LAN を再梱包する。各段 3 resident が同構成の新 LAN 像をロードでき、同構成の段 2 LAN 像を MODULE_ABI_MISMATCH で拒否すること（entry 0 回）を確認する。 |
| 回帰・両機種 | tests/registry.toml の sources・mutations と host の明示リンク入力を追従。input_exec_command の ex_print_iso は実際の列挙中断を維持。ppc_netcd・netcd_read_deadline で期限・回復・旧 FD を照合する。追加・変更した登録検査は --mutate。最終差分で関連検査、ppc_common_compile、src_owner・build_sources・include_layers・link_layers、両機種 make all、MINIMAL/kdebug リンク、map と圧縮 FD 空きを確認する。両機種の loop と CD のゲスト受入を PM に渡す。 |

本追記は指定基点のソース照合。ビルド・実行・変異は段 2 実装後の受入項目。先行の ABI 調査と検索挙動の記録は /home/hight/os32-tmp/run/hal-blk-2/abi-probe.log と /home/hight/os32-tmp/run/hal-blk-2/checked-lookup.log。

### レビュー指摘への対応

| 指摘 | 対応箇所と判断 |
|---|---|
| P1・生 CD の戻り値 | 指摘なし。項 1・2 と偽媒体試験で生読取の元値と ISO の変換結果を照合する。 |
| P2・小 CD から大 CD への交換 | 項 2 と偽媒体試験に umount・交換・再 mount の順、旧容量の保持、新 PVD と旧終端より先の内容の照合を明記した。 |
| P2・refresh の入口と試行数 | 項 3 と FS の世代試験に既存の pending 経路を明記し、同じ交換注入で初回 mount と公開済み mount の試行数・公開結果・回復後の旧 FD を照合する。 |
| P3・後続段の LAN ABI | 段 3 の受入行に通常・R1 の LAN 再梱包、新像のロード、段 2 像の拒否を追加した。 |
| checked umount | 項 4 の完全一致、sync 失敗後の照会、V86 用関数の維持を継続する。 |
| 列挙中の世代変化 | 項 3 と FS の世代試験で IO 打切りと callback の重複防止を確認する。 |
| 検証範囲 | レビュー時の preflight は既存の vmkernel.lz4 と kernel.map の古さで NG。今回の変更は設計文書のみ。ビルド・変異・ロード・ゲスト受入は実装後に行う。 |
