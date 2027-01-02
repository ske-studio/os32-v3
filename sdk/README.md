# OS32 SDK

PC-98 と PowerMac 向け 32bit OS **OS32** のアプリケーション開発キット。
OS のソースツリーを持たなくても、この SDK だけでアプリを作れる。

## 両機種で hello を組む

本体のルートで `make sdk` は PC-98 用の `build/sdk` を、
`make ARCH=ppc PLATFORM=powermac sdk` は PowerMac 用の `build/sdk-ppc` を作る。
一方の再配布で他方の CRT やライブラリを消さないよう配布先を分けた。
両ディレクトリを名前のまま外の `$HOME/os32/` にコピーする。
`CROSS_DIR` と `PPC_CROSS_DIR` はそれぞれ i386-elf と powerpc-elf の
ツールチェーンのルートに設定する。手本の Makefile は本体の `sdk/example/console/` にある。

```sh
cp -r "$HOME/os32/sdk-ppc/example/console" .
cd console
make OS32_TARGET=x86-pc98
make OS32_TARGET=ppc-powermac
```

毎回 hello.elf と hello.bin を上書きする。配布先の親は SDK_DIR、
単独の SDK は OS32_SDK で指定できる。PowerMac の CRT は crt/ppc/、
台本は link/ppc/app.ld、Rust の定義は rust/powerpc-os32-none.json。
両機種とも link_guard.py が libos32nano.a と同じ場所の受領記録を検査する。
`command.mk` を読み込む前に、`LIBS` で SDK のアーカイブ名を列挙し、
`IN_<命令名>` で一緒にリンクする C ソースを指定できる。
`CF_<拡張子を除いたファイル名>` は追加のコンパイル旗、
`MK_<命令名>` は mkos32x の引数を指定する。
assets/i18n/en.po があれば SDK の common と合わせてヘッダを生成する。
PC-98 の対象の CPU はアプリが決めてよい。既定は `-march=i386` で、`CF_` の旗がその後ろに付く。
PowerMac では通らない旗なので、機種で囲む。

```make
ifeq ($(OS32_TARGET),x86-pc98)
CF_hello := -march=pentium-mmx
endif
```

SSE は OS が対応しないので使えない。`-march=pentium3` 以上を選ぶ時は `-mno-sse` も足す
(足さないとコンパイラが自分で SSE を出し、実行中に落ちる)。

両機種とも `make sdk-dist` で `build/dist/os32-sdk-<KAPI>-<target>.tar.gz` を作る。

## Host MIDI の提供範囲

|機種|アプリのビルド|実行時の音像|
|---|---|---|
|PC-98|os32/sndl.h と libos32sndl.a|HDD の /sys/lib/libos32snd.shlib|
|PowerMac|共通の公開ヘッダ os32/sndl.h と USER 用 libos32sndl.a（ppc_sndl_image）|製品 HDD の荷物に同じパスで収録（ppc_sndl_product）|

ツリー内で `make libs` が作る静的ライブラリは PC-98 では `build/out/lib/`、PowerMac (`ARCH=ppc PLATFORM=powermac`) では `build/out/ppc-powermac/user/` に置く。後者は `PPC_USER_OUT` で変更できる。

## 収録物

| | |
|---|---|
| `include/` | プラットフォームライブラリの公開ヘッダ (`libos32gfx2.h` など) |
| `include/os32/os32_cpu.h` | CPU の世代は `os32_cpu_family()`、アプリが使える能力 (FPU・MMX・AltiVec など) は `os32_cpu_caps()` で調べる。AltiVec を使えるのは通常のアプリだけ (詳しくは [APP_POLICY](APP_POLICY.md)) |
| `include/os32/` | KernelAPI の契約 (`os32api.h`, `os32_kapi_shared.h`) |
| `include/rt/` | ランタイム小物 (`dbgserial.h`, `pkg.h`)。`rt/out.h` を使う時は `crt/out.o` もリンクする |
| `lib/` | 静的アーカイブ (`libos32gfx2.a`、GUI の共有ライブラリを呼ぶ C 用の `libos32gui.a` など) |
| `crt/` | スタートアップ (`crt0.o`, `crt0_c.o`, `syscalls.o`, `makebuf.o`, `help.o`) |
| `link/` | リンカスクリプト (`app.ld`) |
| `bin/mkos32x.py` | OS32X 実行ファイルヘッダ (v5、64B) の付加。`bin/os32x_hdr.py` を同じ場所に置いて使う |
| `bin/target_profile.py`・`bin/target_profile_cli.py` | target と、その CRT・リンカスクリプト・Rust ターゲット・ELF emulation・呼出し規約の組 |
| `rust/` | Rust ターゲット定義と `os32api` クレート |
| `example/console/` と `command.mk` | 両機種の手本と共通規則 |
| `APP_POLICY.md` | アプリ開発ポリシー (AI の実装者が最初に読む判断の基準) |
| `KAPI_VERSION` | この SDK が対応する KernelAPI バージョン |
| `SDK_MANIFEST` | 配布 tarball の収録ファイル一覧と SHA-256 |

