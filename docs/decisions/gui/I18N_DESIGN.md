# I18N (表示の多言語化) 詳細設計 r2

> 出所: PM の作業置き場 `~/os32-tmp/run/i18n/DESIGN.final.md` (2026-12-23 確定)
> 状態: **現行 (2026-12-23)** — 表示の多言語化の設計 (確定)。段の状態は票 TASK_I18N が持つ

> 基点 main b97b327 (KAPI v106)。票 `docs/tasks/gui/TASK_I18N.md` の §2 の決定はそのまま使う。この 1 枚で通じるように書いた。読み取りだけで、ビルド・試験はしていない。大きさと時間は仮の数で、段 1 の終わりに実測して決め直す。未決は無い (r1 の U1〜U3 は PM が決めた: system.cfg の `LANG`・既定は英語・hsync は触らない)。

## 0. r1 → r2 の変更

| ID | 変更 |
|---|---|
| (a) | GUI のプログラムと常駐シェルは起動時に読む (決定 3)。外部の短いコマンドだけ、最初に文言を出す時に 1 回で読む。決定 3 からのずれはここだけ |
| (b) | 自前の書式の核をやめた。訳文を先頭から読み、変換 1 つごとに引数 1 つを今ある書式処理に渡す前処理にした。1 行の上限の buf は無い |
| (c) | PO は標準ライブラリだけの部分読みのまま。使う構文だけ受け、知らない構文は行番号つきで断る。msgfmt で読める PO を保つ |
| (d) | 番号は key の CRC32。今ある key どうしの衝突だけ断る。使用済みの番号の台帳も実行時の型の照合も持たない (バイナリと messages.db は同じ配布の組) |
| (e) | 生成物はコミットしない。C は `$(BUILD_OUT)/gen/i18n/`、Rust は各 crate の build.rs が OUT_DIR に作る。`--check` は無くなった |
| (f) | 読み込みの途中のどの失敗でも、読んだ分を捨てて全部英語。読み直し (`reset`) は作らない。状態は 4 つ → 2 つ |
| (g)・A2 | Language の行は起動ページでなく Settings の本文 (PowerMac は起動ページの候補が 0 で選べない) |
| (g)・A3 | 複数のバイナリに入るソース (`userland/shell/bootcfg.c` は shell と gshell の両方) の文言は common だけ |
| A4 | `sys/platform/pc98/platform_bootgfx.h`・`powermac/platform_bootgfx.h` の `BOOTGFX_REASON` の日本語も common へ移す |
| A1 | Settings の本文はバイト数 × 8 で幅を数えている (`modal.rs` の 2 か所)。段 3 で桁で数え、見本の位置を文言から決め、行の buf を広げる。生成器はバイト数も見る |
| A7 | common を自分の区分で上書きした key は、その区分の ja が欠けたら断る |
| A9 | 未使用の検査は生成物を探さない |
| A10 | 触るビルドの規則と試験の台を §6 の表に書いた |
| (h) | rshell でも同じ言語で出る。受入・計測の台本は `LANG` なしで回す。訳さない行の一覧を §5 に |
| (i) | install・cdinst は最後の段。調べ直すと install・cdinst に日本語の文言は無かった (grep の 2 件はコメント `install.c` の `copy_directory`・`inst_disk.c` の `inst_check_path`)。system の日本語は全部 hsync |
| (j) | 段 1 の終わりに実測して予算を決め直す。段 2 を「書式」だけにし、並べられる段は 1 組だけと書いた |
| sol P2 | 原文と訳文の書式は生成器が照らす (msgfmt の検査は key が msgid なので効かない)・文言を足す手順・配備の道・英語の時の画素・移す前に試験の照合を見る・PowerMac の確かめを書式と install の段にも |
| 削った | 一律 78 桁の検査、`os32_msg_reset`・`os32_msg_state`、512 B の buf |

## 1. 今の姿 (正規表現の目安、±20%)

