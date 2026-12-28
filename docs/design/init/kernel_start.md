# sys/kern/init/kernel_start.c — カーネルの起動

> 状態: **現行**。両機種で共通の 8 段。

ソース: `sys/kern/init/kernel_start.c`・`sys/kern/init/kernel_start.h`・`sys/include/platform_boot.h`・`sys/kern/init/shell_loop.c`

PC-98 は `kernel_main` で BIOS の情報を写し、GDT、IDT、ページングと字形を準備する。
PowerMac は OF の情報を引き継ぎ、HPT と別名を設定してから `pm_boot_entry` でログと起動時の画面を開く。
どちらも例外を受けられる状態で割り込みを禁止し、`kernel_start(mem_kb)` を呼ぶ。

| 段 | 共通の処理 | 機種の起動の口 8 本 |
|---|---|---|
| memory | メモリ台帳、機種の予約、共有メモリ、KAPI、共有ページ、ヒープ | `platform_boot_reserve` |
| clock | 割り込み制御、配線確認、時計、割り込み許可 | `platform_boot_irq_controller`、`platform_clock_init` |
| devices | パスと時刻を初期化し、装置と root が揃ったら設定を読む | `platform_boot_devices` |
| root | legacy、kdebug と自己試験、機種の処理、子の mount、Unicode | `platform_boot_root_ready` |
| display | リダイレクトとパイプ、画面、exec | `platform_boot_display` |
| peripherals | 周辺装置とソフト音源 | `platform_boot_peripherals` |
| services | fsck、/usr、サービス、機種の仕上げ、共有ライブラリ、時刻再設定、idle、ログ保存 | `platform_boot_finish` |
| シェル | `system.cfg` の GUI と切替要求に従い、準備、表示、実行、表示の解放、結果出力を繰り返す | `platform_shell_ops` の prepare、loading、result |

最初の 7 段は画面とログに `[boot]` と段名を出す。root の失敗は番号を先に出す。
`boot_stop` は理由を表示し、割り込み許可前なら停止、許可後なら idle を繰り返す。
シェルの読み込み失敗は GUI なら案内を添えて CUI に移り、CUI なら再試行せず停止する。
詳しい順序と機種の契約は [起動の設計](../../decisions/BOOT_FLOW_DESIGN.md) を参照。