## はじめかた

```
target=x86-pc98   # PowerMac は ppc-powermac
dir=os32-sdk-120-$target   # 120 は配布物の KAPI に合わせる
tar xzf "$dir.tar.gz"
cd "$dir/example/console"
make OS32_TARGET="$target" OS32_SDK=../..
```

`hello.bin` ができる。ゲストの `/bin/` に置いて実行する。

## 必要なもの

- 対象機種の gcc・ld・ar・objcopy（PC-98 は `i386-elf-`、PowerMac は `powerpc-elf-`）
  (binutils 2.41 + GCC 13.2.0 + newlib nano 構成)
- `nasm` (アセンブリを書く場合)
- Python 3 (`mkos32x.py` 用)

## アプリを書くときの約束

先に [アプリ開発ポリシー](APP_POLICY.md) (迷った時の判断の基準) を読みます。AI の実装者には、依頼のたびに読ませます。

CRT の `_start` → `_start_c` が `main` を名前で呼び、戻り値を終了コードにします
(`sdk/crt/crt0.asm`、`sdk/crt/crt0_c.c`)。ソース内の関数の順序に制約はありません。
newlib をリンクする x86・PowerPC アプリは、`main` の復帰とヘルプ表示成功時に
newlib の `exit` を通り、登録した `atexit` の処理と stdio の書き出しを済ませます。

通常ファイルを書き専用で開くと、標準ストリームを除き、stdio が 64 KiB ずつ書き出します。読み・読み書き・端末・パイプの既定は 1 KiB です。64 KiB を確保できない時は 1 KiB、それも取れない時は緩衝なしになります。

`_start_c` の第 4 引数 (`__os32_aux` に控える) は常駐 shell 向けの内部入口で、app には 0 が渡ります。app は使いません。

```c
int main(int argc, char **argv, KernelAPI *api);
```

第3引数で `KernelAPI` テーブルを受け取る。OS の機能はすべてここを
経由して呼ぶ (`api->kbd_trygetchar()` など)。

**OS32X ヘッダが要る。** リンクしただけの生バイナリは OS がロードしない。
`mkos32x.py` で最低 API バージョンと要求ヒープサイズを埋め込む。
最低 API バージョンは `KAPI_VERSION` 以下にします。生成定義
`include/os32/os32_generations.h` の `OS32X_MIN_API` が下限 (現在 117、生成ヘッダの値が正) で、これより小さい指定は下限に上がります。

