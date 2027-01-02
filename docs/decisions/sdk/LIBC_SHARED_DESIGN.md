# 通常のコマンドの C ライブラリを共有にする

> 出所: ユーザー「シェル内蔵コマンドが行きているのであればそれ以外はユーザーランドにメモリが置かれる分には増えても良い」。決定は DECISIONS U171 (U91 を置き換えた)。
> 状態: 確定 (2026-12-29)。Opus の起草 → Opus と sol のレビュー → 別の Opus の採否。
> 大きさは試作 (リンクまで) の実測。「計算」「推測」と書いた物は測っていない。動かした事はまだ無い。

## 0. 骨組み

- os32-userland の C のコマンド 46 本は、C ライブラリを `/sys/lib/libos32cmd.shlib` 1 本から使う。os32-v3 の中で組む物と Rust のアプリは静的のまま。
- 仕組みは libos32g3d・libos32snd と同じ (宣言 → カーネルが読んで張る → 表を通して呼ぶ)。**カーネル・形式・KAPI・ABI の世代は変えない。**
- 人が保つ物は「共有する関数の名前の一覧」1 つ。表・番号・入口・版はそこから道具が作る。
- 原本は、使う人が居なくなったら今と同じく返す。

## 1. 範囲

決まりは 1 行: **os32-userland の `commands` は共有、ほかは静的。**

| 物 | 形 | 理由 |
|---|---|---|
| os32-userland の `commands` 48 本 | 共有 | 両機種とも同じ一覧で全部リンクできる (試作) |
| 常駐シェル・gshell・`/bin/sh` | 静的 | 常駐の物は宣言を持てない。壊れた時の足場にもする |
| MINIMAL と起動 FD の命令 (install・cdinst・hsync・fdisk・fsck・less・grep・hexdump・lz4・cfg) | 静的 | 復旧に使う。MINIMAL の HDD と起動 FD に libos32cmd を載せない |
| os32-v3 のほかの命令・診断、Rust のアプリ、外の作者のアプリ | 静的 | 決まりを 1 行に保つ |

### 共有ライブラリが無い・合わない時の復旧

48 本 (df・du・find・stat・tar・gzip・md5sum・touch・head・tail・more・wget・man など) が使えなくなる。次は全部が内蔵か静的なので使える。

| する事 | 使う物 |
|---|---|
| 見る・写す・消す・作る | 内蔵 `ls` `cd` `pwd` `cat` `cp` `mv` `rm` `mkdir` `rmdir` `echo`、静的 less・grep・hexdump |
| 媒体 | 内蔵 `mount` `umount` `sync` `lsblk` `format` `hdprep` `dd`、静的 fdisk・fsck |
| ホストから取る | 内蔵 `serial` `rshell` `sfs` `recv` `push`、静的 hsync |
| CD・FD から入れ直す | 静的 install・cdinst (PowerMac の Minimal は hsync を持たないのでこちら) |
| 設定・画面・再起動・スクリプト | 内蔵 `set` `gfxmode` `reboot` `ver` `mem` `source` `if` ほか、静的 cfg・lz4 |

直し方は `hsync` 1 回か、CD の入れ直し。

## 2. 共有する関数

`build/shlib.mk` の `SHLIB_cmd_NAMES` に名前を並べる。**この一覧がそのまま公開の表**で、並びが番号になる。0 番は道具が `os32_cmd_init` を置く。版は中身から決まるので、並べ替え・削除も自由。

最初の一覧 (95 個、両機種で同じ。48 本に静的に残る C ライブラリの部品は、読むだけの `_ctype_` だけになる):

```
__assert_func __errno __getline __os32_libc_exit _close _exit _fstat _lseek _open _read _sbrk _stat _write
abort atexit atoi bsearch calloc close exit fclose fflush fgetc fgets fileno fopen fprintf fputc fputs fread
free freopen fstat fwrite getc getchar isblank iscntrl isdigit isspace isxdigit lseek malloc memchr memcmp
memcpy memmove memset nl_langinfo open os32_help_exists os32_help_show os32_ls os32_nano_trim os32_yield_tick
perror printf putc putchar puts qsort read realloc sbrk setbuf setlocale setvbuf snprintf sprintf strcasecmp
strchr strcmp strcpy strcspn strdup strerror strlcpy strlen strncasecmp strncmp strndup strpbrk strrchr strspn
strstr strtod strtol strtoll strtoul time unlink vfprintf vprintf vsnprintf write
```

