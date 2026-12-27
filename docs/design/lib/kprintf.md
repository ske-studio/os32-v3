# sys/kern/kprintf.c — 書式つきの出力と、診断の行き先

> 状態: **現行 (2026-12-27)** — 両機種の診断と端末出力を共通化。
ソース: `sys/kern/kprintf.c`・`sys/kern/kprintf_format.inc`・`sys/include/kprintf.h`・`sys/kern/console/console.c`

## 2 つの名前

| 名前 | 意味 | 行き先 |
|---|---|---|
| `kprintf`・`kvprintf` | カーネルの診断の出力 | 両機種ともコンソール |
| `console_printf`・`console_vprintf` | 端末 (コンソール) に必ず出す物 — ユーザープログラムの出力 (KAPI の `kprintf`)、利用者への知らせ | 常にコンソール (`console_write`・`shell_print`・`shell_print_utf8`) |

新しく書くカーネルの中の出力は `kprintf`。端末に出なければ意味が無い物だけ `console_printf` にする。
今 `console_printf` を使うのは `sys/net/nic.c`・`sys/kern/exec/exec_finish.inc`・`sys/kern/exec/exec_launch.inc`、
`console_vprintf` を使うのは `sys/kapi/kapi_print.c` (ユーザープログラムが KAPI の `kprintf` を呼ぶ道。syscall の入口が
この口だけ特別に扱う)。KAPI の表のポインタも `console_printf` を指す (`sdk/kapi.json` の `target`)。

## 仕組み

- 書式の処理の本体は雛形 `sys/kern/kprintf_format.inc`。取り込む側が出力先 (`KPRINTF_WRITE`・`KPRINTF_PRINT`・
  `KPRINTF_PRINT_UTF8`) と関数の名前 (`KPRINTF_VNAME`・`KPRINTF_NAME`) を決める。数値の変換 (`kutoa_dec`・`kutoa_hex`) と
  書式の解析 (`kprintf_spec`) は `sys/kern/kprintf.c` に 1 つだけ在る。
- `sys/kern/kprintf.c` は `console_printf`・`console_vprintf` の別名として `kprintf`・`kvprintf` を定義する。
- USB のサービス中に溜めた行は `usb_shell.c` が同じ雛形で整形する。USBDIAG=1 で起動ログの収集が終わり、割り込みが有効なら `console_write`、それ以外は `console_keep` を使う。
- ビルドの規則は名前を差し替えない (`-Dkprintf=…` を使わない)。ソースが呼ぶ名前がそのまま行き先を決める。

## 機種ごとの方針 `platform_console.h` (固定名)

| 名前 | PC-98 | PowerMac | 使う所 |
|---|---|---|---|
| `CONSOLE_UTF8_AS_STREAM` (`shell_print_utf8` を `console_write` の道に流すか) | 0 (漢字の描画つき) | 1 | `sys/kern/console/console.c` |

fd 1 は両機種とも直接 `console_write` に渡す。`shell_putchar` は直列に写さない。

## 確かめ

- x86: 機械語は変わらない (別名と、定数で消える分岐だけ)。`tools/build_compare.py`・workflow `sep`。
- PowerPC: QEMU の受入 (`ppc-sh-output`・`ppc-sc`・`ppc-fb` ほか) が、端末とログの行き先を別々に見ている。
- host: `console-cui-route-host` (2 つの機種の方針で `console.c` を組む)・`kprintf-va`・`kapi-print-host`。
