# TASK_FD144 — 1.44MB フロッピーからの起動

> 上位: [実機の計画](PLAN.md)

> 状態: **受入完了・実機確認待ち (2026-12-31)** — 1.44MB 起動はエミュレータで F1〜F13 合格。HDD 起動後の形式自動選択も fd0・fd1 で合格 (req526〜528)。Ra266 は 1.44MB 対応と見なされ、空のドライブでは形式を替えない事まで確かめた。媒体を入れた確かめは未実施 (§6)。
>
> 発行: PM (Claude Code `claude-opus-5`、2026-09-18) / それまでの状態: **エミュレータで受入完了 (F1〜F13 合格)**。実機は未検証 (§6)

基点: `feat/gui`。正典の関係は [`RA266.md`](../../decisions/realhw/RA266.md) (実機の構成と方針)、
FDD の仕様表は [`../../03_disk.md`](../../03_disk.md) §3-1。

## 0. なぜやるか

**従来の FD は PC-98 標準の 2HD 1232KB (1024B/セクタ) だけだった。**
これは現代の PC では書けない。実機へ運ぶ手段として 1.44MB が欲しい
(ユーザー指示、2026-09-18)。

**既存の 1232KB を置き換えるのではなく、両方を持つ。** 既定は 2HD のまま。

## 1. 資料が言っていること (読んだ記述のみ)

| 事実 | 出典 |
|---|---|
| DA/UA **`30H〜33H`** = 1.44MB 対応両用インタフェースのアクセスモード (`90H〜93H` が従来の 1MB I/F) | `docs/hw/PC9800Bible/2-9_ディスク.md` 表 2-34 (ローカルミラー、git 管理外) |
| INT 1Bh の主要機能 (01H〜10H) は 1.44MB でも ○ | 同 §INT 1Bh 機能一覧 |
| `0000:0584h DISK_BOOT` (起動したディスクの DA/UA) に **`30〜33h` = 1.44MB メディア**が載る → **BIOS の想定内** | `../../hw/undocumented/memsys.md` |
| **`I/O 04BEh` = 3モードFD I/F 制御** (Undocumented)。WRITE: bit6,5=ドライブ / bit4=1 でモード変更有効 / bit0=1 で 1.44MB。READ: bit4=1.44MB 可 / bit0=現在のモード | `../../hw/undocumented/io_fdd.md` |
| 1.44MB アクセスは **1MB I/F モードのときだけ**可能 | 同 |
| **リードの前に必ずライトしてドライブを指定する** | 同 (解説) |
| **読んだ値が FFh かどうかで搭載を判断できない** — I/O 00BEh のデコードイメージが 04BEh に出る機種がある | 同 (解説) |

**どの機種から 1.44MB 起動に対応したかは資料に無い。** 「1.44MB FDD 搭載機種」
「1.44MB FD I/F サポート機」という表現だけで、機種名の明示が無い。
転送レートや回転数の明記も無い (grep 済み)。

## 2. エミュレータ側 (NP21/W ai-debug、ソースで確認)

| 事実 | 出典 |
|---|---|
| `boot_fd` は **1.25MB を先に試し、失敗したら 1.44MB を試す**。成功で `MEMB_DISK_BOOT = 0x30 + drv` | `src/bios/bios1b.c` |
| **rpm=1 のとき IPL は `1FE0:0000` に 512 バイトだけ読まれる** (rpm=0 は `1FC0:0000` に 1024 バイト) | `src/bios/bios1b.c` `boot_fd1()` |
| DA/UA `0x30` / `0xB0` が 1.44MB (rpm=1) にマップ済み | `src/bios/bios1b.c` |
| `04BEh` は資料どおり実装済み (`dat & 0x10` で `rpm[(dat>>5)&3] = dat & 1`) | `src/io/fdc.c` `fdc_o4be` / `fdc_i4be` |
| Windows ビルドは `SUPPORT_PC9821` で **常に 1.44 対応 ON** | `win9x/np21vs2010.vcxproj` |
| **1,474,560 バイトちょうどの生イメージ**はサイズ一致で 1.44MB (rpm=1) として認識される | `src/diskimage/fd/fdd_xdf.c` の表 |
| **1.44MB の D88 は `fd_type = 0x21` かつ全セクタの `rpm_flg = 1`** が必要。合わないと `rpmcheck()` が読みを弾く | `src/fdd/d88head.h`、`src/diskimage/fd/fdd_d88.c`、`x11/gtk2/dialog_newdisk.c` |

## 3. 決めたこと