| 場所 | 出力の行 / 文字列の候補 | 日本語 |
|---|---|---|
| gshell (`startmenu.rs` の `root_label`・`modal.rs`・`taskbar.rs` の `draw`) | 91 / 約 165 | 7 |
| libos32gui (ほぼ kdebug の行) | 6 / 12 | 0 |
| GUI のアプリ (filer・edit_gui・about) | 89 / 112 | 0 |
| シェルの組み込み (`cmd_file.c` の `refuse_same_file`、help 表 65 行) | 483 / 約 780 | 18 (15 は `mem` の診断) |
| 外部のコマンド (`userland/cmds`) | 321 / 約 420 | 0 |
| system (install・cdinst・hsync・gfxdiag) | 415 / 約 560 | 125 (全部 hsync) |
| 製品の合計 | 約 1,400 / 約 2,050 | 約 150 |

- 書式: `%s` 534・`%d` 355・`%u` 237・幅つき 16 進 112・`%lu` 23・`%c` 5。`%ld`・幅つき `%s`・`*`・浮動小数点は 0。
- 出す口: シェルは `g_api->kprintf` (413 行、v の付く口は無い `sdk/kapi.json` の kprintf の項)、外部のコマンドは newlib nano の `printf` (275 行)、Rust は `b"..."` と `put()`・`put_i32()` のつなぎ (`format!` は使っていない)。
- 日本語は今も出ている: CUI は PC-98 の KCG ROM (JIS X 0208) と PowerMac の東雲 16、GUI は半角 8・全角 16 の升 (`textcore.rs` の `cols_at`)。OpenType (T7b) は main に入り NP21/W で受入済み。
- SQLite: PC-98 は部品 (起動 FD に無い `packages.yaml` の fep の行)、PowerMac はカーネルに静的 (`ppc_kernel.c` の `platform_boot_run`)。製品の DB は `/db/` (`deploy.yaml` の `/db/` の行)。
- polib・msgfmt は入っていない。

## 2. 決めた形

| 事 | 形 |
|---|---|
| 原文の正典 | `assets/i18n/en.po` (msgctxt = 区分、msgid = key、msgstr = 英語)。訳は `ja.po`。冒頭に「意味が変わる時は新しい key」と書く |
| 区分 | `common` と `app:<名前>`。引く順は自分 → common。複数のバイナリに入るソースは common だけ |
| 番号 | key の CRC32 (生成器が計算)。区分 ∪ common の中の衝突は断る |
| 翻訳表 | `/db/messages.db` (settings.db と分ける。配備が上書きする)。英語の行は入れない |
| 口 | 新設の `libos32msg` (`userland/lib/msg/`、KAPI の共有ヘッダだけに依る)。KAPI は足さない |
| 言語の指定 | `/etc/system.cfg` の `"LANG":"ja"`。既存の `bootcfg_get` (v105) で読む |
| 読む時 | gshell・GUI のアプリ・常駐シェル・sh は起動時。外部のコマンドは最初の文言で |
| 失敗 | 黙って全部英語。画面に警告は出さない |
| 反映 | 次に起動したプログラムから (常駐シェルと gshell は次の起動) |

スキーマ (`mk_settings_db.py` と同じく決定的に作る):
```sql
CREATE TABLE meta(schema_version INTEGER NOT NULL);
CREATE TABLE messages(lang TEXT, scope TEXT, id INTEGER, key TEXT, text TEXT NOT NULL,
                      PRIMARY KEY(lang, scope, id)) WITHOUT ROWID;
```
読む文は `SELECT id, text FROM messages WHERE lang=?1 AND scope=?2 ORDER BY id` を自分の区分と common で 2 回 (主キーの順、並べ替え無し)。

## 3. 生成器 `tools/gen_messages.py` (新設、標準ライブラリだけ)

