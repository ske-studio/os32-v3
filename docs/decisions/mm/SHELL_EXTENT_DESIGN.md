# 常駐シェルの像の上限を無くす (0x400000 から置く決まりは変えない) — 確定稿 2026-12-27

> 出所: PM の作業置き場 `~/os32-tmp/run/shell-va/DESIGN.final.md` (2026-12-27 確定)
> 状態: **現行 (2026-12-27)** — 常駐シェルの大きさの上限を 660 KiB から最大 3,604 KiB へ広げる。段 A・B 実装、両機種での受入は未実施

起草 fable、レビュー Opus・sol、採否は別の Opus (~/os32-tmp/run/shell-va/)。ユーザー「4MBからの番地に配置するルールは維持しますが、上限を外して」。
読んだ木: wt/os32-v3/a の HEAD 62922bfd0 (行番号はこの版)。読んだだけで、何も回していない。

## 0. 利用者から見て何が変わるか
- gshell と CUI シェルが 660 KiB を越えても起動する。越えた分だけ、起動の時にメモリを足す。
- 今の大きさのシェルは、番地もメモリの量も変わらない。コマンド・画面・文言も同じ (両機種)。
- メモリが足りなくて gshell を置けない時は、今の「読めなかった」と同じに CUI シェルへ落ちる。

## 0.1 BRIEF とコードの違い (コードを信じた)
1. 「仮想だから上限はすんなり取れる」は、このカーネルではそのままは成り立たない。カーネルは池の物理ページを全部、同じ番地で見ている (P2V は恒等 memmap.h:395、起動の PT は 0〜32 MB を恒等で張る paging_boot.inc:120-135)。仮想の 0x500000 から上は「池の物理 0x500000 から上を見る窓」で、空いた番地ではない。シェルがそこへ伸びるには、その下の物理ページ自身をシェルが持つしかない。→ **伸びた分も恒等のまま、物理 0x500000 から続きで取る。**
2. 段 A の前は、0x500000 のすぐ上に起動の時の常駐の確保 (planar の裏画面など) が下詰めで入った。今の確保の順は伸び代を最後に使う (段 A)。
3. PowerMac は RAM を BAT で張らず、x86 と同じ形の表を共通の paging.c で持つ (kernel_boot.c:4-5、ppc_pd.h:1)。機種で分ける所は無い。
4. 同梱域 (0x600000) は起動で使っていない (memory_boot.c:192-196)。集積域 (0x500000) を起動の後まで持つのは PowerMac だけで、シェルの前に返す (ppc_kernel.c:487-491 → :712)。
5. kstack_hw.c は PC-98 だけに入っている (order.mk、pc98/kernel.c:152)。

## 1. 番地と並び
像の先頭は 0x400000 (リンクの番地は変えない)。**今の並びを「既定」として残し、像が入らない時だけ、sbrk の上限から上の全部 (exec_heap・guard・スタック) を同じ幅 shift だけ上へずらす。**

    need  = PAGE_ALIGN_UP(0x400000 + text + bss + MEM_SHELL_IMAGE_HEADROOM)
    base  = max(need, MEM_SHELL_HEAP_BASE)      /* exec_heap の先頭 = sbrk の上限 */
    shift = base - MEM_SHELL_HEAP_BASE          /* 4 KB の倍数。今のシェルは 0 */
    exec_heap = [base, base + 256 KiB)、guard = MEM_SHELL_GUARD + shift、スタックの上端 = MEM_SHELL_STACK_TOP + shift