**一覧に無い関数を使うコマンドが出た時**は、書く人は何もしなくてよい。
- 状態を持たない部品 (strncpy・rand など) は、静的な写しがそのコマンドにだけ入って動く。
- 状態を持つ部品 (stdio・locale・終了の表・割り当て) を引き込む時だけ、リンクが止まり、部品と引き込んだ元の名前を出す。その関数を一覧に 1 つ足せば通る。
- getopt と `environ` は、使うコマンドの側に一式が入る。共有側は使わないので分かれない。一覧に入れない (データを直に読む関数なので)。
- コマンドが同じ名前の関数を自分の `.o` で持つ時は、そちらが勝つ。共有側の中の呼び出しには効かない。
- 小数の `printf` は入れる (`-u _printf_float` をライブラリのリンクに付ける)。

## 3. 状態の持ち方

状態はライブラリの書き換わるページ (起動ごとの写し、1 ページ) に 1 組だけ置く。

| 物 | 置く所 | つなぎ方 |
|---|---|---|
| stdio・errno・locale・strtok・atexit・割り当て | 共有側 | `_impure_ptr` をコマンド側にも置き、起動時に共有側の値を入れる。ほかは関数を通る |
| ヒープの始まり | コマンドの `_end` | 起動時に渡す |
| `os32_crt_open_flags` (2 GiB を超えるファイルを開く印) | コマンド側 | 起動時に渡す。gzip・md5sum・sha256sum が今の強い定義で立てる。ほかは 0 |
| `kapi` | 両方 | 起動時に渡す |

- 割り当ての部品 (`nano_adapter.c`) は、`_end` を直に見る代わりに変数 `char *os32_crt_heap_start = _end;` を見る。静的の物は初めの値のままなので今と同じ。共有側では最初の割り当ての前に、コマンドの値に替わる。
- PowerMac の `shlib.ld` に `_end = .;` を足す (`__shlib_data_end` と同じ所。PC-98 には在る)。無いとリンクが止まる。

**長い読み込みの間の譲り**: `syscalls.c` に弱い変数 `os32_crt_read_yield = 0` を置き、`_read` は「立っていれば `os32_yield_tick()` を呼んでから読む」。`cmdlib.c` が 1 で定義する。
- 48 本の C ライブラリ経由の読みは、tick が進んだ時だけ譲る。命令ごとの指定は無い。os32-userland の `yield_read.c` と、cmp・cksum・md5sum・sha256sum の `--wrap` は消す。gunzip の `--wrap=main` は残す。
- 静的の物と常駐シェルは 0 のままなので、今と同じく譲らない (fsck・fdisk・外の作者のアプリ)。
- 48 本に、`sdk/README.md` の「譲らない所」で C ライブラリの読みを使う物は無い (DB・区画・`OP_INIT` 前の GUI は居ない。nkf と gzip は読み終えてから名前の付け替え・削除をする)。

## 4. 起動と終了

コマンド側の `.o` は `sdk/crt/shared.c` の 1 つ。crt0・crt0_c とこれで CRT になる (syscalls・help・割り当ての部品はリンクしない)。中身:

```c
#include "cmd_imports.h"              /* 道具が作る: OS32_CMD_VERSION と OS32_CMD_ENTRIES(X) = X(位置, 名前) … */
volatile OS32Import os32_cmd_library  /* .os32_imports 節、4 バイト境界 */ = {"libos32cmd", OS32_CMD_VERSION, 0};
struct _reent *_impure_ptr;
int os32_crt_open_flags __attribute__((weak)) = 0;
void _init(void)                      /* 強い定義。_start_c が main と --help より前に呼ぶ */
{ /* 表の 0 番 (base の先頭 + 32) を呼ぶ */ _impure_ptr = init(kapi, _end, os32_crt_open_flags); }
/* 入口: 名前ごとに別の節 .text.imp.<名前>、弱い定義。ファイル直下の asm、CPU ごとに 1 つのマクロ */
/* x86: movl os32_cmd_library+28,%eax ; jmp *位置(%eax)
   PPC: lis 12,…+28@ha ; lwz 12,…+28@l(12) ; lwz 12,位置(12) ; mtctr 12 ; bctr */
```

