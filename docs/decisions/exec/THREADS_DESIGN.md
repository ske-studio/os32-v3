# アプリの中のスレッド (固定優先度・横取り) 詳細設計
> 状態: **確定・未着手 (2026-12-31)** — 実装はユーザーの合図を待つ。段の状態は票 TASK_THREADS が持つ。

基準は main d35452a8b。測っていない数字は「見積もり」。実在の物は「パス + 関数名」、無い物は「新設」。「ユーザーの案」は、この設計の元になったユーザーの要件と案。確定までの直しの一覧は末尾の §18。略: isr = sys/arch/x86/kernel/isr_stub.asm、ex/ = sys/kern/exec/、thr/ = sys/kern/thr/ (新設)。
## 1. 決めた事と要約
- アプリは今までどおり 1 本。その中に、優先度 1〜7 のスレッドを主スレッドを含めて 16 本まで作れる。優先度の高いスレッドが走れるようになると、低いスレッドは止まって譲る。同じ優先度どうしは、自分で譲る・待つまで替わらない。
- スレッドを作らないアプリは今のまま動く。増えるのは、時計の割り込みの出口・syscall の先頭と末尾・時計の中の、比較 1 回ずつだけ。
- **カーネル (KAPI) に入れるのは同時に 1 本** (門)。カーネルの中は横取りしない (ユーザーの案のとおり)。門の持ち主は、ディスク・CD・USB・フロッピー・LAN の待ちの輪の決まった地点で、上のスレッドが待っていれば自分から渡す。
- 鍵や画面の区切りを待つ KAPI は、待つ間は門を放す。主が鍵を待つ間も、ほかのスレッドはファイルを読める。
- 門が塞がっている時に KAPI を呼んだスレッドは、空くまで待つ。待たせている側は、待っている側の優先度まで一時的に上がる (継承)。これは行儀のよいアプリでも要る (先読み 2 が読み、補助 3 が計算し、補充 7 がソフト OPNA を呼ぶと、継承が無ければ音が切れる)。
- 読みの優先度は読んだスレッドの優先度。先読みは優先度 2 のスレッドで行い、急ぐ時は `thr_prio` で上げる。
- 音を足す口 4 つ・時刻を読む口 2 つ (`get_tick`・`sys_time_now`)・スレッドの口 10 個は門の外で、門が塞がっていても呼べる。
- カーネルが持つ同期は 2 つ: 継承つき mutex と、スレッドごとの合図のビット (31 個、時間切れつき)。Semaphore・イベントフラグ・条件変数・タイマーと、pthread・Win32・SDL2/SDL3 の口は、ライブラリ `libos32thr` で出す (ユーザーの案の物は全部入る)。
- カーネルスタックは今の 1 本。終了・異常終了・CTRL+C・CTRL+STOP はアプリ全体に効く。スレッド 1 本だけを外から止める口は作らない。
- GUI: 全員が待ちに入ると WM に 1 周渡す。スレッドを持つアプリは毎周戻る。子を起動している間、親のスレッドは全部止まる。
- 両機種で口・振る舞い・ライブラリは同じ。違いは arch の 2 関数と時計の出口の差し込み 1 か所ずつ。
## 1b. 時間 (全部見積もり、T3 で測る。HDD は 64 KB で約 22 ms、USB 1.1 は約 73 ms)
| 流れ | 誰が (優先度) | まとめる単位 | 最悪の待ち |
|---|---|---|---|
| 音の補充 (PCM、門の外) | 補充 (7)、5 ms ごと | 先行ぶんを混ぜて `snd2_stream_write` 1 回 | 1 ms + 持ち主が次の地点に着くまで: IDE 約 3 ms (DRQ 1 回 8 KB)、USB 1〜数 ms、装置を待たない長い KAPI (全画面の転送・大きい `mem_map`・SQLite) は 10〜30 ms |
| 音の補充 (ソフト OPNA、`snd2_chip_run` は門の中) | 同上 | 同上 | 読み 1 回の残り 22〜73 ms (継承つき)。先行 93 ms の内 |
| 先読み | 先読み (2) | `sys_read` 64 KB を 1 回 (切らない) | 読みの時間 + 上のスレッドが走った時間 |
| 主の描画 | 主 (4) | 今のまま | 先読みが門を持つ時はその残り (先読みは 4 に上がる)。急ぐ描画と並べる読みは 1 回 16〜32 KB (SDK の約束) |
| 読む者より低いスレッドの計算 | 1〜3 | — | 読みが終わるまで (地点は上にだけ渡す) |
## 2. 既製品を先に探した結果 (U198)
| 部品 | 結果 |
|---|---|
| 核・継承つき mutex | 丸ごと使える物は無い。Prex・FreeRTOS・ThreadX を手本に自作 (継承は 16 本を走査して求め直す 1 関数) |
| イベントフラグ・semaphore・cond・タイマー | カーネルに入れず、事象ビットの上のライブラリ |
| 文脈と FPU | OS32 の今の `arch_user_save/result/restart/resume`・`arch_fp_save/restore/init` (sys/include/exec_arch.h) と `ring3_context_save/clear/restore` (ex/exec.c) |
| SDL2・SDL3 | SDL の `src/thread/pthread/` を無改変で使い、足りない口を pthread の層に足す。pthread・Win32 は自作 (pthread-embedded は LGPL 由来で開いていない) |
| newlib | 4.4.0 に `--enable-newlib-retargetable-locking` を足して組み直す |
## 3. 切り替えが起きる場所は 3 つ
| 場所 | 起きる事 | 差し込み |
|---|---|---|
| ア. 時計の割り込みの出口、**割り込んだ先がアプリのコードの時だけ** | 期限の来たスレッドを起こし、上なら利用者の枠を入れ替える。カーネルに割り込んだ時は旗 `thr_resched` が残るだけ | x86: `irq_stub_0` の `.done` (isr) の 1 か所。PPC: `ppc_trap_dispatch` の DEC の枝 (sys/arch/ppc/kernel_trap.c) の 1 か所 |
| イ. syscall の入口と出口 | 門が塞がっていれば待つ。待つ口・起こす口・門の解放の後に選び直す | `exec_syscall_dispatch` の先頭と末尾 (ex/exec_syscall.inc)、両機種共通 |
| ウ. 門の持ち主が呼ぶ地点 `thr_kpoint(nap)` | 上のスレッドが READY なら持ち主の続きを控え、そちらを走らせる | §4 の 5 か所、両機種共通 |
- スレッドの表に触るのは「syscall の文脈」と「アプリに割り込んだ時計の出口」だけ。入れ子にならないので、表のための irq_save は要らない (時計が書く旗と期限の 1 組だけ守る)。装置の割り込みから直に起こす口は無い。
- PPC はカーネルに割り込むと専用の trap stack と busy の印を使う (sys/arch/ppc/kernel_vectors.S の `ppc_kernel_vector_entry`・`ppc_kernel_vector_return`) ので、そこでは切り替えない。ウは syscall の文脈 (`ppc_exec_kernel_sp` の側) なので起きない。
- カーネルスタックは今の 1 本 (x86 16 KiB = sys/include/memmap.h の `MEM_KSTACK_SIZE`、シェルから起動したアプリはシェルの 40 KB = `MEM_SHELL_STACK_SIZE`、PPC 32 KiB)。止めた持ち主の続きの下を、次のスレッドの ESP0 / `ppc_exec_kernel_sp` にする (`arch_user_resume` が今している事、sys/arch/x86/kernel/ring3_entry.asm の `ring3_resume`、sys/arch/ppc/exec_resume.S の `arch_user_resume`)。重なるのは IRQ と門の外の KAPI だけ (約 1 KiB)。予備のスタックは作らない。受入で `kstack_high_water` (sys/kern/kstack_hw.c) を見て、GUI の側の残りが 2 KiB を切ったら設計に戻す。
- 眠っているスレッドはカーネルスタックを持たない (枠 52 / 176 バイトと FPU 108 / 800 バイト (PowerPC は AltiVec を含む)を表に控える)。待つ口は C の途中で止まらず、普通に戻ってから出口で入れ替える (途中から抜けると ESP0 が下がり続ける)。
## 4. 地点と条件待ち
| # | 装置 | 置く所 (1 行ずつ) | 形 | 止まる時に持っている状態 | 続け方 | 時間の計測 |
|---|---|---|---|---|---|---|
| 1 | IDE | `ide_wait_pending` の先頭 (sys/dev/ata/ide.c)。命令の前・DRQ ごと・終わりの待ちが全部通る (`ide_pio_wait_phase`・`ide_pio_finish`・`ide_wait_bsy`) | 上へ渡す | 命令は出し終え、装置は BSY か DRQ。セクタの途中ではない | 状態を読み直す輪の先頭へ戻る | 止まって戻ったら `wait->start_ms` を今に直す (止まった時間で 10 秒の期限が切れないように) |
| 2 | ATAPI (CD) | `atapi_poll_delay` の中 (sys/dev/ata/atapi.c) | 上へ渡す | パケットの相の間。選択の状態 (atapi.c の `s_drvsel`・`s_cursel`) は門が守る | 同上 | 上限は遅延の合計 `*waited` で数えるので、止まった時間は入らない |
| 3 | USB | `usb_wait` の輪の `usbp_service_now()` の後 (sys/dev/usb/usb_parts.c) | 上へ渡す | 転送は出し終え、完了待ち。止まっている間は 10 ms の tick が進める | `done(ctx)` を見直す | 輪に期限は無い |
| 4 | フロッピー | `fdc_wait_irq` の輪の末尾 (sys/dev/block/fdc_io.inc) | 上へ渡す | 命令は出し終え、IRQ11 の旗待ち。DMA が運ぶ | 旗を先に見る輪なので、戻ればすぐ抜ける | 旗が先なので直さない |
| 5 | LAN など IRQ 待ち | `idle_wait_step` の `_idle()` の所 (sys/kern/idle_work.c) | **寝る** (nap): 1 ms だけ、下のスレッドにも渡す。相手が居なければ今までどおり `_idle()` | 装置に触れていない待ち | 呼び手の輪が条件を見直す | 呼び手の期限は実時間のまま (1 ms ごとに戻る) |
- 1〜4 は下のスレッドへは渡さない (CPU がデータを運ぶか、持ち主が回る方が単純)。fence の待ち (sys/hal/gfx/v2/fence.c) は短いので地点にしない。
- 止めてよい条件 `thr_kpoint_ok` (新設、1 関数): 今のアプリに組がある・自分が門の持ち主・`kctx_irq_depth` = `kctx_exc_depth` = 0・IF=1・`ring3_wm_depth` = 0・`sqlite_engine_active` = 0 (専用スタック (sys/kern/sqlite_engine.c の `sqlite_engine_run`) の上では止めない)・V86 / legacy の中でない・font guard の中でない・今の空間がそのアプリの物 (子の起動・終了の途中を外す)・畳む途中でない。