| 決裁 | 内容 |
|---|---|
| 形式 | **生イメージ (`.img`) にする。** D88 はやらない (§5 の残件) |
| 既定 | **2HD 1232KB のまま。** `-g 144` / `-DFD144` / `make fd144` で明示的に選ぶ |
| ルートエントリ数 | **標準の 224 ではなく 192** (§4-1) |
| ソースの持ち方 | **1 本を 2 通りに組む。** 別ファイルへ写さない — 写すと片方だけ直って静かにずれる |
| `04BEh` | 対応が分かるドライブで 1.44MB に入るときと戻すときに使う (§4-5) |

## 4. 実装

### 4-1. ルートエントリを 192 にした理由 (踏みかけた罠)

IPL はルートディレクトリを `0x6000` へ**一括で**読む。標準の 224 エントリだと
**14 セクタ × 512B = 7168B で終端が `0x7C00` = SP にちょうど当たり、
スタックと衝突する。** 192 なら 12 セクタ = 6144B で 2HD と同じ余裕が残る。

エントリ数は BPB で宣言するので、ホスト側のマウントには影響しない。

### 4-2. ジオメトリ

| | 2hd (既定) | 144 |
|---|---|---|
| バイト/セクタ | 1024 | **512** |
| セクタ/トラック | 8 | **18** |
| シリンダ | 77 | **80** |
| 総セクタ | 1232 | **2880** |
| メディアバイト | 0xFE | **0xF0** |
| FAT セクタ数 | 2 | **9** |
| ルート開始 LBA / セクタ数 | 5 / 6 | **19 / 12** |
| データ開始 LBA | 11 | **31** |
| DA/UA | 0x90 | **0x30** |
| INT 1Bh セクタ長コード | 3 | **2** |
| イメージサイズ | 1,261,568 | **1,474,560** |

**値の正典は `tools/mkfat12.py` の `GEOMETRIES`。** アセンブラ側 (`boot/boot_fat.asm`
と `boot/loader_fat_new.asm` の `%ifdef FD144`) は同じ値を持つので、
**片方だけ直さないこと。**

### 4-3. 触ったファイル

| ファイル | 変更 |
|---|---|
| `tools/mkfat12.py` | `GEOMETRIES` と `select_geometry()`、`-g/--geometry`。FAT の容量とルートDir のセクタ境界を検査して fail closed。`-d` (D88) は 144 で**拒否**する (理由つき) |
| `boot/boot_fat.asm` | `%ifdef FD144` でジオメトリ切替。**`read_sector` を `div` に統一** (§4-4)。FAT を `FAT_SECTS` セクタ読むループ化。パディングを `SECT_SZ - 2` に (溢れたら nasm が止める) |
| `boot/loader_fat_new.asm` | 同じ形。`DA_UA` がカーネルへ渡る `boot_drive` になる |
| `build/boot.mk` | `boot_fat144.bin` / `loader_fat144.bin` を `-DFD144` で組む |
| `build/image.mk` | ファイル一覧を `define FDD_IMAGE_ARGS` で 1 か所に。`images/os32_boot144.img` と `make fd144`。**1,474,560 でなければエラーで止める** |
| `sys/dev/block/fdc.h` / `fdc.c` | `fdc_geom_144`、ドライブごとの現在ジオメトリ (`fdc_get_geom` / `fdc_set_media` / `fdc_boot_media`)、04BEh のアクセスモード |
| `sys/dev/block/fat_diskio.c` | LBA→CHS と `GET_SECTOR_COUNT/SIZE` を**ジオメトリ駆動**に (マクロ直読みをやめた) |
| `sys/dev/block/fdc_device.c` | `fdc_register_devices` が fd0・fd1 を各形式で登録し、`fdc_update_device_geometry` が記述子を今の形式に書き直す |
| `sys/platform/pc98/boot.c` | FD の登録前に起動 DA/UA と BIOS の対応ビットを渡す |

### 4-4. `read_sector` を `div` に統一した理由

spt=18 は 2 の冪ではないので、従来のシフト演算 (`and al,07h` / `shr ax,3`) が使えない。
**2HD 側も同じ `div` に寄せた** — 分岐を残すと片方だけ直して静かにずれる。
2HD の IPL には 641 バイトの余裕があるので、数バイトの増加は問題にならない。

結果として**実コードは両方 381 バイト**で、サイズは中立だった。

### 4-5. `04BEh` に触る範囲を絞った

`fdc_set_media()` は 04BEh に書くので、呼ぶのは**対応ビットがあるドライブだけ**。2HD しか無い機種で `04BEh` を書くと、00BEh のデコード
イメージが出る機種では **1MB/640KB I/F の切替に化ける恐れ**があるため。

