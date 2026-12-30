# root-split — 起動の区画と、残りの大きい区画に分ける 設計 r2
> 状態: **現行 (2026-12-25)** — R1 実装済み。R2 は起動区画を確定後に残りを展開する。両機種で入れ直しまで受入済み (req451・453・476)。`cdinst -u` の断りも確かめた (req524、別の装置の断りは PC-98 だけ)。末尾の確定と追記を優先する。

木 next-1223 を読んだだけ (ビルド・実行なし)。印: **[確]** = ソースで確かめた / **[sol]** = sol が関数名で確かめた / **[推]** = 実装の段で確かめる。
大きさは main の build/out と配備の表から数えた。**外部の apps・game は数に入っていない**。

## r1 → r2 の変更

1. 後ろは**普通の mount 1 つ (`/usr`)** にした。df・sys_fs_info・fdisk の使用中の判定に出て、`umount /usr`・`vfs_devname("/usr")` が効く。`,` で並べた prefix はやめ、/db・/home・/data・/test・/tmp は「その mount に結んだ固定の入口」(§3)。
2. `mount --usr DEV` は断らず消さず、隠れる名前を 1 行出して付ける。`ls /` は 2 重に出さない。後ろの 6 つのディレクトリは付ける時にカーネルが揃える (§3・§4)。「先頭に作らない」の約束は削った。
3. hsync は行き先の判定を 1 関数にし、全体・ディレクトリ・ファイル・`--root`・容量で使う。分けてあるのに付いていない時は 1 件も書かず非 0 (§5)。
4. `mount --usr off` は鍵を残す (鍵 `USRSKIP`)。やめる綴りは `mount --usr none` (§4)。
5. GUI に入れるかの判定は shell_loop_run の輪の中、シェルを差し替えた直後の 1 か所 (§4)。
6. 入口の名前 (/usr・/db…) 自体の rename・rm・rmdir は、マウント点と同じに断る (§3)。
7. 起動の順は fsck の段 S3 に合わせた。S3 の前でも、後ろの mount は services_boot の直前に置ける (§4)。
8. 導入は区画を残す入れ直し ([fdisk の段 4](FDISK_DESIGN.md)、実装済み) を使う。R2 はその後。入れ直した機械は `mount --usr DEV` で戻る (§5・§6)。
9. 更新の順は今の hsync のまま。途中で止めて起動できる事を受入に足した。核の .old への自動の戻しは足さない (§6)。
10. `--root` の鍵は hsync に bootjson_get を組み込んで読む。両機種の受入はシェルの知らせと df で見る (PowerMac は boot.log を保存しない [確])。
11. 後ろは [LBA28 の上限 (約 137 GB)](PC98_LARGE_PART_DESIGN.md) まで (ext2-big は GDT を窓 2 枚で読み、大きさに比例する RAM は無い)。64 MiB は受入の実割当で確かめる。
12. 受入に、配備 → 再起動 → CUI・IME・GUI、辞書の fd が開いている時の `fsck /usr` の断り、「後ろだけ付けられない像」を足した。
- 削った: 後ろ専用の fsck の予約の提案、`mount --usr DEV ROOT` (普通の `mount /hd0/usr DEV ext2` で足りる)、汎用の並びの prefix。
- 反論: 0。採否 1 の「並びの prefix」は、決定 (名前は /usr、一覧に出る、umount /usr) を満たす一番小さい形として上の 1 に替えた。

## 0 結論

- **形 A**: 先頭の区画が `/` (起動からシェルまでの全部)。後ろの区画は起動の途中で `/usr` に付け、付かなくても CUI のシェルまで上がる。
- **後ろの置き方 (A2)**: 後ろの区画の根に usr・db・home・data・test・tmp を置き、`/usr` に付けた mount が `/db`・`/home`・`/data`・`/test`・`/tmp` も受け持つ。**パスは今と 1 字も変わらない**。配備の表・パッケージ・外部アプリ・鍵の無い機械・PowerMac の既定は変わらない。
- 分け目はタグでなく**最上位の名前**。先頭に残るのは `/boot /sys /bin /sbin /etc /var` (PowerMac は `/fonts` も)。
- 指定は /etc/system.cfg の鍵 `USRDEV` (例 `"hd0p3"`)。無ければ今までどおり。汎用の fstab は作らない。
- 先頭は **64 MiB** (PM の決定。下限 32)。段は R1 約 425 行 + 検査 180、R2 約 160 行 + 検査 70。

