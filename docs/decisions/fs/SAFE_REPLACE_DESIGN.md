# 既存ファイルの安全な置き換え・rshell の終了値・FAT の誤りの値 (FS-SAFE-REPLACE・RSHELL-EXIT-STATUS・EXT2DIR-FAT)

> 状態: **現行 (2026-12-24)** — 全部の段 (F1〜F3・R1・T1) を実装した。受入は req431 (6e5a8c801)・Ra266 (2369e5d63) で合格、残りの確かめは持越し台帳の SAFE-REPLACE-REST と HOSTDRV-ALIAS-SELFCOPY が持つ。
> 出所: fable が起草し、Opus と sol がレビューした。確定 2026-12-24。

3 題は別々に実装できる (章 1・2・3、段は章 6)。KAPI のスロット・宣言・版は変えない。部品の番号は使わない。

## 0. 実物の確認と、計画・票との食い違い
| # | 票・計画の言い方 | 実物 |
|---|---|---|
| 1 | 「ext2 の dirent の型と rename」が足りない | ext2 は通常ファイル同士の置き換えを持つ (`ext2_rename_replace` sys/fs/ext2/ext2_dir_rename.inc、入口 `ext2_rename`)。型が UNKNOWN の時だけ unlink + add だが、OS32 の作る媒体は FILETYPE 付き (sys/fs/ext2/ext2_fmt.c の `fmt_write_super`、ホストは mkfs.ext2 tools/nhd_deploy.py の `do_format`)。**ext2 は直す物が無い** |
| 2 | 「SerialFS のリンク」が足りない | ホストの rename は `os.replace` (tools/serialfs_host.py)。シリアルも LAN の /host も同じ `HostFS` (tools/host_sfs_link.py の `__init__`)。HostDrv も `ReplaceIfExists = 1` (sys/dev/hostdrv/hostdrvfs.c の `hdrv_rename`)。**どれも既に置き換わる** |
| 3 | 「FAT・RAMFS の置き換えの口」 | 合っている。FAT は `f_rename` が FR_EXIST (FatFs R0.15 ff.c:5175) → `VFS_ERR_EXIST` (sys/fs/fat/fatfs_vfs.c の `ff_to_vfs`・`fatfs_vfs_rename`)。RAMFS は `.rename` が無い (sys/fs/ramfs/ramfs.c の `ramfs_ops`) → `vfs_rename` が INVAL (sys/fs/vfs.c) |
| 4 | 「今は上書き」(mv・cp・recv・push) | 同じ FS の `mv a b` (b 在り) は FS で違う: ext2 = 置き換え、FAT = `File exists` で失敗、RAMFS = INVAL → コピー + 削除 (userland/shell/cmd_file.c の `do_move_one`)。上書きなのは cp・recv・push・別 FS の mv |
| 5 | 4 つのコマンドを直す | cp・別 FS の mv・recv・push は `shell_copy_stream` 1 本 (cmd_file.c、userland/shell/rshell.c の `cmd_recv`・`cmd_push`)。票に無い 5 つ目: GUI のファイラも `O_TRUNC` (os32-userland/userland/rust/filer/src/model.rs の `start`) |
| 6 | (票に無い) | 同じ形の手本が木に在る: hsync の「一時名 `.hs~<名>` → 検証 → `sys_rename`」(userland/system/hsync.c の `replace_file`)。ただし `O_EXCL` 前提で ext2 だけ (fatfs_vfs.c の `fatfs_ops`) |
| 7・8 | 「応答に終了値の欄が無い」 | 合っている (線の `RSH OUT` にもシリアルの本文にも無い)。ただし欄を足さなくても「コマンド → 完了 → `echo $?` を別送信」で取れ、これが今の決まった取り方 (userland/shell/rshell.c の `$?` の註)。`$?` は 0〜255 (userland/shell/main.c の `sh_status_from_kind`) |
| 9 | pc98emu の台本が rshell.py を使う | NP21/W の台本は `/api/cmd` を使い (tools/guest_tests.py、tools/emu_agent/agent.py の `act_cmd`)、tools/rshell.py を通らない。この台本は今のまま `echo $?` を自分で送る |
| 10 | EXT2DIR-FAT は「表示」の違い | 原因は戻り値。FatFs は「途中が無い」(ff.c:3104) と「途中がファイル」(ff.c:3112・4312) を同じ FR_NO_PATH で返し、fatfs_vfs.c の `ff_to_vfs` が NOTFOUND に写す。ext2 は NOTDIR (sys/fs/ext2/ext2_dir.c の `ext2_lookup`)。リダイレクトの文は両 FS で同じ (`redirect: cannot open %s` assets/i18n/en.po) なので差は無い |