- 読む PO の構文: `msgctxt`・`msgid`・`msgstr`・行の継ぎ・`#,` (fuzzy)・`#.`・`#:`・`#~`・空の msgid のヘッダ。それ以外 (`msgid_plural` など) は行番号つきで断る。独自の書き方はしない (幅の上限は標準の抜き出しコメント `#. max-cols: N`・`#. max-bytes: N` に書く)。
- 出す物: `msg_common.h` と `msg_<区分>.h` (common を取り込み、同じ key は自分の区分が勝つ)、`--rust` で `.rs`、`$(BUILD_OUT)/messages.db`。
- 落とす: key の文字種 `[a-z0-9_.]` と 31 B、(区分, key) の重複、CRC32 の衝突、`.` を `_` にしたマクロ名の衝突、原文の変換が §4 の集合の外、訳文と原文で (番号, 型) の集合が違う、訳文に変換が 2 個以上あるのに番号が無い・混在、ja の字が JIS X 0208 の外 (`shift_jis` で符号化できない)、`max-cols`・`max-bytes` 超え、ja.po に en.po に無い key、common を上書きした key の ja の欠け、en.po の名前が `userland/` と `platform_bootgfx.h` のどこにも出てこない。
- 件数を出すだけ: 言語ごとの未訳 (fuzzy は未訳)。訳が無くてもビルドは通り、英語で出る。
- 文言を足す手順: en.po に 3 行 → ソースで `M_KEY` を使う → `make`。訳は後から ja.po に足せる。
- 配備: `userland/deploy.yaml` に 1 行 (`guest: /db/messages.db`、`tags: [data]`、fep.db の行と同じ)。HostDrv・NHD・CD の .PKG・hsync は同じ一覧から出る。起動 FD は `boot`・`minimal` だけなので入らない。開いたままにしないので hsync の置き換えは通る。PowerMac の像の一覧は段 1 で実物を確かめて同じ行を足す (未確認)。

生成物の置き場 (実物を読んで決めた。回してはいない):
- Rust: `tests/gfx/gfx2_wm_gx.py` の `rustc` が gshell の build.rs を組んで走らせ、ソースは `include!(concat!(env!("OUT_DIR"), ...))` で読む (`ffi.rs`)。build.rs から生成器を呼べば、この試験にも見える。filer・edit_gui・about には build.rs を足す (各 10 行)。
- C: Make の規則で `$(BUILD_OUT)/gen/i18n/` に作り `-I` で渡す。試験の台 9 本がシェルのソースを直に `#include` している (`cmd_sys.c` 4・`bootcfg.c` 3・`cmd_base.c` 2 ほか)。これらは `tests/support` の関数 1 つ (新設、生成器を一時の置き場に走らせて `-I` を返す) を使う。

## 4. 使う側の形

```c
/* msg_sh.h (生成) */
#define M_CANNOT_OPEN  0x1F6EB15DUL, "%s: cannot open '%s': %s\n"   /* CRC32("cannot_open") */
#define MSG_SH_BUF_BYTES 24576UL    /* 全言語で最大の、番号表 + 訳文 */
/* 今 (cmd_file.c の `shell_copy_stream`) */ g_api->kprintf(ATTR_RED, "%s: cannot open '%s': %s\n", cmd_name, src, fs_strerror(rc));
/* 後 */               sh_msg(ATTR_RED, M_CANNOT_OPEN, cmd_name, src, fs_strerror(rc));
/* 外部のコマンド: printf("...", a) → os32_msg_printf(M_XXX, a);   引数の無い文字列: os32_msg(M_XXX) */
```
```rust
/* 今 (startmenu.rs の `root_label`) */ IT_PROGRAMS => b"Programs\0".as_slice(),
/* 後 */                   IT_PROGRAMS => msg::tr0(m::PROGRAMS),      // m::PROGRAMS: Msg { id, en: b"Programs\0" }
/* 今 (boot.rs の `draw`、put 3 行) → 後 */ msg::format(&mut buf, &mut n, m::GFX_NEXT_BOOT, &[Arg::Str(val)]);
```
ja.po: `msgctxt "common"` / `msgid "cannot_open"` / `msgstr "%1$s: '%2$s' を開けません: %3$s\n"`。GCC の `-Wformat` は原文のリテラルと引数を今と同じに照らす。

