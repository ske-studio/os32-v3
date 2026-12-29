# kdebug の実機試験

実機の初回は記録だけで流し、食い違いを洗い出してから照合を締める。必須の確認は設計で列挙したものだけ。
外す・変えるものは実行時に渡す。試験は段ごとの小さなバイナリと共通部分の include に分け、ソースも段ごとに分ける。
道具の判定の誤りで戻す操作を止めない。台本の判定は道具の側に持たせる。

## 共通の決まり

- PC-9821、単一利用者・単一タスク・協調切替、整数演算。既存の実行・復旧・試験の意味を変えない。

- 権限分離や攻撃対策は追加しない。公開ヘッダの新定数は `#define`。CLAUDE.md [C1]〜[D4] を適用。

| 置き場 | 責務 |
| --- | --- |
| `sys/platform/pc98/kdebug/recover.c`・profile 群 (新設) | KPEEK と並ぶ ops。固定長 snapshot、許可表、状態機械、期限、restore/verify。KDEBUG=0 は入口で拒否し書込み 0 件 |
| kernel/HAL の共通部 | 98 表示復帰・短い窓操作・tick・serial の必要最小限の import。汎用の任意番地 write API は作らない |

## 索引

- [sys/dev/video/geforce/diag/gf_stage_state.c](gf_stage_state.md)
- [sys/dev/video/geforce/diag/gfinit.c](gfinit.md)
- [sys/dev/video/geforce/diag/gfinit_bus.c](gfinit_bus.md)
- [sys/dev/video/geforce/diag/gfinit_decode.c](gfinit_decode.md)
- [sys/dev/video/geforce/diag/gfinit_exec.c](gfinit_exec.md)
- [sys/dev/video/geforce/diag/gfinit_mode.c](gfinit_mode.md)
- [sys/dev/video/geforce/diag/gfinit_plan.c](gfinit_plan.md)
- [sys/dev/video/geforce/diag/gfinit_plan_c.c](gfinit_plan_c.md)
- [sys/dev/video/geforce/diag/gfinit_pll.c](gfinit_pll.md)
- [sys/dev/video/geforce/diag/gfinit_resources.c](gfinit_resources.md)
- [sys/dev/video/geforce/diag/gfinit_wire.h](gfinit_wire.md)
- [sys/platform/pc98/kdebug/kdebug_main.c](kdebug_main.md)
- [sys/platform/pc98/kdebug/recover.c](recover.md)
- [sys/platform/pc98/kdebug/recover_cleanup.h](recover_cleanup.md)
- [sys/dev/video/geforce/diag/recover_gf.c](recover_gf.md)
- [sys/dev/video/geforce/diag/recover_gf_locate.c](recover_gf_locate.md)
- [sys/platform/pc98/kdebug/recover_profile.c](recover_profile.md)
- [sys/kern/kdebug/recover_virtual.c](recover_virtual.md)
- [sys/kern/kdebug/recover_wire.h](recover_wire.md)
- [sys/arch/x86/kdebug/selftest_exec.c](selftest_exec.md)
- [sys/kern/kdebug/selftest_kbd_inject.c](selftest_kbd_inject.md)
- [sys/arch/x86/kdebug/selftest_lease.c](selftest_lease.md)
- [kdebug/generated/](generated/README.md)
- [kdebug/gfinit_decode/](gfinit_decode/README.md)
- [kdebug/gfinit_op/](gfinit_op/README.md)
- [kdebug/gfinit_plan_c/](gfinit_plan_c/README.md)
- [kdebug/gfinit_pll/](gfinit_pll/README.md)
- [kdebug/gfinit_resources/](gfinit_resources/README.md)
- [kdebug/recover_plan/](recover_plan/README.md)
- [sys/dev/video/geforce/gfinit/rom.inc](gfinit/rom.md)
- [sys/kern/kdebug/recover_common/clock.inc](recover_common/clock.md)
- [sys/dev/video/geforce/diag/recover_common/log.inc](recover_common/log.md)
- [sys/dev/video/geforce/diag/recover_common/s0.inc](recover_common/s0.md)
- [sys/dev/video/geforce/diag/recover_common/session.inc](recover_common/session.md)
- [sys/dev/video/geforce/recover_gf_stage/c.inc](recover_gf_stage/c.md)

### selftest_internal.h

ソース: `sys/kern/kdebug/selftest_internal.h`

```c
/* sys/kern/kdebug/selftest_internal.h: 移植先の通常C関数、importマクロ対象外 */
u32 kst_kbd_inject(void);
int kst_lease(void);
u32 kst_exec_tramp_user(void); u32 kst_exec_kapi_layout(void);
```

- ホスト試験が旧selftest名を呼ぶ場合、ホストfixtureだけの転送関数でkst_*へ渡す。本番に旧名の成功stubを残さない。

### kdebug_window.c

ソース: `sys/arch/x86/kdebug/kdebug_window.c`

必要ページだけ保存・付け替え・復元