- 使わない入口は `--gc-sections` で消える。飛ぶだけなので、可変個数の引数・小数・戻り番地はそのまま通る (r12・CTR と EAX だけ使う)。
- `userland/lib/cmd/cmdlib.c` (ライブラリ側) は、`g3d_table.c` と同じ形のヘッダ (版と個数は 0、表は空)・KAPI 配置の刻印・`kapi`・`os32_crt_read_yield = 1`・`os32_cmd_init(api, heap_start, open_flags)` だけ。init は 3 つを代入して `_impure_ptr` を返す。
- `main` の戻り・`exit`・`_exit`・`abort` は共有側を通る。crt0_c の弱い参照 `__os32_libc_exit` は入口が受けるので、戻った時も atexit と書き出しが済む。子は自分の写しを持ち、親の状態に触れない。
- 読めない時はカーネルが `main` より前に止める。今ある文で、両機種とも同じ:
  `Error loading /sys/lib/libos32cmd.shlib: cannot open` / `version mismatch` / `invalid library` / `out of memory`

## 5. メモリと寿命

- 原本はアプリのメモリと同じページの池に置く。親と子、GUI の別の窓が同時に使う間は 1 つを共用し、最後の利用者が終わると返す。今の仕組みのままで、カーネルは 1 行も変えない。
- 次の起動はファイルを読み直すので、置き換えた後は再起動なしに新しい物が効く。置き換える前から動いているコマンドが別の窓に残る間は、新しいコマンドが `version mismatch` で止まる。そのコマンドを終えれば動く。

## 6. ビルドと SDK

**ライブラリ** (`build/shlib.mk`): `SHLIBS` に `cmd` を足す。材料は `cmdlib.c`、静的の物と同じ `syscalls.o`・`makebuf.o`・`help.o`、`$(NANO_LIB)`。残す名前 (`ROOTS`) は `os32_cmd_init`・一覧・`_printf_float`。2 つの基底のリンクは今の規則がそのまま行う。`-lgcc` は Rust の部品がある時だけ付く今の条件を外し、いつも付ける。

**道具** (`tools/mkshlib.py`): `--names <一覧>` と `--imports <出力ヘッダ>` を足す。順:
1. 今ある ELF との照合を、書き換える前の像で行う。
2. 表 (0 番 = init、続けて一覧の順) を、元の像と別基底の像の両方に、それぞれの番地で書く。個数も書く。
3. 2 つの像の差から再配置表を作る (今と同じ)。
4. 版 = CRC32 (版の欄を 0 にした像 + 再配置表 + 名前の並び)。本体のヘッダと出力ヘッダに同じ値を書く。
5. 今ある版・個数・番地の照合の行は形を変えない (検査の変異の目印になっている)。

**リンクの確かめ**:
- `sdk/link_guard.py`: 割り当ての部品の照合を、app.ld の時だけでなく、`libos32nano.a` を読み込んだリンクでも行う。
- `sdk/allocator/check_link.py`: `os32_cmd_library` を持つ `.o` (= `shared.o`) は定義の数え上げから外す。割り当ての部品が静的に混ざれば、今ある「receipt が要る」で止まる。加えて、この `.o` がある時に `__sf`・`__atexit`・`__atexit0`・`__global_locale`・`_impure_data` のどれかの定義が居れば止め、部品の名前と、リンク地図の「誰が引き込んだか」の行を出す。
- `sdk/allocator/nano_inputs.json` の指紋 2 つ (上の `check_link.py` と `nano_adapter.c`) を書き直す。

**SDK**:
- `sdk/target_profile.py` に `crt_shared` (crt0・crt0_c・shared の 3 つ) を両機種に足し、`SDK_FIELDS` と `target_profile_cli.py` の `PATH_FIELDS` と `build/sdk.mk` の `SDK_CRT` に入れる。
- `build/app-rules.mk` に `shared.o` の規則。**`shared.o` は `cmd_imports.h` に、`cmd_imports.h` は `libos32cmd.shlib` に依存させる。** これで `make sdk` 単独と並列でも、ライブラリ → `shared.o` → SDK → os32-userland の順になる。
- `sdk/command.mk`: 変数 `SHARED` (共有で組む C のコマンドの名前、既定は空) を見て、名前ごとに CRT を選び、共有の時は `$(nano)` をリンクから外す。前提条件の CRT も同じ選び方にする。Rust の規則は変えない。
- **外の作者は何も変わらない (静的)。** `SHARED` は OS と一緒に配る物だけに使う、と `sdk/README.md` に 1 行書く。SDK に `libos32cmd.shlib` は入れない。