## 1. 題 1 FS-SAFE-REPLACE
### 1-1. 決める形
- 下の層: **「rename は、在る通常ファイルの宛先を置き換える」を書ける全 FS の約束にする**。足すのは FAT の枝と RAMFS の口だけ。
- 上の層: 宛先が在る通常ファイルの時、**同じディレクトリの一時名へ書く → 大きさを確かめる → `sys_rename(一時名, 宛先)`**。失敗・中断は一時名を消して終わり、元は触っていない。
- KAPI は足さない。使うのは今の `sys_open`・`sys_stat`・`sys_rename`・`sys_unlink`・`sys_fs_info`・`get_tick`。`sys_rename` は宣言も版も変えず、kapi.json の説明に「在る通常ファイルの宛先は置き換える」を足す。
- `O_EXCL` は使わない (FAT・SerialFS・HostDrv に無い)。hsync は今のまま。

### 1-2. FS ごとの今と、足す物
| FS | 一時名を作る | rename で在る宛先 | 空きの数 | 足す物 |
|---|---|---|---|---|
| ext2 | 可 | 置き換え。公開の前の失敗は元が残る (ext2_dir_rename.inc の `ext2_rename_replace` の註) | 在る | 無し |
| FAT (FD・HDD) | 可 (8.3 だけ、ffconf.h の `FF_USE_LFN`) | EXIST で失敗 | 在る | 1-3 (a) |
| RAMFS (/tmp) | 可 (16 本・1 本 32 KiB・計 64 KiB、ramfs.h の `RAMFS_FILES`) | 口が無い | 口が無い | 1-3 (b) |
| SerialFS (シリアル・LAN の /host) | 可 (`--allow-write` の下、serialfs_host.py の `HostFS`) | `os.replace` | 0 = 不明 (serialfs.c の `sfs_total_blocks`・`sfs_free_blocks`) | 無し |
| HostDrv (NP21/W の開発用) | 可 | ReplaceIfExists | 0 = 不明 (hostdrvfs.c の `hdrv_total_blocks`・`hdrv_free_blocks`) | 無し |

### 1-3. 下の層の直し
(a) FAT: `fatfs_vfs_rename` (fatfs_vfs.c) の最後を次の形に。FatFs (ff.c) は触らない。

```c
fr = f_rename(fpath_old, fpath_new);
if (fr == FR_EXIST) {                       /* 新設の枝 */
    FILINFO so, sn;
    if (f_stat(fpath_old, &so) == FR_OK && f_stat(fpath_new, &sn) == FR_OK) {
        if ((so.fattrib & AM_DIR) && !(sn.fattrib & AM_DIR)) return VFS_ERR_NOTDIR; /* ext2 と同じ (ext2_dir_rename.inc の ext2_rename) */
        if (!(so.fattrib & AM_DIR) && !(sn.fattrib & AM_DIR)) {
            fr = f_unlink(fpath_new);
            if (fr == FR_OK) fr = f_rename(fpath_old, fpath_new);
        }                                   /* 宛先がディレクトリは EXIST のまま (ext2 と同じ) */
    }
}
return ff_write_result(fc, fr);
```

