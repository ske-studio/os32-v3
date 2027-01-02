## 第2部 メモリマップ

### 開発方針と現在の実装上限

- **最低動作環境の数値は未確定**。旧物理固定配置での9.6MB下限説明
  (2026-09-04、記録はアーカイブ) は当時の設計記録。
  現行は高位 VA と物理 pool を分離し、旧ホットデプロイ窓も撤去済み。
  f12 の8MBホスト証拠をゲストや全バックエンドの最低動作環境へ一般化しない。
- **CPL=3 は高位 VA の私有 AS**。image/libc は `MEM_EXEC_LOAD_ADDR` (0x80100000)、
  exec_heap は `MEM_EXEC_HEAP_BASE` (0x88000000)、可変 stack は `MEM_APP_STACK_TOP` の下に置く。
  PT は使用 PDE ごとに疎確保し、PD + lease 先頭 PT + 使用 PDE 集合 (重複は1回) +
  shlib data + 実 data pages が起動予算。旧 `paging_app_band_pdes()` と物理0x00C00000天井は f12 で撤去。
  VA または実 free pages が不足すれば切り詰めず `EXEC_ERR_NOMEM`、失敗時は全返却する。
  8MB はホストで起動予算を確認済み、ゲスト構成確認は H-4 に持越し。
- **物理 pool の供給と USER の VA は別管理**。装置窓は RAM と区別し、
  boot の `gfx_boot_reserve` がバックバッファを池から確保する。旧物理末尾の
  ホットデプロイ窓は撤去済み。PEGC 640x480 の9MB下限という2026-09-09の実測は
  旧物理固定配置での記録であり、現行構成の下限は v3 の最終段の構成別ゲスト確認で判断する。
- GUI の必要 RAM はバックエンド・常駐領域・アプリの実測から別途定義する。
  v3 の最低条件「8MB 機で GUI + 私有 2MB のアプリ」は目標として維持する (V3_GOALS §3)。構成別の判定は v3 の最終段、それまでのゲスト受入は 64MB の 1 構成 (DEFERRED_TESTS)。
- 32bit フラットアドレス空間の設計対象は 4GiB（0x00000000〜0xFFFFFFFF）。
  これは全域が利用可能 RAM、単一アプリの利用可能領域、または実装済み容量を意味しない。
  ROM・MMIO・予約帯・ガード・カーネル領域を区別し、物理 RAM の利用可能範囲を管理する。
- K6-RAM (2026-09-11) で旧 16 MiB 制限を撤廃した。PC-98 の起動時の静的な恒等写像は 32 MiB までで、それより上は検出量に応じて動的に張る。現在の RAM 登録上端は 2 GiB (`MEM_PHYS_RAM_CEILING`、[memmap.h](../sys/include/memmap.h))。v4 でこの上端を見直す (ROADMAP「他アーキテクチャへの移植」)。
- PowerMac は起動時の恒等写像を 16 MiB に保つ。高位は OF の reg と available の共通部分を頁単位で内側へ丸め、HPT を除いて恒等写像する。末尾は両機種とも 2 GiB と低位の管理表に収まる量で制限する。mem の Physical は登録した末尾 (高位なしなら 16 MiB)、RAM は登録した領域の合計 (PowerMac は穴と 15–16 MiB を除く。PC-98 で SYS16M の追加に成功すれば 1,024 KiB 増える)。
- 共通の描画面 (下地・カーソル、SYSMEM、lock の作業域、親画面と動画の控え) は 5 MiB から上へ連続頁を探す。上端は両機種とも登録 RAM の末尾 (`pgalloc_limit_pfn()`)。[画面の確保](decisions/ppc/GFX_HIGH_SURFACE_DESIGN.md) §1–2。
- PowerMac で装置に渡す番地は、USB のデータを除いて低位の固定プールだけ (AWACS、OHCI・EHCI の記述子、GEM)。高位に置ける端末ヒープや画面の影・退避・描画の面は CPU だけで読み書きする。
- USB の記憶装置のデータは、両機種とも、行き先・元のメモリの物理頁へ装置が直に読み書きする (`usbp_dma_pages`)。その頁は高位でもよく、アプリのメモリでもよい。64 KiB に満たない読みと、物理頁を引けない時は、機器ごとの 64 KiB の窓 (普通のカーネルのメモリ) を通して写す。[EHCI の設計](decisions/usb/USB_EHCI_DESIGN.md) §3–4。
- 装置に渡す番地と高位 RAM の詳細は [高位 RAM 設計](decisions/ppc/PPC_HIGH_RAM_DESIGN.md) §3–5。
  大容量対応には RAM 検出、ページ割当、ページ表、exec 配置、デバイス窓、媒体・転送用予約、
  境界演算を一貫して拡張し、検証する。定数だけの拡大で対応済みとは扱わない。