| 条件待ち | 今の所 | 組のあるアプリでの形 (無いアプリは今の輪のまま) |
|---|---|---|
| 鍵 (CUI) | sys/kern/input_wait.c の `legacy_wait` の `idle_wait_step()` | 1 回見て無ければ `thr_cond_wait(10)`。30 秒の時間切れ (同じ関数の 2 か所) の起点も `wait_begin` を使う。`ime_getchar_kapi`・`ime_getkey_kapi` (sys/kern/ime/ime.c) は、条件待ちの印がある時は `ime_cancel_input()` を呼ばない (合成の途中を消さない)。`ime.c` は FEP の部品の側 (sys/conf/modules.mk の `MOD_fep_SRCS`) なので、部品が使うカーネルの関数の一覧 (tools/prototypes/fep_imports.def) に `thr_cond_pending` を 1 つ足す |
| 標準入力の `sys_read` (CUI) | sys/fs/vfs_fd_stdin.inc の `vfs_stdin_continue` の「鍵が無い」枝 | 条件待ちの印がある時は、読みかけの k 文字と `active` を残して戻る (やり直しが続きから読む)。`exec_stdin_state` (ex/exec_stdin.inc) の条件を「GUI か、組のあるアプリ」に広げる。標準入力を読むスレッドは 1 本 |
| vblank | sys/hal/gfx/v2/display.c の `gfx2_vblank_wait` の 1 か所 | 裏側を期限 0 で 1 回呼び、**TIMEOUT の時だけ** `thr_cond_wait(1)` (`vsync` の口が無い裏側は今までどおり NOSYS で即戻る)。期限 0 で数を取りこぼさないよう 2 つ直す: GeForce の `wait_counter` は期限より先に数を見る順に替える (sys/dev/video/geforce/display/flip.c)。Rage 128 の IRQ 無しの道は、呼ぶたびに状態のビットを消す 1 行 (sys/dev/video/rage128/r128_irq.c の `r128_vblank_wait`) を外し、見つけた後にだけ消す |
| 音の待ち | sys/hal/sound/snd2_pos.c の `snd2_stream_wait` の `_idle()` の枝 | `thr_cond_wait(1)` |
| `sys_halt` | sys/kern/sys.c の `sys_halt` | 1 ms の眠り (やり直さない) |
| OP_WAIT・GUI の鍵 | gshell、ex/exec_schedule.inc | §8 |
- `thr_cond_wait(ms)` (新設) は印を付けて 1 を返すだけ (組が無ければ 0)。印は `thr_cond_pending()` (新設) で読める。KAPI の本体は普通に戻り、`exec_syscall_dispatch` の末尾が印を見て、**戻り値を書かずに**枠を控え、やり直しにして門を放す。PPC は戻り値と第 1 引数が同じ r3 (sys/arch/ppc/kapi_call.c の `arch_syscall_result`・`arch_kapi_read_block`) なので、この順でないと壊れる。
- 待ちの開始時刻はスレッドごとに 1 つ (`wait_begin`、0 = 無し)。無い時に今の時刻を入れ、やり直しでは入っている値を使う (期限を延ばさない)。syscall が普通に終わる時 (戻り値を書く枝) に 0 へ戻す。`exec_wait_begin` (ex/exec_schedule.inc) はこれを返す形に替える。
## 5. 状態の移り変わりと切り替えの手順
| 出来事 | 状態 | どこで | 控える物 | 戻し方 |
|---|---|---|---|---|
| 作る | FREE → READY | `thr_create` (syscall) | 新しい枠 (`arch_user_fork`) と初期の FPU | 選ばれた時に `thr_load` |
| 上が起きて譲る | RUN → READY | ア (時計の出口) | 枠 + FPU (`thr_save`) | `thr_load` で同じ枠へ書き戻す |
| 待つ (`thr_wait`・`thr_lock`・`thr_join`) | RUN → WAIT | イ (出口) | 枠 + FPU。戻り値は書いたまま | 起こす側が `arch_user_result` で戻り値を書いて READY |
| 門で待つ | RUN → WAIT(門) | イ (入口) | 枠 + FPU、やり直しの印 | 門が空くと READY、同じ syscall をやり直す |
| 条件待ち | RUN → WAIT(期限) | イ (出口) | 枠 + FPU、やり直し、戻り値は書かない。門を放す | 期限で READY、やり直す |
| 地点で止まる (持ち主) | RUN → READY (1〜4) / WAIT 1 ms (5)、`g->held` = 1 | ウ | FPU、syscall の文脈 (`ring3_context_save`)、`k_jmpbuf`。利用者の枠はスタックの上にそのまま | `thr_load` が tp と FPU を戻してから `exec_longjmp`、着地で `ring3_context_restore` |
| 終わる | RUN → DEAD → FREE | `thr_exit` / `thr_join` | 終了の値 | join した側の枠へ直に書く |
| park (GUI) | 全員そのまま | `exec_park_transfer` | 今のスレッドの枠 + FPU | `exec_resume` の末尾で `thr_pick` → `thr_load` |
| アプリの終了・異常終了 | 全部 FREE | `exec_finish` | — | 組ごと解放 |
```c
/* ---- ア: x86 の irq_stub_0 の .done (isr)。IRQ_LEAVE と TP_LEAVE 0 の後、popad の前 (計測は閉じた後) ---- */
        cmp byte [thr_resched], 0                              /  jz  .no_thr
        test dword [esp + ISR_IRQ_EFLAGS_OFF], EFLAGS_VM       /  jnz .no_thr    ; V86 では切り替えない
        test dword [esp + ISR_IRQ_CS_OFF], X86_SEL_RPL_MASK    /  jz  .no_thr    ; カーネルに割り込んだ: 旗を残して戻る
        push esp  /  call thr_tick_exit_x86  /  add esp, ABI_WORD_BYTES          ; 新設: { struct arch_syscall v = { frame }; thr_tick_exit(&v); }
.no_thr:                                                                         ; (「/」は改行。この後は今の popad と IRETD_USER)
/* ---- ア: PPC の DEC の枝 (kernel_trap.c の ppc_trap_dispatch)。handler(f) と --kctx_irq_depth の後、return の前に 1 行 ---- */
        if (f->vector == PPC_VECTOR_DEC && (f->srr1 & PPC_MSR_PR) && thr_resched) { struct arch_syscall call = { f }; thr_tick_exit(&call); }
/* ---- 共通 (新設 ex/exec_thr.inc、exec.c が取り込む)。g = thr_group() = g_cur_app ? g_cur_app->thr : 0 ---- */
void thr_tick_exit(struct arch_syscall *live)            /* IF=0 / EE=0。アプリのコードに割り込んだ時だけ */
{   ThrGroup *g; Thr *n; thr_resched = 0;                /* 旗はビット: 1 = 期限 (THR_RS_DUE)、2 = 中断 (THR_RS_ABORT、§8)。2 を消すのはここだけ */
    ++kctx_irq_depth; ring3_abort_check(); --kctx_irq_depth;   /* 組の有無を見る前、両機種同じ。畳む時は今の IRQ の移譲の道で戻らない */
    if (!(g = thr_group())) return; thr_wake_due(g, tick_clock_ms());                    /* 期限の来た待ちを READY に、次の期限を時計に頼む */
    if ((n = thr_pick(g)) == g->cur) return;             /* 今のスレッドも候補 */
    thr_save(g->cur, live); g->cur->state = THR_READY; thr_load(g, n, live);
}
static void thr_save(Thr *t, const struct arch_syscall *live)        /* 枠と FPU はいつも一緒 */
{   arch_user_save(&t->uc, live); if (t->redo) { arch_user_restart(&t->uc); t->redo = 0; }
    arch_fp_save(&t->fp); }
static void thr_load(ThrGroup *g, Thr *n, struct arch_syscall *live) /* 走らせる道はここ 1 つ */
{   g->cur = n; n->state = THR_RUN;
    *g->tp_cell = n->tp;                                 /* tp の書き込みはここだけ */
    arch_fp_restore(&n->fp);
    if (g->held && n == g->gate) { (void)irq_save(); exec_longjmp(g->held_jb); }   /* 地点で止まった持ち主の続きへ */
    if (live) arch_user_load(live, &n->uc);              /* 新設。同じ枠へ書き戻し、スタブがそのまま戻る */
    else arch_user_resume(&n->uc, g->as_root);           /* 今ある関数。ESP0 = 今の位置。戻らない (ウと resume から) */
}
static int thr_due_take(void) { unsigned f = irq_save(); int d = thr_resched & THR_RS_DUE; thr_resched &= ~THR_RS_DUE; irq_restore(f); return d; }   /* 期限のビットだけ消す */
static void thr_switch(ThrGroup *g, struct arch_syscall *live)       /* イの出口: 控える → 選ぶ → 必ず書き戻す */
{   Thr *cur = g->cur, *n; if (thr_due_take()) thr_wake_due(g, tick_clock_ms());
    if (cur->state == THR_RUN && thr_pick(g) == cur) return;         /* 替わらない: 何も控えない */
    thr_save(cur, live); if (cur->state == THR_RUN) cur->state = THR_READY;
    while (!(n = thr_pick(g))) { thr_idle(g, live); (void)thr_due_take(); thr_wake_due(g, tick_clock_ms()); }   /* 全員待ち (§8)。GUI は WM へ譲る事がある */
    thr_load(g, n, live);
}
/* ---- イ: exec_syscall_dispatch (ex/exec_syscall.inc) に足す行 ---- */
    ThrGroup *g = thr_group(); int out = g && kapi_gate_out(slot);   /* 先頭。組が無ければ比較 1 回 */
    if (g && !out && !thr_gate_enter(g)) { thr_switch(g, view); return; }   /* 塞がり: WAIT(門)・redo = 1・継承 */
    /* out の時は 中断の確認 (入口と出口)・GUI の pump・idle_work・last_kernel_tick の更新・STOP の park を飛ばす */
syscall_complete: if (g && g->cur->cond_ms) thr_cond_commit(g);        /* 条件待ち: 戻り値を書かない。WAIT、期限、redo = 1 */
    else { arch_syscall_result(&call, result); if (g) g->cur->wait_begin = 0; }   /* 普通に終わる時、待ちの開始時刻を「無し」に戻す */
    /* 今の出口の処理。ただし条件待ちの印がある時は exec_park_stop を飛ばす (終わっていない syscall を STOP で止めない)。最後に */
    if (g) { if (!out) thr_gate_leave(g); thr_switch(g, view); }     /* 放す時、門で待つ全員を READY に */
/* ---- ウ: 地点 ---- */
int thr_kpoint(int nap)                                  /* 戻り値 1 = 渡して戻って来た。通常は比較 1 回で 0 */
{   ThrGroup *g; Thr *me, *n; unsigned f; volatile Ring3CallContext ctx;
    if ((!nap && !(thr_resched & THR_RS_DUE)) || !(g = thr_group()) || !thr_kpoint_ok(g)) return 0;
    f = irq_save(); me = g->cur; thr_resched &= ~THR_RS_DUE; thr_wake_due(g, tick_clock_ms());
    n = nap ? thr_pick_other(g) : thr_pick(g);           /* nap は自分以外の最高。普通の地点は自分より上だけ */
    if (!n || n == me) { irq_restore(f); return 0; }
    if (nap) { me->state = THR_WAIT; me->due_ms = tick_clock_ms() + 1; thr_arm(g); } else me->state = THR_READY;
    arch_fp_save(&me->fp); ring3_context_save(&ctx);
    if (exec_setjmp(g->held_jb) == 0) { ring3_context_clear(); g->held = 1; thr_load(g, n, 0); /* 戻らない */ }
    g->held = 0; kctx_irq_depth = 0; kctx_exc_depth = 0; /* 続き。thr_load が tp と FPU を済ませている */
    ring3_context_restore(&ctx); irq_restore(f); return 1;
}
/* ---- GUI の park と resume (組のある時の決めは 1 つ: 走行中のスレッドからの park だけ AppSlot の控えを使う) ---- */
static void exec_park_transfer(int id, AppSlot *a, const struct arch_syscall *frame, void (*commit)(void))   /* ex/exec_syscall.inc の今の関数に足す */
{   ThrGroup *g = a->thr; int run = !g || g->cur->state == THR_RUN;
    if (run) { arch_user_save(&a->frame, frame); arch_fp_save(&a->fp_state); }   /* 全員待ちからの park は控え済み: 写さず、FPU も二重に保存しない */
    if (g) { g->park_run = run; if (g->gate == g->cur) thr_gate_leave(g); }      /* 門を放す */
    /* 以下は今のまま (heap の控え、ring3_context_clear、CR3、commit、exec_longjmp)。OP_WAIT と GUI の鍵の park は、今の exec_wait_park が a->wait_restart = 1 にしている */
}
static void thr_resume(AppSlot *a)       /* exec_resume の末尾 (ex/exec_schedule.inc、今の arch_user_resume の呼び出しの所)。a->frame に戻り値・やり直しを書いた後に呼ぶ。戻らない */
{   ThrGroup *g = a->thr; Thr *n, *c = g->cur;
    (void)thr_due_take(); thr_wake_due(g, tick_clock_ms());
    if (g->park_run) { c->uc = a->frame; c->fp = a->fp_state; c->state = THR_READY;   /* 走行中に park したスレッドだけ、AppSlot の控えを写す */
        if (a->wait_restart && thr_pick_other(g) != 0) { c->state = THR_WAIT; c->due_ms = tick_clock_ms() + 10; thr_arm(g); } }   /* やり直しは 10 ms 後 (下にも CPU を回す) */
    g->park_run = 0; a->wait_restart = 0;                /* exec_resume が枠をやり直しにした後。見てから消す */
    if (!(n = thr_pick(g))) thr_idle(g, 0);              /* 誰も走れなければ WM へ譲り直す (戻らない。全員待ちなので枠は要らない) */
    thr_load(g, n, 0);
}
```
- 割り込み禁止の区間: アは全体が IF=0 (IRQ の出口)。ウは `irq_save` から `arch_user_resume` の中の iret まで、戻りは `exec_longjmp` の前から `irq_restore(f)` まで。イは IF=1 のままでよい (カーネルに割り込んだ時計は旗を立てるだけ。旗が出口の途中で立った時は、次の時計の出口で見る = 最大 1 ms 遅れ)。x86 のスタブは戻りで cli する (ring3_entry.asm の `int80_stub`)。
- 新しいスレッドの FPU: `arch_fp_save(&cur->fp); arch_fp_init(); arch_fp_save(&new->fp); arch_fp_restore(&cur->fp);` (FNSAVE は状態を消すので作成者を戻す)。x87 の無い機械の代行の状態 (sys/arch/x86/kernel/x87.c の `x87_active`) は同じ関数が運ぶ。代行は IF=0 (isr_handlers.c の `nm_handler`) なので途中で切り替わらない。PPC は f0-31 と FPSCR (sys/arch/ppc/fp_context.S の `arch_fp_save`・`arch_fp_restore`)。MMX は x87 と同じレジスタ。
- arch の新設は 2 関数ずつ: `arch_user_load(live, uc)` (`arch_user_save` の逆)、`arch_user_fork(out, live, entry, sp, arg)` (作成者の枠を写し、PC・SP と引数のレジスタ EAX / r3 だけ替える)。
- 切り替え 1 回の見積もり: Ra266 で 5 µs 以下、486 で 30 µs 前後、386+387 で 100 µs 台。ウの道は CR3 の載せ直しが 1 回入る。
## 6. 表・優先度・時計
```c
typedef struct Thr {                     /* 新設 thr/thr.h */
    u32 tid;                             /* (世代 << 4) | 番号。0 = 空き。組の中だけで通じる */
    u8  state, why, base, eff, redo, main;   /* FREE・READY・RUN・WAIT・DEAD / 待ちの種類 / 優先度 1..7 と継承後 */
    u32 ev, wait_mask, wait_obj, wait_owner; /* 事象ビット / 待つビット / 鍵の語の番地か相手の tid / 継承先の tid */
    u32 due_ms, wait_begin, cond_ms, tp; i32 exit_code;
    struct arch_user_context uc; struct arch_fp_context fp;
} Thr;
typedef struct ThrGroup {                /* アプリごと。thr_init で確保し、AppSlot に足す 1 語 `thr` が指す */
    Thr t[16]; Thr *cur, *gate; u8 held, dying, kill_kind, park_run, turn[8];
    u32 *tp_cell, as_root; k_jmpbuf held_jb;
} ThrGroup;                              /* x86 約 3.6 KiB、PPC 約 7.9 KiB */
```
- 走れるのは前景のアプリの組だけ (`thr_group()` が `g_cur_app` から引く)。park・子の起動で `g_cur_app` が替われば、その組は自動で止まる。大域の控えと戻しは要らない。組が替わる所 (`exec_resume`・子の終了) では期限のビットを立てて (`thr_resched |= THR_RS_DUE`、irq_save の中) 期限を求め直す。
- `thr_pick`: 16 本を走査し、`eff` が最高の READY か RUN。同じ `eff` の中は `turn[eff]` (その段で今番のスレッド) が走れればそれ、違えば番号の次。横取りされた側は番のまま、`thr_wait(0, 0)` は番を次へ回す。時間では回さない。
- 優先度 1〜7 を作れる (主は 4)。0 の Idle はスレッドでなく、全員待ちの時の輪 `thr_idle` (§8)。ユーザーの案の割り当ては `os32/thr.h` の定数。
- 時計: 期限は `tick_clock_ms` (sys/hal/time/tick.c) の絶対値で、比較は符号つきの差 (49.7 日の一周に備える)。1 kHz の中の仕事は `tick_clock_step` (tick.c、両機種共通) の 3 行だけ:
```c
volatile u8 thr_resched; static u32 due_ms; static u8 due_on;        /* 新設 tick.c。旗のビットは THR_RS_DUE = 1、THR_RS_ABORT = 2 */
void tick_due_arm(u32 ms)                                            /* 過ぎていればその場で期限のビット */
{   unsigned f = irq_save(); due_on = (i32)(ms_now - ms) < 0; if (due_on) due_ms = ms; else thr_resched |= THR_RS_DUE;   irq_restore(f); }
void tick_due_cancel(void) { due_on = 0; }                           /* 待つスレッドが居なくなった時、組を解放する時 */
/* tick_clock_step の ++ms_now の後 */
if (__builtin_expect(due_on, 0) && (i32)(ms_now - due_ms) >= 0) { thr_resched |= THR_RS_DUE; due_on = 0; }
```
- 起こす処理 (16 本の走査と切り替え) は時計の出口で、期限が来た回だけ約 5 µs (Ra266、見積もり)。IRQ0 の予算 200 µs (記録の最悪 185 µs) に足して T2 で測る。`snd_wake` の口 (sys/hal/sound/snd_wake_tick.c) は触らない。
## 7. 同期の口
| 口 | 置き場 | 作り |
|---|---|---|
| Mutex (継承つき) | カーネル `thr_lock`/`thr_unlock` | 利用者の 32 ビット語が本体 (0 = 空き、tid、bit31 = 待ちあり)。syscall の文脈は入れ子にならないので読み書きは不可分。再帰の回数はライブラリが数える |
| 事象ビット | カーネル `thr_wait`/`thr_set` | スレッドごとに 31 個。立てた分は残る。bit24-30 はライブラリ用 |
| Semaphore・イベントフラグ・cond・Win32 の Event と複数待ち | ライブラリ | 共通の 2 関数「節を列に入れて待つ」「先頭へ渡して起こす」(内部 mutex + 節の「渡された」印 + `thr_wait`)。起きるたびに印を見て輪で待ち、時間切れと合図が重なったら成功にして残ったビットを消す。全部待ちは鍵 1 つの中で全条件を一度に確定する |
| タイマー (1 回・周期) | ライブラリ | 優先度 6 のスレッド 1 本。周期は「最初の時刻 + n × 間隔」で数える |
- 継承は 1 関数 `thr_recalc`: 全員の `eff = base` に戻し、「待つ側の eff を持ち主へ移す」を変化が無くなるまで繰り返す。入れ子・複数保持・時間切れ・優先度の変更・鍵 → 門の連鎖が全部ここで済む (門は「持ち主が `g->gate` の鍵」として扱う)。
- 渡し方: `thr_unlock` は待ちの中で eff が最高の 1 本へ直に渡す (同じなら持ち主の次の番号から)。同じ語を待つ残りの `wait_owner` を直す。門は予約せず、放す時に全員を READY にする。
## 8. 終了・異常終了・中断・GUI・子の起動
| 場面 | 扱い |
|---|---|
| `sys_exit`・`main` の戻り | どのスレッドが呼んでもアプリ全体。門の中なので今の `exec_finish` (ex/exec_finish.inc) のまま、最後に `thr_group_free` (新設) |
| `thr_exit` | そのスレッドだけ DEAD。join の待ちを起こし、値を相手の枠へ書く。主はライブラリが `sys_exit` にする (カーネルは INVAL) |
| 異常終了・CTRL+C・CTRL+STOP | アプリ全体。`ring3_kill_kind` (ex/exec_fault.inc) の先頭に数行: 持ち主が地点で止まっている時は畳まず、今のスレッドを DEAD、種別を `g->kill_kind` に控え、`g->dying = 1`、`abort_req = 1` にして `thr_load(g, g->gate, 0)` で持ち主へ直に戻る。持ち主は KAPI を終え、出口の `ring3_abort_check` (`exec_syscall_dispatch` の末尾) が今の道で畳む (種別は控えた物)。持ち主が止まっていなければ今の道のまま。PPC でカーネルの中の落ちから戻る時は、busy の印を `g->held_jb` の BUSY の欄にも写す (sys/platform/powermac/exec_boot.c の `kernel_fault` が `a->jmpbuf` にしている 1 行と同じ) |
| 計算だけの輪への中断 | `ring3_abort_request` (ex/exec_abort.inc) と CTRL+C の受け付け `input_interrupt_capture` (sys/input/input_interrupt.c) が `thr_resched` の中断のビット (2) も立てる (旗は sys/hal/time/tick.c に置く。syscall の側は期限のビットしか消さないので、中断は次の時計の出口まで残る)。次の時計の出口で `thr_tick_exit` の先頭が、IRQ の深さを 1 にして囲んで `ring3_abort_check` を呼ぶ。組の無いアプリも同じ、両機種同じ形。x86 の今の IRQ1・IRQ4 の確認 (isr の `irq_stub_1`・`irq_stub_4`) はそのまま |
| 暴走の判定 (ex/appslot.c の `appslot_abort_admit`) | `last_kernel_tick` の更新は門の中の KAPI だけ (門の外だけを呼ぶ輪も CTRL+STOP で止まる) |
| 全員待ち・CUI | `thr_idle(g, live)`: IF を開けて `ring3_abort_check`・`idle_work_run`・`_idle()`。持ち主が止まっている間は `_idle()` だけ (前景の仕事に再入しない)。戻ったら呼び手が旗を消して `thr_wake_due` を呼ぶ |
| 全員待ち・GUI・門が空 | WM へ譲る (`exec_park_transfer(…, live, appslot_park_yield_commit)`、§5 の断片)。WM は次の周に戻す |
| 全員待ち・GUI・持ち主が止まっている | `_idle()` だけ (カーネルの続きを持ったまま park しない)。持ち主は 1 ms 以内に戻る |
| 主の OP_WAIT・GUI の鍵 | スレッドを持つアプリはいつも「譲り + やり直し」型で park する。gshell の `op_wait` は、スレッドを持つアプリでは `wake_ready` と期限を `maybe_park` の前に見る (userland/gshell/src/handler.rs の `op_wait`。やり直しのたびに先に park すると出来事を受け取れない)。やり直しの時は、カーネルの `gui_call` (sys/kern/gui.c) が残り時間 (最初の開始時刻 `wait_begin` から数える、1 以上。`wait_begin` は OP_WAIT が戻り値を書いて終わる時に 0 へ戻る) を arg に入れる (`op_wait` の先頭が期限を作り直すため)。戻った時、ほかに READY が居れば主のやり直しは 10 ms 後 |
| gshell | `should_park` (userland/gshell/src/multiapp.rs) に「今のアプリがスレッドを持つ (`thr_self() != 0`)」を足す (1 本だけの時も park する)。`exec_app_state` は変えない: 「譲り」の WAIT_POLL のままで、前面のアプリは毎周起きる (multiapp.rs の `poll_ready`)。WAIT_HELD は使わない (窓を移れなくなる、userland/gshell/src/wm.rs の `may_leave`) |
| STOP の park・`exec_kill` | 今の道 (レジスタを変えない) + `thr_group_free` |
| 子の起動 | 呼んだスレッドは門の中で子を待つ。`g_cur_app` が子になるので親の組は止まる。子も自分で `thr_init` できる |
## 9. ライブラリの約束と互換の口
| 物 | 決め |
|---|---|
| `_impure_ptr` (errno・stdio の作業域) | スレッドごと。`thr_init(&_impure_ptr)` で番地を渡し (1 回検査)、`thr_load` が今のスレッドの `tp` を書く。`tp` は利用者の控え (`struct _reent` + TLS 16 語)。ライブラリがスレッドの始めに用意し、終わりに解放する |
| malloc・free | 鍵つき。SDK の割り当て器の公開の入口の外側 (失敗の理由と再試行を含む、sdk/allocator/nano_adapter.c の `enter`) を鍵で包む。足りない時の `sys_yield` (`retry_allowed`) は鍵を放してから `thr_wait(0, 1)` |
| stdio・atexit・env | 鍵つき。`__retarget_lock_*` を `thr_lock` + 再帰の回数で書く (新設 userland/lib/thr/lock.c)。鍵を取るのは 2 本目を作った後だけ |
| sndl | 鍵 1 つを公開の入口 (userland/lib/snd/entries.inc) で取る。`sndl_auto(1)` (新設) が優先度 7 の補充スレッドを作り 5 ms ごとに `sndl_pump`。close は補充を止めて join してから。drain の輪は 1 回ごとに鍵を放す |
| gfx2・GUI ライブラリ・libos32cmd | 鍵を足さない。描くスレッドは 1 本、GUI ライブラリは主スレッドだけ、自前の newlib を持つ共有ライブラリは 1 本だけが呼ぶ |
| pthread (限定) | create/join/detach/exit/self/equal、attr (stacksize・schedparam)、mutex (普通・再帰、いつも継承)、cond、key、once、sched_yield、sem (getvalue・timedwait を含む)、`pthread_setname_np`、rwlock (SDL3 用)。cancel・signal・fork・process-shared は無い |
| Win32 `os32/win32thr.h` | CreateThread (CREATE_SUSPENDED は開始前だけ)、ExitThread、WaitForSingleObject、WaitForMultipleObjects (16 個まで)、CloseHandle、Sleep、SwitchToThread、Get/SetThreadPriority、CRITICAL_SECTION、Mutex・Semaphore・Event (手動・自動)、Tls、Interlocked 4 つ (鍵 1 つで作る)。Terminate・Suspend・開始後の Resume・PulseEvent は無い |
| SDL2・SDL3 | SDL の pthread の裏側を使う。`SDL_Delay(0)` は 1 ms の眠り。版を固定し、外部の SDL を両機種で組んで動かす (386 の CAS も) |
- スタックは `mem_map` で取り (既定 64 KiB)、旗 `OS32_MAP_GUARD` (新設、最下位 1 頁を張らない) であふれを異常終了にする。detach はカーネルに無く、ライブラリが次の作成の前に回収する。作成の途中の失敗は逆順に返す。
- **SDK の約束 (sdk/README.md に 5 行)**: (1) 計算を続けるスレッドは、待たせてよい物より低い優先度にする。(2) 先読みは優先度 2 の別のスレッドで行い、急ぐ時は `thr_prio` で上げる。(3) 鍵を持ったまま終わらない、鍵を持ったまま長い読みをしない。(4) 描画と同時に読むなら 1 回 16〜32 KB。(5) 描くスレッドと GUI ライブラリのスレッドは 1 本に決める。これらを破った時の手当て (時間で回す・飢えの救済・持ったまま終わった鍵の引き渡し) は作らない。
## 10. KAPI。v131 の末尾に 10 個 (303 → 313、ABI の世代は 12 のまま)
| 名前 | 引数 | 戻り値 | 引数の誤り |
|---|---|---|---|
| `thr_init` | `u32 *tp_cell` | 0 (2 回目も 0)。主を表に載せる (優先度 4) | CPL0 のアプリは NOSYS、確保できなければ FULL、番地が範囲外なら異常終了 (今の検査) |
| `thr_create` | `const THR_Desc *d` {size, entry, arg, sp, prio, tp} | tid (> 0) | 表が一杯は FULL、prio が 1〜7 の外・`thr_init` の前は INVAL |
| `thr_exit` | `i32 code` | 戻らない | 主は INVAL |
| `thr_join` | `u32 tid, u32 ms, i32 *code` | 0 (枠を空ける) / TIMEOUT | 居ない tid・自分は INVAL |
| `thr_self` | — | tid (`thr_init` の前は 0) | — |
| `thr_prio` | `u32 tid, u32 prio` | 前の優先度 | INVAL |
| `thr_wait` | `u32 mask, u32 ms` | 受けたビット (> 0、消える) / 0 = 時間切れ。mask 0 は眠り、`(0, 0)` は同じ優先度の次へ譲る。ms 0xFFFFFFFF = 無期限 | mask の bit31 は INVAL |
| `thr_set` | `u32 tid, u32 bits` | 0 | 居ない tid は INVAL |
| `thr_lock` | `u32 *word, u32 ms` | 0 / AGAIN (ms 0 で取れない) / TIMEOUT | — |
| `thr_unlock` | `u32 *word` | 0 | 持ち主でなければ INVAL |
- 門の外 (sdk/kapi.json の項目に `"gate": "out"`、生成器が表 `kapi_gate_out[]` を出す): `thr_*` の 10 個、`snd2_stream_write`・`_pos`・`_start`・`_pause` (今も irq_save で守っている、sys/hal/sound/snd2_stream.c と snd2_pos.c の同じ名前の関数)、`get_tick` (1 語の読み)、`sys_time_now` (IF=0 の中で時計を数語読むだけで、待たず、スレッドの表に触らない。sys/kern/time/ktime.c の `sys_time_now`、sys/platform/pc98/clock_source.c と sys/platform/powermac/clock.c の `platform_clock_read_us`)。**ほかは全部「中」** (`snd2_stream_volume`・`snd2_chip_*`・ファイル・メモリ・描画・入力・ネット・DB・exec・GUI)。門の外の KAPI は途中で切り替わらない (最後まで走る)。
## 11. 使い方の例: 先読みを分ける再生 (4 本)
マルチメディアの再生 (mplay) はこの形にせず、`sndl_auto(1)` の補充スレッドだけを使う見込み (設計は別に起草中で、そちらが正)。