- unlink と rename の間で落ちるのは装置の故障だけ (U71、手当てしない)。使用中の実体 (pinned・開いた SQLite) は今のまま `vfs_rename` が先に BUSY で断る (vfs.c)。

(b) RAMFS: rename と、空きの 3 つの口を新設し `ramfs_ops` (ramfs.c) に足す。確保をしないので途中で失敗しない。

```c
static int ramfs_rename(void *ctx, const char *oldpath, const char *newpath)   /* 新設 */
{
    RamFs *fs = ctx;
    RamFile *src = at_path(fs, oldpath), *dst;
    const char *name = file_name(newpath);
    if (!src) return VFS_ERR_NOTFOUND;
    if (!name) return VFS_ERR_INVAL;
    dst = find_file(fs, name);
    if (dst == src) return VFS_OK;
    kstrncpy(src->name, name, sizeof(src->name));   /* 先に名前を替える (表を詰めると src が動く) */
    if (dst) {                                      /* 旧宛先を返す: ramfs_unlink と同じ詰め方 */
        fs->cap_total -= dst->cap;
        kfree(dst->data);
        *dst = fs->files[--fs->count];
    }
    return VFS_OK;
}
static u32 ramfs_block_size(void *ctx)   { (void)ctx; return RAMFS_GROW; }                    /* 新設 */
static u32 ramfs_total_blocks(void *ctx) { (void)ctx; return RAMFS_DATA_MAX / RAMFS_GROW; }   /* 新設 */
static u32 ramfs_free_blocks(void *ctx)  { RamFs *fs = ctx; return (RAMFS_DATA_MAX - fs->cap_total) / RAMFS_GROW; } /* 新設 */
```

- 旧宛先の FD は `vfs_rename` が inode で失効させる (vfs.c、RAMFS は `ramfs_lookup` を持つ ramfs.c)。根への rename は VFS が先に INVAL で断る (vfs.c の `vfs_rename`)。
- 利用者に見える変わり: `df` の /tmp の行が `-` (userland/cmds/df.c) から数字になる。

### 1-4. 上の層の手順 (シェル: cp・別 FS の mv・recv・push)
`shell_copy_stream` (cmd_file.c) を次の形にする。今の読み書きの輪 は `copy_body` に括り出し、今の直接上書きの道はそのまま残す。
判断の今の式は `userland/lib/msg/fe_rules.h` (シェル・ファイラ・エディタで共通)。下は最初の設計の時の形。

```c
/* cmd_file.c 新設 (static) */
enum { RP_DIRECT, RP_TMP, RP_REFUSE };
static int replace_plan(const OS32_Stat *dst, const char *dst_path, u32 new_size);
/*  RP_TMP になる所は、dst->st_nlink >= 2 なら RP_DIRECT (別の名前も同じ中身のまま = 今と同じ結果)
 *  sys_fs_info が負・total_blocks == 0 → RP_TMP    (容量を言わない FS: SerialFS・HostDrv)
 *  need = ceil(new_size / block_size)、old = ceil(dst->st_size / block_size)、free = free_blocks、
 *  cost = need + need / 256 + 2 (ブロック) として
 *  cost <= free → RP_TMP / need <= old か cost <= free + old → RP_DIRECT / 他 → RP_REFUSE */
static int replace_tmp_open(char *tmp, u32 cap, const char *dst_path);
/*  dst_path の最後の '/' まで (その '/' を含む。無ければ空) をそのまま写し、"~R%06X.TMP" を付ける。
 *  番号は get_tick の下位 24 bit から +1 ずつ 4 つまで (毎回 & 0xFFFFFF)。sys_stat が NOTFOUND の名だけを
 *  O_WRONLY|O_CREAT (O_TRUNC なし) で開く。戻りは fd。4 つとも在る・開けない・道が収まらないは負 (何も消さない) */
static int copy_body(const char *cmd, int fd_in, const char *src, int fd_out, const char *dst,
                     u8 *buf, u32 cap, u32 *copied);     /* 0 / -1 (文は出した。NOSPC・中断も -1) */
static void replace_discard(const char *cmd, const char *tmp);
/*  呼ぶ前に src と一時名を閉じておく。sys_unlink(tmp) → 消せず NOTFOUND でもなければ M_CANNOT_REMOVE (tmp の名で) */
```