- 4GiB の exclusive end は u32 に格納できない。上端・長さの計算は広い整数または
  明示的なページ数表現を用い、wrap による範囲検査の通過を禁止する。
- 現開発段階では ABI 変更を許容し、kernel・SDK・userland・apps・game の
  クリーン再ビルドと配備整合性で揃える。既存データの保全とは別の方針である。

### §2-1 物理メモリ配置

> 番地の定義の正典は `sys/include/memmap.h` (OS の配置) と `sys/platform/pc98/platform_boot_layout.h` (PC-98 の起動と低位メモリ)。ここが食い違ったらそちらが正しい。
> カーネルスタックは 0x90000 → 0x1FC000 (V86 ゲストに 640KB を渡すため) →
> 0x2FC000 (2026-09-17 決裁 D1) → **0x3FC000** (T3ab、固定 PD/PT 枠の後) と動いてきた。D1 の移設は
> 「浮いた番地と固定番地を同じ帯で隣り合わせにしない」ため —
> カーネル帯域は `KHEAP_BASE` 以降が `__bss_end` 由来で浮くので、カーネルが
> 育つと共有メモリが固定番地のスタックへ食い込む
> (票 `docs/archive/kernel_v21/TASK_KSTACK_USER.md`)。
> 0x9FFFC は今もローダー段の ESP として使われるが、カーネルは `kentry.asm` で
> `MEM_KSTACK_TOP` に張り替える。
>
> カーネル本体の上限は `MEM_KERNEL_IMAGE_MAX` で、**`build/os32.ld` の
> `ASSERT` がリンク時に守る**。超えるとリンクが失敗し、何をすればよいかを
> メッセージが言う。

PC-98 の HDD・FD は像の大きさによらず集積域 `[0x500000, 0x600000)` に全量を集め、検証して `0x100000` から展開する。HDD 第二段の読込み上限は集積域の 1 MiB。共通の配布像の生成・導入と FD ローダの上限はヘッダ込み 638 KiB（`MAX_IMAGE_SIZE`）。[FD 生成時](08_build.md)に必須部品と余白を含めて収まるかを確かめる。

集積域まで実メモリが必要。HDD は 1 KiB ブロック、FD は [64 KiB 窓](design/boot/loader_fat_new.md) ごとに集積域 `[MEM_BOOT_STAGING_BASE, MEM_BOOT_STAGING_BASE + MEM_BOOT_STAGING_SIZE)` (1 MiB) へ転送し、毎回その直前に A20 を検査する。`python3 -B -m tests.infra.ci run --check hdd_staging` はFD の予算と HDD の 1 MiB 境界、読み先、展開と失敗時の停止を照合する。最後の BIOS 読み以降は展開と CRC 照合で
入力の寿命が終わる。プール初期化時にこの領域を予約しないため、通常の空きページになる。
PC-98 の救済の起動だけは、像の後ろに根があるので集積域 1 MiB を予約し、根を展開して起動した後に返す。