宣言 (全部新設、`userland/lib/msg/os32_msg.h`、C89):
```c
typedef union { long i; const char *s; } OS32_MsgArg;
typedef struct { void (*text)(void *ctx, const char *p, unsigned len);
                 void (*arg)(void *ctx, const char *spec, char conv, OS32_MsgArg a); } OS32_MsgSink;
void        os32_msg_bind(const char *scope, void *(*alloc)(unsigned long), unsigned long cap);
int         os32_msg_load(void);                          /* 今読む。0 = 英語、1 = 訳あり。2 回目からは結果だけ返す */
const char *os32_msg(unsigned long id, const char *en);   /* まだなら読んでから引く。GCC の format_arg(2) */
int         os32_msg_collect(const char *en, va_list ap, OS32_MsgArg *a);   /* 原文の型で引数を取る。最大 9 個 */
void        os32_msg_walk(const char *fmt, const OS32_MsgArg *a, int n, const OS32_MsgSink *s, void *ctx);
int         os32_msg_printf(unsigned long id, const char *en, ...);         /* 別の .o。format(printf,2,3) */
```

書式の前処理 (b):
- 扱う変換は `%[-0][幅][.精度][l]{s,d,i,u,x,X,c}` と `%%` (今の製品にある物の全部)。訳文は `%n$` を前に付けられる。
- `os32_msg_walk` は文を先頭から読み、地の文は `text` に、変換は `n$` を除いた 1 つ分の指定と引数 1 つを `arg` に渡すだけ。文字にするのは受け取った側の今ある処理。
- 外部のコマンド (`os32_msg_printf`): 選んだ文に `$` が無ければ `vprintf(fmt, ap)` にそのまま渡す (今と同じ)。有れば引数を取ってから歩き、`arg` は `printf(spec, 値)`、`text` は `fwrite`。
- シェル (`sh_msg`、シェルの中の新設): kprintf に v の口が無いので、英語の時も同じ歩き方で `g_api->kprintf(attr, spec, 値)` に 1 つずつ渡す。地の文は 64 B ずつ UTF-8 の境界で切って順に出す (切り捨てない)。`cmd_output.h` の `kprintf` の割り込みの印は今と同じく出力ごとに通る。
- Rust (`msg::format`、新設の薄い包み 1 本を `#[path]` で取り込む): 同じ `os32_msg_walk` を呼び、`text` は今の `put`、`arg` は `%s` → `put`・`%d` `%u` → `put_i32`。それ以外の変換を持つ文言は `.rs` に出さない (使うとコンパイルで落ちる)。書く先は呼び手が今持っている buf。

読み込み:
- `bind` は静的な 3 語を置くだけ。`load` は `bootcfg_get("LANG")` を呼び、無い・`en` なら 0 で終わる (確保もしない、SQLite も開かない)。
- それ以外は `alloc(cap)` → 既存の `db_open_existing("/db/messages.db", 0)`・`db_prepare_only`・`db_bind_text`・`db_step`・`db_column_int`・`db_column_text`・`db_finalize`・`db_close` で 2 回読んで閉じる。間に yield しない。
- 塊は [自分の区分の (id, 位置) 表 | common の表 | 訳文]。引く時は自分 → common の順に二分探索。捨てるのはプロセスの終わり。
- 確保できない・開けない (部品が無い時の `OS32_ERR_NOSYS` を含む)・prepare・bind・step の失敗・`cap` に入らない、のどれでも件数を 0 に戻して閉じ、0 を返す (f)。
- `bootcfg_get` は v105 の口なので、文言を入れた段でそのプログラムの `build/app.conf` の要求版を 105 にする (今は shell 93・gshell 90・cfg 50)。
- 英語だけの時の費用: プロセスごとに 1 回 system.cfg を読む (1 ページ以内)。文言を出さない外部のコマンドは 0。

## 5. 言語の指定と表示