| 順 | する事 | 失敗した時 |
|---|---|---|
| 1 | 今と同じ: `refuse_same_file` → src を開く → `sys_stat(dst)` (cmd_file.c の `refuse_same_file`・`shell_copy_stream`)。src の大きさは `sys_stat(src)` でここで採る | 今と同じ |
| 2 | 宛先が無い・通常ファイル (`OS_S_IFREG`) でない → **今の道** (直接書き、失敗で新しい名だけ消す) | 今と同じ |
| 3 | `replace_plan` (書く前に 1 回): RP_DIRECT → 今の道 (`O_TRUNC`)。RP_REFUSE → 1 バイトも書かずに `M_WRITE_FAILED` と `No space left on device`、-1 | REFUSE は**元が残る** |
| 4 | RP_TMP: `replace_tmp_open`。負なら今の道へ (理由は問わない: FAT のディレクトリ満杯は IO で返る ff.c:1835・fatfs_vfs.c の `ff_to_vfs`、/host は書く許しが無いと ROFS) | — |
| 5 | `copy_body` で一時名へ | 読み・書き (NOSPC も)・中断: `replace_discard` して -1、**元は残る**。巻き戻して書き直す事はしない |
| 6 | 閉じて  `sys_stat(一時名).st_size == copied == src の大きさ` (今の検証と同じ基準) | `M_VERIFY_FAILED`、`replace_discard`、元は残る |
| 7 | `sys_rename(一時名, dst)` | `M_CANNOT_CREATE` の文で理由 (pinned なら BUSY)、`replace_discard`、元は残る |

- 空きを読む費用は**宛先が在る通常ファイルの時の 1 回だけ** (新しい宛先では呼ばない)。
  - ext2: メモリの上のスーパーブロックの数 (ext2_vfs.c の `ext2_vfs_free_blocks`・`ext2_vfs_block_size`)。読み書きなし。
  - RAMFS: メモリの上の `cap_total`。読み書きなし。
  - FAT: `f_getfree` (fatfs_vfs.c の `fatfs_vfs_free_blocks`)。マウント後の初回だけ FAT 1 本を走査し、以後は FatFs が持つ数を返す (ff.c:4834-4836)。
  - SerialFS・HostDrv: 0 を返すだけ (通信なし)。
- RP_TMP の余白 (need/256 + 2 ブロック) は ext2 の間接ブロックと FAT のディレクトリの伸びの分。余白に掛かった物は、旧の占有を足せば入る時は直接上書き (今の動き) に回る。旧より大きく、旧の占有を足しても余白の分だけ足りない物は、FAT で実際は入る時も断る。
- 一時名は 8.3・Win32・RAMFS (31 字) の全部で通る形。tick から作るのは、GUI のファイラの写しが周ごとに進み (model.rs の `step`)、その間に別の窓の保存が同じディレクトリで走り得るから。在る名は使わない (利用者のファイル・前の残り・コピー元を切らない)。4 つで打ち切るのは、同じ tick の近くに 4 つ在る事が残り物でしか起きないから。
- 同じ FS の mv は今のまま `sys_rename` を 1 回 (cmd_file.c の `do_move_one`)。1-3 が入ると FAT・RAMFS でも置き換わる。別 FS の mv は「上の手順 → 成功したら src を unlink」(`do_move_one`) のまま。
- 文言は足さない (`M_CANNOT_CREATE`・`M_WRITE_FAILED`・`M_VERIFY_FAILED`・`M_CANNOT_REMOVE`)。成功の表示は変わらない。