- shift = 0 になる条件は今の判定 (exec.c:553) と同じ。sbrk の予備 64 KiB・exec_heap 256 KiB・スタック 40 KiB は変えない。
- exec_heap とスタックを別の所 (池の好きな番地) へ出す案は採らない。guard・水位・監査・PowerMac の起動の診断の番地が全部動き、得るのは続きで要る量が 300 KB 減る事だけ。
- **上に残る物: DMA の池 0x7E0000-0x7FFFFF、128 KiB (memmap.h:232-234)。シェルの上端はここまで。** 無くせない理由: ISA の DMA は物理 16 MB 未満で 64 KiB 境をまたげず [HW2]、8 MB 機では 8 MB 未満に要る。ドライバは恒等の番地を装置に渡す。カーネルの帯へ移すとカーネルの予算が 128 KiB 減る。PowerMac も同じ番地を USB の DMA に使う (platform_ppc_memmap.h:10)。動かすなら別の票。
- 両機種とも PDE 1 (0x400000-0x7FFFFF) の起動の PT 1 枚の中で済む。

## 2. 物理
- 0x400000-0x4FFFFF は今のまま固定の区間 (kernel の持ち物、memory_boot.c:249)。**池には戻さない。** 集積域と池の先頭が同じ番地である事 (vk32_boot.c:28)・起動の写像と監査・ld の表明を 1 つも動かさずに済み、今のシェルで物理の量が変わらない。
- shift > 0 の時だけ、起動の時に物理 [0x500000, 0x500000 + shift) を番地を名指しして取る: `pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, n, 0x500, 0x500 + n, LEDGER_BOTTOM_UP, &pfn)` (n = shift / PAGE_SIZE。名指しの前例は pci_boot_memory.inc:29-30)。持ち主は kernel (固定の区間と同じ。番号は足さない)。像が恒等で続くので連続が要る。増える量は shift だけ。
- 返すのは exec_launch がシェルの起動から戻った所の 1 か所 (exec_launch.inc:458-465)。正常終了・fault・切替・起動の失敗の全部がここへ戻る (ID 1 の終了は exec_finish.inc の longjmp で exec_launch_image へ帰る)。戻った時はカーネルのスタックの上なので、シェルのスタックの下を返しても安全。
- CUI と GUI の行き来: 前のシェルが戻って返してから、次のシェルが自分の像の shift で取り直す (shell_loop.c:16-56)。大きさが違っても同じ道。起動の fsck (boot_fsck.c:52) も同じ。
- 集積域: PC-98 はローダだけが使い、カーネルが動く時は空き。PowerMac は BOOT が持ち、シェルの前に返す (0.1 の 4)。残っていれば名指しの確保が失敗して §7 の出口。

## 3. PDE・PT
作らない。池のページは起動の時から恒等・supervisor・RW で張ってある (paging_boot.inc:120-135、pgalloc.c:318-341)。変えるのは guard の PTE 1 枚だけ (既定の位置 ⇔ + shift)。PDE 1 の PT は全部の PD が共有する (paging_addrspace.inc:76) ので、AS が残っていても食い違わない。

## 4. 恒等・番地の比較の全数 (23 か所。直すのは 12)
恒等は保つので、V2P・P2V・DMA は直さない。直すのは「番地を定数で見ている所」。