- `LANG` は `lib/bootjson.c` の `bootjson_kind` の表に文字列の種類を 1 つ足す (小文字 2〜3 字だけ通す、約 8 行、両機種同じ)。
- CUI: 組み込み `lang [en|ja]` を新設 (`kdebug on|off` `cmd_sys.c` の `cmd_kdebug` と同じ形)。引数なしは `LANG=ja (system.cfg)` の 1 行。
- GUI: Settings の本文に `Language : English / 日本語` の行を足し、OK で既存の `bootcfg_save` (`lib.rs`) を呼ぶ。言語の名前は訳さない。
- SQLite の無い時・messages.db が無い・壊れている・その言語の行が無い時は英語で動く。

| 事 | 決め方 |
|---|---|
| 幅 | 半角 1・全角 2 (今の `textcore::cols_at`)。幅を数える関数は 1 つにして、描く・並べる・当たりを見るの 3 つで同じ値を使う |
| gshell の固定幅 | `START_W` 56 (`taskbar.rs`)・`BTN_W` 72 (`modal.rs`)・メニューの幅 (`startmenu.rs`) を「今の値と、文言の幅 + 余白 16 px の大きい方」にする。英語は今の値のまま (Start 40 + 16 = 56、Cancel 48 + 16 = 64 < 72) で画素は変わらない。「スタート」64・「キャンセル」80 は広がる |
| タスクバーの窓の名前 | 窓のボタンに入る 11 桁まで。UTF-8 の字の境でだけ切り、バイト数では切らない (`taskbar.rs` の `copy_label`)。「エディタ」は 8 桁で全部出る |
| Settings の本文 (段 3) | 桁で数える。色の見本は 24 桁固定 (`modal.rs`) をやめ文言の右に置く。行の buf 64 B を 128 B に。上限の残る文言は `max-cols`・`max-bytes` で生成器が断る |
| CUI | 80 桁を超えた分は今と同じく折り返す。検査はしない |
| 字と色 | 訳文は JIS X 0208 の中だけ。色は変えない |
| rshell | 画面と同じ言語の UTF-8 がそのまま流れる (今の日本語の行と同じ道) |

訳さない物: コマンド名・オプション・`usage:` の構文の行・help 表の引数の欄。機械が読む行 (`KEY=値 (system.cfg)`、`OK`・`MISSING`・`CORRUPT` などの状態の語、`rc=`・`ERR_*`・`PASS`・`FAIL`・試験の結果の行、`RSH READY`・`gs:`・`GS OUT`)。シリアルと kdebug の記録、`userland/diag`・`tests`・Rust の試験アプリ、カーネル、hsync、`mem` の診断 (`cmd_sys.c` の `cmd_mem`)。

受入を壊さない決め方:
- CI の像・NP21/W と pc98emu の受入・計測・実機の普段の像は `LANG` を書かない (英語)。日本語を見るのは I18N の受入の項目だけ。
- 原文を en.po へ移す時は 1 バイトも変えない。段ごとに、移すファイルの文言を `tests/`・pc98emu の台本で grep して、照らしている所を先に一覧にする (例: `tests/fs/stage2.py` の `reset` の `Usage: install`・`HDD Installer`)。
- 今ソースに日本語で書いてある画面の文言 (gshell 7・シェル 3・bootgfx 2) は、その段で原文を英語にし、今の日本語を ja.po に入れる。`LANG` の無い像では英語になる。install・cdinst は今も全部英語で、起動 FD には messages.db が無いので、段 9 の後も FD では今と同じ英語が出る。

## 6. 段 (1 段 = 半日〜1 日)