### 1-5. エディタと GUI のファイラ、仕様に書く事
| 物 | 今 | 直し |
|---|---|---|
| エディタ `save_file` (os32-userland/userland/rust/edit_gui/src/doc.rs) | 宛先を `O_TRUNC` で開いて行ごとに書く | 1-4 の順 2〜7 と同じ。大きさは行の長さの和 + 行数で先に分かる。RP_REFUSE は `OS32_ERR_NOSPC` を返す (今の「保存の失敗」の表示、本文はメモリに残る) |
| ファイラ `CopyJob` (filer/src/model.rs の `start` 〜 `abort`) | `start` が宛先を `O_TRUNC` で開く。`finish()` は戻り値が無く `step()` は 0 を返す (`step`・`finish`) | `start` で順 2〜4 (REFUSE は NOSPC を返す)。**`finish()` を `-> i32` にし、一時名の時は閉じて大きさを確かめ `sys_rename`、失敗は一時名を消して負**。`step()` は `return self.finish();`。`fail`・`abort` は一時名を消す。呼び手は負を今の失敗の表示で受ける (filer/src/lib.rs の `on_timer`) |

- 順 2〜7 と一時名の作り (名前の写し方・番号の & 0xFFFFFF を含む) は 3 か所 (C 1・Rust 2) で同じにする。共通の関数は作らない。約束は docs/design/fs/vfs.md に 1 節:
  - rename は在る通常ファイルの宛先を置き換える (全 FS)。
  - 置き換えた後の宛先は新しい inode で、mode とリンク数は新しく作った物になる (OS32 に chmod・ln は無い)。
  - リンク数が 2 以上の宛先は直接上書き。/host はリンク数が見えない (常に 1) ので、ホストで張った別のリンクは旧い中身のまま、名前だけが新しい中身になる。
  - /tmp の 1 本の上限 (32 KiB) は、書く前の見積りに入らない。

## 2. 題 2 RSHELL-EXIT-STATUS
### 2-1. 決める形
`tools/rshell.py` に引数 `--status` (新設) を足し、付けた時だけ、**1 行目が済んだ後に `echo $?` をもう 1 行送って**その値を終了コードにする。ゲスト・通信の形・rshell_serial.py・host_agent は触らない。今の像 (両機種・実機の入っている版) でそのまま動く。

新設 `guest_status(body)`: 2 行目の本文 (echo を外した後) が `rb'(-?\d+)\r?\n?'` に全体で合えば `int & 0xFF`、合わなければ None。

| 道 | 1 行目 | 2 行目 |
|---|---|---|
| LAN (rshell.py の `main`) | 今と同じ。`state == 'done'`・`complete`・`ok` で本文を出す | 同じ `client` で `request('cui', 'echo $?', timeout)` → `body_without_echo` → `guest_status` |
| シリアル (rshell.py の `serial_command`) | 今と同じ (`rshell_serial.py … cmd <行>`) | 同じ呼び方で `cmd 'echo $?'`。`serial_command` を「(通ったか, 本文) を返す」形に分け、出力を書く所と分ける |

### 2-2. 決まり
- `--status` なし: 出力も終了コードも今と同じ (通信が通れば 0)。送る行も 1 行のまま。
- `--status` あり: 出力は 1 行目の本文だけ。終了コード = 2 行目の値 (0〜255)。
- 2 行目を送るのは 1 行目が通った時だけ (LAN は done・complete、シリアルは終了コード 0 と echo の一致)。1 行目が通らない・途中で切れた (truncated)・2 行目が通らない・本文が数字 1 行でない → **255 と stderr の 1 行**。ゲストの 255 (`exit(-1)`) も 255 だが、その時は stderr に何も出ない (手本: OpenSSH `ssh(1)` の EXIT STATUS)。
- 対象外: `exit` (rshell を閉じるので 2 行目を送らず 0)、再起動・GUI への切替 (2 行目が届かないので 255 と stderr)。`sfs run` の行は道具が既に exit を返す (rshell_serial.py の `run_line`)。
- `--status` の後、ゲストの `$?` は 0 (`echo` の値) になる。
- 余分は 1 往復。前景 1 本で、道具の 2 行の間に別の行は入らない。
- NP21/W の台本 (`/api/cmd`) は今のまま、要る所で `echo $?` を自分で送る。

