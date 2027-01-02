## 第7部 シェル (外部プログラム)

一覧・補完・ワイルドカードには直下のマウント点も出る。`cp -r` は再帰中に別のマウントを飛ばす。`find`・`du`・`tar` は中に入るため、`du -s /` の合計と所要時間が変わる。

OS32カーネルは内蔵シェルを持たず、起動時に外部プログラム `userland/shell.bin` を実行してシステム制御を引き渡します。各種コマンドや入力機能はすべてこのシェルプログラムがKernelAPIを介して提供します。

### §7-1 コマンド一覧

**基本コマンド** (cmd_base.c):

| コマンド | 書式 | 説明 |
|---------|------|------|
| `help` / `?` | `help [cmd]` | コマンド一覧表示 |
| `clear` / `cls` | `clear` | 画面クリア |
| `tick` | `tick` | タイマカウンタ表示 |
| `ver` / `uname` | `ver` | OS バージョン表示 |
| `date` | `date [-s "YYYY-MM-DD HH:MM:SS"]` | 日時表示・設定 (2000〜2039 年) |
| `uptime` | `uptime` | 稼働時間表示 |
| `np2` | `np2` | NP21/W エミュレータ検出 |
| `time` | `time CMD` | コマンドの実行時間を計測し、標準エラーへ出す ([time.1](manpages/time.1)) |
| `exit` | `exit` | このシェルを終わる |

`exit` は **`sh.bin` (`SHELL_AS_APP` ビルド、端末の子) だけ**に登録される。常駐シェル
`shell.bin` には無い — 抜けてもカーネルの起動ループが同じものを載せ直すだけなので。

**システムコマンド** (cmd_sys.c):