| 本設計での扱い |
| --- |
| 同じ静的 PT を使い、書くページにだけ RW。4MB 全体を毎回張らない |

- MMIO/VRAM は volatile、supervisor・PCD、書きだけ RW。PAGEの保存→写像→操作→復元を irq_save/restore 内で行う。index/data と RMW は一組の間だけ割込み禁止。

- TIME、ログ、ROM全体の検査を割込み禁止区間に入れない。窓の排他フラグを KPEEK と共有し、busy 中の別 op は BUSY。PTE復元失敗は致命エラーとして後続を止める。

- **割込み禁止の区間** (§2 の「index/data と RMW は一組の間だけ割込み禁止」): 実装は `docs/design/kdebug/recover.md` の区間を分ける契約に従う。

- T2窓をkdebug_windowへ移し、peekと同じboot寿命の排他・PTE復元失敗ラッチを使う；最大2 PTEを保存し、READはsupervisor/PCD・RWなし、WRITEだけRW、map失敗でも全PTEを復元してIRQを戻す。

- GFのSELECTとDATAはそれぞれ短い独立したIRQ禁止・窓区間とする；単一タスクでGPUを扱う割込みが無い前提に合わせ、4a本文§2の「一組の間」をこの形で具体化し、ログ・待ちはIRQ禁止区間に入れない。

### kpeek.c

ソース: `sys/kern/kdebug/kpeek.c`、`sys/platform/pc98/kdebug/kpeek_pc98.c`、`sys/platform/powermac/platform_kpeek.h`

### peek の読み出し

幅は 1・2・4 バイトだけ (ほかは WIDTH)。番地と長さは幅の倍数で、長さは 1〜1024 バイト、末尾は 4 GiB 未満とする (違反は ARG)。
-k と -p は全ページを読む前に調べる。未写像は NOMAP、PCD・PWT と PC-98 の A0000h 以上 E8000h 未満は DENY。失敗したページの先頭を返す。
幅ごとの値をリトルエンディアンで返す。幅 1 はメモリ順のまま。
PowerMac の -m が読めるのは `hw` が許すレジスタだけで、1 回に 4 バイトの 1 語。今は OHCI の HcRevision と、GEM の TX・RX の設定の語だけ (`sys/platform/powermac/hwb_resource.c`)。任意の物理番地を読める PC-98 より狭い。要求全体を検査し、外れれば何も読まず DENY を返す。-l は LAN を返して文字出力に戻る。

### PowerMac の診断機能の棚卸し

| 判断 | 対象 | 理由 |
|---|---|---|
| 載せる 3 | peek・自己試験と合否数・kaudit (済み) | 両機種で状態の採取と動作の確認に使う |
| 片方 15 | 観測点、LAN 直送、復帰と仮想復帰、GeForce、Trident、iotime、tick・描画・音の計測、HOST_EMU、CRT、V86 捕獲、NIC trace、HWDEV | PC-98 固有の装置・経路か専用の計測像に依存する |

観測点を登録するのは PC-98 の GeForce と Trident だけ。PowerMac は PROBE_OP に OS32_ERR_NOSYS を返す。

### 共通の op を足す時に直す所

USB 統計・入力計測・HW・peek の振り分けは `sys/kern/kdebug/diag_call.inc` の `diag_common_call` に足す。
PC-98 の復帰一時停止中にも使えるものは停止判定の前に置く。
機種固有の op は PC-98 の `recovery_call` と PowerMac の `diag_call` が先に扱う。
HW の範囲の引き当て (action 7) は PowerMac だけで扱う。

### 常駐側の関数やデータを使う時

[import の定義](../kernel/module/kdebug_imports.md) に 1 行足す。両機種とも部品は生成した stub 経由で関数を呼ぶ。
自己試験では各機種の `platform_kdebug_kbd.h` から生成したデータ参照マクロを読む。

### 起動時の自己試験

両機種とも ops 第 6 版の `selftest_post_exec` が共通の段 6 で頁数と写像・貸出し・台帳を照合し、機種の試験に進む。PC-98 では slack・PCM・KCG もここで確かめる。その後、両機種で頁の池 (`pool_model`) とアプリのメモリ (`appmem`) を試し、最後に Unicode の表を確かめる。監査を飛ばした回も Unicode の試験は行う。ここまでを音の部品の読み込み前に終える。
`platform_boot_finish` の後に初めて画面の初期化が成功すると `selftest_post_probe` が監査と画面の確認を行う。`audit` は AS 起動、V86 復帰、計測像での GUI 引き渡しから呼ぶ。監査を飛ばした回は `memmap_audit_skip` だけが増える。

- 共通の試験を足す時は `sys/kern/kdebug/selftest_run.inc` に試験の読み込みと呼び出しを足す。
- 機種だけの試験を足す時はその機種の `platform_selftest()` に足す（PC-98 は `sys/platform/pc98/kdebug/kselftest.c`、PowerMac は `sys/platform/powermac/platform_kdebug_kbd.h`）。