**os32-userland**: `Makefile` に `SHARED ?= $(NAMES)` を 1 行 (`command.mk` を読む前)。`utils.mk` の CRT と割り当ての部品の選び方を `command.mk` と同じにし、譲りの細工を消す。命令のソースは変えない。
**注意**: 新しい `.o` には世代の刻印が要る (今の CFLAGS で組めば付く)。入口の asm は節を元に戻す。

## 7. 配備

- `userland/deploy.yaml` に libos32snd と同じ形の 1 組 (`/sys/lib/libos32cmd.shlib`、タグ `programs`)。NORMAL に入り、CD・HostDrv・hsync の一覧はそこから出来る。MINIMAL の HDD と起動 FD には、これも 48 本も入らない。
- **hsync**: 引数なしの `hsync` は `/sys` を外すが、`libos32cmd.shlib` の 1 本だけは写す。コマンドと版が揃う物だから。`/sys/lib` のほかの物は今と同じく外す。
  - `main` の `sync_directory(src, dst, 0)` の後で、全体同期・復旧でない・中断していない時に、この 1 本を `sync_file` で写す (元 `/host` + パス、先 `g_root` + パス、一覧の項目は `inventory_entry`)。走査の除外の条件は変えない。
  - `note_target` は、この 1 本では「シェル再起動が必要」の印を立てない。始めに出す「sys は既定で除外」の文に、この 1 本は写すと足す。空きの見積もりには数えない (足りなければ `sync_file` の今の失敗になる)。
- `hsync` 1 回で 48 本とライブラリの両方が揃う。途中で止まった時も `hsync` をもう 1 回。`hsync bin` や `hsync sys` だけを打った時は片方だけ新しくなり得る。その時も `hsync` で直る。

| 状態 | 起きる事 |
|---|---|
| 片方だけ新しい | `version mismatch` |
| ライブラリが無い | `cannot open` |
| 途中で切れた・形が壊れた | `invalid library`。版は組み合わせの照合で、中身の化けは見つけない (今のほかのライブラリと同じ) |

## 8. 段

行数は推測。段は順に進め、3 段をまとめて main に入れる。

| 段 | 中身 | 触るファイル | 行数 | 読む節 |
|---|---|---|---:|---|
| 1 ライブラリと SDK | 本体・道具・確かめ・選び方・配備の 1 組 | 新: `userland/lib/cmd/cmdlib.c` (30)・`sdk/crt/shared.c` (55)。直し: `tools/mkshlib.py` (45)・`build/shlib.mk` (25)・`sdk/crt/syscalls.c` (3)・`sdk/allocator/nano_adapter.c` (3)・`check_link.py` (12)・`nano_inputs.json` (2)・`sdk/link_guard.py` (4)・`sdk/link/ppc/shlib.ld` (1)・`sdk/target_profile.py` (4)・`target_profile_cli.py` (1)・`build/app-rules.mk` (4)・`build/sdk.mk` (2)・`sdk/command.mk` (10)・`userland/deploy.yaml` (3)、os32-userland の `Makefile`・`utils.mk` の CRT の選び方 (8) | 約 210 | §2〜§4・§6 |
| 2 切り替え | 48 本を共有にし、hsync で揃うようにする | os32-userland の `Makefile`・`utils.mk` (譲りの細工を消す)・`yield_read.c` (消す)、`userland/system/hsync.c` (15) | 約 +20 −25 | §1・§3・§7 |
| 3 受入と文書 | 両機種で動かし、文書を直す | 下の文書 | 約 40 | 全部 |

**段 1 の終わり**: 両機種の `make all` が通り、`SHARED="wc printf"` で組んだ 2 本を**両機種のゲストで動かす**。
- `wc <ファイル>` (stdio・割り当て・戻った時の書き出し)、`wc --help` (main より前)、`printf '%.2f\n' 3.14159` (可変個数と小数)。
- 版の違うライブラリに替えると `version mismatch` で止まる事。
- 動かなければ段 2 に進まず PM に返す。os32-userland の `SHARED` の既定は、この段では空のまま。

