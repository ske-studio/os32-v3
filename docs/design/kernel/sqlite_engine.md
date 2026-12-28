# sys/kern/sqlite_engine.c — SQLite エンジンの実行とモジュール管理

> 状態: **現行 (2026-10-31)**

SQLite モジュールを管理し、専用スタック上で呼出しを実行する。
再入や割込み文脈からの実行を制限する。

## 落とし穴

- 複数の接続を開いたままにすると共有 MEMSYS5 プールが枯渇し、後の DB 処理が失敗する。
  プールは `lib/sqlite3/os32_sqlite_vfs.c` で管理され、アプリ側の割当には
  予約を残す制限もある (`lib/sqlite3/os32_sqlite_vfs.c` の `budget_malloc()`)。
  利用を終えた接続とステートメントを閉じ、失敗時は DB の診断を確認する。
  `make check-sqlite-engine-host` がエンジンの実行契約を検査する。

## 内部設計と契約 (D1)

辞書の有無にかかわらず FEP の初期化を行う。
**SQLite / FEP の失敗は回復構成 (MINIMAL) へ移る**
画面に失敗したモジュールと理由、「MINIMAL で起動」を表示し、`db_*` は `OS32_ERR_NOSYS` 系、FEP は API 別 stub (§5-6)。

学習用の既定の予約は 99 KiB。APP と SYSTEM の割当は予約を除いた分まで。

| 項目 | 決定 |
|---|---|
| MINIMAL | SQLite を読まないので取り分も無い (D21・D26) |

- sys/kern/sqlite_engine.h に内部型 `ServicesVerState { u32 stack_used, stack_size, public; char state[24]; }` と `void services_ver_state(ServicesVerState *out);` を宣言する。
- sys/kern/sqlite_engine.c が high_water、SQLITE_ENGINE_STACK_SIZE、services_public、既存 services_state_name() をコピー。getter は出力・I/O・割当なし。collector が一回呼ぶ。

## 実行の門と、実行中の故障 (`sqlite_engine_run`)

- SQLite への外側の呼出しは、起動の試験・診断の口も含めて全部 `sqlite_engine_run` を通る。`sqlite_engine_active` を立ててから専用スタックへ移り、戻ってから下ろす。SQLite から VFS への callback はこの内側で走り、入り直さない。
- `active` は「途中で止めてよいか」の印で、FD や接続の持ち主とは関係が無い。
- 断る条件: 部品が無い・実行中 (再入)・IRQ か例外の中・I/O を伴う口 (`io=1`) を割り込み禁止で呼んだ時。どれも SQLite に入る前に断り、割り込みを勝手に許可しない。
- x86 の #PF と一般例外は、アプリを終わらせる判定 (`ring3_in_syscall`) より **先に** `active` を見る。立っていれば `sqlite_engine_fault` が番号・EIP・CR2 をシリアルと画面に出して停止する。アプリの終了・接続の close・rollback・FD の回収はしない (途中で止まった SQLite の状態は、接続の隔離だけでは安全に続けられない)。EIP が SQLite の中かでは判定しない (VFS や割り込みの中でも途中である事は同じ)。
- この判定が在るのは x86 の例外処理だけ。PowerMac の例外処理は `active` を見ない。
- CTRL+STOP は要求だけを残し、SQLite を抜けた後の syscall の境目で処理する。
- 普通の不正な引数はここに来ない。文字列と SQL は、SQLite に入る前にカーネルへ写して断る。

## 学習用の予約

PowerMac でも Unicode の準備後に `services_boot()` を呼ぶ。HDD は配布時に対を付けた `/boot/sqlite.mod` を読み、PC-98 と同じく RUNNING の SQLite handle を 1 個 FEP に渡す。
最終の接続数・予約の検査後に FEP を公開し、facade は RUNNING も照合する。
quiesce と接続・group の解放を確認できたときだけ予約を解除する。回収失敗は `MODULE_ISOLATED` を返し、SQL の owner と予約を保持する。

### 起動の順 (`services_boot`)

1. SQLite を起こす。`services_settings` が settings.db を短い常駐の接続で読み、閉じる。
   - `fep_mem_reserve_kb` (type=0 の int): あれば予約の値。99 KiB 未満は 99 KiB に丸めてログを出す。KiB から byte への桁あふれは -1 にして後の照合で落とす。
   - `fep_user_dict_path` (type=1 の text): 学習 DB のパスの写し。DB・表・行が無ければ既定 `/etc/fep_user.db`。読めなければその rc を写しに残す (学習だけが止まる)。
2. `os32_sqlite_outer_boot_check(0, 0)` で接続が残っていないことを確認する。
3. 学習の予約を設定し、FEP を読み込む。常駐枠は起動試験、設定、学習の順で 1 つを使う。
4. `os32_sqlite_outer_boot_check(ime_boot_connections(), reserve)` で実数 (0〜1) と予約を確かめて公開する。
   辞書が読めない場合も [段階 0](ime/ime_kkc.md) で入力できる。

失敗時は学習のパスを無効にし、FEP の文と group を片付けてから SQLite を止める。

- `services_boot` は起動ごとに 1 回だけ。成功すると SERVICES_READY になり、その後で FEP を公開する。
- どの段の失敗でも、公開を止めて FEP・SQLite を戻し、MINIMAL で続ける。戻せない時は MINIMAL_QUARANTINED とし、資源を返さず量を記録する。

### 予算

MEMSYS5 の池から学習用の予約を引いた額が APP と SYSTEM の合計の上限になる。
断られるのは APP の確保だけで、SYSTEM と FEP は池の残りまで使える。
1 件ごとに 8 byte の札 (種類と額) を前に置き、解放と realloc は確保した時の種類の額を動かす。realloc の失敗では元の塊が残る。
学習の既定は従来の下限 99 KiB で、設定値が大きければそちらを使う。
システム辞書と連接表は [FEP の頁領域](ime/ime_kkc.md) に置き、この池を使わない。