| 段 | 中身 | 触る物 (行は目安) | 見える事 |
|---|---|---|---|
| 1 | 縦に 1 本: 生成器、libos32msg (bind・load・引く)、`LANG`、`lang`、gshell の Start メニュー・窓のメニュー・タスクバー・ダイアログのボタンと題 (引数なし約 30 件)、固定幅。終わりに §8 の実測 | `tools/gen_messages.py` 新 260、`assets/i18n/*.po` 新、`userland/lib/msg/` 新 130、`lib/bootjson.c` +8、`cmd_sys.c` +30、gshell 4 本 ±80 と `build.rs` +10、`build/libs.mk`・`assets.mk`・`programs.mk`・`ppc-user.mk`・`userland/deploy.yaml`・`app.conf` | `lang ja` の後に GUI を起動すると Start メニューとボタンが日本語 |
| 2 | 書式: `os32_msg_collect`・`os32_msg_walk`、`os32_msg_printf`、`sh_msg`、Rust の `msg::format`。使う所は 3 か所だけ (gshell の `boot.rs` の `draw`、`cmd_file.c` の `shell_copy_stream`、`cfg` の 1 行) | `os32_msg.c` +90、`msg.rs` +50、シェル +40、`tests/support` の関数 +15、台 9 本に `-I` | 上の 3 つの文が日本語 |
| 3 | gshell の Settings の全ページ (約 55 件)、本文の幅 (A1)、Language の行、`bootcfg.c` と `platform_bootgfx.h` の文言を common へ。段 1〜3 の後に残っていた gshell の直書きの文 11 件も訳の表に移した (「実行」の題・絶対パスの求め・処理中、CUI への切替の確認と設定の書き込みの失敗、停止の確認、閉じられない時、端末が要る物、起動の失敗、4 本の上限、CUI 専用) | `settings.rs`・`modal.rs`・`boot.rs` ±180、`bootcfg.c`・bootgfx 2 本 ±15 | Settings が日本語、GUI から言語を選べる |
| 4 | GUI のアプリ: filer・edit_gui・about (約 100 件) | 各 `lib.rs` ±130、`build.rs` 新 3 本 | ファイルマネージャーとエディタ |
| 5 | シェル 1: ファイルの操作 (`cmd_file`・`cmd_dir`・`cmd_fs_shared`・`cmd_mnt`) と help 表の説明 (約 200 件) | `userland/shell` 6 本 ±250 | `cp`・`ls`・`help` |
| 6 | シェル 2: 残りの組み込み (診断を除く約 200 件) | `userland/shell` ±250 | |
| 7 | 外部のコマンド 1 (約 150 件) | `userland/cmds` ±200 | |
| 8 | 外部のコマンド 2 (残り約 150 件) | `userland/cmds` ±200 | |
| 9 | install・cdinst (約 150 件) | `userland/system` ±200、台 2 本 | FD では英語、HDD では日本語 |

- 順は 1 → 2 → 対象ごと。並べられるのは「4 と 3」「4 と 5」だけ (4 は別のバイナリで common に足さない)。common に足す段 (3・5〜9) どうしは並べない。
- 文書は段 1 と一緒に: 票 §3・§4 を確定に、KAPI_SPEC「起動設定の取得と更新 (v105)」の表に `LANG`、`08_build.md` に生成器、`docs/manpages/lang.1`。

## 7. 検査

- 登録は 2 本だけ。`i18n_gen` (段 1): 小さい PO の組から決まったヘッダと DB が出る、悪い例 5 つ (重複、引数の食い違い、JIS の外、`max-cols` 超え、知らない構文) を断る。変異 1 本: 引数の照合を外すと落ちる。
- `i18n_core` (段 1、段 2 で書式を足す): `os32_msg.c` をホストで組み、db の口を贋物にして、訳あり・訳なし・自分の区分が common に勝つ・読み込みの途中の失敗で全部英語・番号の入れ替え、の 5 例。変異 1 本: 番号の入れ替えを無視すると落ちる。
- 両機種 (NP21/W と QEMU の PowerMac) で見るのは段 1・2・5・9: `LANG` なしで画面が段の前と同じ、`lang ja` で日本語、messages.db を消すと英語。段 1 と 9 は起動 FD でも英語を見る。ほかの段は NP21/W だけ。実機は像を更新する回に目で見る。