## 3. 題 3 EXT2DIR-FAT
`ff_to_vfs` (fatfs_vfs.c) は変えず、FR_NO_PATH の時だけ**途中の要素**を調べる関数を足す。失敗の道だけで、成功の道には 1 命令も足さない。

```c
/* fatfs_vfs.c 新設。fpath = "0:/A/B/C" (ff_make_path の出力、書き換えて戻す)。最後の要素は見ない */
static int ff_no_path_to_vfs(char *fpath)
{
    FILINFO fno;
    char *p = fpath + FAT_VOLUME_PREFIX_LEN + 1;        /* 根の '/' の次 */
    for (; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        FRESULT fr = f_stat(fpath, &fno);
        *p = '/';
        if (fr != FR_OK) return VFS_ERR_NOTFOUND;       /* 途中が無い (ext2 と同じ) */
        if (!(fno.fattrib & AM_DIR)) return VFS_ERR_NOTDIR;
    }
    return VFS_ERR_NOTFOUND;
}
```

| 入口 | FR_NO_PATH の時 |
|---|---|
| 読み・書き・unlink・mkdir・rmdir・get_size・stat (fatfs_vfs.c) | `return ff_no_path_to_vfs(fpath);` |
| `fatfs_vfs_list` | 上と同じ。NOTFOUND が返った時だけ、`f_stat(fpath)` が OK でディレクトリでなければ NOTDIR (`f_opendir` が最後の要素をファイルと見た、ff.c:4312)。この判定は list だけ |
| `fatfs_vfs_rename` | `f_stat(fpath_old)` が OK なら `ff_no_path_to_vfs(fpath_new)`、そうでなければ `ff_no_path_to_vfs(fpath_old)` (旧 → 新の順、ext2_vfs.c の `ext2_vfs_rename` と同じ) |

- 余分な f_stat は、在る途中の要素の数 + 1 回まで (最初の欠け・最初のファイルで止まる)。失敗の時だけ。
- 利用者に見える変わり: FAT で `cat /fd/FILE/x`・`ls`・`cd`・`mkdir`・`rm`・`cp`・`mv`・`stat` が `Not a directory` (en.po)。シェルは ext2 で既に NOTDIR を受けている (cmd_fs_shared.c の `fs_strerror`)。文言・ja.po は足さない。
- RAMFS は階層が無く `/tmp/a/b` は NOTFOUND (書きは INVAL、ramfs.c の `file_name`)。触らない。

## 4. 触るファイルと行数・大きさ
| 題 | ファイル | 行 (概算) | 載る所 |
|---|---|---|---|
| 1 | sys/fs/fat/fatfs_vfs.c | +14 | 常駐 (fat-mod が入れば fat の部品) |
| 1 | sys/fs/ramfs/ramfs.c | +26 | 常駐 (両機種) |
| 1 | userland/shell/cmd_file.c | +95 / −10 | shell.bin・sh.bin |
| 1 | os32-userland/userland/rust/edit_gui/src/doc.rs | +60 | エディタ |
| 1 | os32-userland/userland/rust/filer/src/model.rs | +60 | GUI のファイラ |
| 1 | docs/design/fs/vfs.md、sdk/kapi.json の `sys_rename` の説明、V3_PLAN §9 の行 | 文書 | — |
| 2 | tools/rshell.py | +30 | ホストだけ |
| 3 | sys/fs/fat/fatfs_vfs.c | +35 | 常駐 (同上) |