**段 2 の終わり**: `SHARED ?= $(NAMES)` で 48 本が両機種でリンクできる。`hsync` 1 回で §8 の受入 3 が通る。PC-98 の起動 FD の容量の検査が通る (hsync と静的の命令が数十〜約 200 B 増える。hsync のページの余りは PC-98 で約 660 B)。

**段 3 の受入** (利用者の入口から、両機種で同じ手順):
1. `wc`・`sort`・`tr` (比較の関数を渡す)・`seq 0 0.1 1`・`gzip`→`gunzip`→`cmp`・`tar`・`man`・`sleep --help`・パイプの途中の終わり・Ctrl+C。
2. GUI の端末で大きいファイルの `md5sum` 中に、別の窓が動く。別の窓でも `wc` が動く。
3. `libos32cmd.shlib` を別の名前へ移すと、48 本が文を出して止まり、内蔵と hsync は動く。`hsync` だけで直る。
4. 終了後の `mem` の空きが、起動前と同じに戻る。
5. CD の Minimal と Normal の入れ方が通る。

**触る今ある検査** (足さない。落ちた物の期待を新しい形に合わせるだけ): `sdk_external`・`utils`・`utils_external`・`kapi_sync`・`shlib_reloc`・`ppc_sndl_image`・`ppc_gui_shlib_image`・`gfx2_draw_abi`・`gfx2_mpeg_export`・`package_machines`・`ring3_instructions`・`third_party_licenses`・`link_layers`・`hsync_samesize`・`hsync_boot`・`hsync_space`。正しい組は os32-touched-checks で引く。

**文書**: `docs/09_exec.md` (共有ライブラリの表の行)、`docs/design/mm/shlib.md` (一覧に 1 本)、`docs/design/sdk` の crt と allocator (起動時に渡す物)、`sdk/README.md` (`SHARED` の 1 行、48 本の読みは譲る事)、`docs/08_build.md` (`hsync` が写す 1 本、組む流れ)。

## 9. 見込み (PC-98 / PowerMac)

| 項目 | 今 | 後 |
|---|---:|---:|
| 48 本の合計 (試作の実測) | 1,710,176 / 2,441,280 B | 613,504 / 720,016 B |
| ライブラリ (同) | — | 75,192 / 103,040 B |
| 差し引き | — | **1,021,480 / 1,618,224 B 減** |
| `wc` 1 本 (同) | 21,280 / 33,712 B | 4,236 / 4,236 B |
| `wc` 1 回に読む量 (計算) | 21,280 / 33,712 B | 79,428 / 107,276 B |

- メモリ (計算): 動いている間だけ原本 72 / 100 KiB。コマンド 1 本は平均 18 / 30 KiB 減るので、1 本だけ動かす時は増え、同時に 5 本 / 4 本ほどで元が取れる。終われば 0 に戻る。
- 起動 1 回ごとに 1 個余分に読むので、少し遅くなる。時間は測っていない。気になった時の足し方は §10。

## 10. 入れない物

- **原本を残す仕組み。** 使ってみて遅さが気になった時に、後の段で足せる (空きが 2 MiB 以上なら残す・起動がメモリ不足なら全部返す・使われていない版違いは読み直す、の 3 か所、カーネル約 12 行の推測)。ライブラリとコマンドの側は変わらない。
- 入った関数を全部公開する形 (内側の関数・割り当ての私有の関数・コンパイラの補助まで選り分けが要る)。
- 静的の予備を持たせる・無い時に静的で続ける形、版の範囲や古い版の受け口 (U152)。
- `libos32msg`・`libos32host`、GUI のライブラリ、Rust のアプリとの共用。新しい検査と、共有・静的を比べる検査 (U156)。

## 11. 自信のない所

1. 実際に動かした事が無い。特に PowerMac の可変個数・小数と、`_impure_ptr` のつなぎ。段 1 の終わりで確かめる。
2. 起動ごとに 72 / 100 KiB 余分に読む時の体感。
3. PC-98 の起動 FD の空き。静的の命令がページの境目を越えると、1 本で 4 KiB 動く。段 2 の終わりで見る。

**ユーザーに決めてもらう事**: 無し。
