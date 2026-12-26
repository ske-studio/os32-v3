# 新しい検査を 1 本書く

> 状態: P1-4 確定 (2026-11-26、sol 確定可)。

検査の要否と置き場は [POLICY_DEV §6「試験のコードの方針」](../../../POLICY_DEV.md#試験のコードの方針) で決める。
検査名は保証する契約から付ける。期待する値・失敗条件を現行の設計書の節、KAPI 定義、装置資料に求め、登録に出所を記す。根拠が足りなければ先に設計を補う。足す順はビルドと一致、起動、木の形、デバッグで触る契約とする。旧登録の変換や網羅表の作成は行わない。（P4「新しい検査が満たす事」）

## 本体と入力の置き場

仕様 §6 の予約先は次の 20 か所。必要になったディレクトリから作る。

- `tests/{kern,hal,arch,platform,dev,gfx,sound,input,fs,net,kapi}/` の各々は同名の `sys/` 下の実装を担当する。
- `tests/{boot,lib,sdk,userland,tools}/` の各々はルートの同名の実装を担当する。
- 1 所属の 1 契約はその所属に置く。複数所属の結合は `tests/integration/`、起動・ゲスト・実機は `tests/system/`、ビルドと検査基盤は `tests/infra/` に置く。
- 本体は `tests/<所属>/<id>.py`。共通ハーネスと fixture は `tests/support/` に置き、入力データは `tests/support/fixtures/<id>/` に置く。支援だけのファイルは独立した検査に数えない。

対象パスの一致は検査の分類候補にしかならない。実際に組んだ入力、実行した製品経路、観測した戻り値や出力から契約を決め、観測できない範囲を登録の `limits` に書く。模型を単独で動かした結果やコンパイル成功を製品の実行結果として数えない。

## ホストで組む範囲と機種別の実行

対象の製品 C と実ヘッダをテスト用 main にリンクし、入力を与えて戻り値や出力を観測する。差し替えるのは I/O や特権命令などホストに無い境界だけ。支援は指定した作業木の build/config.mk を対象の ARCH・PLATFORM で make 展開し、INC_KERNEL の順序を保つ。親の MAKEFLAGS 等を除き、生成先を一時領域にする。必要な fixture の include を先頭に加え、残りも同じ作業木から読む。変異時に元の木へ戻る探索は禁止する。コンパイルだけで終わる契約は L1 として扱う。

KAPI・FS・HAL の共通契約では、入力と期待値と比較関数を本体に一度書く。例えば同じファイルを読み、PC-98 と PowerPC の実行側が返したバイト列と長さを同じ関数に渡す。起動・呼出規約・ログ採取を機種側に閉じ、結果は構成ごとに残す。割り込みや MMU 固有の契約は各所属で検査し、物理デバイスのタイミングは L5 として限界を記す。

kapi_sync は target 名・rustc の版・target JSON の内容で検査専用の Cargo 出力先を分け、同じ target の core は Cargo のロックの下で共有する。CI は runner OS・束・toolchain・Cargo.lock・target JSON をキーに取得物とこの出力先を保存し、キャッシュに起因し得るコンパイルエラーでは空の置き場で再試行する。

## 最初の登録例 — PowerPC の配布像を組めること

登録検査 `ppc_media_build` は core・link・sh・link-sh・powermac・neg1 の各構成で `make ARCH=ppc PLATFORM=powermac` の all と iso を組む。verify は PPCKERN.ELF と boot.iso、構成名・出力先、旧旗の拒否理由、実像の帯と root を照合する。構成と互換指定は [製品媒体と互換名](../../../decisions/ppc/PPC_SHELL_ALIGN_X86_DESIGN.md#製品媒体と互換名) に従う。

変異の実行器は隔離した core の木で build が成功した直後（after_build）に、登録で指定した boot.iso を削除し、通常時と同じ verify を呼ぶ。終了値 1 と診断 `missing boot.iso` が揃えば検出となる。登録の全文は[登録設計の見本](registry_v2.md)に置く。当面は適用対象を毎回実行し、REUSED は使わない（U11）。バイト再現性と起動到達は別の検査が判定する。

## 起動の受入と既存の道具

PowerPC は QEMU で決めた到達点を採る。PC-98 の媒体を選んだ取り込みでは、U11・U13 により pc98emu が CI の媒体を NP21/W で起動する。自動化する範囲は、候補 SHA、配布 run/attempt、媒体の sha256 を照合し、到達点と画面又はログの所在を集計へ渡すところまで。起動の記録は計画が選んだ機種だけに取り、U150 で不要なら `"boots": []` とする。runner は hosted から始める。（DECISIONS の U11・U13・U21）

D-8 はゲストに配備する診断と入力・実機台本を userland/diag/ にまとめる。atadeny.bin のソースも含む。同じ配備物を作る Rust クレートは現行 Cargo 入力位置に保ち、ホストの QA は tests/ に書く。（P1_LAYOUT の D-8）

D-12 は決定済み (DECISIONS の U22、ユーザー 2026-11-26「現行の内容を精査し新規でつくる」): P4 の順 3 で、今の層・所有・文書・KAPI の互換の検査と道具が何を保証しているかを読み、要る契約を設計書に書いてから、検査本体も解析の道具も新しく書く。今の道具をそのまま新しい登録に載せ直さない。

## 配布物と再生成の合否

PC-98 は all・kernel-r1 と deploy-u3・iso を組み、kernel.elf・kernel.map・vmkernel.lz4、D88・生 2HD・1440 KiB FD・インストール ISO、PKG、deploy-set.json、hostdrv.tar.gz と格納した HostDrv の manifest を要求する。両 FD と HostDrv と配布カーネル、D88 と生 2HD、deploy-set と配備元を照合する。

build_identity を名指しした時の再生成比較 (ふだんは回さない、U149) は、各構成を同じコミット ID・時刻で清浄な木から 2 回組む。x86 は P2-0 の build_compare.artifacts(all_products=True) と packages の配布物、PowerPC は各指定の ELF とオブジェクトを比較し、パス集合の差も落とす。P2-0 と同じく PowerPC の boot.iso は媒体の時刻が入るため存在だけを要求する。link-sh/root_image_blob.o を生成する構成でもこのファイルは存在だけを比較する（現行の ROOT_BLOB は空）。

PowerPC の common-compile は ppc-ci-image と同じ KBOOT_SH=1・KBOOT_LINK=1 で C_COMMON_PC98_PENDING の C 入力ごとに PowerPC ELF の再配置可能オブジェクトを生成する。リンクと起動は対象外。

## PowerMac の起動到達点

各構成の同じ boot.iso を QEMU mac99・128 MiB の 7450 と 7455 で並列に起動し、各 CPU で 40 秒以内に到達点を確認する。core はシリアルの
`KBOOT READY stage=pre-user`、link はその後の LAN link=1 と `LINK HEAP used=`、
sh・link-sh・shell は `Loading /sys/shell.bin` に続くシェルのコマンド待ち通知（シリアル EOT）と `LINK HEAP used=`
までを確認する。neg1 は `FATAL trap vector=0x300 reason=0x2 addr=0x80000`
と ` System halted.` で停止し、READY に進まないことを確認する。PC-98 は配布媒体を pc98emu が手で受け入れる。

QEMU は構成の到達点を観測した時点で終了し、観測中の時間切れは ERROR（終了コード 2）、片方の CPU のログが欠ける場合や、採取済みのログに必要な到達点が欠ける場合は FAIL（終了コード 1）とする。

CI の媒体検査と PowerMac 起動は同じ attempt の配布物を読む。手元では同じ検査の build 段で媒体を作る。再現性比較は二つの空の木で組み、KAPI の Rust 検査は C の実測値から作る専用 crate を対象 ABI で検査するため、専用の Cargo キャッシュを使う。

## PowerMac の ATA ゲスト完了

ppc_ata_guest は sh の診断像で 7450・7455 を各6回起動する。書込み・置換は各300秒、それ以外は各90秒以内に完了を観測する。
normal は BAR、BSY から ready までの読出し2回、IDENTIFY と単一セクタ 0・1024・2047 の内容を照合し、absent はドライブも登録も0件とする。
normal は APM の hd0 を公開し、IDENTIFY が一時的に失敗して回復する前後の物理表、固定親と公開区画の同一性、区画内読取の内容と区画外拒否を照合する。
write は予約した媒体への非整列バッファからの書込み、複数セクタ1コマンド、範囲拒否、読戻し3件、終了、metadata CRC と raw 全体を照合する。
deny は未予約・未マウントで許可された両 API が LBA 32・64–65 だけを書き、書き込み権限のない子は終了値73・provider 呼出し0回となることを確かめる。
write と write1 は予約の終了後にマウントした区画への生書き込みが -17 で拒否され、ATA 書き込みが発行されないことを確かめる。
write1 は unit 1 でも同じ検査を行う。replace は外来表を持つ媒体を使う。表変更後の状態不一致、処理中 I/O、検読エラーの各 COMMIT で復旧回数・旧 handle 失効・LBA 0–3 の原本一致を検査し、同じゲストで再予約して COMMIT する。

### PowerMac の DEC 処理速度

`ppc_boot_clock` は verify ごとに候補の DEC と kboot を core の隔離 ISO に組み、7455 の READY を確認する。
半速・100 Hz は raw の不足、始点再使用は同一標本を全桁の比較値と端点で識別し、直後の FATAL 行まで観測する。
一回きりの対照では同じ core の前景端点を EE=0 で 8 ms 遅らせる。注入しない時は新式・旧式とも READY であることを先に確かめる。注入時、旧式の誤差は始点で正、終点で負で停止し、新式は両方で READY とする。

## PowerMac の遠隔シェル

`ppc_link_session` は link-sh の診断像を 7450 と 7455 で起動し、各 CPU で
agent の先行と常駐開始から 300 tick 後の起動を試す。CUI READY の期限は 60 秒、
通常操作は VM ごとに 180 秒、help は別枠の 480 秒。作業ディレクトリ、環境、
pipe、redirect、日英のファイル、flush の出力をコマンドの prefix と EOT まで照合する。
`/bin/fault.bin k` は syscall の中でカーネルに DSI を起こし、そのアプリだけが終わる事と、
直後も tick が進む事を見る。後起動の回の最後は、フォントの守りの中の例外で停止させる。
同じ要求の結果は 1 回だけ受理し、重複・古い ID と不正な改行を拒否する。

子の正常終了 7 と USER fault 139、USB と遠隔シェルの往復、常駐 fault 時の
reader と capture の解放、常駐世代更新後と agent 再起動後の echo を確認する。
heap peak は正で 1 MiB 未満、確保失敗は 0。各 VM の起動条件、serial、
UART trace、QMP 履歴、画面、要求と世代ごとの出力を evidence に保存する。
正常と 3 変異で同じ 4 VM を使い、PRINT の二重化、常駐世代の停止、
終了した owner の reader 残留を個別に検出する。

## PowerMac の半行と LAN 要求

7450 と 7455 で serial の ESC 行を保持し、USB で echo half を打つ。LAN の echo resumed は10秒内に ack され、1秒間 running のまま結果を返さない。USB Enter の後で同じ世代・rid の応答が一度だけ届き、画面では ESC 行の棄却が実行に先行する。

## PowerMac の長い出力

7450 で110行を出力し、480秒内に truncated と正の drop、freeze の非零終了値を観測する。同じ VM で echo recovered の完全な応答を確認する。PPC-P3OVF-QEMU により延期中。

## PowerMac の HW run 中断

同じ起動で peek -k の端末列数を QEMU の物理読みと、-m の HcRevision を hw の値と照合する。未写像は NOMAP、窓外と HcRevision の末尾を越える要求は DENY とし、応答が途絶えても失敗とする。

7450 の KDEBUG 付き link-sh を 1 台起動し、300 秒以内に OHCI の正常読出しと wait・poll の LAN・USB 救済、USB Ctrl+C での wait の通常中断を観測する。poll は実 PCI 読出しの進行を要求する。各中断で先に打った e を残し、同一 run の ABORT とプロンプト復帰後に cho retained-… を送り、20 秒内に retained-… の単独行を確認する。LAN・USB 救済では再 load の終了値を 0、中断と再 load の POINT を順に 1、0 とする。再 load に中断印が残る変異と、組込の通常中断確認を外す変異を検出する。

## PowerMac の USB と RPC

7450・7455 の link-sh で初回 ESC・Ctrl-C、正常 cat、応答抑止時の単独 HOSTDOWN (今も SFS CALL を 1 回だけ使う `ls /host/f` の STAT)、USB 入力の進行、再 cat、抜去中の LAN と再列挙後の USB/LAN を確認する。各 CPU の期限は 180 秒。WDATA から RELEASE の host 差は 80〜200 tick。

同一 full rid の OPEN に結び付けた設定幅は 100 tick。待機可能な poll と client の実比較で prev < deadline ≤ end を最初に満たす周回に、上位の close がちょうど 1 回ある事を決め手とする。最初の終了理由 (POLL・CLIENT・link の無通信の失効 IDLE) は同じ tick の中の順で変わるので決め手にせず、記録の整合だけを確かめる: POLL・CLIENT は source と同じ、IDLE は期限以上・close 以下 (deadline ≤ 失効の tick ≤ close の tick)。期限より前の失効は link の無通信タイマーの退行として不合格。reason と reason_tick は診断に残す。上位が閉じず link の失効だけで片付いた場合は close 0 で不合格。CLIENT の timeout・close・return はこの順で、timeout と close は同一周回。POLL の通知は close 後。prev と end は記録の作り (prev は期限未満の最後の比較、end は最初の期限以上の比較) から順序が決まるので、判定の決め手は end の周回と close の周回の一致と close 1 回。幅は OPEN の直後の 1 回の時計の読みから作り、cat の完了と RELEASE の直後に読んで、USB・出力・重複の検査より先に分類する。変異 rpc_ticks は設定幅 50 を直接観測し、両 CPU が確認した時だけ suppressed CALL configured for 50 ticks を返す。

### ext2 formatter の媒体選択

`ext2_medium_select_host` は PC-98 の二入口を実 formatter、HD・loop 提供者、実 loop ドライバに通す。基点と同じ入力で、戻り値、在否・幾何の問い合わせと装置名の解決からキャッシュ破棄・入出力までの呼び出し順、装置、位置、長さ、媒体の最終内容を照合する。未装着 lo0 を hd0 に流す変異と、明示入口の生番号 0x0100 を hd0 に丸める変異、明示入口で 0x0604 を問い合わせ前に拒否する変異を識別する。入力と境界は[媒体解決の設計](../../../decisions/fs/EXT2_MEDIUM_RESOLVE_DESIGN.md) §3 に従う。