| # | 場所 | 直し方 |
|---|---|---|
| 1 | exec.c:544-560 exec_shell_layout | 消して shell_extent_layout (§1 の式) |
| 2 | exec_launch.inc:143-147・276-279 | §8 段 B |
| 3 | paging.c:444-453 memmap_want_at | 先頭 (:410 の sqlite の行の隣) で `a == paging_shell_guard` を NP。帯の中の guard の 2 行を消して RW |
| 4 | paging.c:547-566 paging_master_audit | :566 の隣に `if (a == paging_shell_guard) want = 0;` (0x500000 以上の guard) |
| 5 | kstack_hw.c:5・9・34 | シェルのスタックを `paging_shell_guard + PAGE_SIZE` から + MEM_SHELL_STACK_SIZE で引く。底が前と変わったら `low[1]` を上端に戻す |
| 6 | app_sys.ld、ppc/app_sys.ld:6・48-49 | §8 段 B (ASSERT と sbrk の上限の記号を消す) |
| 7 | os32.ld | MAX_SIZE の節を消す |
| 8 | cmd_sys.c (`mem`) | 触らない。定数の行は既定の並び。伸びた時は「実測」の sbrk 上限が動く (mem.1 に書く) |
| 9 | dbgserial.c | 行を消す (下の present の検査が拾う) |
| 10 | memmap_audit_live.py | paging_shell_guard の 4 バイトの値を shell_guard.json に採るか `--shell-guard` で渡す。無ければ止める。3 行は [LOAD, g)・[g, g+4K) NP・[g+4K, +STACK_SIZE) |
| 11 | kboot_accept.py | MEM_SHELL_MAX_SIZE を消す |
| 12 | gen_memmap.py | 説明に「既定の並び」と書く (検査 :593-598 はそのまま) |
| 13 | redir_access.c:144 `V2P(va)`、:163-164 | そのまま (恒等。アプリ帯より下) |
| 14 | exec_image.inc:13-20 像を `P2V(load_addr + pos)` へ直に読む | そのまま。1 回は 1 ページ以内で 64 KiB 境をまたがない |
| 15 | launch_read_byte (exec_image_map.inc:120-)、exec_argv.inc:4 | そのまま (恒等で読む。上端は ctx の値) |
| 16 | exec_heap.c:195-198・206-212 | そのまま (先頭は ctx の値。256 KiB 以上の貸し出しは池から恒等) |
| 17 | exec_finish.inc:169-194 exec_restore_context | そのまま (ctx の値) |
| 18 | exec_entry_commit.inc:22-27 shell_service の text の範囲 | そのまま (起動の時の実値) |
| 19 | DMA に渡すポインタ・sector buffer | そのまま。シェルのバッファは恒等で 0x7E0000 未満 = 16 MB 未満。64 KiB 境の判定は番地で見る。[HW2] の直しは無い |
| 20 | fault の表示 isr_handlers.c:205、double_fault.c:66-69 | そのまま (追跡は 0xF00000 未満。シェルの guard には今も名前を付けていない) |
| 21 | 起動の時の検査 memory_boot.c:163-164・248-249、paging.c:151-171・226、paging_boot.inc:172、ppc_kernel.c:311-328 | そのまま (起動の時は既定の並び) |
| 22 | mkvmkernel.py (PDE の表) | そのまま |
| 23 | paging_boot.inc:74-76 (boot_layout_valid。paging_as_audit からも呼ばれる) | 下の boot_shell_valid に替える |

`u32 paging_shell_guard = MEM_SHELL_GUARD;` は paging.c の `#include "paging_boot.inc"` より前に置く。paging_boot.inc に足す:

    /* 固定の 1 MiB。guard が池の側へ出た時は全部 present (guard は master の監査が見る)。 */
    static int boot_shell_valid(void)
    {
        u32 g = paging_shell_guard;
        if (g >= MEM_POOL_BASE)
            return boot_range_valid(MEM_SHELL_LOAD_ADDR, MEM_POOL_BASE, 1);
        return boot_range_valid(MEM_SHELL_LOAD_ADDR, g, 1) &&
            boot_range_valid(g, g + PAGE_SIZE, 0) &&
            boot_range_valid(g + PAGE_SIZE, MEM_POOL_BASE, 1);
    }

boot_layout_valid の最後の 3 行 (:74-76) は `boot_shell_valid();` 1 行に替える。#3・#4 も要る。

## 5. 再配置 (段 1a)
使わない。リンクの番地は 0x400000 のまま。

## 6. 新しい上限
0x500000 から続けて空いている物理ページと、DMA の池。シェルの全体は 0x400000-0x7DFFFF の 3,968 KiB まで = 像 (text+bss) は 3,604 KiB まで (今は 660 KiB)。カーネルに書く数は `MEM_DMA_POOL_BASE - MEM_SHELL_LOAD_ADDR` の 1 つ (理由: その先は DMA の池。足し算のあふれ止めも兼ねる)。実際の判定は名指しの確保がする。8 MB 機では池が 0x500000-0x7DFFFF の 2,944 KiB で、シェルが伸びた分だけアプリの取り分が減る。