| スレッド | 優先度 | 輪 | 待つ所 |
|---|---|---|---|
| 音の補充 | 7 | 5 ms ごとに、復号済みの PCM の列から先行ぶんを取り `snd2_stream_write` 1 回 (門の外) | `thr_wait(0, 5)` |
| 画面 (主) | 4 | 出す時刻の来た絵を 1 枚 flip、入力を見る。時刻は `snd2_stream_pos` (門の外) の再生位置に合わせる | vblank の条件待ち (1 ms ごとに門を放す) |
| 復号 | 3 | コンテナの塊を絵と音に復号し、2 つの列へ積む。列が一杯なら待つ (主より下なので、追い付かない時も画面と入力は止まらない) | `thr_wait` (列の空き) |
| 読み | 2 | `sys_read` 64 KB を 1 回ずつ、読み込みの列へ | `thr_wait` (列の空き)。装置の地点で 7・4・3 に譲る |
- 列は 3 本 (読んだ塊・絵・PCM)、どれも mutex 1 つと事象ビットで守る。データは塊ごと受け渡し、1 バイトずつ運ばない。
- 待ちの見積もり: 補充は読みの間でも約 3 ms (IDE) で動く。PCM の列を 200 ms ぶん持てば、復号が主の描画に 100 ms 止められても音は切れない。頭出しは、主が列を空にして読みのスレッドを `thr_prio` で 4 に上げ、終われば 2 に戻す。
## 12. 決まりの書き換え
| 行 | 新しい文の案 |
|---|---|
| CLAUDE.md「体制」の「OS32 はシングルタスク」の行、ROLES の「前提 (どの役も)」の行 | **OS32 はアプリ 1 本 (前景)。その中は固定優先度のスレッド (16 本まで) が横取りで替わる。カーネルに入るのは同時に 1 本で、カーネルの中は、門の持ち主が決まった地点で自分から渡す** — これで要らない機能 (複数アプリの並行・複数 CPU・公平さのための優先度の変更・行儀の悪いアプリの救済・悪意の相手・現実に起きない番号の一周) を入れない |
| docs/POLICY_DEV.md §10 の「シングルタスク・協調切替」の行 | 前提「アプリ 1 本・中はスレッド」: 上の文 + 使い方: 同じアプリのスレッドどうしの競合は、門・irq_save・ライブラリの鍵のどれで守るかを設計に書く。仕組みを足す時は「正しく書いたアプリでも起きるか」で分け、起きない物は SDK の約束に書く |
| docs/POLICY_DEV.md §10 の「最終目標」「番号の一周の線引き」「予算が足りない時の棚卸し」「装置の故障への手当てをしない」の行、docs/ROADMAP.md の「Win32 API と DirectX の互換」の行 | 「スレッドは擬似的に」を「1 つのアプリの中で、固定優先度の横取りで提供する (`thr_*` 10 個と `libos32thr`)」に。「シングルタスク (前景 1 本・協調切替)」を前提の新しい名前に。一周の例に tid の世代 (届かない) を足す |
| docs/POLICY_DEV.md §10 の「画面と HAL の処理にタイマーの見回りを入れない」の行と、newlib の configure の行 | 前者に 1 文: スレッドの期限は時計が旗を立てるだけで、装置の見回りは足さない。後者に `--enable-newlib-retargetable-locking` |
| docs/CONSTRAINTS.md [C1] の規則の行 | 「atomic、TLS、スレッド API は新規導入しない」を「atomic とコンパイラの TLS (`__thread`) は使わない。スレッドは KAPI の `thr_*` と `libos32thr` だけを使い、カーネルと部品の中ではスレッドを作らない」に |
| V3_PLAN の「P6 実行モデル」の行、docs/ROADMAP.md の「2026-09-30 のユーザー決定」の行、docs/decisions/MEMMAP_V3.md §3-5-3 | P6: 「アプリどうしは協調型。アプリの中は固定優先度の横取りのスレッド。自動の番犬は作らない…」。ROADMAP に 2026-12-31 の決定を 1 行。MEMMAP に「スレッドは同じ空間・同じヒープ。変わるのはスタックを `mem_map` で取る事だけ」 |
| docs/09_exec.md の「GUI アプリのスロットと譲り合い」「GUI の KAPI-loop の STOP」「GUI slot への trim 要求と配送」 | 「譲り合い」の行の「スレッドは無い」を消し、「全員が待ちに入ると WM に譲る」を足す。「既知の制約」の行は「スレッドの無いアプリでは」を前に。x87 の行に「スレッドの切り替えでは枠と一緒に x87 を保存・復元する」。trim の節の前提の名前。新しい節「スレッド」に §3〜§8 の要約 |
| docs/decisions/ARCH_CTX_DESIGN.md の前提・「既存計画との整合」・「IRQ 出口」・AC-CTX-2・AC-CTX-4・「出口と協調切替」の行、ARCH_COMPAT_CONTRACT.md の AC-CTX-2・4・5 の行 | 前提を「単一 CPU・アプリ 1 本・中はスレッド」に。IRQ 出口・AC-CTX-2 に「IRQ の出口で切り替えるのは、時計がアプリのコードに割り込んだ時だけ。前景の仕事はしない」、AC-CTX-4 に「idle_work は門の持ち主と全員待ちの輪だけ」、AC-CTX-5 に「装置の待ちの輪は `thr_kpoint` で上のスレッドへ渡してよい。条件待ちは門を放してやり直す」 |
| sdk/README.md の「時間のかかる処理の譲り方」の「OS32 はシングルタスクです」・「譲った後」・「文字だけの画面 (CUI)」の行、sdk/include/os32/sndl.h の `sndl_pump` の説明、docs/KAPI_SPEC.md | 最初の行を「同時に進めるアプリは 1 本です。アプリの中ではスレッドを使えます」。約束 5 行 (§9) の節を新設。sndl は「`sndl_auto(1)` を呼べば `sndl_pump` は要らない」。KAPI_SPEC に `thr_*` と門の表 |
## 13. カーネル常駐か部品か、大きさ (見積もり) — **カーネル常駐**。時計の出口と syscall の出入りに差し込むので部品にできない。両機種同じ判断
| | x86 (PC-98) | PowerMac |
|---|---|---|
| 常駐の RAM | 固定は旗と期限の数語。組は使うアプリ 1 本ごとに約 3.6 KiB (`thr_init` で確保、終了で返す) | 同じ、組は約 7.9 KiB |
| カーネルの像 (text) | 約 3.5 KiB (lz4 の後で約 2 KiB) | 約 5 KiB |
| スタック・媒体のファイル・起動の時間 | 増減なし | 同じ |
| アプリ側 | libos32thr 約 10 KiB (使うアプリだけ)、スレッド 1 本につきスタック 64 KiB + 控え約 0.4 KiB。全アプリに newlib の鍵の口 約 0.5 KiB | 同じ |
## 14. ファイルごとの変更と新しい関数 (行数は見積もり、合計 約 3,150)
| ファイル | 変更 | 行 |
|---|---|---|
| thr/thr.h・thr.c (新設、ホストの台で組める) | 表・選ぶ・期限・事象・鍵・継承・門・join | 60 + 300 |
| ex/exec_thr.inc (新設、exec.c が取り込む) | `thr_group`・`thr_save`・`thr_load`・`thr_switch`・`thr_tick_exit`・`thr_idle`・`thr_resume`・`thr_due_take`・`thr_kpoint`・`thr_kpoint_ok`・`thr_cond_wait`・`thr_cond_commit`・`thr_cond_pending`・`thr_kill_redirect` | 190 |
| sys/arch/x86/kernel/thr_arch.c (新設)・isr_stub.asm、sys/arch/ppc/thr_arch.c (新設)・kernel_trap.c、sys/include/exec_arch.h | arch の 2 関数ずつ、時計の出口の差し込み | 30 + 12 + 30 + 6 + 4 |
| sys/hal/time/tick.c、ex/exec_syscall.inc・exec_schedule.inc・exec_finish.inc・exec_fault.inc・appslot.c・appslot.h | `tick_due_arm`・`tick_due_cancel` と旗、門の出入り、park・resume・終了、AppSlot に 1 語 | 16 + 54 |
| ide.c・atapi.c・usb_parts.c・fdc_io.inc・idle_work.c、input_wait.c・display.c・snd2_pos.c・sys.c | 地点 5 か所、条件待ち 4 か所 | 14 + 24 |
| sys/kern/exec/appmem_map.c、sdk/kapi.json・生成器、sdk/include/os32/os32_kapi_shared.h | `OS32_MAP_GUARD`、10 項目と `"gate"`、定数と `THR_Desc` | 12 + 52 + 20 |
| userland/lib/thr/ (新設): thr.c・start_x86.asm・start_ppc.S・lock.c・sync.c・timer.c・sndl_auto.c | スレッドと TLS、入口、newlib の鍵、同期の共通 2 関数と 4 種、タイマー、補充 | 170 + 24 + 60 + 240 + 80 + 50 |
| 同: pthread.c・win32thr.c、ヘッダ (`os32/thr.h`・`pthread.h`・`semaphore.h`・`sched.h`・`os32/win32thr.h`) | 互換の層 | 330 + 280 + 270 |
| sdk/allocator/nano_adapter.c、userland/lib/mmtime、userland/lib/snd、tools/ci/build_cross.sh、nano_inputs.json、userland/gshell/src/multiapp.rs・handler.rs、sys/kern/gui.c、sys/kern/ime/ime.c、sys/fs/vfs_fd_stdin.inc、ex/exec_stdin.inc・exec_abort.inc、sys/input/input_interrupt.c、flip.c、r128_irq.c、sys/platform/powermac/exec_boot.c | malloc の鍵、眠り、sndl の鍵、newlib の旗、`should_park` と `op_wait` の順、残り時間、IME の取り消し (と fep_imports.def に 1 項目)、読みかけ、中断の旗、vblank の 2 つ、BUSY の欄 | 70 + 40 |
| tests (`thr_core`)、userland/diag/thr_demo.c、文書 | ホストの台と場面、受入の実例、§12 | 450 + 140 + 130 |

