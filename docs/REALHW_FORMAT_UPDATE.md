# Ra266 の更新手順 — ABI 世代 (`kapi_abi`)・共有ライブラリの世代 (`shlib_protocol`)・実行形式 (`os32x_format`) が変わる版

> 状態: **現行 (2026-12-16)**。HDD 起動のまま更新する手順の正典。PM は [os32-realhw-update](../.claude/skills/os32-realhw-update/SKILL.md) §1 のノート宛て依頼で、普段の更新手順を §2 に差し替える。電源・FD・ケーブルの操作はユーザーに頼む。

## 1. いつ使うか

実機の `ver` の Commit と配備する媒体の Commit で `sdk/kapi.json` の `generations` を比べる。対応する定数は `sdk/include/os32/os32_generations.h` にある。

- `memory_layout` が変わる場合は他の変更にかかわらず対象外。ユーザーに手順を示して別に決める。
- `kapi_abi`・`shlib_protocol`・`os32x_format` のいずれかが変わる場合は §2 を使う。
- 世代と形式が同じなら、KAPI の版だけが上がる場合も普段の順 (boot → 再起動 → 全体) でよい。

古い hsync は `/host/sys/shell.bin` を検査し、shell が要求する世代や形式が合わないと `hsync -n boot` も `hsync boot` も書込み 0 件で断る。同じデバイスを指す `--root` や `--force-kapi` でも通らない。次は `userland/system/hsync.c` の `running_generation_gate` と `sys/kern/exec/os32x_hdr.c` の診断の対応。

| 変更 | hsync の reason | カーネルが実行を断る理由 |
|---|---|---|
| `os32x_format` | `shell_header_unconfirmed` | `unknown format or flags` |
| `kapi_abi` | `kapi_abi_mismatch` | `KAPI ABI generation mismatch` |
| `shlib_protocol` のみ | 常駐 shell は通過。異なる世代を要求する shell なら `shlib_protocol_mismatch` | 非互換の共有ライブラリや依存アプリで `shared library protocol mismatch` |

形式を読める場合、hsync は配置、ABI、共有ライブラリの順に照合する。常駐 shell は静的リンクで SHLIB フラグなし、protocol は 0 なので (`build/programs.mk`、`sdk/mkos32x.py`)、その比較を通る。新旧のアプリが動くことを前提にせず、常駐 shell の組込み `cp` で起動に必要な一式を先に写す。

**`/boot` だけで再起動しない。** 新しいカーネルが古い shell を断ると `sys/kern/init/shell_loop.c` の `shell_stop` が `boot_stop` で停止する。画面には `FATAL: shell.bin: ABI or layout mismatch; rebuild required` と `  rebuild /sys (make clean && make all) and deploy it` が出る。

## 2. ノートに依頼する手順

前提:
- 配備元 (実機では LAN 版 SerialFS の `/host`、NP21/W では HostDrv) に、入れる版の一式を置いてある。入れる版そのものを NP21/W で起動して `ver` まで確かめてある (スキル os32-realhw-update の罠の 1 行目)。
- ユーザーが求めたリモートの更新では、手順を先に示す事も、`/boot` の上書きの許可を取り直す事も要らない (U159)。ほかの時は、互換の無い更新なので手順をユーザーに示してから行う (ROLES §6 の表「配置の世代・ABI が変わる版を実機に入れる」)。実機の操作はノートのセッションが行い、`/boot` の上書きはそのセッションでユーザーの許可を受ける。
- 戻しの物が揃っている: 実機の今の版 (`ver` の Commit と Image CRC が同じ) の成果物がノートにあり、起動できる救済 FD がユーザーの手元にあって版が分かっている。FD の版と構成から FDRECOV-1 対応か §3 C の旧 FD 用 2 行に対応するかを確認し、FD からも LAN 版 SerialFS で旧版の配備元に接続できることを確かめる。戻しの物や復旧経路が未確認なら始めない (ユーザーが求めた更新では、揃っていなくても始めてよい、U159)。
- この更新では起動 HDD の既存ファイルを保持する。区画を初期化する `format` は実行しない。