## 8. 大きさ (仮。段 1 の終わりに実測して段 5 以降の予算を決め直す)

| 物 | 仮の予算 | 段 1 で測る物 |
|---|---|---|
| libos32msg | 引く + 読む 0.8 KB、書式の前処理 0.5 KB | gshell (今 305,664 B) の増分、文言 1 件あたりの増分 (番号の 4 B + 呼び出し) |
| shell (173,376 B)・sh (161,088 B) | 各 +2 KB、help 表は 1 行 +4 B | 起動 FD の空き (段 1 は `lang` と bootjson の分だけ) |
| 外部のコマンド (25 本で 605 KB) | 1 本 +1.5 KB | 代表 1 本 (cfg) を段 2 で |
| messages.db (ja) | 段 1 は 8 KB、全部で 200 KB 以内。起動 FD には入れない | x86 と PowerMac の像の増分 |
| メモリ | 英語は静的な 3 語。日本語は 1 件 8 B + 訳文 (gshell 約 8 KB、常駐シェル約 25 KB、コマンド各 2 KB 以内) | 日本語の時の gshell の起動の差 (1 回) |

## 9. 作らない物

| 物 | 理由 |
|---|---|
| カーネルの文言の翻訳、1 行ずつ SQLite を引く方式、独自の翻訳ファイル・書式 | 票 §6 |
| 自前の書式の核、位置引数つきの newlib | 今ある書式処理に 1 つずつ渡せば足りる (b) |
| polib・msgfmt・xgettext への依存 | 使う構文は少ない。GPL の道具をビルドの必須にしない。翻訳する人が手元で使うのは自由 |
| 動いている画面の言語の切り替え、読み直し | 次の起動からで足りる (f) |
| 使用済みの番号の台帳、実行時の版と型の照合 | バイナリと messages.db は同じ配布の組 (d) |
| 生成物のコミットと照合 | build.rs と Make で毎回作る (e) |
| 複数形の規則、日本語以外の字 | 原文は `page(s)` の書き方。JIS X 0208 の外は断る (決定 5) |
| man ページ (70 本) の翻訳、apps・game、libos32gui の口の追加、KAPI の追加 | 別の物。アプリが libos32msg を静的に持てば足りる |
| 画面への「翻訳表が読めない」の警告 | コマンドを打つたびに出る |

## 確定 (2026-12-23、Opus の r2 の確認、PM が追記。**上の本文と食い違う所は、この節が正**)
- a (段 2): 歩き方が扱う変換から `.精度` を外す (カーネルの kprintf は精度を読めない。今の使用は 0 件)。
- b (段 2): 引数が 10 個以上の行は訳さない (cmd_sys.c の一覧・cmd_recover.c・stat.c・gfxmodes.c の値の並び)。生成器は 10 個以上を断る。
- c (段 2、Rust): `%u` は u32 用を使う。`msg.rs` にスライスへ書く小さい put を持つ (gshell・filer の put は共用しない)。
- d (段 5): 端末でない時に標準出力へ出す側 (cmd_dir.c など) は `os32_msg_printf` を使う。`ls -l > file` の中身を変えない。
- e (段 3): Settings の Language の行は最後 (Boot の後ろ)。今の行 0〜3 の位置は変えない。LANG は値が変わった時だけ書く。英語でも窓が 1 行高くなるのは意図した変化。
- f1 (段 1): 生成物の依存に `en.po`・`ja.po`・`gen_messages.py` の 3 つを、Make の規則と build.rs の rerun-if-changed の両方に書く。
- f2 (段 1): PowerMac の像に messages.db を載せる所 (tools/ppc/install_packages.py ほか) を実装の最初に調べ、完了条件に「QEMU の PowerMac で日本語が出る」を入れる。
- 決定 3 (起動時にまとめて読む) からのずれ: 短いコマンドだけ、最初に文言を出す時に 1 回でまとめて読む (PM、ユーザーへ伝達 2026-12-23)。
- 実装に進むかはユーザーの返事待ち (依頼は「設計を出して」)。