**ヘッダは v5・64B。** `mkos32x.py` は `--elf <app.elf>` と ELF の刻印を照合します。
形式・KAPI 配置・世代の条件は [KAPI_SPEC の世代契約](../docs/KAPI_SPEC.md#t2c-os32x-v4-と生成する世代-kapi-v69) を参照してください。
SDK を差し替えたら旧オブジェクトを混ぜず、全て作り直してください。

### Rust の GUI アプリ

SDK の `rust/rust-toolchain.toml` の channel を使い、`rustup toolchain install nightly-2026-04-29 --component rust-src` で準備する。
3 本のアプリに crates.io の依存はないが、初回は build-std が標準ライブラリの依存を取得するためネットワークが必要になる。
Cargo は更新時刻を見るので、SDK を替えたら外の木の `out/` を消してから組む。

外の木の `userland/rust/<名前>/` にアプリを置き、`apps` の各行を `RUST_APPS` に渡す。
`command.mk` が外の木の `sdk` と `userland/rust/libos32gui_stub` にシンボリックリンクを作る。
スタブはこの配置で `../../../sdk/rust/os32api` を参照する。

### 時間のかかる処理の譲り方 (GUI の基本)

OS32 はシングルタスクです。プログラムが制御を返すと窓を移れます。移った先だけが進み、元の仕事は戻るまで止まります。
返さずに処理を続けると、その処理が終わるまで、ほかの窓が固まります。GUI で動くプログラムは、
長くなり得る処理 (ファイルの読み書き・LAN・まとまった計算) を小さく区切り、合間に制御を返してください。
GUI アプリは `OP_INIT` より前に `sys_yield` を呼ばないでください。仕事は Timer か入力のハンドラで進め、
音は `Focus(out)` で止めてください。裏でも再描画、後始末、切替前の未読イベントは届きます。
音の装置やホスト要求を持って譲ると、解放するまで別の仕事へ移れません。

| 形 | 譲り方 | 手本 |
|---|---|---|
| 窓を持つアプリ | 1 tick のタイマーを張り、`on_timer` の 1 回で 1 単位だけ進めて戻る。待つのはイベントの輪 (`OP_WAIT`) に任せる。終わったらタイマーを外す | `os32-userland/userland/rust/filer` の `CopyJob::step` (読み書きは 1 回に最大 128 KiB) |
| 窓を持たないコマンド (GUI の端末から使う物) | 区切りで `os32_yield_tick()` を呼ぶ。前回の復帰から tick が進んだ時だけ譲る | シェルの `copy_body` と `sh_yield_gui` |

コマンドの形は次のとおりです。

```c
#include "os32api.h"

int n;
for (;;) {
    os32_yield_tick();
    n = api->sys_read(fd, buf, sizeof(buf));
    if (n <= 0) break;  /* ループの後でエラーを判定 */
    consume(buf, n);
}
```

- **区切り**: 読みの前と、書きの切れ目。1 単位は 128 KiB までにします。1 単位の間はほかの窓が止まるので、
  遅い装置 (FD など) では小さくするほど滑らかになり、処理は遅くなります。
- **端末へ多く書く時**: 1 tick の制限の例外です。端末がためられる出力は 8 KiB で、あふれると古い行から消えます。
  約 1 KiB ごとに `sys_yield` を呼びます (手本は `userland/cmds/cfg.c` の `out_flush_console`)。
- **譲らない所**: 最後の確かめから名前の付け替えまでと、その後の同期・後始末 (`mv` の元を消す所など)、DB を開いている間、
  `fsck` のように区画や管理情報を直に書く処理、日本語入力の辞書などシステム全体の資源を止めている間。鍵を読む KAPI (`kbd_getchar`・`kbd_trygetchar`・`kbd_trygetkey`) と
  ホストとの通信 (`libos32host`) も中で譲るので、この間は呼びません。
- **譲った後**: 走るのはいつも 1 本で、譲るとその状態を控えて次へ移り、戻った時は続きから始まります。
  譲っている間にほかの窓が同じファイルを変える事への備え (調べ直し・ロック) は足しません。
- **途中で終わる事 (コマンド)**: 端末の Ctrl+C・ESC と CTRL+STOP で終わる時、外部コマンドの後始末は走らず、
  一時ファイルが残る事があります。CTRL+STOP は譲る所のほか、KAPI の呼び出しが終わった所でも効きます。
  元のファイルを置き換える時は一時名に書き、確定は名前の付け替え 1 回で済ませます。
  宛先を直に開いて上書きした時は、書いた所までが残ります。
- **途中で終わる事 (窓を持つアプリ)**: 窓を閉じる操作は `on_close`、終了は `on_quit` で届きます。
  そこで処理を自分で中断し、一時ファイルを消します。CTRL+STOP の時はコマンドと同じです。
- **待つだけの時**: 窓を持つアプリは `OP_WAIT` で待ちます。窓を持たないコマンドは、1 周ごとに `sys_yield` で譲ってから
  `sys_halt` で割り込みを待ちます。`sys_halt` だけでは窓を移れず、
  `sys_yield` だけでは空回りします。
- **文字だけの画面 (CUI)**: 前景は 1 本なので、`sys_yield` を呼んでも切り替えは起きません。CUI の速さを落とさない事を確かめます。

制御が返る仕組みは [09_exec の譲り合い](../docs/09_exec.md#gui-アプリのスロットと譲り合い) を参照してください。

### グラフィックスの注意

全画面描画には `libos32gfx2.a` をリンクする。`gfx2_draw_enter(0, …)` で、
`gfxmode set` で保存した画面 (無ければ今の画面) に入り、借りた DRAW 面に描いた矩形を `gfx2_draw_present` で確定する。途中で失敗しても
取得済みのセッションは閉じる。

```c
#include <os32_gfx2_draw.h>

int draw_box(void)
{
    GX *g;
    GXSurface *screen;
    GXRect rect = {40, 160, 30, 80};
    GXColor color = {GX_COLOR_INDEX, 7};
    int close_rc;
    int rc = gfx2_draw_enter(0, &g);
    if (rc) return rc;
    rc = gfx2_draw_screen(g, &screen);
    if (!rc) rc = gfx2_draw_fill(screen, rect, color);
    if (!rc) rc = gfx2_draw_present(g, &rect);
    close_rc = gfx2_draw_close(g);
    return rc ? rc : close_rc;
}
```

### CD のイメージの音楽を鳴らす (libos32cd)

`os32/os32_cd.h` を読み込み、`libos32cd.a`・`libdrflac.a`・`libos32sndl.a`・`libos32gfx2.a` (UTF-8 の関数) をリンクする。
対応する形式は [cdimg.1](../docs/manpages/cdimg.1) を参照。`.cue` が指す MP3・Ogg などの曲 (1 ファイルに 1 曲) は TOC に載らず、`cd_track_path` で曲番号 (1〜99) からパスを取る (鳴らすのは呼び手。パスは `cd_close` まで有効、像の中の曲は NULL。そういう曲だけの `.cue` も開け、TOC は 0 曲)。流れは次の順で、`fmt` は 44.1 kHz・16 ビット・ステレオ。

1. `sndl_init` → `sndl_open(&fmt, 512, 7)` → `cd_open` → `cdp_start`
2. 毎周期 `cdp_pump` → `sndl_pump`。`cdp_pump` は 0 = 再生中、1 = 終わり、負 = 誤り
3. `cdp_stop` → `sndl_close` → `cd_close`

- SEEKTABLE の無い 1 本の FLAC は、後ろの曲へ移る時に時間がかかる場合がある。
- FLAC は 1 回の `cdp_pump` で約 0.17 秒ぶんを復号するので、その 1 コマが延びる。
- 再生中にデータも読むなら、別に `cd_open` した物を使う。
- `cdp_start` に成功した後は、必ず `cdp_stop` → `cd_close` の順に閉じる。曲の表を読むだけなら `cd_close` だけでよい。

### 鍵盤ポリシー (KAPI v92)

`kbd_policy_*` を使うプログラムは最低 KAPI 版を 92 に指定します。C の `os32_kbd_policy.h` と
Rust の `os32api::kbd_policy` に配送型と IKM1 v2 の定数があります。
[KernelAPI 仕様の鍵盤ポリシー節](../docs/KAPI_SPEC.md#鍵盤ポリシー-v92) を参照してください。

### 出力の種類と予約欄

IN2_Event.type、GUI_EV_*、EXEC_KIND_* に未知の値が来たら、その項目を飛ばして処理を続けます。入力の未定義ビットと予約欄は 0 にします。

### 文字列を返す KAPI の寿命

`sys_getcwd` / `vfs_devname` の返り値は、
アプリ (CPL=3) では**トランポリンページ内の写し**で、**次の KAPI 呼び出しで
上書きされる**。2 本は同じ 1 本の写しを共用するので、一方を呼べばもう一方の
返り値も変わる。使う前に自分のバッファへ写しを取ること。

```c
char cwd[256];
const char *p = api->sys_getcwd();
strncpy(cwd, p, sizeof(cwd) - 1);   /* 次の api-> 呼び出しより前に写す */
cwd[sizeof(cwd) - 1] = '\0';
```

(`db_last_error` / `db_column_text` は共有メモリを返すので対象外。詳細は
OS 側の `docs/KAPI_SPEC.md` の「API関数」の注記。)

## 互換性

`KAPI_VERSION` は機能版です。同じ世代で、アプリの最低 API 版を満たすカーネルなら利用できます。
古い SDK のアプリが新しいカーネルで無条件に動くわけではありません。形式・KAPI 配置・ABI 世代・
メモリ世代、および依存する共有ライブラリのプロトコルが一致する必要があります。
世代が違う場合は現行 SDK で再構築します ([世代契約](../docs/KAPI_SPEC.md#t2c-os32x-v4-と生成する世代-kapi-v69))。

## target の選択

USER アプリの target は PC-98 が `x86-pc98`、PowerMac が `ppc-powermac` です。
`python3 $(OS32_SDK)/bin/target_profile_cli.py --target <target> --make --root $(OS32_SDK)`
で呼出し規約・ELF emulation・CRT・台本・Rust 定義・ツールチェーン・旗を引きます。
`command.mk` は USER の CRT 一式、アプリの入力、書庫と nano のグループ、`-lc -lgcc` の順でリンクします。
`SHARED` は OS と一緒に配る C コマンドだけに指定します。SDK の既定は空で、静的にリンクします。
os32-userland では C コマンド 46 本を既定で共有リンクし、`_read` で `os32_yield_tick` を呼んでほかの窓に実行を譲ります。

Rust では `RUSTC_WRAPPER=$(OS32_SDK)/bin/rustc_stamp.py` を使い、
`OS32_SDK_TARGET` に target を指定します（既定は `x86-pc98`）。

## T2c の世代契約

OS32X v5 は64Bのヘッダで、アプリは0x80100000にリンクする。
旧SDKの .o / .a / Rust crate は新CRTと混ぜず、全て作り直す。
C の全コンパイル単位には `-include $(OS32_SDK)/include/os32/os32_unit_stamp.h`、
PC-98 の asm には `-p $(OS32_SDK)/crt/generations.inc` を付ける。
リンクは `python3 $(OS32_SDK)/bin/link_guard.py --target <target> <ld> ...`、Rust は
`RUSTC_WRAPPER=$(OS32_SDK)/bin/rustc_stamp.py` を使う。
生成器が記録した `.inputs.json` / `.generations.json` もビルド成果物として保つ。
`example/console/Makefile` が C の最小例。4世代の正典と形式は
[KAPI_SPEC の世代契約](../docs/KAPI_SPEC.md#t2c-os32x-v4-と生成する世代-kapi-v69)。

USER の newlib 利用プログラムは `lib/libos32nano.a` を `-lc` より前にリンクする
(付属 example を参照)。`libos32nano.json` は CRT と adapter の hash 照合用で、
ライブラリと一緒に配る。`bin/link_guard.py` が選択された全入力を調べ、未結線の
memalign・mallinfo・usable-size 等と重複 morecore を拒否する。
archive の由来とライセンスは `lib/nano.LICENSE`、提供元の hash は
`lib/libos32nano.json` に収録する。

### 共有ライブラリを使うアプリ

C のスタブは 4 バイト境界の `.os32_imports` に `static volatile OS32Import` を置く。
名前は拡張子を除く 23 バイト以内の名前、続く 2 語は要求版と初期値 0 の base。
Rust では同じ配置の static mut の base を read_volatile で読む。使う宣言だけがリンク後に残る。
mkos32x は同名の重複を断り、宣言があれば protocol 4 と末尾表を記録する。
末尾表は OSLK、宣言数、再配置数 0、各宣言の名前 24 バイト・版・像の先頭からの base 欄の位置の順。
数値は LE 32 bit。起動時に OS が各 base に機種のバイト順で配置番地を入れる。

### Rust で右クリックメニューを使う

基本の `libos32gui::init(api)` の後、イベントループに `os32api::gui::stub::extra::run(&mut app)` を使います。
実行先には /sys/lib の libos32gui.shlib と libos32gui2.shlib が必要です。後者は使用時に読み込まれます。

```rust
use os32api::gui::{menu::Item, stub::extra};

// on_raw で右ボタンの押下を受けたとき。x と y は親のクライアント座標。
let mut open = Item { id: 1, ..Item::EMPTY };
open.label[..4].copy_from_slice(b"Open");
let id = extra::menu_open(parent, x, y, &[open]);
```

項目は 1〜16 個、番号は 1〜255、文言は UTF-8 で 43 バイトまでと末尾の NUL です。
disabled は選択禁止、separator は区切り線です。少なくとも 1 項目を選択可能にしてください。
負の戻り値はその場で処理します。成功時は戻り値を u16 で保存し、on_modal の番号と照合します。
一致したら保存した番号を消し、結果 0 なら取消、それ以外ならその項目を実行します。modal_result の呼び出しは不要です。