0. 古い OS のまま、配備元の版と世代を実機の側から照合する (書かない)。
   ```
   ver
   sfs run hsync -n boot
   ```
   `DEPLOY build=<入れる版の SHA>` を確認する。ABI 変更時は `Error: reason=kapi_abi_mismatch host=<新> running=<旧>; 0 files written` (形式が変わる版は `shell_header_unconfirmed`) を確かめる。
   - hsync が続けて出す案内 (PC-98 は救済 FD からの全体復旧、PowerMac は CD からの `cdinst` で HDD を作り直す) は、壊れた時の道。この更新では従わず手順 1 へ進む。
   - `shlib_protocol` だけの変更なら計画成功が期待値。新旧の `generations` を照合して手順 1 に進む。形式の変更時はヘッダを読めない他の原因もあるので、媒体の SHA と形式を必ず照合する。
   - `build=` が違う、理由や世代が想定外、ABI や形式が違うのに計画が通った場合は書かずに報告する。LAN の配備元の root と §1 の判定を再確認する。PM の記録によると、2026-12-03 は古い root から boot を同期し、再起動後に shell が動かなくなった。
   - **退避を含む最初の書込み前に**、予行に使った成果物をノートの空の場所に展開する。`boot/vmkernel.lz4`、`boot/kdebug.bin`、その版の部品一覧にある全 `.mod`、`sys/shell.bin`、`sys/lib/libos32gui.shlib`、`sbin/hsync.bin` の存在を確認する。この一式と boot 直下の全ファイルを LAN で公開中の root と相対パス・SHA-256 で照合し、実機でも `sfs run ls /host/boot` の一覧を突き合わせる。欠落・混在・出所不明なら書かない。
   - 対象 HDD の第二段の導入記録で読込み上限を確認し、配備する `vmkernel.lz4` のバイト数と比べる。上限不明か超過なら書かない。Ra266 は導入記録によると 2026-12-25 に第二段を `6a895d32d` で入れ直した。この版の予算は 510,976 バイト。実機の HDD は読み直していない。古い第二段の HDD は `install --stage2 hd0 write` で書き換えるまで旧上限のまま。手動コピーでは第二段は変わらない ([第二段の更新・復元](08_build.md#hdd-起動のまま第二段を更新復元するra266) 参照)。
1. 古い OS のまま、古い `cp` で起動に要る物を写す (各コマンドの rc=0 と、sfs run では `sfs: exit=0` を確かめる。**1 本でも失敗したら再起動しないで止める**、§3 の A)。

   | 写す物 | 理由 |
   |---|---|
   | `/boot` の全部 (`vmkernel.lz4`・`kdebug.bin`・部品の `.mod` 全部) | 部品はカーネルの像の CRC と対で照合される (`sys/kern/module/module_image.c` の pair)。sqlite と fep は起動に、lan は次の段の `sfs run` に要る |
   | `/sys/shell.bin` | `sys/kern/init/shell_loop.c` の `exec_run_shell` で起動。古いままだと §1 の FATAL |
   | `/sys/lib/libos32gui.shlib` | GUI に要る (古いままだと CUI に落ちる)。shell までなら無くてもよい |

   ```
   cp /boot/vmkernel.lz4 /boot/vmkernel.old
   sfs run cp /host/boot/<各ファイル> /boot/<同じ名前>
   sfs run cp /host/sys/shell.bin /sys/shell.bin
   sfs run cp /host/sys/lib/libos32gui.shlib /sys/lib/libos32gui.shlib
   ```
   - PowerMac は LAN の `/host` が起動の時から見えるので `sfs run` を付けない。カーネルは `/boot/vmkernel.elf`。導入したまま 1 度も `hsync boot` をしていない HDD にはこのファイルが無く (HFS の起動区画のカーネルで上がる)、控えの `cp` は `No such file` になる。その時は控えを飛ばして進める。
   - 照合済みの boot 直下のファイルを 1 本ずつ写す。`obs/` などのディレクトリは除く。実機では `/host` が見えるのは `sfs run` の中だけ。
   - 手動コピーでは自動退避がない。`vmkernel.old` は控えで、HDD ローダ (`boot/boot_main.c`) が探すのは `/boot/vmkernel.lz4` だけ。旧カーネルだけを戻しても部品や shell が合わない。
   - `libos32snd.shlib` は手順 3 の sys 同期で更新する。それまで音を使うアプリは起動しない。
   - **全コピー成功後だけ** `sync` を実行する。`sync` は `vfs_sync()` の戻り値を捨てて 0 を返すため、rc では永続化を確認できない (`userland/shell/cmd_mnt.c`)。プロンプトが戻り、画面やシリアルログに I/O エラーがない場合だけ `reboot` する。
2. `ver` の Commit・Image CRC を新しい成果物と照合し、SERVICES_READY を確認する。shell が来ない、シリアルが応答しない場合は §3 の C。古いアプリは世代違いで拒否されることがある。
3. ディスクの hsync はまだ古い。LAN で `sfs run /host/sbin/hsync.bin --fep-off` を実行し、成功後に `sfs run /host/sbin/hsync.bin sys` を実行する。全体同期は既定で `/sys` を外す。各回とも終了成功・`errors=0` を確認する。
4. ディスクの新版で `sfs run hsync --fep-off` を実行し、終了成功・`copied=0`・`errors=0` を確認して再起動する。
5. 手順 2 の照合を繰り返し、起動ログの部品の PAIR と rc、`mem` (selftest_fail・leftover が 0、KDEBUG=1 では audit_fail が 0、KDEBUG=0 では `unmeasured` で可)、`db_test` と依頼した変更点の試験を確認する。GUI の確認は依頼した場合だけ。各段の rc、結果と証拠の所在を報告する。

## 3. 止まったとき

想定外の結果が出た段で操作を止め、状態を報告する。戻し先は手順 0 で記録した旧版。戻し方をユーザーと確認してからノートに依頼する。

- **A. コピー途中で失敗 (再起動前、戻しは実機未確認)**。再起動せず、常駐中の古い shell を保つ。失敗したコピーを再試行するか、配備元を旧版に切り替えて旧版の一覧から手順 1 の対象一式を写し直す。退避済みの `vmkernel.old` は上書きしない。途中の像は起動した像と違い、通常の `hsync boot` は `not_booted_image` で断ることがある。旧版の `sfs run hsync -n --verify boot` と `sfs run hsync -n --verify sys` が `copied=0` になることを確認してから (`PLAN … reason=mtime_only` は時刻だけの差で、出てよい)手順 1 末尾と同じ条件で同期・再起動する。
- **B. 新版の shell が動く (逆方向の更新は実機未確認)**。手順 3 で /sbin の更新前に止まった場合は、配備元を切り替える前に新版の hsync を確保する (`sfs run cp /host/sbin/hsync.bin /hsync-new.bin`、未使用の名前を選び rc=0 を確認)。旧版を配備元にし、新旧を入れ替えて手順 0〜5 を行う。退避した場合の手順 0 は `sfs run /hsync-new.bin -n boot` を使う。新版の hsync を確保・起動できない、または HDD 起動で LAN が使えない場合は C へ。新版の組込み `cp` で旧版の起動用一式を写し、再起動後は旧版の hsync を配備元から使う。
- **C. shell が来ない、シリアルが応答しない、または B を続けられない**。ユーザーが求めた更新の続きなら、HDD への復旧書込みの承認は要らない (U159)。ほかは [D2] に従う。[hsync の FD 復旧手順](manpages/hsync.1) に従う。ノートの配備元を旧版に戻し、ユーザーに救済 FD での起動を頼む。HDD が別デバイスの `/hd0` であることを確認し、`sfs lan on` の成功を確かめる。続けて次の順で戻す。手順 1 の直後に止まった時も、手順 3 の後まで進んだ時も同じ (2026-12-26 に NP21/W の LAN の形、/usr が別区画の HDD で両方を通した)。

  ```
  sfs lan on                                          (FD に書く。書込み禁止を外しておく)
  sfs run hsync -n --no-backup --root /hd0 boot       (計画だけ)
  sfs run hsync --no-backup --root /hd0 boot
  sfs run hsync --no-backup --root /hd0 sys
  sync
  ```
  各回の `errors=0` を確認し、ユーザーに FD を抜いて HDD からの起動を頼む。`ver` の Commit・Image CRC・SERVICES_READY を旧版と照合してから、残りを配備元の旧版の hsync で戻す。
  ```
  sfs run /host/sbin/hsync.bin --fep-off
  sfs run /host/sbin/hsync.bin sys
  reboot
  sfs run hsync --fep-off                             (copied=0)
  ```
  - `--no-backup` が無いと、FD で起動した像と HDD の像が違うため `not_booted_image` で断る。
  - 手順 3 の後は HDD の `/sbin/hsync.bin` が新版で、旧カーネルでは `KAPI data layout mismatch` で動かない。だから `/host` の物を直に使う。
  - 範囲を付けない `hsync --root /hd0 --verify --no-backup` (手順 0 と hsync の案内が出す形) は、/usr が別区画の HDD では `usr_not_mounted` で断り、1 件も書かない。Ra266 はこの形なので使わない。
  - 新版にだけある部品 (`/boot` の `.mod`) は戻した後も残る。旧版の起動に影響は無かった。

**世代をまたぐ FD からの戻しは、NP21/W で確認済み、実機では未確認**。PM の記録によると、2026-12-04 の復旧は同じ世代内で FD から `hsync --no-backup --root /hd0 boot` を行い、HDD 起動後に全体同期したもの。

## 4. 予行と実績

pc98emu に、旧版の NHD と新版の HostDrv で §2 を予行するよう頼む。NP21/W では `sfs run` を外し、手順 3 は HostDrv の `/host/sbin/hsync.bin` を直接使う。手順 0 の診断と各段の結果を記録し、停止中に `e2fsck -fn` で確認する。逆方向の B も予行を勧める。

2026-11-08 の NP21/W では `os32x_format` 4→5 (`c7585a3f` → `d4a4cc96`) を 2 回通し、2 回目は各段で `e2fsck -fn` が正常だった (既存記録 `~/os32-tmp/evidence/2026-11-08/manual-boot/`)。2026-12-26 の `kapi_abi` 5→6 (`4b2ae54` → `57db366`) は、NP21/W と QEMU の PowerMac の両方で、手順 0〜4 と、手順 1 の途中で止めた時の戻し (§3 A) を通した。同じ日に、Ra266 と同じ 3 区画の HDD で `6a895d3` → `2254922` の手順 0〜5 と §3 の A・C を NP21/W で通した (LAN は lgy98。pc98emu の依頼 461)。

Ra266 の更新前後の組合せは PM の記録による。世代値は各 Commit の `sdk/kapi.json` で照合した。

| 日付 | 世代 | 前 → 後 | 結果と出所 |
|---|---|---|---|
| 2026-11-22 | `kapi_abi` 1→2 | `4e0e8b1` → `aa32e91` | 更新成功。実機のコピーを `sfs run cp` に修正 (`56d7be02d`)。ノート `~/os32-tmp/evidence/2026-11-22/realhw-aa32e91/` (原本未確認) |
| 2026-11-30 | `kapi_abi` 2→3 | `dff3ea4` → `93ada88` | PM の記録によると手元ビルドを手動コピー後に同期し、再同期で copied=0 |
| 2026-12-14 | `kapi_abi` 3→4、`shlib_protocol` 2→3 | `5868cf5` → `e97a794` | `hsync -n boot` が `kapi_abi_mismatch` で停止 (`5a3570660`)。PM の記録によると `vmkernel.old` を手で残し、手動コピー後に同期して成功。ノート `~/os32-tmp/evidence/2026-12-14/ra266-e97a794/` (原本未確認) |