BIOS 作業域 `0000:05AEh` の bit 0〜3 は順にドライブ 0〜3 の 1.44MB 対応を示す
(出典: `docs/hw/undocumented/memsys.md` の 05AEh)。`pc98_boot_floppy` が保存済みの値を渡す。
1.44MB 起動 (DA/UA の上位が 30h または B0h) なら起動ドライブも対応とする。
それ以外のドライブでは対応ビットが 0 なら 04BEh に書かない。

HDD 起動時は fd0・fd1 とも 2HD で始める。対応ドライブの FAT マウントが
`FR_DISK_ERR` で、FDC が誤りの結果を返していれば、2HD と 1.44MB を切り替えて一度だけ付け直す。
空のドライブは READ DATA が終わらず結果が来ないので、もう 1 つの形式は試さない (起動時にも空の FD を付けようとするので、待ちが倍になる)。
成功時はその形式を保ち、失敗時は元へ戻す (2 回目に結果が来なければそのまま)。`FR_NO_FILESYSTEM` は切り替えない。

**04BEh は読み戻さない** (読みは嘘をつく機種がある)。起動時の形式の指定の結果は画面に出さず、
そのまま起動を続ける。

## 5. 受入 (エミュレータ実測、2026-09-18)

| ID | 条件 | 判定・証拠 |
|---|---|---|
| F1 | IPL が 512B セクタ・18 セクタ/トラックで読める | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F2 | `boot_fat144.bin` が 512 バイトに収まる | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F3 | LOADER.BIN の探索とロード | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F4 | カーネル起動 | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F5 | `boot_drive` が 0x30 として渡る | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F6 | ルートマウント | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F7 | kselftest | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F8 | シェル起動 | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F9 | 読み出しがバイト単位で正しい | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F10 | `04BEh` が効く | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F11 | **ホスト機能が無くても起動する** | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| F12 | `make check` | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |
| **F13** | **2HD (1232KB) の回帰** | **合格** (証拠 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`)) |

### 5-1. ホスト機能への依存 (F11 の内訳)

**起動経路はホスト機能を一切必要としない。** 致命的なのはルートマウントだけで、
それはフロッピー自身。

| 機能 | 無いときの挙動 | 根拠 |
|---|---|---|
| HostDrv (`/host`) | **静かに飛ばす**。`hostdrvfs_detect()` が I/O ポートを見て 0 を返し、`kernel.c` が `if (hostdrvfs_detect())` で囲っているのでマウントを試みない | `sys/dev/hostdrv/hostdrvfs.c`、`sys/platform/pc98/kernel.c` |
| サブマウント (hd0 / cd0 / lo*) | **失敗を無視**。ext2 → iso9660 → fat と試して全部落ちてもループが続く | `sys/platform/pc98/kernel.c` |
| SerialFS | 明示的な `serial` コマンドのときだけ。失敗は `SerialFS mount skipped (%d)` | `userland/shell/rshell.c` |
| Host Services | アプリが呼んだときに `-100` (`HOST_ELINK`)。起動経路は呼ばない | F11 の実測 |

**HostDrv を実際に外した試験は未実施** — ini の `HOSTDRV0` を消す必要があり [D2] の承認対象。

### 5-2. FD のフォント構成

現在の FD / MINIMAL の構成は [08_build.md「起動 FD と MINIMAL」](../../08_build.md#起動-fd-と-minimal) を参照。
フォントの追加・除外と `FONT..NG` の記録は 受入記録 (アーカイブ: `docs/archive/realhw/FD144_ACCEPTANCE_2026-09.md`) に保存した。

## 6. 残件

| 件 | 備考 |
|---|---|
| **実機での検証** | 1.44MB 起動に対応する機種が資料で特定できない。`04BEh` のラッチがカーネル引き継ぎ後も保たれるかも未検証 |
| **D88 形式の 1.44MB** | `fd_type=0x21` + 全セクタ `rpm_flg=1` が必要。`tools/mkd88.py` は 2HD (0x20 / `rpm_flg=0`) しか書かない。**実機へ D88 で渡すなら要る** |
| 書き込みの試験 | 読みは F9 で押さえたが、1.44MB への書き込みは、エミュレータの fd0 で 200,001 バイトを `cp` し、付け直して一致した (req526)。**実機と、エミュレータの fd1 は未確認** |
| HDD 起動からの 1.44MB | 2026-12-30 の pc98emu では 2HD 固定で読めなかった。エミュレータでは、fd0 で 1.44MB と 2HD を入れ替えて付け、fd1 で 1.44MB を付け、中のファイルの cksum が一致した (req526〜528)。実機 Ra266 (ac9e69c) は、空の fd0 が約 4.6 秒で失敗する事だけを見た。媒体を入れた確かめは [FD-TRACK-WRITE](../DEFERRED_TESTS.md) で確認する |
