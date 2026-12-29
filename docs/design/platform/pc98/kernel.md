# sys/platform/pc98/kernel.c — 設計
> 状態: **現行 (2026-12-28)** — 出所: GF_DRIVER_DESIGN (2026-10-29 確定、D0 で移した)
ソース: `sys/platform/pc98/kernel.c`

**PC-98 の `GFX=` の選び方** (ユーザー決定 U169)。名前の指定はその装置だけを試し、使えなければ pc98 に落とす。`auto`・未設定・知らない名前は、起動のたびに GeForce → Trident → hal-emu → Cirrus → PEGC → pc98 の順で最初に見つかった物を使い、結果は保存しない。GeForce と Trident は PCI の一覧、hal-emu は NP21/W の装置の番号で、起動の予約の時に決め (`sys/platform/pc98/gfx_surfaces.c`)、決めた後の失敗は pc98 に落とす。GUI の自動起動 (`GUI=1`) でも同じ。最初の `gfx_init`（GUI または CUI の描画アプリ）で、承認待ち無しに devinit を一度行う（N5、`sys/hal/gfx/gfx_core.c`）。

## 共通の起動と PC-98 の分担

`kernel_main` は FD なら fd0 の FAT、HDD なら hd0 の ext2 を root に選ぶ。HDD の救済の起動では、像に付いた根を `/` (rd0) と `/tmp` (rd1) にする。フォントやヒープが低位メモリを再利用する前にローダの引継ぎ情報を写し、ページングと例外の入口を整えてから割り込みを止めたまま共通の `kernel_start` に渡す。
起動の順は [起動の流れ](../../../decisions/BOOT_FLOW_DESIGN.md) と `sys/kern/init/kernel_start.c` が持つ。

| 段 | 共通の処理と PC-98 の仕事 |
|---|---|
| 1 memory | ページと台帳を初期化し、PC-98 は確保できた DMA 領域をプールにする。共通で共有メモリ、KAPI、ユーザー共有ページ、ヒープを用意する。 |
| 2 clock | 割り込みコントローラと時計を初期化してから割り込みを許可する。 |
| 3 devices | PC-98 は CPU の校正、DMA、入力、FD、ファイルシステム、パレット、PCI、ディスクの準備を経て `/` をマウントする。失敗時は戻り値を表示して共通の `boot_stop` で止まる。成功後に root の設定を読む。 |
| 4 root | 旧環境の初期化、kdebug と自己試験の後、PC-98 は HostDrv を検出すれば `/host` にマウントする。失敗しても続ける。netcd を使う時は LAN を先に始める。ISO9660 を登録し、ATAPI と KCG を読み、残る LAN の準備を済ませる。共通で子マウントと Unicode の読込みを行う。 |
| 5 display | リダイレクトとパイプを準備する。PC-98 はシリアルと GFX の設定を読み、`gfx_boot_reserve` で画面用の領域を予約して監査する。その後で `exec_init` を呼ぶ。 |
| 6 peripherals | PC-98 の監査、exec 後と Unicode 読込み後の自己試験、音源、旧式 NIC、USB の順に進み、共通でソフト音源を登録する。 |
| 7 services | root の検査、`/usr` のマウント、SQLite・FEP 等のサービスの順に進む。PC-98 は起動画面を出し、表示部品を読み、USB の記録を出す。共通で共有ライブラリ、時刻の再取得、保留中の仕事を済ませ、`/var/log/boot.log` を保存する。 |
| 8 shell | `sys/kern/init/shell_loop.c` の `shell_loop_run` に渡す。 |

## CUI シェルと gshell の切替

`GUI=1` なら gshell、それ以外なら shell を最初に選ぶ。次のシェルの指定はループの先頭で受け取る。PC-98 の `platform_shell_ops` は字形と共有ライブラリを確認し、画面の切替と直列の診断を受け持つ。GUI を開く時は `gfx_prepare_backend` で予約済みの領域を使い、描画の所有権を gshell に渡す。

必要な `/usr` や字形、共有ライブラリが使えない時、gshell を読み込めない時、または gshell が 3 回続けて例外で終了した時は CUI に戻る。CUI シェルの読込み失敗は `boot_stop` で止める。再起動時は前の画面を解放し、シェル帯 (`MEM_SHELL_LOAD_ADDR`、0x400000) に次のシェルを載せ直す。