## 7. 失敗の出口
- 取れない (空きが続いていない・RAM の終わり・DMA の池に当たる): shell_extent_claim は何も取らず、guard も動かさずに EXEC_ERR_NOMEM。exec_launch_image が `shell_print("Error: not enough memory for resident shell\n", ATTR_RED)` を出して返す (両機種同じ文)。
- その後の失敗 (読めない・argv 等) は今の exec_launch_abort。どの出口も exec_launch に戻り、shell_extent_release が guard を既定へ戻してページを返す。
- claim の失敗は EXEC_ERR_NOMEM で layout_reject は立たない。text+bss が 3,968 KiB を越える像だけは、今と同じヘッダの検査で断る。shell_loop.c:36-41 → gshell は「gshell load failed -> CUI shell」(gui_fallback.c:33) で CUI へ。CUI は 660 KiB まで shift = 0 で claim は失敗しない。越えて置けない時は今の CUI の読み込み失敗と同じ (PC-98 は FD を試して停止、PowerMac は文を出して待つ)。

## 8. 段 — 1 本の候補、コミット 2 つ (A → B)。受入は B の後に 1 回
memmap.h・paging.h・kstack_hw.h は hwdev の契約に入っている (kdebug.mk) ので、カーネルと部品は同じビルドで配る。
### 段 A: 池の確保の順 — シェルの伸び代を最後に、上から使う
形 (pgalloc_owner.inc): 1 つの区間の最初適合が alloc_span、順を決めるのが alloc_owner。

    static int alloc_owner(u32 owner, u32 n, u32 first, u32 end, u32 dir, u32 prev, u32 *pfn)
    {
        u32 lo = MEM_POOL_BASE / PAGE_SIZE, hi = MEM_DMA_POOL_BASE / PAGE_SIZE;
        if (hi > limit_pfn) hi = limit_pfn;
        if (end > limit_pfn || dir != LEDGER_BOTTOM_UP || first >= end || n == end - first ||
            first >= hi || end <= lo)
            return alloc_span(owner, n, first, end, dir, pfn);
        /* 上の帯だけは prev の続きから。stage の中では解放が無い。 */
        u32 upper = !prev ? hi : prev >= hi ? prev + 1 : end;
        return (end > upper && alloc_span(owner, n, upper, end, LEDGER_BOTTOM_UP, pfn)) ||
               (first < lo && alloc_span(owner, n, first, lo, LEDGER_BOTTOM_UP, pfn)) ||
               alloc_span(owner, n, first > lo ? first : lo, end < hi ? end : hi,
                          LEDGER_TOP_DOWN, pfn);
    }

- alloc_span は空きの表を 32 ページ分の語で調べる。prev を渡すのは `pgalloc_alloc_next` (アプリのページを続けて取る道) だけで、ほかは 0。
- 伸び代 = [0x500000, 0x7E0000)。新しい数は無い (どちらも今ある定数)。順は 伸び代より上 → SLACK → 伸び代の中を上から (広い所を先に見る、ユーザー 2027-01-01)。TOP_DOWN と番地の名指し (n == end - first) は今のまま。境をまたぐ連続は元から取れない (下は固定の区間、上は DMA の池)。
- 見た目は変わらない。常駐の確保の物理の番地が、0x500000 の上から 0x800000 以上 (8〜9 MB 機では 0x7E0000 の下から) へ動く。
- 触る既存: 本物の pgalloc を組むホスト検査 (gfx2 の pgalloc_pin・gfx2_upload_copy・gfx2_video_order、kselftest/devres_ledger_commit、hdd_staging/pool.c)、registry.toml:3304-3326 の変異 (pgalloc_owner.inc の文字列を置き換える。old の文字列を崩さない)、ゲストの自己診断 gfx_ledger.inc・gfx2_map.inc・pool_model.inc。番地を固定で見ていて落ちたら、範囲で見る形に直す (os32-test-basis)。