## 1 起動からシェルまでに開くファイル

| 順 | 関数 (PC-98) | 開く物 | タグ | 区 |
|---|---|---|---|---|
| 1 | boot/loader_hdd.asm → boot_main | /boot/vmkernel.lz4 | core | 前 |
| 2 | kernel.c vfs_mount("/")・machcfg_load_root、kernel_boot_memory.inc (legacy_init・kdebug_load・atapi_module_load・kcg_module_load・unicode_file_load・kernel_boot_e82557) | /etc/machine.cfg・system.cfg・netcd.cfg、/boot/v86.mod・kdebug.bin・hwdev.mod・atapi.mod・kcg.mod・e82557.mod、/sys/unicode.bin | core | 前 |
| 3 | kernel.c fm_module_load・pcm86_module_load・pcm_module_load・lgy98_boot・pc98_usb_boot | /boot/fm.mod・pcm86.mod・pcm.mod・lgy98.mod、usb.mod・ohci.mod・ehci.mod (検出時)・xgip.mod・usbkbd.mod・usbstor.mod・usbmouse.mod・hidpad.mod | core・programs | 前 |
| 4 | sqlite_engine.c services_boot → fep_boot.c fep_boot_start | /boot/sqlite.mod・fep.mod、/etc/settings.db・fep_user.db / **/db/fep_m.db** | core / data | 前 / **後** |
| 5 | boot_splash、trident・cirrus・geforce_module_load、shlib_init、bootlog_save | /boot/*.osri・trident.mod・cirrus.mod・geforce.mod、/sys/lib/libos32gui.shlib、/var/log/boot.log (書く。別名込みで最大 3 本 [sol]) | 混在 | 前 |
| 6 | shell_loop.c shell_loop_run → userland/shell/ui.c shell_run | /sys/shell.bin か /bin/gshell.bin、/etc/profile、$HOME/.profile・.sh_history (HOME=/、16 件 [sol]) | core・gui | 前 |

- PowerMac [確]: カーネルは OF が #2 Apple_HFS から読む。root_boot.c (`/`・kdebug_load) → machcfg_load_root → gem_boot (/boot/gem.mod) → pm_ide_boot・pm_cd_boot (atapi.mod) → console_text.c (/sys/unicode.bin・/fonts/shino16.kcg) → boot_splash_begin → usb_load.c (usb・ohci・xgip・usbkbd・usbstor・usbmouse・hidpad、EHCI の検出時は ehci。xgip と hidpad は programs、ほかは core) → snd_boot.c (awacs.mod) → services_boot → shell_loop_run。
- 後ろに在るのは /db の辞書だけ。先頭に /db が無ければ `vfs_stat` は NOTFOUND (ext2_dir.c ext2_lookup [sol]) で、services_boot は辞書なしの SQLITE_ONLY で進む [確]。GUI は /usr/share/fonts (後) が要るので CUI に落とす (§4)。

| 置き場 | 今の大きさ | 内訳 |
|---|---|---|
| 先頭 | 約 5.6 MiB | /boot 2.0 (25 本)、/bin 2.7、/sys 0.7、/sbin 0.26、/etc 0.01。core 1.91 と base 0.27 (= MINIMAL) は全部ここ |
| 後ろ | 約 27.2 MiB | /db 16.0、/usr 7.3、/test 3.9、/home 0.005 |

- **64 MiB**: 中身 5.6 + 更新時の `.hs~` の一時領域 + boot.log + 辞書・設定・分割前の /tmp で 約 8 MiB (2026-12 に控えを廃止する前の見積もり。救済像の常設分は別に数える)。PowerMac は install が辞書 16 MiB を先頭の /db に写す [sol] ので 約 24 MiB (後ろを付けると隠れて残る)。分けずに Normal 24・Full 33 MiB を入れても収まる。暫定の値とし、受入 2 で両機種の `df` の実割当を記録して確かめる。
- 副次: カーネルと部品がいつも円盤の先頭 64 MiB の中に在る。

## 2 A と B

| 観点 | A: 先頭が `/` (採) | B: 後ろが `/`、先頭は /boot |
|---|---|---|
| 起動の失敗時 | 後ろが見えない・壊れた時も、`/`・シェル・/sbin・/etc が先頭に在る | 根が無い。先頭にシェルと /etc の写しをもう 1 組置くか、上がらない |
| 部品の順 | 今のまま | 根の装置の指定を先頭に置く別の設定と、ローダの読むパスの変更が要る |
| hsync | 今の打ち方。パスで 2 つへ分かれる | /boot が別の mount になり、写しの組の同期が増える |
| fsck | 根は 64 MiB で短い | 根が数十 GiB。起動時の検査が毎回長い |
| 変更 | R1 約 425 行 | 推定 400〜500 行 + 2 重の管理 [推] |

## 3 後ろの置き方 (A2 の決まり)

比べた物: /usr の下へ移す (パスが全機種で変わる。PM が不採用)、symlink (ext2 の lookup が辿らない [確])、名前ごとの区画 (枠を 4〜5 使い空きを分け合えない)。

- **入口を結ぶ規則** (1 つ): ext2 を prefix `R/usr` に付ける時、`R/etc/system.cfg` の `USRDEV` がその装置名なら、その mount が `R/db`・`R/home`・`R/data`・`R/test`・`R/tmp` も受け持つ。R は空 (動いている根) でも `/hd0` (FD から起動して直す時・導入の時) でもよい。fsck の「umount → 検査 → `sys_mount("/usr", dev, "ext2")`」は同じ規則で元に戻る。名前の表は sys/include/config.h の `SYS_USR_NAMES` の 1 か所。
- 規則を見る所: `vfs_mount` の入口 (VFS の作業域に入る前)。sys/kern/init/boot_usr.c が登録した関数を呼ぶ (vfs.c は設定を読まない)。sysconfig.c に、パスを受けて鍵を読む口を足す。
- `vfs_find_mount` (sys/fs/vfs.c): 印の付いた mount は、`R/usr` に加えて 5 つの名前も今と同じ規則 (要素の境目で前方一致、長い方が勝つ) で比べる。相対パスは R より後ろ (`/usr/bin/ls` → `/usr/bin/ls`、`/hd0/db/x` → `/db/x`)。印の無い mount は今と同じ。
- **付ける時にカーネルが揃える**: 登録の直後に、区画の根の 6 つを `ops->stat`、無ければ `ops->mkdir`。作れなければ外して失敗を返す (= 付けられない)。これで `ls` に出る名前は必ず stat できる。
- `vfs_ls`: 親の一覧に、5 つの名前を /usr と同じ今の道 (親に同じ名前が在れば足さない) で足す。先頭に同じ名前のディレクトリが残っていても 1 回だけ出て、中身と stat は後ろを指す。
- 守り: 相対パスが入口そのもの (`/usr`・`/db`…) の時、`vfs_rename`・`vfs_rm_impl`・`vfs_rmdir`・`vfs_mkdir` は `vfs_rel_is_root` と同じ戻りにする。`/usr/a` → `/data/a` の rename は同じ区画なので通る。先頭との間は今どおり断る (別の ctx)。
- 一覧と名前: mount の表では prefix `/usr` の普通の 1 行。`vfs_fs_info` の全件の列挙・`df`・`lsblk`・fdisk の `vfs_part_busy` と commit_check ([FDISK_DESIGN](FDISK_DESIGN.md) §3) にそのまま出る。`umount /usr` で 6 つとも外れる。
- /tmp はパイプの溢れや大きな一時ファイルに後ろの空きを使う。先頭の /tmp の中身は隠れるだけで、外せばまた見える。救済・FD 起動のように /tmp に直接付けた mount は、入口と同じ長さでも優先する。
- /var は後ろが付かない時の原因調べのため先頭に残す。GUI の本体 (0.56 MiB)、/sys/share (0.13 MiB) は先頭に残す (PM の決定 #3)。

## 4 起動時の mount とシェルの口

- 鍵 (lib/bootjson.c bootjson_kind に 2 つ): `USRDEV` = `hdU` か `hdUpN` (空 = 分けていない)、`USRSKIP` = 0/1 (1 = 分けてあるが付けない)。system.cfg は配備の表に無い [確] ので hsync では上書きされない。/host に手で置いた物から守るため、分けてある時の hsync は /etc/system.cfg を飛ばす。
- `boot_usr_mount()` (sys/kern/init/boot_usr.c、共通): 規則の関数を登録する (鍵が無くても)。`USRDEV` が在り `USRSKIP` が 1 でなければ、`/hdN` に子として付いていれば外してから `vfs_mount("/usr", dev, "ext2")`。
- **順 (両機種)**: 根の mount → 機械の設定 → /boot の部品 → USB → fsck の根の検査 (S3 の boot_root_check。書いたら起動し直し、続ける時だけ次へ) → **boot_usr_mount** → services_boot → スプラッシュ → シェル。PC-98 は platform_boot_services の先頭 [確]、PowerMac は platform_boot_run の services_boot の前 [確]。mount は exec を要らないので、S3 (PowerMac の pm_exec_boot の前倒し) より先に入れても同じ場所に置ける。USB より後なのは、USB の部品が /boot に在り、検査を止める鍵が先に要るから。
- **付けられない時** (区画が無い・範囲の外・ext2 でない・6 つを作れない): 起動は続ける。
  - kprintf: `[usr] hd0p3: mount failed rc=-N` / `[usr] hd0p3 mounted`。
  - shell_loop_run: `is_gui` を決めた直後 (輪の毎回、`gui_take_next_shell` の後) に `boot_usr_missing()` (鍵が在って `/usr` の装置が鍵と違う) を見て、CUI にする。`os32gui` で切り替えても同じ所を通る。
  - CUI のシェルの開始時 (userland/shell、両機種で同じ文): `usr volume hd0p3 is not mounted: /usr /db /home /data /test are unavailable.` (/tmp は起動の区画で使えるので挙げない) と `  check: fdisk -l / fsck hd0p3 / mount --usr on`。`USRSKIP` が 1 の時は `usr volume hd0p3 is off (mount --usr on)`。
- **シェルの口** (userland/shell/cmd_mnt.c、両機種で同じ):

| 綴り | 動き |
|---|---|
| `mount --usr` | 鍵 2 つと、付いているかを出す |
| `mount --usr DEV` | 先頭に 6 つのどれかが在れば `note: /db /usr on hd0 will be hidden` を 1 行。鍵を書く → `sys_mount("/usr", DEV, "ext2")`。失敗なら鍵を元に戻して理由を出す |
| `mount --usr off` | `USRSKIP`=1。外せれば外し、使用中なら `takes effect after reboot` |
| `mount --usr on` | `USRSKIP`=0。付いていなければ付ける |
| `mount --usr none` | 鍵 2 つを消す (分けるのをやめる)。外せなければ次の起動から |

- FD から起動して直す時は `mount /hd0/usr hd0p3 ext2` (規則が /hd0/etc/system.cfg を見て入口を結ぶ)。
- 後ろの検査: 辞書の fd が開いている間は `fsck /usr` (書く方) は断られる (fsck 確定: `vfs_fd_mount_busy`)。`fsck -n /usr` は付けたまま読める。直す手順は `mount --usr off` → 再起動 → `fsck hd0p3` → `mount --usr on`。

## 5 道具の追従

| 道具 | 追従 |
|---|---|
| hsync | 1 関数 `dest_kind(パス)` = 先頭 / 後ろ (付いている) / 後ろ (付いていない) / 別の mount。鍵は <根>/etc/system.cfg を bootjson_get で読む (動いている根も `--root` も同じ道)。(a) 同期の範囲 (全体、指定のディレクトリ、指定のファイル) が後ろの名前を含み、付いていない時は、書く前に `Error: reason=usr_not_mounted; 0 files written` で 1 を返す。`hsync boot`・`sys`・`bin`・`sbin`・`etc` は通す。(b) 別の mount を飛ばす今の規則 (other_mount) は、鍵の装置が付いた <根>/usr だけ通す。(c) inventory_room の要る量を装置ごとに数える (今は全部を根の空きと比べる [確])。(d) 分けてある時は /etc/system.cfg を飛ばす |
| hdprep・install (FD)・pkg.c・packages.yaml・mkpkg.py | 変更なし。先頭の大きさは installer の前の fdisk で決め、installer は今の OS32 の項目の長さを保つ |
| cdinst (R2) | `cdinst -u DEV` は同じ装置の別の番号付き OS32 区画をマウントせずに読み、ext2 の形式と空き、先頭の容量を先に検査する。先頭だけを初期化し、MINIMAL、新規の /etc/system.cfg (USRDEV と USRSKIP=0)、起動部品、同期、確定の順。予約中の許可は変えない。確定後に番号付きの先頭を /hd0、後ろを /hd0/usr に付け、init_dirs のうち後ろに入る /home/user・/usr/bin・/usr/man・/tmp を既存なら残して作り、残りを展開して必須ファイルを検査し同期する |

- 入れ直した機械 (先頭を作り直すと鍵が消える): `mount --usr DEV` で後ろが元のまま戻る。man (mount.1) と INSTALL.md に書く。
- 鍵の無い機械 (FD 起動・Minimal・既存の 1 区画・PowerMac の既定) は、規則の関数が 0 を返すだけで、mount の表も経路も今と同じ。
- **両機種で同じ**: 鍵・`mount --usr`・シェルの知らせ・hsync の表示・cdinst の引数は共通のソース。違うのは区画の番号だけ (PC-98 hd0p3、PowerMac は APM の番号)。

## 6 段・検査・受入

| 段 | 中身 | 行 (見積り) |
|---|---|---|
| R1 核 | vfs.c・vfs.h 90 / config.h・bootjson 16 / sysconfig.c 12 / boot_usr.c と両機種の呼び出し・ビルドの表 67 / shell_loop.c 6 / シェルの知らせ 14 / cmd_mnt.c 85 / hsync.c とビルド 73 / 文言 (assets/i18n)・man (mount・hsync)・docs/06_filesystem・08_build・INSTALL.md 62 | 約 425 + 検査 180 |
| R2 CD の導入 | 区画別の事前検査 → 先頭の導入と確定 → 両区画の再マウントと追加展開 | 約 160 + 検査 70 |

- 依存: R1 は fdisk を待たない (`USRDEV` に `hd1` を書けば今の名前で動く)。R2 は fdisk 段 4 の区画表を残す入れ直しを使う。根の検査との順の受入 (8) は fsck S3 の後。
- 触る既存の検査 (新しい検査は足さない): `vfs_mount_route` (入口の振り分け・相対パス・ls が 2 重にならない・入口の rename と rm の断り・印の無い mount が不変・hsync の dest_kind の 4 つ。変異: 相対パスを名前の後ろから取る / 5 つの名前を見ない / 付いていないのに書く)、`bootcfg` (鍵 2 つ)、`hsync_space` (装置ごと)、`shell_switch_gate` (切替のたびの判定)、R2 で `install_replace`・`ppc_hdd_install_replace`。層の検査 `src_owner`・`build_sources`。
- **受入** (NP21/W と PowerMac、利用者の入口から同じ手順。見る物はシェルの知らせと df):
  1. 鍵なしの今の像: 起動・`df`・`ls /`・hsync -n・`os32gui` の切替・mount と umount が前と同じ。
  2. 先頭 64 MiB に Minimal → `format` した後ろに `mount --usr DEV` → `df` に `/usr` の行、`ls /` に 6 つが 1 回ずつ、`ls /usr` と stat が同じ物。先頭の `df` の実割当を記録する。
  3. hsync (全体) → 再起動 → CUI → 日本語入力 → GUI の順に確かめる。/usr・/db が後ろに入り、先頭の空きが減らない。
  4. **後ろだけ付けられない像** (根と FAT は残す): CUI と知らせの 2 行、GUI=1 でも `os32gui` でも CUI。`hsync`・`hsync db`・`hsync db/fep_m.db`・`hsync --root /hd0` が 0 件で非 0、`hsync boot` は通る。
  5. `fsck /usr` (辞書の fd が開いている) が断られ、`-n` は読める。`mount --usr off` → 再起動 → `fsck hd0p3` → `mount --usr on`。
  6. `mv /usr /x`・`rm -r /db` が断られる。`mv /usr/a /data/a` は通る。
  7. 更新の中断: `hsync boot` で /boot を書いた直後に止めて (リセット) 起動 → CUI まで上がる (両機種)。
  8. `fsck /` の予約 → 再起動 → 検査 → 後ろが付く。
  9. (fdisk 段 4 の後) 先頭を入れ直す → `mount --usr DEV` → /home の印のファイルが残る。
  10. (R2) `cdinst -u DEV` で Normal → 3 と同じ。/home と /data の印も残る。別装置・先頭自身・不存在・別種・未初期化・容量不足は先頭のバイト一致を確認する。
  11. 確定後の失敗は先頭を戻さず、後ろの未完了と再実行の命令を表示して 1 で終わる。/home・/data 以外の配布先は途中まで更新されてよい。導入媒体から再試行する。
- 実機の手順は [INSTALL](../../../INSTALL.md#起動区画とデータ区画に分けて入れる-pc-98)。PC-98 の起動 FD は sqlite.mod・fep.mod を持たないので、日本語入力は最後の再起動の後。

## 7 並行する設計との境目

- fdisk (確定): 名前 hdUpN、先頭 = 表の最初の OS32 の項目。後ろは `n` (os32) + `format hd0pN`。範囲の外の項目 (HPA を外せなかった時) は mount が断り、§4 の「付けられない時」になる。後ろは普通の mount なので、使用中の判定は追加なしで効く。
- ext2-big (確定): mount は GDT の先頭 1 ブロックを読むだけ。
- fsck (確定): 根の印は根だけ。後ろは §4 の手順。提案は無い。

## 8 前提で扱わない場合 (U71)

- 付いていない間に手で `mkdir /usr` して書いた物 (付けると隠れる。`mount --usr DEV` が 1 行知らせる)。
- 入口の名前の下に別の装置を付ける事 (今の「長い方が勝つ」で動くが、検査しない)。
- 既存の 1 区画の機械を、中身を保ったまま 2 区画に作り替える道具。
- 後ろの装置の故障、起動中に後ろを抜く事、鍵の書き込みの途中の電源断。

## 9 決まった事

- PM の決定: #1 A2 (パスは変えない)。#2 先頭 64 MiB。#3 GUI の本体と /sys/share は移さない。#4 FD で Minimal → `mount --usr` → hsync。

## 確定 (2026-12-24、PM。Opus の r2 の確かめ 7 件を全部採る。本文と違う所はこの節が正)
1. シェルの `mount --usr DEV` と `on` は、DEV が /hdN に付いていれば先に外す (起動時の boot_usr_mount と同じ処理を共用)。
2. `mount --usr DEV` は USRDEV と一緒に USRSKIP=0 も書く。失敗したら 2 つとも元に戻す。
3. `none` は鍵を消さず、USRDEV="" と USRSKIP=0 を書く (空 = 分けていない)。付いていて外せない時は鍵を変えず、`run: mount --usr off, reboot, then none` と出して断る。
4. enum boot_kind: USRDEV の種別は GFX_NAME と MON_HORIZONTAL の間、USRSKIP は FLAG。
5. 結ぶ規則は、末尾の `/` を落として比べる (vfs_prefix_length)。
6. 受入 6 は、空の `/data` への `rmdir /data` が断られる事に替える。
7. hsync が usr_not_mounted で止まる時は、次に打つ物を 1 行出す (稼働中の根は `mount --usr on`、--root の時は `mount <根>/usr DEV ext2`)。
man に「off = 分けたまま付けない、none = 分けるのをやめる」、辞書は on の後の再起動で戻る、と書く。system.cfg を読むのは ext2 を R/usr に付ける時だけ。

## 段 R1 の途中の PM の追記 (2026-12-24、欠けの答え)
8. 起動 FD の空き: PC-98 のアプリを -ffunction-sections -fdata-sections で組む形を先に入れた (空き 71 → 114 KiB)。hsync 専用の JSON の組み方・-Os は要らない。64 KiB の下限は同じ。
9. 鍵 2 つの更新の途中で書けなかった時: 元の 2 つを書き戻す。書き戻しも失敗したら、今の値と `mount --usr` で確かめる事を 1 行出して 1 で終わる。それ以上の復旧 (控え・印) は作らない。
10. 鍵が無く、手で `mount /usr DEV ext2` してある所へ `mount --usr DEV`: 確定 1 のとおり、いったん外して結び付きの形で付け直す。使用中で外せなければ鍵を元に戻して断る。

## R1 レビュー後の確定と R2 への申し送り

- 起動と `mount --usr DEV`・`mount --usr on` は共通の usr_attach でまず /usr に付ける。EXIST で /usr が空き、同じ番号の /hdN に hdN が自動で付いている時だけ、それを外して 1 回付け直す。再試行に失敗したら /hdN を元に戻す。hd1p2 が別区画なら /hd1 は付いたまま。
- 入口と同じ長さの通常の mount は通常の方を優先する。例えば分割後に /data に FAT を付けると /data 以下の書き込みは FAT に届く。
- R2 で /hd0/usr を通す時は vfs_register_mount の 6 入口の stat・mkdir を install_mount_lock の前へ移し、失敗時の unlock の分岐も消す。