両機種とも root の設定を読んだ後、共通の `kernel_start` が `kdebug_load` の直後に `selftest_run` を 1 回呼ぶ。
成功時は合格数と総数、失敗時は項目名と FAILED 集計を起動ログに出す。
`mem` は同じ合否数を表示する。KDEBUG=0 なら skipped と表示し、合否数はともに 0。

校正済み待ちとユーザー領域の検査が揃う場合だけ、`KST_HAS_CALIBRATION_AND_USER_MEMORY` で `time_now` などの組を有効にする。

### gfinit_budget.inc

ソース: `sys/dev/video/geforce/diag/gfinit_budget.inc`

実際のRECはBEGIN/END・内部MMIO・cleanupも含め、manifestの全分岐・反復展開と各フィールド最大桁数から最大送信バイト数Bを計算する。UARTの実設定bits/frameで`T_wire=ceil(B×bits/frame/9600)`を求め、有限の送信待ち余裕を加えたT_logをtrial_beginの予算に渡す。kdebug_call内だけを数える総時間上限=60秒+T_log（PAUSEDの承認待ちは除外）、実測送信時間だけを60秒の実行予算から除外し、T_log超過はLOG_FAIL。待ち5秒は実行予算内。事前に算定不能・桁溢れ・recoverが総予算を受理しない場合は書く前に拒否する。

REC予算は転送/比較の計2組4行（480行ずつの処理は内部反復）・DAC768アクセス・全レジスタ操作/待ち/失敗分岐の最悪行数から開始前に算定し、既存gf_budgetのnode/arg式へ反復分を加える（`sys/dev/video/geforce/diag/gfinit.c`）。trial全体の送信除外60秒・PAUSED積算外は維持。

> [要確認] GF_STAGES の C 実行は定数期限へ移行している。この旧 C 送信予算式は現行の C-only には適用されない。

5 回の読取りに新しい時間の上限は作らない。既存の verify の読取り (sys/platform/pc98/kdebug/recover.c) と同じく、送信の時間は tx_ticks、読取りの時間は試行の spent に数え (同・808-818)、期限の検査 (同) で超えたら REC_TIMEOUT。trial_limit (60 秒、recover_profile.c) は変えない。

- 予算: 増える 10 行・最大 3850B は RUNNING だけ。B'=B+3850 で log_limit と transport.max_polls を算出し直す (gfinit.c)。cleanup の restore_limit・P/S の予約・diag/final は変えない。

- GFの送信枠は不変planの全node・READ引数と最大REC行長から両辺を含む上界をchecked算出し、実UARTの8N1速度でwire時間の2倍＋3秒を有限上限にする；送信中の実tickだけを60秒の実行枠から除外し、PAUSEDを双方から除外

### recover_diag.h

ソース: `sys/kern/kdebug/recover_diag.h`

recover.c の static 1 枠（リング・動的確保なし）。

```c
struct rec_tx_diag {                  /* 全て32bit、48 B。共有 recover に追加しない */
    u32 sid, seq, pos, fn; int rc;
    u32 where, sent, polls, bytes, valid, attempted, active;
};
```

### kpeek.c

PC-98 の `peek -m` は任意の物理番地を一時窓に読み取り専用で写像する。幅・整列・長さ・4MB 境界と番地の溢れを検査し、読み終えたら PTE を復元する。

### recover_gf_expand.h

ソース: `sys/dev/video/geforce/diag/recover_gf_expand.h`

- 展開関数はrecover_gf.cで定義し、新規recover_gf_expand.hに宣言する。このヘッダはgfinit*.hからincludeしない。

- gen_hwdev_contract.pyの傘はrecover.h/recover_gf.h/gfinit*.h。新ヘッダはgfinit.cとhost試験からのみ読む。

```c
/* recover_gf_expand.h：既存型の前方宣言だけ、契約の傘には入れない。 */
struct recover_profile;
struct gfinit_plan;
int recover_gf_profile_expand(struct recover_profile *p, struct gfinit_plan *buf);
```

### recover_gf_c.h

ソース: `sys/dev/video/geforce/diag/recover_gf_c.h`

許可表は `recover_gf` のC専用phaseに§3各先の幅・値式・順・verify maskを登録。PLL・indexed対象は既存targetを共有、mode dataはCOLD。

C出口は50C/510/508/578/580/524、CONFIG/START、CR00..18・19/1A/25/28/33/44/47、DACCLK/TEST、cfg50/54/Command/route、セル検査結果を保持する。

同じ target への別操作も固有 substep を保ち、旧 phase/rule/trace は変更しない。

> [要確認] row ID・件数は設計時の値。現行の生成表と C 操作の型付き規則の件数は再照合が必要。

### gfinit_verify.inc

ソース: `sys/dev/video/geforce/diag/gfinit_verify.inc`

記録属性と比較 mask

C 実行中は変更できない。