### 段 B: シェルをずらして置く
変更:
- sys/include/memmap.h: MEM_SHELL_MAX_SIZE (:263) を消し、:249-261 の説明を §1 に合わせる。ほかの定数は「既定の並び」として残す。
- 新しい共通のファイル sys/kern/exec/shell_extent.c・.h (common.mk と order.mk:27 の appslot.c の隣に足す):

      struct shell_extent { u32 shift, base, heap_size; };
      int  shell_extent_layout(u32 text, u32 bss, u32 heap, struct shell_extent *out);
      int  shell_extent_claim(u32 shift);
      void shell_extent_release(void);

  layout は §1 の式。heap > MEM_SHELL_EXEC_HEAP_SIZE は EXEC_ERR_NOMEM、heap_size は今と同じ (heap ? heap : 256 KiB)。claim は「§2 の名指しで取る (shift = 0 なら取らない。失敗は何も変えず EXEC_ERR_NOMEM) → ページ数を static に控える → shell_stack_place(MEM_SHELL_GUARD + shift)」。release は「shell_stack_place(MEM_SHELL_GUARD) → 控えたページを pgalloc_free_n_owner で返す → 0 にする」。shell_stack_place(g) は、g が paging_shell_guard と同じなら何もしない。違えば paging_shell_guard_move(g) の後、[g + PAGE_SIZE, + MEM_SHELL_STACK_SIZE) を KSTACK_MARK で埋める (定数は kstack_hw.h へ移す)。
- sys/kern/mm/paging.c・paging.h (sqlite の guard と同じ作り、sqlite_engine.c:146-149・196-198):

      u32 paging_shell_guard = MEM_SHELL_GUARD;
      int paging_shell_guard_move(u32 va)
      {
          u32 old = paging_shell_guard;
          if (va == old) return 0;
          paging_set_page(old, V2P((void *)(uptr)old), PAGE_RW);
          paging_shell_guard = va;
          return paging_set_not_present(va, va + PAGE_SIZE - 1);
      }

  監査は §4 の 3・4。
- sys/kern/exec/exec_launch.inc: :144 は `max_size = MEM_DMA_POOL_BASE - MEM_SHELL_LOAD_ADDR;`。:276-279 は「layout (失敗は NOMEM) → claim (失敗は §7 の文と NOMEM) → `sbrk_end = exec_heap_base = se.base; exec_heap_size = se.heap_size; stack_top = MEM_SHELL_STACK_TOP + se.shift; guard_b = MEM_SHELL_GUARD + se.shift;`」。:458-465 の exec_launch は、呼ぶ前に `int shell = exec_nest_level == 0;` を控え、exec_shlib_release_unused の次に `if (shell) shell_extent_release();`。
- sys/kern/kstack_hw.c: §4 の 5。起動の時の塗り (:17-19) は残す。
- sdk/link/app_sys.ld・ppc/app_sys.ld: ASSERT と `__os32_shell_sbrk_limit` の行を消す。診断の nano_adapter.c は :23 の extern と `initial` を消し、:33-34 を `primary_initialized == 1 ? primary_arena.limit - primary_arena.initial : 0` に。gshell の診断 (diagnostics.rs:58) は sbrk を使うまで capacity=0 になるので、tools/ops/t3c2.md の `sbrk_peak < sbrk_capacity` に「capacity=0 (未初期化) は比べない」を足す。
- build/os32.ld、dbgserial.c、tools 3 か所: §4 の 7・9〜12。
KAPI は v119 のまま、配置の世代も据え置き (既定の並びは同じ)。カーネルの増分は両機種 0.4〜0.6 KB の見込み。

受入 (両機種同じ手順)。太らせ方: 出来た .bin のヘッダの bss_size (24 バイト目、LE) を増やす。ビルドは変えない。ゲストの /bin/gshell.bin か /sys/shell.bin を控えてから置き換え、終わったら戻す。

    python3 -c "import sys,struct;i,o,k=sys.argv[1:];b=bytearray(open(i,'rb').read());v,=struct.unpack_from('<I',b,24);struct.pack_into('<I',b,24,v+int(k)*1024);open(o,'wb').write(b)" gshell.bin gshell-pad.bin 1024