実ビルドの地図は `build/out/MEMMAP.md` に生成する
([生成文書の見方](INDEX.md#生成文書の見方))。定義は `sys/include/memmap.h`、
実ビルドの数値は `build/out/kernel.map` の `__bss_end` / `__kernel_resident_end`から求める。
表は全て絶対番地とし、カーネル本体の使用量・残り予算・成長時に動く帯も表示する。
`__bss_end` が伸びると `KHEAP_BASE` 以降の KAPI / SHM / ガードも動くため、
数値の地図はコミットせず、説明をこの節に残す。

T7a-2e の低位 `[0, MEM_CONV_END)` (640KiB、160 PFN) は、用途 V86_LOW の
単一 `FIXED/kernel/WB` 永久予約。一般 pool への供給は0で、V86 session の前後も
型・owner・PFN 数は変わらない。通常 page0 はNP、残りはsupervisor/RW。
V86 は低位を直接 RW/USER 写像し、mailbox 868B を既存KHEAPへ退避してから
640KiB をゼロ化する。終了時は不変のboot原本からpage0全4096Bとmailboxを戻し、
保存したPTEを復元する。旧159頁のbacking確保は0 (sessionのpool peakは636KiB減)。
planar BBはboot時pool確保の32頁・別SURFACE_BACKINGで、boot→gshellの既存移譲を使う。
旧font/cache・KCG scratch・低位BBの予約と番地定数は撤去済み。bootinfoとboot stackは退去済み。

T4c-1 では `__kernel_resident_end` は core BSS 末尾のページ境界。
SQLite は `/boot/sqlite.mod` の body と512KiB pool・32KiB stackを同じ module owner で
連続割当し、prefixだけ起動成功時に返す。stack 直下に追加の1頁を NP guard として
保持し、owner 回収前に supervisor/RW に戻す。動的な kernel VA は
`paging_sqlite_stack_guard` と `[sqlite] stack_guard=... p=...` で観測し、boot/live audit で NP を照合する。
SQLite の全頁（隔離時も含む）は
SLACK/pool の内数であり、別枠として再加算しない。`[sqlite] owner=... state=... pages=...`
は起動後の独立観測で、既存の boot audit 回数を増やさず総和の diff を表示する。
memory_layout は4を維持する。変更はリンク時に浮く core 内部の常駐鎖と owner 割当であり、
USER/shlib VA、固定 paging/stack/shell、公開 KAPI slot とデータ配置は変わらない。
部品と本体の組合せは [SQLite の ops 版](../tools/module_schema.py)、import/facade の ABI 印、VK32 の対 CRC で照合する。

T5-0b の #DF (vector 8) は専用 task gate (GDT末尾 idx6 / selector 0x30) で受ける。
既存 idx3 の ring3/V86 TSS・idx4/5 の利用者セグメントは維持する。core BSS の
104B TSS・4KiB stack と固定 master CR3 を使い、GDT/IDT/旧新TSS/入口は各PD共有の
核の恒等写像に残す。前の EIP/ESP、CR2、ソフトウェアが控えた前の CR3 と
kernel/engine/unknown をシリアル・TVRAM に1行出して停止し、復帰・回収しない。
EIP は #DF の仕様上再開点ではなく、CR2 は例外フレーム書込み失敗の番地にもなる。
engine stack は製品設定の深度100のhost実測24,388Bに対して32KiB (残余 8,380 B、上限 100 を維持 — ユーザー決定 2026-10-18) を選択 (定義は
`sys/kern/sqlite_engine.h`)、NP guard 1頁は変更しない。実guard配送の受入は台帳 KSTK-DF。

`sys_usable_mem_end()` は `MEM_PHYS_EXEC_FLOOR` から最初の PERSIST 所有頁までの
低位連続上端を返す（起動時の `ledger_arena_freeze()` で確定）。検出 RAM の最高番地ではない。
DMA の恒久予約もここで止めるため、BB がさらに上に置かれても、この上端は DMA 開始番地になる。
PC-98 の描画用 RAM は pgalloc_limit_pfn() までの利用可能な連続頁から取る。起動時の BB は上から、SYSMEM・ロック中の一時面・層や親の控えは下から探す。16 MiB より上も使える。DMA の池と装置の窓は動かさない。

両機種とも kdebug が動作中なら、共通の段 6 で exec_init 後に `[mem] pages ...` を 1 行出す。
`fixed` は固定占有、`slack` / `pool` は通常の使用中ページも含む供給量から
BB と kdebug を除いたもの、`meta` は metadata と workspace (ARENA_TOP 時も残す固定3頁を含む)、
`bb` は固定/RAM の BB、`kdebug` は採用した部品の本体、`other` は DMA 等。
VRAM/MMIO の表示面は BB に加えない。領域台帳と allocator の供給量から求めた総和を
`memory_boot_ram_kb()` のページ数と照合する。後者は従来どおり低位640KiB〜1MiBを含み、
15〜16MiBを除く。この照合で `MemStat.audit_runs` が 1 増え、不一致なら
`MemStat.audit_fail` も 1 増える。
不一致は `ng diff=総和−物理頁数` と表示し、起動は続ける。
KDEBUG=1 の自己試験は部品が RUNNING の場合だけ呼び、post_exec の `slack_cycle` は
空き頁を1頁ずつ確保して再割当拒否・使用中 owner の保持・返却後の空き頁数を確かめる。
T3b1 のゲスト受入は 2026-10-18 に完了した (経緯: `docs/archive/v3/TASK_T3_LAYOUT.md` §4)。


Unicode-JIS は `/sys/unicode.bin` の昇順 7,070 組 (28,280 B) を起動時に一度読み、
検証成功時だけ kernel owner の連続7頁 (28,672 B) に保持する。一般割当域の
SLACK または pool の内数で、表ありは owner 使用頁 +7・空き頁 −7、KHEAP 常駐消費0。
頁末の392 Bは探索しない。失敗時は確保頁を返し、かな算術だけで起動を続ける。
表・表ポインタはユーザーへ公開せず、変換は KAPI `unicode_to_jis` を呼ぶ。

旧低位予約は T7a-2e で V86_LOW に統合。

#### 動的レイアウト (番地が実行時に決まるので生成できない部分)

生成される地図に出るのは `sys/include/memmap.h` と `kernel.map` で決まる固定の番地だけ。
以下は搭載メモリ量・バイナリの大きさ・起動の仕方で変わるので手で持つ。

```
[ USER の高位 VA (memory_layout 世代4) ]
0x80100000 - img_end               .text + .data + .bss
img_end - sbrk_end                 libc 初期量: BSS 端の端数 + 1 page、RW
sbrk_end = page_up(img_end)+PAGE_SIZE = guard_a (1 page NP)
0x88000000 - exec_heap_end         exec_heap 初期量: 未指定64KiB、明示値はページ丸め/最低64KiB
stack_top-stack_size-PAGE_SIZE     guard_b (1 page NP)
stack_top-stack_size - stack_top   可変 stack 全量 RW
stack_top - 0x90000000             宣言した shlib の text RO 共有 / data 私有複製 (隙間は NP)
```

実行中の libc EXACT 伸長・副 arena・大塊と exec_heap の追加領域は `mem_map` を使う。
固定初期域と extent の回収を分け、終了後の leftover は0。
resident shell/gshell は既定で sbrk 上限0x4B5000、exec_heap 256KiB (小さい明示値のみ縮小) を維持する。
常駐の mem_alloc は 256 KiB 未満をこの枠から、256 KiB 以上をカーネル所有の連続ページから出す。
後者は同時に 1 件だけで、2 件目や確保失敗は NULL。mem_free で全ページを返す。
HDD 宛てのコピー (`cp` は USB の記憶装置宛ても) は元が読み単位を超え、空きが 5 MiB 以上なら 1 MiB を借りる。
確保できない場合は元のバッファを使う。
両機種とも像は 0x400000 から置く。text + bss が 660 KiB を越えたら、像の末尾に
sbrk 用の 64 KiB を足してページ境界へ切り上げ、そこを sbrk 上限とする。
exec_heap・guard・40 KiB のスタックも同じ幅だけ上げる。
追加分は 0x500000 から連続で取り、終了・切替・起動失敗で返す。
通常の下からの確保は DMA の池より上、SLACK、最後に伸び代の上端からの順に探す。
アプリのページを続けて取る時 (`pgalloc_alloc_next`) は、DMA の池より上だけ前のページの次から探す。
DMA の池が始まる 0x7E0000 まで空いていれば像は最大 3,604 KiB。
gshell の追加分を取れなければ CUI へ戻る。
[常駐シェルの配置設計](decisions/mm/SHELL_EXTENT_DESIGN.md)を参照。

`mem` の `実測: Shell band sbrk上限` は CPL0 の常駐 shell だけに出る実際の上限値。
`実測: ... resident heap total / used` は常駐 exec_heap の総量 / 使用量 (B) であり、
定数の予約帯や USER の AS 側使用量とは別。表示の詳細は [mem.1](manpages/mem.1) を参照。

> シェルは newlib の sbrk ヒープと KAPI `mem_alloc` の exec_heap の 2 系統を
> 持つ。かつては両方が BSS 終端から始まり互いを上書きしていた
> (`ls > file` の化け、`pipe: out of memory`、double free 警告)。
> 2026-09-03 に exec_heap を 0x380000 (旧 NP ギャップ) へ分離した (今はシェル帯の
> 既定では `MEM_SHELL_HEAP_BASE` から)。
> PTE に USER は立てないので CPL=3 のアプリからは見えない。

#### ページング (H3b 2026-09-06 / K6-RAM 2026-09-11)

静的 PT (bootstrap) の守備範囲は 32MB (PAGING_BOOT_MAP_SIZE = PAGING_MAP_SIZE、固定 PT 8 枚、画像外)。
RAM の登録は §2-1 の `MEM_PHYS_RAM_CEILING` まで。paging_init が恒等で張るのは
min(検出量, 32MB) — その上端が paging_boot_identity_end() — で、それより上の RAM は
pgalloc_stage_online() が paging_map_phys() で張り、PT はブート workspace から動的に取る。高位 RAM のある構成では、GeForce の BAR0 16MiB、BAR2 先頭の instmem、BAR1 の DISPLAY・push・層3 VRAM view 用に PT 70 頁 (4+2+64) を追加予約する。BAR1 は整列済み 256MiB の最大 64 頁を共有し、起動時には DISPLAY 終端から BAR1 長まで全体に PT を作る。BAR2 は R_max = align4096((4980h×8+4000h)×32+100000h) = 618000h を BAR2 長で切り、起動時に UC 写像して直ちに P=0 に戻す。追加 PT 数は ceil((base の 4MiB 内 offset + R)/4MiB) で、整列済み BAR2 では最大 2 頁。PT は master の寿命まで残し、後の map/unmap で回収しない。BAR2 の予約は起動時の永久予約で、層1 は予約済み範囲と全対象 PTE の Present=0 を確認して supervisor/RW/PCD で恒等写像する。unmap は P を落とし TLB を flush するだけで、予約と PT を保持して再開始時に再利用する。FIXED 型の低メモリ構成は従来の workspace 1 頁を保ち、GF の写像に不足すれば 98 へフォールバックする。
**GeForce 層2 push の予算と寿命**: pushbuffer は一般 VRAM から 4KiB 整列の
64KiB (16 頁) を予約し、BAR1 の部分 extent を UC で写像する。VRAM 容量 V、
instmem の予約量 R に対し開始 offset は `align_down(V - R - 0x10000, 0x1000)`、
表示面の終端 `0x4B000` 以上とし、範囲が BAR1 長に収まることを確認する。
起動時は PFB・vs を読まず、BAR1 の `[align_up(DISPLAY終端, 4KiB), BAR1長)`
全体を UC 写像して直ちに P=0 に戻す。DISPLAY の既存 PTE は開いたまま保つ。
これらの PT は BAR1 の最大 64 頁を共有し、live AS 作成後の map/unmap は既存 PT を
再利用する。V・R と push 開始 B は devinit 後の command start で求め、層3 の予約は
`[align_up(DISPLAY終端, 4KiB), B)` を使う。
`gf2_map_vram` は offset・長さと加算の範囲を検査し、map 成功時に写像と VRAM の
予約を保持する。正常停止では最終 fence を待って停止し、fault / timeout も共通の
停止列へ進む。engine stop 成功後に可変 inst を返し、F1 stop 成功後にだけ push の
写像と予約を解放する。停止に失敗した場合は残資源を保持し、unmap に失敗した場合も
写像・予約状態を保持する。再構築時は改めて予約・写像し、初回 reference の完了後に RUN へ移る。

15〜16MB (F00000h-FFFFFFh) は PC-98 のシステム空間で既定では RAM にはしない (MEM_SYSTEM_SPACE_*)。ただしセットアップで「16MB システム空間: 切り離す」(I/O 043Bh bit2=1) の機械では、そこは通常 RAM で PEGC の VRAM は F00000h に出ない (FFF00000h の別名でだけ見える — undocumented io_mem.md)。実機 Ra266 はこの構成 (R7-1、2026-10-14)。

`/etc/system.cfg` の SYS16M が整数 1 の時だけ、root のマウント直後にローダーの検出量が 16384 KB 以上、BIOS 0401h が 78h、043Bh bit2 が 1、16MB より上に登録済み RAM があることを順に確認する。全条件を満たすとこの 1MB を恒等 RW で写し、通常のページ確保に加える。範囲指定の確保には出さず、PEGC と Cirrus は候補から外れる。

追加しない場合、PEGC 候補は F00000h と FFF00000h の両窓 (各512KB) を supervisor + PCD で恒等に張り、043Bh bit2=1 または `GFXDIAG=altwin` なら別名から双方向の別名試験を行う。最初に成立した窓を DISPLAY に使い、両方不成立なら pc98 へ落ちる。最初の確認はアプリの起動中に走るので、窓の付け替えはアプリのページ表でも通る。Ra266 (043Bh bit2=1) は別名の窓だけが成立する (2027-01-02 実測)。
16MB 超で RAM が載っていない範囲は既定 Not-Present で、必要な範囲だけ paging_map_phys() で張る。
**OS が番地を決めるデバイス窓は v3 のデバイス窓の帯 `[0xFE000000, 0xFF000000)`** (`MEM_DEVICE_APERTURE_*`、
2026-09-29) に置く。RAM の量に関係なく RAM と重ならないよう物理地図で MMIO にし (RAM として登録できる上端 =
`MEM_PHYS_RAM_CEILING` = 2GB、D11 — `[2GB, 4GB)` は窓の帯も含めて RAM にしない、T1a)、帯の先頭 4MB の PT を paging_init が**静的に 1 枚** (画像外の固定域) 持つ —
新しい PDE は live AS が 0 の間しか足せないが、gfx の init は exec の後にも走るため。
最上位4MB (FFC00000h〜FFFFFFFFh、PDE 0x3FF) にも静的 PT (003EB000h) を持ち、全アプリ PD に共有する。固定 PD/PT は 1/8/1/1 の11ページ。003FB000h はスタックガード (NP)、003FC000h〜003FFFFFh の4ページはカーネルスタック (RW)。定義は [sys/include/memmap.h](../sys/include/memmap.h)、保護属性の適用は `sys/kern/mm/paging.c` を参照。
**固定 PD/PT 枠の並び (T3ab、半開区間)**: 見張り `[0x3E0000,0x3E1000)` (NP)、枠 `[0x3E1000,0x3FB000)` 26 頁 (`MEM_FIXED_PAGING_FRAME_PAGES`)、見張り `[0x3FB000,0x3FC000)` (NP)、カーネルスタック `[0x3FC000,0x400000)` 4 頁。枠のうち使うのは先頭の 11 頁 (PD `0x3E1000`、起動時の PT 8 枚 `0x3E2000`〜、デバイス窓の PT `0x3EA000`、最上位 4MB の PT `0x3EB000`) で、残りの予備 15 頁もカーネル所有のまま持ち、SLACK へ返さない。枠全体は恒等の supervisor/RW、NP は両側の見張りだけ。
**DMA の池は固定 `[0x7E0000,0x800000)` の 128KiB** (`MEM_DMA_POOL_BASE`、各割当は [HW2] の 64KB 境界をまたがない)。一般の池や BB を配る前に台帳へ `LEDGER_R_DMA` / カーネル所有 / WB の恒久区間として登録し、通常 RAM として二重に配らない (`sys/kern/mm/pgalloc.c`)。検出した RAM がこの区間に届かず登録できなかった機械では、池の初期化・自己診断・PCI の結び付け・PCM を行わず、`[dma] RAM short; pool/PCI/PCM skipped` を 1 行出して起動を続ける (`sys/platform/pc98/kernel.c`)。
PFN ごとの owner と pin 数 (各 1B/PFN、pin 上限 255) は、2 面の bitmap の直後に検出した `limit_pfn` 分だけ置く。`PGALLOC_META_BYTES` が全量を計算し、ページに切り上げて低位 RAM 末尾へ予約する。64MB 機では pin 表は 16KB (4 頁)、metadata 全体は 36KB (9 頁)。高位 RAM の登録量は、この metadata と恒等・デバイス窓用 PT がアプリ帯最大上端から 15MB までに収まる量にも制限される。

**FIXED 型の台帳の置き場 (metadata 2 頁 + workspace 1 頁) はカーネルの BSS の末尾の専用区画 `.ledger_fixed`** (NOLOAD、頁整列) で、`MEM_LEDGER_META_BASE` はその先頭のリンカ記号 `__ledger_fixed_start`。起動時から恒等の supervisor/RW で present。ARENA_TOP 型の機械では動的な置き場を使い、この 3 頁は使わずにカーネル所有のまま持つ。最上位 PT は初期には全 NP、PEGC 候補の写像成功後だけ FFF00000h〜FFF7FFFFh の128ページを公開する。
監査は候補の有無でなく台帳の公開済み map 範囲に一致させる。正常時は両窓 RW|PCD、F00 成功後の FFF 失敗時は F00 の予約・写像・公開を残して FFF は NP、候補なしなら最上位 PT の全 PTE は NP。
帯を物理地図で MMIO に登録するのは 16MB 超の RAM を登録する経路 (`memory_boot_add_high`) だけで、高位 RAM の無い
構成 (8MB〜15MB、台帳の置き場は FIXED / ARENA_TOP — TASK_T1_LEDGER §3-3) では帯は明示の MMIO 登録でなく UNKNOWN のまま — RAM にはならないので現状の RAM 判定・窓のマップには
支障は無く、明示の登録は v3 の資源割当で引き継ぐ:

```
0x00F00000 - 0x00F7FFFF          PEGC のリニア窓 (H2、043Bh bit2=0 のとき)  supervisor + PCD
0x00F60000 - 0x00F67FFF          WAB (Cirrus Xe10) のバンク窓 (ITF の既定。backend は使わない)
0xFE000000 - 0xFE1FFFFF          WAB (Cirrus Xe10) の 2MB リニア窓 (NP21/W は 4MB を窓として出す) supervisor + PCD
  +000000h 表示面 / +04B000h クライアント面 (300KB) / +096000h 塗りパターン
0xFFF00000 - 0xFFF7FFFF          PEGC 別名窓 (043Bh bit2=1 では15〜16MBは通常 RAM、追加しない時はこの窓を使用) supervisor + PCD
0xFF000000 - 0xFFFFFFFF          ROM ミラー / PCI 機の MMIO (MEM_PHYS_MMIO_TOP、RAM にしない)
```

> リニア窓は 2026-09-29 まで 0x01000000 (16MB 直上) だったが、16MB 超の RAM と重なる (NP21/W 17MB、
> 実機 64MB) ので帯へ移した。512MB 付近は PCI の BIOS が BAR を置く帯 (Ra266 の実測 0x20000000〜) なので
> 避けた。**Cirrus は NP21/W 互換のためだけ**で、auto の probe は NP21/W の上でだけボードの ID を読む
> (実機 Ra266 のアクセラレータは PCI の Trident)。経緯は [pgalloc「落とし穴」](design/mm/pgalloc.md#落とし穴)。

> **デバイス窓の貸し出し規則 (e11b2)**
> master のデバイス窓は **supervisor + PCD**、主記憶 BB は supervisor + WB を維持する。
> CPL=3 の描画は CLIENT lease の私有 VA を使い、Unicode 変換は KAPI を呼ぶ。
> Cirrus DISPLAY の RW は授権された lease に限定し、旧 alias の PTE/PDE に USER を立てない。
> 通常の AS map/unmap は共有 PT に掛かる要求を全範囲無変更で拒否する。
> kselftest (`paging_map_user_keep_selftest`) は拒否と PFN/属性/PDE の不変を検査する。
> `ring3_guard bb` は旧BB番地 (現在はV86_LOW) 0x6A000 への書込みで PF error=7、kill を期待し、
> 正規 CLIENT lease の生存対照は `ring3_guard lease` が担う。

> **CR0.WP = 0 で走る** (`sys/arch/x86/arch_cpu.h` の MMU 有効化)。`sys/kern/mm/shlib.c` が
> 「カーネルからは RO の USER ページにも書ける」前提で共有ライブラリを張るため。
> 裏返しとして **CPL=0 (KAPI の wrapper) は PTE の RO 保護を受けない** ので、CPL=3 が
> 出力引数に共有ライブラリの `.text`/`.rodata` を渡しても #PF は起きない。出力ポインタは
> 書く前に `sys/kern/exec/exec.c` の `ring3_user_ranges_writable()` で present + RW + USER を
> 確かめる (生成される wrapper の先頭。票
> `docs/archive/kernel_v21/TASK_KAPI_OUTPUT_GUARD.md`)。

> 0x90000 の 868B は V86 が低位メモリを初期化する前に退避し、終了時に復元する。

### §2-2 DMA 64KB境界制約

PC-98のDMAコントローラ(8237相当)は16ビットアドレスカウンタとページレジスタを持つ。  
DMA転送が64KB物理アドレス境界 (0x10000, 0x20000, ...) を**またぐ**場合、カウンタがラップアラウンドしてデータが壊れる。

**ルール**: INT 1BhによるFDD読み込みにおいて、`ES:BP`で指定するバッファの開始アドレスから転送バイト数分のアドレスが同じ64KBページ内に収まるようにすること。

```
64KBページ = 物理アドレス >> 16
条件: (start >> 16) == ((start + size - 1) >> 16)

例 NG: 0xFC00 + 8192 = 0x11C00 → ページ0とページ1をまたぐ
例 OK: 0x10000 + 8192 = 0x12000 → ページ1内に収まる
```

### §2-3 セグメント方式によるDMA境界回避

0x10000以降のアドレスへの読み込みにはES:BPセグメント方式を使用する。  
FD は 1 セクタずつ BP を進め、64 KiB ごとに集積域へ転送し、同じ窓を再利用する。以下は 8 KiB 単位の境界計算例。

```
ES=0x1000 → 物理 0x10000 (ページ1先頭, OK)
ES=0x1200 → 物理 0x12000 (ページ1内, OK)
ES=0x1E00 → 物理 0x1E000 (ページ1末尾, 0x1E000+8192=0x20000, ぎりぎり収まる)
ES=0x2000 → 物理 0x20000 (ページ2先頭, OK)
```

---