| 新しい関数 (スタブは全部 T0、戻り値のある物は NOSYS) | 書く段 | 呼び手 |
|---|---|---|
| KAPI の本体 10 個、`thr_pick`・`thr_wake_due`・`thr_arm`・`thr_recalc`・`thr_gate_enter`・`thr_gate_leave`・`thr_group_free` | T1 | KAPI の wrap、`thr_switch`・`thr_tick_exit`、`exec_syscall_dispatch`、`exec_finish`・`exec_kill` |
| `thr_group`・`thr_save`・`thr_load`・`thr_switch`・`thr_tick_exit`・`thr_idle` (CUI の分)、`thr_due_take`、`tick_due_arm`・`tick_due_cancel`、`arch_user_load`・`arch_user_fork` (x86・PPC)、`thr_tick_exit_x86` | T2 | `exec_syscall_dispatch`、IRQ0 の `.done`、DEC の枝、`thr_arm`、`thr_create` |
| `thr_kpoint`・`thr_kpoint_ok`・`thr_pick_other`・`thr_cond_wait`・`thr_cond_commit`・`thr_cond_pending`・`thr_kill_redirect` | T3 | 地点 5 か所、条件待ち 4 か所、`exec_syscall_dispatch`、`ime_get*_kapi`・`vfs_stdin_continue`、`ring3_kill_kind` |
| `thr_idle` の GUI の分 (WM へ譲る)、`thr_resume` | T4 | `thr_switch`、`exec_resume` |
ライブラリの関数は `os32/thr.h`・`pthread.h`・`os32/win32thr.h` の宣言が一覧 (T0 で全部スタブ、書く段は T5〜T8)。
## 15. 段 (9 段。1 段は半日〜1 日、回す検査は触った物だけ)
| 段 | 中身 | 並列 | 読む節 | 回す物 |
|---|---|---|---|---|
| T0 | スタブを全部置く (新設ファイル、KAPI 10 個と `"gate"`、ヘッダ、ライブラリの骨、`thr_core` の骨)。両機種でリンクが通る | — | §10・§14 | 両機種の `make all`、`kapi_abi`・`kapi_sync`・`kapi_range`・`include_layers`・`link_layers` |
| T1 | 核と鍵 (表・選ぶ・期限・事象・鍵・継承・門・join)。ホストの台だけ | — | §6・§7 | `thr_core` |
| T2 | 両機種の出入り (IRQ0・DEC・syscall、arch の 2 関数、時計)。門はあるが地点は無い。中断の旗。IRQ0 の最悪と切り替えの時間を測る。**GUI アプリの `thr_init` は T4 まで NOSYS** | x86 と PPC は互いに可 | §3・§5・§6 | 両機種の `make all`、`thr_core`、`pc98_timer`、`nofpu_emu`、`ppc_common_compile` |
| T3 | 地点 5 か所、条件待ち 4 か所、異常終了・中断。スタックの残りと音の待ちを測る | — | §4・§5・§8 | `thr_core`、両機種の `make all` |
| T4 | GUI (park・resume、gshell の `should_park` と `op_wait`、`gui_call` の残り時間)、子の起動。GUI アプリの `thr_init` を開ける | T5 と可 | §8 | `thr_core`、`appslot_policy`、`gfx2_layer_park`、`gfx2_wm_resume`、`input_powermac_park` |
| T5 | libos32thr の核 (スレッド・TLS・`_impure_ptr`)、`mem_map` の旗、newlib の組み直しと鍵、malloc、mmtime | T3・T4 と可 | §9 | `exec_heap`、`sdk_external`、nano の入力の検査 |
| T6 | 同期 4 種とタイマー、pthread、SDL2・SDL3 を両機種で組んで動かす | T7 と可 (同期の後) | §7・§9 | `thr_core` (ライブラリを同じ台に載せる)、`sdk_external` |
| T7 | Win32 | T6 と可 | §9 | `thr_core`、`sdk_external` |
| T8 | sndl の鍵と `sndl_auto`、`thr_demo`、文書、受入 | — | §9・§12・§16 | `sndl_pcm_le`、`ppc_sndl_host`、`docs_links`・`docs_source_refs`・`docs_status` |
## 16. 検査と受入
- 触る既存の検査: `kapi_abi`・`kapi_sync`・`kapi_range`、`include_layers`・`link_layers`、`appslot_policy`、`nofpu_emu`、`pc98_timer`、`exec_heap`、`sdk_external`、nano の入力の台帳、`docs_*`。足す登録検査は `thr_core` の 1 つ。
- `thr_core` (ホスト): `thr.c` とライブラリの `sync.c` を偽の arch で組み、場面の表で回す — 優先度の横取りと同じ優先度の番、期限と ms の一周、登録の時に過ぎていた期限、鍵の渡しと継承 (入れ子・複数・時間切れ・鍵 → 門)、門の待ちとやり直し、地点での受け渡しと 1 ms の眠り、vblank を待つ主と先読みの組 (先読みが止まらない)、PPC の r3 (条件待ちで戻り値を書かない)、持ち主が止まっている間の異常終了、GUI の全員待ち (門が空の時だけ譲る)、走行中の park と全員待ちの park の控え、標準入力の読みかけ、組の無いアプリへの中断の旗、sem・フラグ・cond の合図と時間切れの重なり。変異は選び方・継承・やり直しの順の 3 つ。
- 受入 (利用者の入口、両機種で同じ手順): シェルで `thr_demo <大きいファイル>`。補充スレッド (7) で音を鳴らし続け、先読み (2) が 64 KB ずつ読み、主が毎コマ vblank を待って進み具合を描く。見る物: 音の不足の数が 0 (`snd2_stream_pos`)、読みが終わる、CTRL+STOP で全部止まってシェルに戻る、時間切れで自分で終わる。CUI と GUI の端末の窓、HDD・USB・CD、NP21/W・Ra266・PowerMac G4。併せて: スレッドを使わない今のアプリが同じに動く、Ra266 の IRQ0 の最悪が 200 µs 以下、カーネルスタックの残り (GUI の側で 2 KiB 以上)。
## 17. 未決と未確認
- ユーザーの判断が要る未決は無い (ディスクの優先度は決定済み。16 本はアプリごと、newlib は組み直す、SDL は pthread の裏側、GUI は §8 — 設計の確かめで PM が決めた)。知らせる事: 全画面の転送などの長い描画の間は、音の補充が 10〜30 ms 待つ事がある (先行の内)。
- 読みで確かめた: x86 の IRQ0 は `TP_LEAVE 0` の後で枠を入れ替えるので計測の対は崩れない (isr の `irq_stub_0`)。GeForce の vblank は時間切れでも commit せず pending のまま戻る (flip.c の `gf4_vblank_wait`)。font guard の中は地点の条件で外す。`sys_time_now` は両機種とも待たない (§10)。
- 未確認 (段で動かして確かめる): vblank の全部の裏側が 1 ms ごとの見直しで取りこぼさない事 (T3) / SDL の時計の裏側 / USB の IF=0 の 1 回ぶんの長さ / 切り替えの時間と IRQ0 の増分 / スタックの残り。
## 18. 確定 (2026-12-31)。設計の確かめで出た 17 件を本文に入れた。直す前に該当の実コードを読み、どれも指摘どおりだった
1. 全員待ちの輪は `thr_idle(g, live)` の後に旗を消して `thr_wake_due` を呼ぶ (§5 の `thr_switch`、§8)。resume で誰も走れない時は WM へ譲り直す (`thr_resume`)。
2. OP_WAIT のやり直し: gshell の `op_wait` は `maybe_park` が `wake_ready` より先なので順を替え、`gui_call` が残り時間を渡す (§8)。
3. 組のある時の GUI の park と resume を断片にした: 門を放す、走行中だった時だけ `a->frame`・`a->fp_state` を写す、条件待ちの syscall は `exec_park_stop` を飛ばす (§5)。
4. `exec_app_state` と WAIT_HELD は使わない (gshell の `may_leave` が窓の移動を断る)。WAIT_POLL のまま前面で起きる (`poll_ready`) (§8)。
5. 標準入力の `sys_read` は読みかけを残す (`vfs_stdin_continue` は鍵が無いと `active` を消す。`exec_stdin_state` は GUI だけだった) (§4)。
6. vblank は TIMEOUT の時だけ条件待ち。GeForce の `wait_counter` は期限を数より先に見ていた、Rage 128 の `r128_vblank_wait` は入るたびにビットを消していたので直す (§4)。
7. PPC の異常終了で `held_jb` の BUSY の欄にも写す (`kernel_fault` が `a->jmpbuf` にしている事と同じ) (§8)。
8. T4 までは GUI アプリの `thr_init` を NOSYS (§15)。
9. 鍵待ちの 30 秒の時間切れも `wait_begin` を起点にする (`legacy_wait`) (§4)。
10. 中断: 要求と CTRL+C の受け付けが旗を立て、`thr_tick_exit` の先頭で両機種同じに確かめる。PPC の DEC の枝だけに置く形はやめた (§5・§8)。
11. `get_tick` と `sys_time_now` を門の外にした (`sys_time_now` は IF=0 の中の読みだけと確認) (§1・§10)。
12. IME: `ime_getchar_kapi`・`ime_getkey_kapi` は条件待ちの時に `ime_cancel_input()` を呼ばない。合成中の特別扱いはしない (§4・§17)。
13. `thr_resched` をビットに分けた (1 = 期限、2 = 中断)。`thr_switch`・`thr_kpoint`・`thr_resume` は irq_save の中で 1 だけ消し、2 は `thr_tick_exit` だけが消す。x86 の `cmp byte …, 0` はそのまま (§5・§6・§8)。
14. GUI の park のやり直しの印は、今ある `a->wait_restart` を使う。`exec_resume` は `wait_restart` の時だけ枠をやり直しにし、ほかの譲りには 0 を書くので、`thr_resume` が見てから消す (§5)。
15. `wait_begin` は 0 = 無し。syscall が普通に終わる時 (戻り値を書く枝) に 0 へ戻す (§4・§5・§8)。
16. `ime.c` は FEP の部品の側なので、部品が使うカーネルの関数の一覧に `thr_cond_pending` を 1 つ足す (§4・§14)。
17. 「ほかに READY が居るか」は `thr_pick_other(g) != 0` で見る。時計の口は `tick_due_arm(ms)` と取り消しの `tick_due_cancel()` (§5・§6・§14)。