1. ふつうの版: 起動 → GUI → 端末で `mem` → アプリ 1 本 → CUI で `mem` (実測の sbrk 上限 004B5000) → GUI。
2. gshell だけ +1024 KiB: GUI → アプリを 1 本開いて閉じる → CUI。3 往復し、CUI の `mem` の空きページが毎回同じ。KDEBUG=1 では audit_fail が 0、KDEBUG=0 では `unmeasured` で可。
3. CUI だけ +1024 KiB: CUI の `mem` の実測の sbrk 上限 = ALIGN(0x400000 + text + bss + 64 KiB)。コマンド 1 本 → GUI → CUI。
4. gshell だけ +3072 KiB: 「gshell load failed -> CUI shell」が出て CUI が動き、空きページは 1 の CUI と同じ。

試験: 新しいホスト検査 `shell_extent` 1 本 (shell_extent.c を本物の pgalloc のホストの土台で組む。`host_pool_boot_ws(kb, 0x7E0, 0x800)` で DMA の分を抜く。paging_shell_guard_move は記録だけの代役。池を組み直す時は `initialized = 0`)。
1. 16 MB で [0x500, limit) の 1 ページ → pfn 0x800。8 MB で 1 ページ → 0x7DF。
2. text+bss が 660 KiB ちょうど → shift 0、1 バイト越え → 0x1000。
3. claim(0x3000) → 0x500-0x502 が kernel の持ち物、guard は既定 + 0x3000。release で空きと guard が戻る。
4. 0x501 が埋まっていれば claim は NOMEM で、空きも guard も不変。
変異 2 本: 伸び代の TOP_DOWN を BOTTOM_UP に → 1、release の返却を抜く → 3。

触る既存の検査と固定: `make check` の gen_memmap --check、ppc_ram_sizes (KBOOT SHELL-LAYOUT は起動の時の既定なので期待は同じ)、exec_heap (registry.toml:21268 の変異はそのまま)、ring3_instructions.py:119、SDK の検査 (sdk/link を触る)、層の検査 (新しいファイル)、check_p2v。固定: kboot_accept.py:25、tools/guest_acceptance.yaml:926・1040 (sbrk 上限 00375000 と MEM_SHELL_GUARD の古い文を今の値に直す)。残りは os32-touched-checks で引く。
文書: docs/02_memory.md §2-1 (:143 付近)、docs/manpages/mem.1、tools/ops/t3c2.md、docs/design/include/memmap.md、docs/09_exec.md のシェルの帯、GUI_LIBS_DESIGN §6 の「越えたら止めて PM へ」、決定の一覧。

## 9. 引き換え・順・未確認
引き換え:
- 上限は「無い」ではなく「DMA の池まで (像 3.5 MiB)」。その先は DMA の池を動かす別の票。
- 段 A で、常駐の確保の物理の番地が全機種で変わる。番地を固定で見ている検査が落ちうる。
- 8 MB 機では、シェルが伸びた分だけアプリのメモリが減る。

順: GUI のライブラリの段 2 の gshell の増分が PowerMac の余りに入らない時は、これを先に入れる。DMA の池を動かして先へ伸ばす案 (16 MB 以上の機械で約 10 MiB) は別の票: 両機種の音・USB・LAN を実機で確かめ直すため。ユーザーが見送りと決めた (2026-12-27「見送って」)。像が 3.6 MB で足りなくなったら改めて出す。

ユーザーに聞く分岐: なし。

未確認:
1. gshell が終わる時に GUI のアプリ (AS) が全部畳まれているか。残っていても §7 の出口になるだけ。
2. 段 A で sys_usable_mem_end (sys.c:163-169、pgalloc.c:359-370) が大きい側へ変わる。使い手 (gfx_surfaces.c:245、pool_model.inc:14) が困らないか。
5. カーネルの増分の実測と、PC-98 のカーネルの予算の余り。
6. 段 A の後の 8 MB 機 (FIXED 型) の起動。
7. 同梱域 (0x600000) を将来使う時は、伸び代の外へ置き直す必要がある。
8. 段 A・B が触る登録検査の全数。