| コマンド | 書式 | 説明 |
|---------|------|------|
| `mem` / `heap`| `mem` | システム・常駐ヒープの実測と定数地図、アプリ実測 (CPL0 は ID 2–5、CPL3 は自己のみ)。詳細は [mem.1](manpages/mem.1) |
| `reboot` | `reboot [rescue]` | システム再起動。`rescue` は印を立て直して救済の像で起動する。印が消えれば次は普段の起動 (HDD から起動した常駐シェルだけ) |
| `lsblk` / `dev` | `lsblk` | ブロック・キャラクタデバイス一覧 |
| `ide` | `ide [0-3]` | IDEドライブのCH/S・LBA情報 |
| `format` | `format hdUpN [ext2\|fat]` (省略は ext2。FAT16・FAT32 には fat を明記し、区画名・種類・容量を確認して `yes` で進む) か `format DRIVE [SECTORS]`。DRIVE は内蔵 0〜3、loop lo0〜lo3、拡張 hdN (4〜2147483647、先頭ゼロ不可、現在は未対応)。SECTORS は正の 32 ビット符号なし十進数、省略時 2880。不正な引数は使い方を表示して書き込み前に戻る | HD は書込み許可のある端末で、対象の全マウントを解除して実行する。既存の OS32 区画先頭に ext2 を作る (区画が無ければ断る。長さは区画長と群上限で頭打ち)。loop は losetup で装着した像に作る。対象がマウント中なら EXT2_ERR_BUSY (-17) を表示し、シェル終了値は 1。 |
| `hdprep` | `hdprep [DRIVE] [MB]`。DRIVE は内蔵 0〜3、拡張 hdN (4〜2147483647、先頭ゼロ不可、現在は未対応)。MB は 8〜131072 MiB、省略時は置けるだけ。1 語の拡張番号 `hdN` もドライブ指定で容量は既定。1 語の `1` は hd1 に置けるだけ、`032` は既定の HDD に 32 MiB を要求する | HDD に ext2 の一時置き場を作る。ドライブを省くと PC-98 は hd0、PowerMac は ATA unit 0〜3 中の HDD 1 台を自動選択。対象と範囲を見て `yes` で進む。詳しくは `help hdprep`。 |
| `usbstat` | `usbstat` | USB のコントローラ・ポート・機器・HID・転送失敗の数を表示 (診断像と対の kdebug 部品だけ)。詳細は [usbstat.1](manpages/usbstat.1) |
| `sndreset` | `sndreset` | 音源のリセット。詳細は [sndreset.1](manpages/sndreset.1) |
| `os32gui` | `os32gui [on\|off\|-t 秒\|mouse [real\|keys]]` | GUI シェル (/bin/gshell.bin) へ切り替え / 起動時 GUI の既定を `/etc/system.cfg` に書く (GUI v1.1 K4) |
| `gfxmode` | `gfxmode [候補]`、`gfxmode rage128 [1-4]` | 引数なしで Settings の起動ページと同じ表から一覧または理由を表示。候補を指定すると次回起動のグラフィクスバックエンドを `/etc/system.cfg` の `GFX`（文字列） に書く (GUI v1.1 H2b) |
| `lang` | `lang [en\|ja]` | 表示の言語を見る / `/etc/system.cfg` の `LANG`（文字列）に書く。次に始めるプログラムから効く。未設定と辞書の無い時は英語 ([os32_msg](design/lib/os32_msg.md)) |
| `kdebug` | `kdebug [on\|off]` | 設定値と部品の実状態を表示 / 次回起動の `KDEBUG`（整数 1・0） を `/etc/system.cfg` に書く (KAPI v75) |
| `peek` | `peek [-k\|-p\|-m] [-w1\|-w2\|-w4] [-l[<mac>]\|--lan] addr [len]` | kdebug 部品でメモリを読んで 16 進で出す (`KDEBUG=1` のときだけ、読むだけ、KAPI v78 `kdebug_call`)。PowerMac の `-m` は `hw` が許すレジスタを 1 語ずつだけ (今は OHCI と GEM の数語)。`-l` は使えず文字で続ける。番地空間・拒否は [kpeek.c](../sys/kern/kdebug/kpeek.c)、ホストの採取・照合は [rshell_peek.py](../tools/rshell_peek.py) 冒頭 |
| `kbdstat` | `kbdstat [-w]` | キーボード 8251 の診断カウンタ (IRQ1 回数・空 IRQ・エラー・オーバーラン・起動時の 0043h・書いたコマンド語・直近のステータスとスキャンコード・いまの 0043h) を 1 行で。KAPI v62 `kbd_diag`。**`-w`** は受信 1 バイトごとの行 (`seq` / 生の `code` と make・break / 処理後の修飾) を ESC か 30 秒まで出し続ける (KAPI v67 `kbd_diag_log`、seq が飛べば `LOST` 行)。rshell から読める。読み方は [POLICY_DEBUG §4-57](POLICY_DEBUG.md#4-57-キーボード-8251-の信号線) |

HDD の区画と ext2 の検査は `/sbin` の外部コマンド: [`fdisk [-l] [DRIVE]`](manpages/fdisk.1)、[`fsck [-n\|-p\|-y] [-b sector] target`](manpages/fsck.1)。

**GeForce の CUI 受入** (`cmd_gf1.c` / `cmd_gf2.c`、`kdebug_call`):

`gf2 enter` で層4の lifecycle と同じバックエンドから入場し、シェルを続行する。
表示出力は GeForce、テキストは98側のまま。`gf1`・`gf2` の試験後は `gf2 leave` で
98へ戻す。二重入場・未入場や別 owner の退場は rc を返す。入場したシェルの終了・
CTRL+STOP・fault は既存の owner 回収から退場する。
`gf2 display <packed-session>` の事前拒否と開始失敗は `stage` / `rc` を記録する。

層5は `gf2 feature <語>`。語は `info`、`clock-read` / `clock-calc` / `clock-prog`、
`ram-prog`、`perf-count` / `perf-get` / `perf-select`、`therm`、
`fan-mode` / `fan-get` / `fan-cstate`、`volt-get` / `volt-set` / `volt-id`、
`gpio-find` / `gpio-get` / `gpio-set`、`tile-find` / `tile-set` / `tile-clear`、
`save` / `restore` / `free`、`poll` / `wait` / `last-rc`。
引数は既存の診断 operand 0〜7へ、`gf2 feature arg-lo <番号> <下位16bit>` と
`gf2 feature arg-hi <番号> <上位16bit>` で十進数を設定する。各 operand の意味は
[wire 定義](../sys/dev/video/geforce/diag/gf_command_wire.h)、受入条件は
[層5設計 §10](decisions/realhw/GF_FEAT5_DESIGN.md#10-受入--試験と変異)を参照。
例えば `gf2 enter` → `gf2 feature therm` → `gf2 feature save` →
`gf2 feature restore` → `gf2 feature free` → `gf2 leave`。

**PCI コマンド** (cmd_pci.c):

実機 PC-9821Ra266 の内蔵 LAN (Intel 82557 = `8086:1229`) を見つけるための口
(票 TASK_LAN_82557 L-A)。
**NP21/W は PCI を実装していない**ので、エミュレータでは
`lspci: no PCI (mechanism #1 not present)` が正しい応答。

| コマンド | 書式 | 説明 |
|---------|------|------|
| `lspci` | `lspci` | PCI デバイス一覧 (vendor:device・クラス・Header Type・IRQ / Pin・BAR の生番地) を 1 行 1 デバイスで |
| `lspci -v` | `lspci -v [bus:dev.fn \| bus dev fn]` | 1 デバイスを複数行で: Revision・Class/Subclass/ProgIF・Header Type (multi-function 明示)・Command (I/O / Mem / BusMaster)・Status・Subsystem (Type 0) またはバス番号 (Type 1)・**BAR の生値を 0 も含めて全部** (io / mem32 / mem64-lo・hi / prefetch と番地)・Interrupt Line / Pin。**読み取り専用** (BAR の大きさを調べる書き込みもしない)。未知の PCI カードの識別用。行づくりは `userland/shell/pci_verbose.c` (試験 `check-pci-decode-host`) |
| `pcidump` | `pcidump bus dev fn` | そのファンクションのコンフィギュレーション空間 256 バイトを 16 進ダンプ (Command / Subsystem / Cap ポインタを実機から持ち帰る用) |

**ディレクトリコマンド** (cmd_dir.c):

| コマンド | 書式 | 説明 |
|---------|------|------|
| `ls` | `ls [-la] [path...]` | ディレクトリ一覧表示 (`-a` で `.`/`..` も表示) |
| `cd` | `cd [path]` | カレントディレクトリ変更 (引数なしで `$HOME` へ) |
| `pwd` | `pwd` | カレントディレクトリ表示 |
| `mkdir` | `mkdir dir...` | ディレクトリ作成 |
| `rmdir` | `rmdir dir...` | ディレクトリ削除 |

**ファイルコマンド** (cmd_file.c):

| コマンド | 書式 | 説明 |
|---------|------|------|
| `cp` | `cp [-r] SRC DST / SRC... DIR` | ファイルのコピー (`-r` で再帰) |
| `mv` | `mv SRC DST / SRC... DIR` | ファイルの移動 |
| `rm` | `rm FILE...` | ファイルの削除 |
| `cat` / `cat2` | `cat [-n] FILE...` | ファイル内容表示 (`-n` で行番号付き) |
| `echo` | `echo [args...] [> FILE]` | テキスト出力 (stdout経由) |

**マウント・実行コマンド** (cmd_mnt.c):

| コマンド | 書式 | 説明 |
|---------|------|------|
| `mount` | `mount PREFIX DEV FS` / `mount --usr [DEV\|off\|on\|none]` | マウント (例: `mount /data hd0p2 ext2`)。`--usr` は後ろの区画を `/usr` などに付ける。詳細は [mount.1](manpages/mount.1) |
| `umount`| `umount PREFIX` | アンマウント |
| `sync` | `sync` | メタデータ書き戻し |
| `exec` | `exec FILE.BIN` | OS32Xバイナリを明示的に実行 |

**環境変数コマンド** (cmd_env.c):

| コマンド | 書式 | 説明 |
|---------|------|------|
| `env` | `env` | 全環境変数を表示 |
| `set` / `export` | `set VAR=VALUE` | 環境変数を設定 |
| `unset` | `unset VAR...` | 環境変数を削除 |

**リモートシェル(rshell) コマンド** (rshell.c):

| コマンド | 書式 | 説明 |
|---------|------|------|
| `serial` | `serial [baud]` | 引数なし = 現在の設定 (mode / 実効速度 / FIFO の有無) を表示。`serial 9600` = 互換モードで初期化 (SerialFS は自動でマウントしない — `sfs run` の中だけ)、受信の誤り (overrun / framing / parity / リング溢れ) の数も出す、`serial 115200` = V･FAST (FIFO 搭載機のみ)。**出せない速度は適用せず拒否する**。rshell 中の切替は 5 秒無音で元の速度へ自動で戻る (票 TASK_SERIAL_VFAST) |
| `terminal` | `terminal` | ターミナルモード (ESCで終了) |
| `rshell` | `rshell` | リモートシェルモード開始 (ESCで終了) |
| `send` | `send TEXT...` | RS-232C文字列送信 |
| `sfs` | `sfs run COMMAND...` / `sfs lan on\|off\|peer MAC\|peer auto` | 常駐シェルの rshell から 1 行で実行する。シリアルでは実行中だけ /host が付く。LAN は on/off の次の起動から切り替わる。PC-98 では on 直後のシリアル経由の `sfs run` でも常駐を始める。更新の順は [08_build](08_build.md#lan-配信の起動)。詳細は `man sfs` |
| `recv` | `recv [host:PATH [LOCAL]]` | ファイル受信 (SerialFS または旧プロトコル) |
| `push` | `push LOCAL host:PATH` | SerialFS 経由でホストへファイル送信 |
| `tvdump` | `tvdump` | テキストVRAMダンプをシリアル送信 |

※ 起動時に自動的にrshellモードに入るため対話コマンドもホストと連携可能です。

ホストで `tools/rshell.py --status cmd "ls /nonexistent"` を実行すると、本文だけを表示し、続けて `echo $?` で得た終了値を返す（`exit` は追加送信せず 0）。通信や値の取得に失敗すると標準エラーに理由を出して 255 を返す。
LAN で出力が 8 KiB を越えると古い行が落ちる。その時は標準エラーに落ちた数を出し、残った最後の部分 (`hsync` の集計など) を表示して、終了値も同じように返す。

両ファイラと GUI の Programs は、基名が 1 字以上あり、末尾が `.bin` のファイルを実行候補とする。
拡張子の大文字・小文字は区別しない。Programs は 192 件を超えた分を「...」で示す。
一覧の取得に失敗すると途中の結果を捨て、次に Programs を開いた時に再試行する。

**ファイラ・ファイル管理コマンド** (cmd_filer.c):

| コマンド | 書式 | 説明 |
|---------|------|------|
| `filer` | `filer [dir]` | CUIファイラ (カーソル移動・Enter実行・拡張子関連付け)。起動した物が 0 以外で終わるか起こせないと、その文を残して鍵を待つ |

**その他の組み込みコマンド**:

| コマンド | 書式 | 説明 |
|---------|------|------|
| `losetup` | `losetup <path> <slot> \| -d <slot> \| -l [slot]` | スロット 0〜3 に既存の像を装着する。CD のイメージ (.cue など) は読み取りだけで、データが 2 本以上のファイルに分かれた像や 8 か所を超えて分かれる像は `cdimg -x` で .iso にしてから付ける。使用例は `help losetup`、詳細は [losetup.1](manpages/losetup.1)。 |
| `dd` | `dd <dev> lba=N count=M [file=PATH] [noerr]` | ブロックデバイスのセクタ読み出し。書き込みが途中で終わると、書き終えたセクタの次の LBA と書けたバイト数を出す |
| `export` | `export VAR=VALUE` | 環境変数の設定 |

**エイリアス**: `cls`→`clear`、`uname`→`ver`、`.`→`source`、`cat2`→`cat`、
`heap`→`mem`、`dev`→`lsblk`。

### §7-2 プログラム実行とPATH探索

| 実行方法 | 例 | 説明 |
|---------|------|------|
| 直接実行 | `./test2.bin` | カレントディレクトリのバイナリを実行 |
| コマンド名実行 | `test2` | 未知コマンド → `.bin` を補完して探索 |
| PATH探索 | `grep hello` | `$PATH` 内のディレクトリを順に探索 |

- `.bin` は名前に既にあれば足さない。`.bat`・`.sh` で終わる名前は `source` で実行する。拡張子の判定だけ英字の大小を区別せず、ファイルは入力した名前のまま探す
- 環境変数 `PATH` にコロン区切りでディレクトリを設定可能 (デフォルト: `/bin:/sbin:/usr/bin` — `config.h` の `SYS_DEFAULT_PATH`)
- 起動時に `/etc/profile` → `$HOME/.profile` の順で自動読み込み (環境変数・PATHの初期設定用)
- `*` や `?` などの簡単なワイルドカードもサポート

`df [-k] [PATH]` はマウント別の容量と空きを表示する。起動 FD には入らない。

`/usr/bin` には Normal で `edit` が入り、Full で `imgview`・`osriview`・`g3ddemo` も入る。
`edit` は画面に入る桁数と行数を使う (最大 240 桁×75 行。800×600 なら 100 桁×37 行)。

**外部コマンド** (`/bin` に配置、cdimg・cfg・grep・hexdump・less・v86 は `userland/cmds/`、ほかは `os32-userland/`):
`cal` `cdimg` `cfg` `df` `diff` `du` `find` `grep` `hclip` `hdate` `head` `hexdump` `ime` `imgconv` `less` `lpr` `man` `more` `mplay` `sleep` `sort` `stat` `tail` `tar` `tee` `touch` `v86` `wget` `wc`
(mplay(1) は MPEG 音声（Layer I〜III）・FLAC・Ogg Vorbis・AC-3・WAV と CD のイメージの音楽、MPEG-1・MPEG-2 の動画 (.mpg・.m1v・.m2v・暗号の無い .vob・.mp4・.mov・.mkv・.ts・.m2ts・.avi) と `.cue` が指す別ファイルの曲を再生し (AAC・H.264 は `MEDIA_PATENT=1` で自分で組んだ版だけ)、[cdimg](manpages/cdimg.1) は曲の一覧と .iso への書き出しを扱う。GUI の端末で mplay を起動すると、音だけの間は端末に時刻が出て窓を動かせる。動画で全画面に移り、終了時に机へ戻る)
(`ime` は FEP の有効化/辞書操作、`v86` は V86 モードでのゲスト起動 (`-g` は実機の ROM の INT 18h AH=31h/30h の I/O 記録 — [05 §5-5](05_drivers.md))、`cfg` は設定レジストリ `/etc/settings.db` の get / set / list / status / init / export — `docs/archive/settings/TASK_S2.md` §2)
(Host Services (KAPI v51 の host_*、WSL2 の `host_agent.py` が要る、`docs/archive/network/TASK_N3.md`): `wget <url> [file]` は URL 取得 (http_status 確定後にファイル作成、非 200 は捨てて終了 1)、`imgconv <元> <保存先>` はホストの `/file/<相対パス>` または HTTP(S) の画像を OSRI で保存し、`osriview <保存先>` で表示する、`imgview <元>` は同じ元を全画面で表示 (Esc で終了)、`lpr <file>|-` は本文をホストのプリンタへ (basename の空白・制御文字を `_` に、`-` は stdin)、`hclip get|put <file>` はホストのクリップボード読み書き (1〜4096B)、`hdate` はホスト時刻を 1 行表示 (RTC は設定しない)。終了コード: 0 成功 / 1 業務失敗 / 2 リンク / 3 usage / 4 ローカル I/O)
(`stat PATH...` は `sys_stat64` の結果を 1 パス 1 行で出す — 種別 / サイズ / `st_dev` (生値と `(dev_type << 8 | unit) + 1` の復号、[06_filesystem.md](06_filesystem.md) §6-1) / `st_ino` / mode / 時刻。存在しないパスは `stat: <path>: <理由>` で終了 1)
(`tar c|x|t` は ustar サブセットの束ね道具 — 通常ファイルとディレクトリだけ、100B 名、圧縮なし。圧縮は `lz4` を外で掛ける (`etc.tar.lz4`)。ホストの Python `tarfile` で読める — `docs/archive/settings/TASK_S6.md`)
(その他 `/sbin` に `install` `cdinst`、`/usr/bin` にアプリ群。詳細は [09_exec.md](09_exec.md) 参照)

**追加の外部コマンド** (PC-98 は NORMAL、PowerMac は HDD 導入時の `/bin`。起動 FD と RAM root には含まない)

| 書式 | 動作 |
|------|------|
| `sha256sum [-c] [FILE ...]` | SHA-256 を計算する |
| `md5sum [-c] [FILE ...]` | MD5 を計算する |
| `cksum [FILE ...]` | CRC とバイト数を表示する |
| `cmp [-s] FILE1 FILE2` | 二つのファイルをバイト単位で比較する |
| `tr [-d] SET1 [SET2]` | 標準入力の文字を置換または削除する |
| `cut -c LIST [FILE ...]` | UTF-8 の文字位置を 1 から数えて取り出す |
| `uniq [-c] [FILE]` | 連続した同じ行を一つにまとめる |
| `comm [-123] FILE1 FILE2` | 整列済みの二つのファイルを比較し、片方だけの行と共通行に分ける |
| `join [-1 N] [-2 N] FILE1 FILE2` | キーで整列した二つのファイルを共通のフィールドで結合する |
| `paste [-s] FILE ...` | 対応する行をタブで連結する |
| `fold [-w WIDTH] [FILE ...]` | 指定した幅で行を折り返す |
| `expand [-t N] [FILE ...]` | タブを空白に展開する |
| `unexpand [-a] [FILE ...]` | 行頭の空白をタブにまとめる |
| `split [-l N] [FILE [PREFIX]]` | 指定行数ずつ分割する |
| `strings [-n N] [FILE ...]` | 印字できる文字の並びを取り出す |
| `od [-e] [-b] [FILE ...]` | 数値で内容を表示する |
| `tsort [FILE]` | 空白区切りの前後関係の対を読み、依存順に並べる |
| `uuencode [-m] [FILE] NAME` | バイナリを印字可能な文字列に変換する |
| `seq [FIRST [STEP]] LAST` | 数列を 1 行に一つずつ出力する |
| `printf FORMAT [ARG ...]` | 書式に従って出力する |
| `rev [FILE ...]` | 行ごとに UTF-8 の文字の順序を逆にする。末尾の改行の有無を保つ |
| `gzip [-c] [-d] [-1 ... -9] [FILE]` | gzip 形式で圧縮する |
| `gunzip [-c] [FILE.gz]` | gzip 形式を展開する |
| `nkf [-wsej] [FILE ...]` | 日本語の文字コードを変換する |

### §7-3 パイプ・リダイレクト

シェルは標準入出力のリダイレクトとパイプラインをサポートします。

| 演算子 | 書式 | 説明 |
|--------|------|------|
| `>` | `cmd > file` | stdoutをファイルに書き出し (上書き) |
| `>>` | `cmd >> file` | stdoutをファイルに追記 |
| `2>` | `cmd 2> file` | stderr を上書き。内蔵命令の赤いエラーも対象 |
| `2>>` | `cmd 2>>file` または `cmd 2>> file` | stderr を追記 |
| `2>&1` | `cmd > file 2>&1` | その時点の stdout の先を stderr と共有 |
| `<` | `cmd < file` | ファイルをstdinとして入力 |
| `\|` | `cmd1 \| cmd2` | cmd1のstdoutをcmd2のstdinに接続 |

- 左から順に適用する。`cmd 2>&1 > file` では stderr は元の stdout に残る。`cmd > a 2>&1 > b` では stderr は a、stdout は b に入る
- 台本の各行は終了時に外側の入出力先に戻る。FD ごとの段と全アプリで同時に開ける先はどちらも 8 まで。パイプは入れ子を含めて同時に 2 本まで
- 段か接続先が満杯なら、その命令と後続の段を実行せず、台本を終了する (`$?` は 2)。既に作ったファイルは残る
- GUI 端末では、ファイルに向けた台本の中の外部命令は毎行断る。`2>&1` だけなら起動できる
- パイプは前の段が終わってから次の段を実行する。64 KiB を超える出力にも対応
  - 次の段は、先頭 64 KiB の控え、メモリの塊、`/tmp/os32-pipe<枠>.tmp`、書き溜めに残った分の順に読む
  - 空きを 4 MiB 残して 64 KiB の連続領域を取れなくなったら、残量にかかわらず書き溜め用に 64 KiB を確保する。満杯になってさらに出力が来た時だけ一時ファイルへ書く
  - 書き溜めを確保できない時や一時ファイルを開けない時、全量を書けない時は、理由を表示して後続の段を実行しない。終了値が 0 なら 1 にする
  - 読み切った塊はその場で返す。最後の参照が外れると残りのメモリを返し、一時ファイルを削除する。電源断で残ったファイルは同じ枠で次に開く時に空にする
- リダイレクトはカーネルのFDリダイレクトAPI (`sys_redirect_fd` 等) を使用
- `>` の出力は宛先ごとに最大 64 KiB ためてから書く。`2>&1` でも書いた順は変わらない。コマンドの実行中に別の窓から同じファイルを見ると、まだ書き出していない分は見えない ([第6部 §6-4](06_filesystem.md#6-4-fdリダイレクト-fd_redirectc--fd_redirecth))
- 出力先を開けない時は命令を実行せず `$?` は 2。書き込みに失敗した時 (書込み禁止・満杯など) は、命令の後にファイル名と理由を表示し、`$?` が 0 なら 1 にする
- フィルタコマンド (grep, wc, head, tail, tee, sort, more, less 等の外部コマンド) はstdin/ファイル両対応で、パイプラインと連携可能
- `ls` / `pwd` は `isatty(1)` で出力先を判定し、非TTY時は1行1エントリ形式で出力

### §7-4 入力機能

| 機能 | キー | 説明 |
|------|------|------|
| コマンド履歴 | ↑/↓ | 16件リングバッファ (`.history` に永続化、起動時に復元) |
| Tab補完 | Tab | 共通プレフィクス補完 (ディレクトリ探索含む) |
| Tab候補表示 | Tab×2 | 候補一覧表示 |
| カーソル移動 | ←/→ | 常駐シェルでは折り返しをまたいで 1 文字ずつ移動。全角も 1 文字として扱う |
| 行頭移動 | Home | カーソルを行頭に |
| 文字削除 | Del | カーソル位置の文字を削除 |
| 行クリア | PC-98: ESC、PowerMac: Ctrl+C | IME の未確定が無い時に入力中の行をクリア。PowerMac の単独の ESC は行を残す (操作は各機種の標準 OS に合わせる、POLICY_DEV §10「操作は各 arch の標準 OS」) |
| バックスペース | BS | カーソル左の文字を削除 |

**日本語入力**: 入力は `ime_getkey()` (KernelAPI) 経由で取得され、IME/FEP有効時は
UTF-8マルチバイト文字の入力・表示 (`shell_print_utf8`) に対応する。
未確定の文字がある間は ESC で読みを消すか、変換中なら読みに戻る (候補一覧では一覧を閉じる)。シェルの行は保持する。

#### 連文節で入力する

シェルで `ime on` を実行する。GUI の端末では Shift＋空白で日本語入力に切り替える。
初回は `IME: loading...` が消えるまで待つ。例えば `kyouhaiitenkidesu` と続けて打ち、
空白で「今日は｜いい天気です」に変換し、Enter で確定する。｜は文節の境目を示す。
反転した文節が操作の対象で、ほかの文節には下線が付く。

| 鍵 | 変換中の操作 |
|---|---|
| Shift＋←／→ | 前／次の文節へ移る |
| ←／→ | 1 字縮める／伸ばす。そこから後ろを変換し直す |
| 空白 | 次の候補へ進む |
| ↑／XFER | 一覧を開く。一覧内の ↑ は前、↓・XFER は次、←／→ はページ切替 |
| 一覧の 1〜9 | その候補を選んで次の文節へ移る |
| Esc／BS | 一覧を閉じる。一覧がなければ読みに戻る |
| F6・NFER／F7／F8／F10 | ひらがな／全角カタカナ／半角カタカナ／元の打鍵にする。F9 は予約 |
| ↓（一覧外）／Enter | 注目文節まで／全文を確定する。長い文が残ったらもう一度 Enter |

第一候補以外の漢字を選び直して確定すると、文節の先頭語を覚える。境目を動かしただけのときや、
かなへの変換では覚えない。同じ読みの自立語を覚えると別の文でもその表記が出ることがある。
1 語だけだと「いく」のようにひらがなが先になる語もある。二時・四時・五個などは候補を確認する。

起動時の `renbunsetsu ready` は連文節用の領域を予約できた印で、実際に表を読むのは初回の入。
`renbunsetsu off (memory…)` は空き不足、`renbunsetsu off (table)` は表が使えない状態、
`dictionary unavailable` は連文節辞書が使えない状態を示す。従来の辞書が使える場合は短く区切って変換できる。
辞書の更新は `hsync --fep-off` で行う。

### §7-5 スクリプトエンジン

シェルはバッチスクリプト実行機能を内蔵しています。起動時に `/etc/profile` が自動実行され、環境変数やPATHの初期設定が行われます。

| コマンド | 書式 | 説明 |
|---------|------|------|
| `source` / `.` | `source FILE` | 指定ファイルをスクリプトとして実行 |
| `if` | `if VAL1 == VAL2 CMD...` | 条件一致時のみ CMD を実行 (ELSE 分岐なし) |
| `goto` | `goto LABEL` | ラベルへのジャンプ |
| `return` | `return` | スクリプト実行を終了してシェルに復帰 |
| `ask` | `ask "prompt" VAR` | ユーザー入力を受け取り環境変数 VAR に格納 |

**ラベル定義**: 行頭に `:LABEL` 形式で記述。`goto LABEL` でジャンプ先を指定。

---

### §7-6 起動設定の移行と復旧

両機種の `/etc/system.cfg` は UTF-8 の JSON オブジェクト。BOM とコメントは使えない。
既定は改行込み 4095 バイトまで、入れ子はルート込み 32 段まで。空設定は `{}`。
同名は先頭が有効。型違いはその項目だけ、文書不正・過長は全項目が既定になり、保存も拒否する。

旧版から更新するときは停止中に原文を退避し、ホストで
`python3 tools/convert_system_cfg.py system.cfg.old system.cfg.new` を実行する。
失敗したら該当値を作業用コピーで直して再変換する。コメントは退避に残る。
変換後の各値を照合し、カーネル・shell・sh・gshell と一緒に入れ替える。元が不在なら作成不要。
起動後は `cat /etc/system.cfg`、`ver`、`kdebug` で確認する。

`os32gui -t 秒` は 0〜21474836 秒を保存して切り替える。引数なしなら既存の秒を 0 にする。
`sfs lan peer auto` は空文字列を保存する。

PowerMac の `GFX` は次の 4 つから選ぶ。

- `auto` (既定) は Rage 128 を先に試す。カードが無い時や部品を読めない時は Open Firmware の画面 (`of_fb`) で起動する。
- `rage128` は次の起動以降も設定が残る。カードが無ければ `[rage128] no card` と出て `of_fb` で起動する。
- `of_fb` は Rage 128 を使わずに起動する。画面が出ない時は `/etc/system.cfg` の `GFX` を `of_fb` に替える。
- `geforce` はカードが無ければ `[geforce] no card` と出て `of_fb` で起動し、設定は残る。カードの識別と資源の登録に成功すると、写像と部品読み込みの前に設定を `of_fb` に戻す (配布物に `geforce.mod` は無い)。

`RAGE128_STEP` は PowerMac の Rage 128 で、どこまで動かすかを決める実機の切り分け用の値。
1 = MMIO だけ、2 = CCE の PIO まで、3 = 輪まで、4 = 帰線の割り込みまで。無い時とほかの値は 4。`gfxmode rage128 <1〜4>` で、次の起動の画面と一緒に書く。段を省くと、保存済みの値をそのまま使う。
`os32gui mouse` は保存値を `real` / `keys` で表示し、`os32gui mouse real` / `os32gui mouse keys` は
`/etc/system.cfg` の `GUI_MOUSE` に `REAL` / `KEYS` を保存する。成功時は `GUI_MOUSE=KEYS (system.cfg)` などの保存内容と、次の GUI 起動から有効になる旨を表示する。
Start → Settings... の「ポインタ」は保存値を表示する。OK で保存に成功するとすぐ切り替わる。

Start → Settings... の「操作音」は `UISND` (0 切・1 入) に保存し、成功時に反映する。起動時に鍵が無いか読めない時は入。起動音にも効く。
Start → Settings... → Boot : GFX... でも次回起動の GFX を選べる。確認後に Save を押しても自動再起動はしない。
両機種で `gfxmode diag stripes|altwin|off` は診断用。PC-98 の `auto` は、起動のたびに GeForce → Trident → hal-emu → Cirrus → PEGC → 標準の順で最初に見つかった物を使う。名前を指定すると、その装置だけを試す。どちらも使えなければ標準の画面になる。

復旧例は `{"GUI":0,"GFX":"auto","KDEBUG":0}`。容量不足で一部だけ書かれた場合は FD から空きを確保し、
退避した JSON 全文を復元して再解析・照合後に再起動する。旧形式に戻す場合は像も一式戻す。

PC-98 では、BIOS で 16MB システム空間を切り離した機械で、`/etc/system.cfg` の JSON に
`"SYS16M": 1` を加えて再起動すると、条件を満たせば 15〜16MB を RAM に加える。
起動記録の `[mem] SYS16M: 1024 KB added` と `mem` で確認する。`not available` なら追加していない。
追加すると PEGC と Cirrus は使えず、PEGC 指定時は 16 色になる。鍵を消すか整数 0 に戻して再起動すると
既定の動作に戻る。PowerMac はこの鍵を読まない。

### gfxmode list と test

`gfxmode monitor` の行頭は 0 から始まる端子番号。例えば `0* VGA` は端子 0 が表示中。`gfxmode list [bpp] on <n>` は端子 n で使えるモードに絞る。端子は保存しない。

- `gfxmode test <bpp>|<WxH> [bpp] [Hz] on <n>` は monitor の端子番号 n で試す。終了時に元の端子とモードへ戻り、保存する場合も端子番号は残さない。
- `gfxmode second <n> <WxH> [bpp] [Hz]` は 2 つ目の画面を端子 n に出し、キー入力か 10 秒で閉じる。
- `gfxmode vblank` は 1 秒間の垂直帰線の回数を表示する。非対応なら `gfxmode: vblank is not available on this device` と表示する。
- `gfxmode gamma <r> <g> <b>` は赤・緑・青を各 0〜100 % で指定する。例えば `gfxmode gamma 100 70 70` は緑と青を弱める。
- `gfxmode dpms standby|suspend|off` は画面の省電力状態を試す。gamma と dpms はキー入力か 10 秒で終了し、ガンマは直線、電源はオンに戻る。失敗時は操作名とエラー番号を表示する。

両機種の通常インストールで `gfxmode list [bpp]` はモード番号・大きさ・深さ・垂直 Hz・水平 kHz を表示する。深さは 4・8・16・32。周波数不明は `-`、現在は `*`、推奨は `+`、インターレースは `i`、ダブルスキャンは `d`。現在の接続で使える行と、接続を限定しない行を表示する。Trident は 400 行で 70.1 Hz、480 行で 59.9 Hz。モニターの範囲を申告した機械では、Trident にも 800x600・1024x768・1280x1024 の行が増える。

`gfxmode monitor` は表示中の端子と接続を検出した端子を 1 行ずつ表示し、表示中の端子に `*` を付ける。端子の種類、モニタ名、推奨モードの解像度と周波数、水平・垂直周波数の範囲、最大画素クロック（未記載は `-`）、出所を表示する。GeForce の VGA・DVI は EDID で接続を見分けるので、線がつながっていても EDID が読めなければ行が出ない。名前や推奨モードを取得できないときはその項目を省く。範囲の記述子がなければ `EDID (no range given)`、表示中のモニタの範囲が不明なら `range unknown: 640x480@60 only`、接続を検出できてもモニタの情報が読めない端子は `no EDID`、固定の装置では `this device has fixed modes` と表示する。設定は変更しない。

`gfxmode monitor 30-81 56-76 110` の順に水平範囲（15〜200 kHz）、垂直範囲（40〜200 Hz）、最大画素クロック（10〜400 MHz）を指定する。モニタと配線が対応する値だけを指定すること。再起動後、EDID が読めない GeForce のアナログ出力で申告が有効になり、`monitor` に `(declared)` と出る。Trident では `list` の行が増える (`monitor` の表示は固定の装置のまま)。ほかの装置でも保存できるが、行は変わらない。`gfxmode monitor none` で申告を消す。

`gfxmode test <WxH> [bpp] [Hz]` は下記の set と同じ選び方で試す。例は `gfxmode test 800x600 16 60`。

`gfxmode test <bpp>` は今と同じ大きさ・画素クロック・水平と垂直の総数・同期極性と走査方式の行を試す。同じ深さなら現在の行、深さを変えるときは最小の該当番号を使う。今より浅い色も、該当する行があれば試せる (16 bit の画面で `gfxmode test 8`)。該当しなければ理由を表示して戻る。
色帯・階調・四隅の枠・大きさと深さが出た後、Enter で seen、ほかのキーで cancelled、10 秒で timeout として元に戻る。切替後の描画面の確保失敗でも画面を閉じて戻る。CUI で 8・16・32 bit が seen のときだけ `Keep this mode for the GUI? (y/N)` と聞く。y で同じ深さを保存し、それ以外は設定を変えない。Rage 128 では、ここで保存した値も次の起動から文字・GUI・アプリに使う。

`gfxmode set <bpp>` は今の大きさと周波数、`gfxmode set <WxH> [bpp] [Hz]` は指定した大きさで画面の行を保存する。深さを省くと今の深さを使う。周波数は四捨五入した整数 Hz で照合する。Hz を省くと 60 Hz に最も近い行を選び、同じ差なら低い方を使う。同じ Hz なら画素クロックが高い方を選ぶ。
大きさは 640×400～1920×1200、深さは 8・16・32、Hz は 40～200。今の接続で使える行のうち `i` と `d` を除く。
`gfxmode set 640x480 16 60` の保存先は `/etc/system.cfg` の `GFXMODE`（例 `640x480-16bpp@60`）。周波数が不明なら `@60` の部分は付かない。
Rage 128 では次の起動から、保存した大きさと色数を文字・GUI・アプリに使う。未設定時と `gfxmode set default` 後の既定は 800x600・16 bit。1920x1200・32 bit は起動時の走査用の窓に収まらないため、同じ大きさの 8 bit で起動し、GUI と全画面アプリで 32 bit に切り替える。

文字の画面から起動した全画面アプリも、`gfx2_draw_enter(0, …)` で保存した行を使う。保存した行を使えない時は、既定の画面でそのまま続ける。

保存した行には `gfxmode list` で `=` が付く。保存時に画面は切り替えない。GUI は次に起動するときに適用する。保存した行が見つからなければ 1 行知らせ、設定を残して既定の画面で続ける。行があっても設定できない時は戻り値を添えて知らせる。既定の描画面も開けない時は別の行で知らせ、GUI 起動を中止する。`gfxmode set default` で値を空にして装置の既定に戻す。保存できないときは `could not save` と理由の番号が出る。

### §7-7 待ちが続いた時の再起動

常駐シェルは、手元のプロンプトでの待ちが設定の分数だけ続くと再起動する (PC-98 と PowerMac で同じ)。
設定は `/etc/system.cfg` の `SHELL_IDLE_REBOOT`。数字だけの整数で、単位は**分** (`GSERIAL_TIMEOUT` は秒)。
キーが無い時と 0 は切。例: `{"GUI": 0, "SHELL_IDLE_REBOOT": 360}` (6 時間)。

| 場面 | 動き |
|------|------|
| 設定を読む時 | 常駐シェルが始まる時に 1 回。ファイルを直した後は、次の起動 (か GUI から CUI に戻った時) から効く |
| 数え始め | 手元のプロンプトを出す時。コマンドが終わった時、起動時の自動の rshell が閉じた時、空の Enter・行の取消の後も同じ |
| 数え直し | プロンプトでキーを打った時 (Enter が無くても数え直す。打っている最中には再起動しない) |
| 数えない間 | コマンドの実行中 (全画面アプリ・スクリプト・コマンドの中のキー待ちを含む)、rshell が開いている間、GUI の端末の sh |
| 再起動 | 経過が設定の分数に届いたら `sh: idle <分> min, rebooting` を 1 行出して、`reboot` と同じ再起動をする。予告の待ちと取消のキーは無い |
| 再起動の後 | 通常の起動。rshell は自動で始まるので遠隔の入口が戻る |

再起動で、それまでの画面 (rshell が抜けた理由など) は消える。
GUI で起動する設定 (`GUI` が 1) の機械では常駐シェルが走らないので、この機能は働かない。