- 大きさ: 常駐は題 1 + 題 3 で約 +0.6 KB、シェルは題 1 で約 +0.9 KB。起動 FD (2HD の空き 140 KB、int-1223n) に収まる。部品は増えない。
- [FAT_MODULE_DESIGN](FAT_MODULE_DESIGN.md) (以下 fat-mod) との境目: 題 1 (a) と題 3 は `fatfs_vfs.c` の中だけで、VfsOps の形も ff.c も変えない。fat-mod が先なら移った先の同じ関数に、後なら今の場所に入れる。長い名前が有効になっても一時名は 8.3 のまま通る。

## 5. 触る既存の検査と新しい検査
| 検査 | 何をするか |
|---|---|
| 既存 `input_exec_command` (tests/registry.toml) | expect の「転送は既存宛先へ直接書き」を 3 分けの形に。fixture (tests/support/fixtures/input_policy/command.c) に**一時名と宛先の 2 つの模型**と rename・fs_info を持たせ、existing=1 は「失敗・中断で宛先が元のバイトのまま、一時名が残らない」。`shell_copy_stream` の中を指す変異 8 本 (`ex_remove_existing`・`ex_open_leak`・`ex_unlink_link_name`・`ex_keep_partial`・`ex_copy_close`・`ex_move_unlink`・`ex_move_bad_size`・`ex_omit_copy`) の old を新しい形に (os32-test-basis)。足す場合: リンク数 2 → 直接、空きの 3 分け、一時名が在る → 次の候補で在る物が無傷、リンク数 2 で入らない → 元が残る、旧 12・空き 1・新 13 (ブロック) → REFUSE、相対名の宛先 (`cp a b`・`recv host:x`)。失敗名: `replace plan mismatch`・`temp name clobbered` |
| 既存 `gfx2_wm_gx` (エディタの保存) | 保存の stub に rename・fs_info が要るかを実装者が確かめ、「入らない → 失敗の表示・元が残る」を 1 件 |
| 既存 `df_space` | 触らない (ホストで組んだ df に偽の数を渡す検査)。/tmp の行の変わりは受入で見る |
| 新 `fs_rename_replace` (ホスト、list_scan.c と同じく fatfs_vfs.c・ramfs.c を組む) | FAT: 在るファイルへ rename → 新しい中身・旧い名が無い、宛先がディレクトリ → File exists、元がディレクトリで宛先がファイル → Not a directory。RAMFS: 在るファイルへ → 置き換え、末尾の項目が元の時も名前が正しい、free が cap の分だけ戻る (ディレクトリの例は無い: 階層が無く、根は VFS が INVAL)。失敗名: `fat replace mismatch`・`ramfs replace mismatch`。変異 2 本: FAT の `f_unlink(fpath_new)` を消す、RAMFS の `kstrncpy(src->name…)` を表を詰めた後へ |
| 新 `fat_notdir` (同じ fixture でよい) | ファイルの下 → NOTDIR、無いディレクトリの下 → NOTFOUND、ファイルを opendir → NOTDIR、**`rename(/F, /NODIR/x)` → NOTFOUND**、`rename(/F/x, /y)` → NOTDIR。失敗名: `fat notdir mismatch`。変異 2 本: `!(fno.fattrib & AM_DIR)` を 0 に、rename で常に旧を見る |
| 新 `rshell_exit_status` (ホスト、偽の transport) | `--status`: 2 行目 `127` → 終了コード 127・出力は 1 行目だけ。2 行目が数字でない・1 行目が truncated → 255 と stderr、2 行目を送らない。`--status` なし → 要求は 1 回・出力と 0 は今と同じ。失敗名: `status not delivered`・`default behaviour changed`。変異 2 本: 1 行目の失敗でも 2 行目を送る、数字でない本文を 0 と読む |

