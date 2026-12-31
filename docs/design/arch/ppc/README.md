# sys/arch/ppc/ — 設計

> 状態: **現行 (2026-12-23)** — 出所: PPC_BOOT・PPC_MMU・PPC_KBOOT・PPC_SHELL_EXEC・PPC_SHELL_SC・PPC_FP_NEWLIB・PPC_SQLITE_STACK の各確定設計の契約を今のソースと照らして要約
ソース: `sys/arch/ppc/`

PowerPC の CPU に依る部分。USER の ABI の表は [09_exec](../../../09_exec.md)、CPU の事実と資料は [docs/ppc](../../../ppc/README.md)、7400・7410 の分岐は `docs/decisions/ppc/PPC_7400_DESIGN.md`。機種 (PowerMac) の側は [platform/powermac](../../platform/powermac/README.md)。

## 変換 (`kernel_hpt.c`・`kernel_mmu.S`・`kernel_cpu.c`)

- **ソフトの表は共通の mm が作る x86 形の PD/PT、ハードの HPT はその写し** (案 D)。DSI・ISI の miss の時だけ `ppc_hpt_spill` が PD を引いて HPT に 1 つ入れる。保護違反・ほかの原因は spill せず通常の fault に回す。
- HPT は 128 KiB 固定・その大きさに整列。VSID は segment 番号ごとに固定で、AS の切替は PD の根の切替。空きが無い時は主・副の 16 枠を順番に追い出す。
- 消す順は「V を落とす → sync → tlbie → eieio → tlbsync → sync」、入れる順は「下位の語 → eieio → V 付きの上位の語 → sync」。
- RAM の BAT は使わない (引き取りの時に全部無効にする)。7455 の BAT4〜7 も消す。
- 属性: RAM は M (0x10)、`PTE_PCD` は I/G (0x28)。guarded のページからの実行は spill しない。

## 例外と割り込み (`kernel_vectors.S`・`kernel_trap.c`・`kernel_dec.c`)

- 外部割り込み (0x500) と DEC (0x900) は `kctx_irq_depth` を増減して共通の handler を呼ぶ。戻り先の `MSR[POW]` は落とす。
- USER の `sc` は EE=1 にして `exec_syscall_dispatch` へ。USER のほかの例外は共通の kill の経路 (`ppc_user_fault_kill`) へ。
- 常駐シェル (owner 1) の fault は `ppc_trap_set_resident_fault` の handler が回収する。それ以外の supervisor の fault は `ppc_trap_fatal_sink` に理由・番地・フレームを出して止まる。
- わざと fault を起こす読みは `ppc_trap_onfault` (理由まで一致)・`ppc_trap_onfault_data` (DSI の miss・保護・I/O)・`ppc_trap_onfault_transfer` (範囲つき、EE=0 が前提) で 1 回だけ拾う。入れ子にしない。
- **DEC は edge**。遅れた時は負の DEC に周期を正になるまで足す (1 回だけだと例外が来なくなる)。割り切れない周期の端数も持ち越す。物理 1 kHz、論理の `tick_count` は 100 Hz。

## exec (`exec_*.c`・`exec_*.S`・`kapi_call.c`・`syscall_code.c`)

- 命令を書いたら `arch_exec_publish` (dcbst → sync → icbi → sync → isync) を必ず通す。
- KAPI の引数は r3〜r10、9 個目からは USER の r1 + 8 (`arch_kapi_va_next`)。r1 は stub で動かさない。固定と可変で合わせて 16 語まで。
- **入れ子の実行では USER の例外に使うカーネルの SP (`ppc_exec_kernel_sp`) も親の文脈と一緒に退避・復元する** (`arch_priv_save`・`arch_priv_restore`)。
- 文脈の大きさと位置は `arch_exec_storage.h`・`arch_jmp_storage.h` の 1 か所で決め、アセンブラと C が同じ定数を読む。

## 浮動小数点と AltiVec (`fp_context.S`・`kernel_fp.c`)

- 起動を許す CPU は 7400・7410・7450・7455 だけで、どれも FPU と AltiVec を持つ。判定しない。アプリには `os32_cpu_caps()` が両方を返す。FP の例外は使わない (`MSR[FE]`=00)。
- `struct arch_fp_context` をスタックに置くのは `sqlite_engine_run` だけ。引数の領域で 16 バイト整列が崩れないよう、この関数から引数が 9 個以上の呼び出しをしない。
- 保存域は 800 バイト・16 バイト整列: FPR 32 本、FPSCR、VRSAVE (264)、v0〜v31 (272)、VSCR (784)。大きさと位置は `arch_exec_storage.h`。`stvx`・`lvx` は番地の下 4 ビットを黙って捨てるので、整列を崩さない。
- アプリ (USER) の MSR には FP と VEC を立てる (`exec_enter.S`・`exec_resume.S`・`kernel_vectors.S` の `.Lrestore_user`)。**常駐シェルと gshell (PR=0) には VEC を立てない。** カーネルは保存と復元の葉の中だけで VEC を立て、AltiVec の演算は使わない (リンク時に `tools/ppc/kboot_audit.py` が見る)。
- 新しいアプリは、レジスタが全部 0、VSCR は NJ=1 で始まる。NJ=0 だと非正規化数で assist の例外 (0x1600) が来るが、OS は模擬を持たず、アプリを終わらせる。BSD は NJ=0 で始めて例外の側で受ける。
- 保存するのは、子の起動・GUI の切り替え・カーネルの SQLite の時だけ。割り込みと普通の KAPI の呼び出しはベクタのレジスタに触らない。
- 確かめる道具は `userland/ppc/fp_probe*` (検査 `ppc_sndl_exec` と週次の `ppc_gui_product` が使う)。
- カーネルの普通のコードは整数だけ。FP を使う区間は `arch_kernel_fp_begin`〜`end` で囲み、VEC を立てるのは状態の保存・復元だけ。割り込み・例外の中と入れ子は拒否 (-1)。区間の中で exec・park・longjmp・USER の callback をしない。
- カーネルに libgcc を入れない。USER は x86 と同じ版・無改変の newlib nano (AC-LIBC-1)、FP は 750 の hard-float (`build/arch/ppc.mk` の `PPC_USER_ABI`)。
- SQLite は `services_boot` が `/boot/sqlite.mod` を読み、専用スタックで動く (無ければ MINIMAL)。割り込み・例外の深さが 0 でない時は断る。契約は [sqlite_engine](../../kernel/sqlite_engine.md)。

## DMA とキャッシュ (`dma_cache.c`)

`ppc_dma_sync` は PREWRITE = dcbst、PREREAD = dcbf、POSTREAD = dcbi、POSTWRITE = sync だけ。**POSTREAD は両端が 32 バイト整列でなければ断る**ので、小さい descriptor は I/G に写したページに置き、`sync` だけで済ませる (GEM・OHCI の決まり)。

## 休止 (`kernel_cpu.c`)

7455 は nap、**7450 は nap を使わない** (QuickSilver の実機で固まった。errata の疑い、台帳 PPC-7450-IDLE-SPIN)。機種設定 `nap7450` で切り替える。