## 6. 段分けと両機種の受入
| 段 | 中身 | 並列 | 受入 (利用者の入口、両機種で同じ手順) |
|---|---|---|---|
| F1 (半日) | 1-3 の FAT・RAMFS + `fs_rename_replace` | T1・R1 と並列可。T1 とは同じファイルなので同じ実装者が続けて | `echo a > /tmp/A`・`echo b > /tmp/B`・`mv /tmp/A /tmp/B`・`cat /tmp/B` → `a`、`df` の /tmp の行が数字 (両機種)。PC-98 は FD でも同じ mv |
| F2 (1〜1.5 日) | 1-4 のシェル + `input_exec_command` の直し (模型 2 つ)。F1 の後 | R1 と並列可 | (1) 在る宛先へ `cp` 中に Ctrl+C (PC-98 は裸の STOP でもよい。ESC は実行中の中断ではない) → 宛先が元のまま・`~R*.TMP` が残らない。(2) `recv`・`push` で在る宛先が新しい中身に。(3) FD: 空きに入る → 置き換え / 旧の占有を足せば入る → 上書き (今と同じ) / それでも入らない → すぐ `No space left on device`・元が残る。(4) 使用中 (フォント・loop の像) の宛先へ `cp`・`recv` → BUSY で断り元が残る (今は通る見込み、章 8 の (4))。(5) NP21/W の HostDrv: 長い名から短縮名へ自分自身を `cp` しても 0 バイトにならないか (HOSTDRV-ALIAS-SELFCOPY が狭まるかの確かめ。直らなければ台帳の行は残す) |
| F3 (1 日) | 1-5 のエディタとファイラ + `gfx2_wm_gx`。F1 の後、F2 と並列可 | — | エディタ: 在るファイルを保存 → 中身が替わる。満杯に近い FD で、**旧と同じ大きさの保存 → 保存できる**、**旧の占有を足しても入らない保存 → 失敗の表示・元のファイルが残る**。ファイラ: 在る宛先への写しを途中で取り消す → 元が残る |
| R1 (半日) | 章 2 (rshell.py + `rshell_exit_status`)。ホストだけ | F・T と並列可 | 両機種 (今の像のまま): `rshell.py --status cmd "ls /nonexistent"` の終了コードが非 0、`cmd "ver"` が 0、`--status` なしは出力も終了コードも前と同じ。PC-98 は `--transport serial` でも同じ |
| T1 (半日) | 章 3 + `fat_notdir` | F1 の隣 | PC-98 の FD: `echo x > /fd/F`・`cat /fd/F/y` → `Not a directory`、`cat /fd/NODIR/y` → `No such file or directory`。ext2 で同じ手順が同じ文。PowerMac は FAT の媒体が在る時に同じ手順 |

## 7. 未決 (ユーザーの判断が要る物)
無し。

## 8. 作らない物・未確認
- 作らない: 電源断・リセットで残った `~R*.TMP` の掃除 (`rm` で消せる)。hsync の方式の統一。設定の保存 (cfg・input_config・save_core)・tee・tar・wget・`>` のリダイレクトの置き換え。ext2 の型 UNKNOWN の置き換えの枝。応答に終了値の欄を足す事 (LAN の線・シリアルの尾)。rshell_serial.py・gserial の `--status`。リダイレクトの文に理由を足す事。RAMFS の「ファイルの下」の戻り値。np21w のフォークと emu_agent の直し。KAPI の版上げ。
- 未確認: (1) GUI で、ファイラの写しの周の間に別の窓の保存が実際に走るか (走らなくても一時名の形は同じで害は無い)。(2) LAN の rshell の 1 往復の所要 (測っていない。`--status` の時だけ 2 往復になる)。(3) `gfx2_wm_gx` の fixture が rename・fs_info を持つか。(4) pinned の宛先への cp が今 `O_TRUNC` で通る事 (F2 の受入 (4) で確かめる)。
