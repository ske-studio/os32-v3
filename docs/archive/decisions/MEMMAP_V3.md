# MEMMAP_V3 — v3 のメモリマップ (カーネル帯の切り直し・アプリ帯の仮想化・物理台帳)

> 状態: **確定 (2026-10-22)** — §6 の T0〜T7 は全部着地 (T6b-M は不要、T6b-1/2 は凍結)。各段の受入と残件は各票 (T7 は受入完了・実機確認待ち) と台帳で管理する。
> それまでの状態: **実装中 (2026-10-19)** — T5 完了・次は T7。以下の方針決定は 2026-09-30 の記録。**方針確定**。2026-09-30 にユーザー・Fable 5.1・Codex (gpt-6-astra) の 3 者討論で決定 (Codex 最終確認 **Approve**、ユーザーの判断もすべて確定)。実装は §6 の票 T0〜T7 の順で進行。**§3-5 (池の運用規則) は Codex 往復 6・7 の突き合わせを 2026-09-30 に反映 (§8-3)。残っていた判断 (R2 の採否・閾値・trim・起動予約、必須モジュール失敗時の MINIMAL、MEMSYS5 の量と FEP の取り分) は同日ユーザーが決定 (D23〜D28)。**保留 5 件 (V3_PLAN_DRAFT U6) の拾い方も同日ユーザーが決定 (D29〜D34、仕分けは U6_PENDING_REVIEW (アーカイブ: `docs/archive/v3/U6_PENDING_REVIEW.md`))。ユーザー判断待ちの項目は無い。** **V3_PLAN_DRAFT §7-2 の論点 X1〜X8 への Codex の回答 (2026-09-30) をユーザーが全部承認し、決定を変えない補足として反映 (D35 = D7 の改訂だけが決定の改め。対応表は §8-4)。**
> **T5 着手前の再照合 r5 (2026-10-18)** — EARLY の承認済み計画はユーザー決定で作らない (§4-5)。FAT/HostDrv はcore、CDはPOST_ROOT、RO SQLiteは凍結。段は§6、決定の詳細は §12 (T4〜T6b で決めた争点)。
> それまでの状態: 設計 v2 (Codex 往復 1 の 9 件を反映。2-2 は保留、2-3 (KHEAP 192KB) は着地) — 経緯は §11。
>
> 発行: PM (Claude Code `claude-fable-5-1`、2026-09-23)。出所: ユーザー指示 2026-09-23「カーネル予算はシュリンクではなく考え直す。順に実行」→ 2026-09-29「3 者で討論して決める」。
> 正典の関係: 番地の正典は `include/memmap.h`、地図は `build/out/MEMMAP.md` ([02_memory.md §2-1](../../02_memory.md) に説明と生成手順への入口)、v3 全体の柱と順序は 票 V3_PLAN §3・§4 (本案)、目標の 2 段は [V3_GOALS.md](../../decisions/V3_GOALS.md) §3 (論点の経緯は草案 `docs/archive/v3/V3_PLAN_DRAFT.md`)。
> 討論前の経緯は `docs/archive/kernel_v21/TASK_KSTACK_USER.md`。
> 討論の基点は `feat/gui` 39a09b89 (KernelAPI v68)。本文の `file:line` はその基点の行で、数字は `docs/02_memory.md` §2-1 の生成ブロックと `size` / `ls -l` / `readelf` の実測 (容量は KiB)。**「推測」と書いたものは未確認**で §10 に集める。

---

## 0. 決定事項の一覧 (D1〜D36)

| # | 決定 | 出所 |
|---|---|---|
| — | **ユーザー承認 2026-10-18: 根拠のあいまいな基準の見直し**。stack・集積・record容量・FEP予約と受入を同期 | §2-1・§4-2・§4-5・§4-6・§5-4/5-5・§6・§7、詳細は §12 |
| D1 | **カーネル・シェル・通常 RAM は恒等写像 (supervisor)**、**アプリだけ 0x80000000〜 の私有写像** | 両者合意、ユーザー承認 |
| D2 | **物理地図と所有権台帳を先に** (RAM の存在 / 割当可否 / owner / 写像を別情報に、PFN 半開区間) | Codex P0、両者合意 |
| D3 | `exec_child_claim` / `sys_reserve_top` / `EXEC_DYN_RESERVE` / `MEM_APP_BAND_DEVICE_FLOOR` は撤去。物理は全部池から owner 付き | 両者合意 |
| D4 | 物理池の境界定数とアプリ仮想配置定数を分離 | 両者合意 |
| D5 | DMA プールは 64KB 整列、ISA の 16MB 未満・境界は割当条件 (`dma_alloc(size, align, limit)`) | 両者合意 |
| D6 | 15〜16MB は既定で予約 | 両者合意 |
| D7 | 全再ビルド・旧形式は拒否・~~KAPI スロット順は維持~~ (**D35 で改訂**: fork 時の整理で順を変えてよい、世代の識別と旧新混在試験が条件)。互換層なし。**KAPI / ABI の後方互換は基本考えない** (ソース互換は極力維持するが絶対ではない) | ユーザー (2026-09-29、09-30) |
| D8 | シェルの 2 ヒープは API 2・供給元 1 | 両者合意 |
| D9 | 8MB 機は **9801 planar と PEGC の両方で GUI + 私有メモリ総量 2MB のアプリ** (内訳は任意) | ユーザー |
| D10 | 通常アプリの `--cpl0` 廃止。バックエンド・ドライバは CPL=0 モジュール (当面は静的)、常駐シェルは例外 | ユーザー (当面許可) |
| D11 | アプリ帯の起点 0x80000000 (RAM の登録上限 2GB) | ユーザー |
| D12 | SQLite はカーネルの機能として残すが同一リンクにしない | ユーザー |
| D13 | 低位 640KB は V86 用などに解放してよい | ユーザー |
| D14 | フォントは OpenType へ。**`.kcgfont` (IPAex から焼いたビットマップ) は廃止**。**漢字 ROM (KCG ROM) は予備として残す** (モジュール 4KB) | ユーザー (2026-09-30) |
| D15 | 同時使用はしない。快適の判定は前景 1 本 (起動 2 秒・入力→描画 100ms・マルチメディア 1 本、比較は P100/32MB の Win95) | ユーザー |
| D16 | 進め方: Fable 最終案 → Codex 突き合わせ → この票と `V3_PLAN_DRAFT` に記録 | ユーザー |
| D17 | コア / モジュールの区分 (§4-4)。**FDC はコア** (最終ブート手段) | ユーザー (2026-09-30) |
| D18 | ブートスプラッシュはユーザーランドで実行してからアンロード。表示は**シリアルのやり取り (rshell / SerialFS) の前で十分** = ルート FS をマウントした後の最初のアプリ | ユーザー (2026-09-30) |
| D19 | **BB は v3 の最初は gshell 所有 + 全画面 lease** ((b)、§5-7)。**PEGC 直描きは全画面 lease に限る**。アプリ私有サーフェス + WM 合成 ((c)) は**サーフェス層の票**で。**P8 (音・入力) / P9 (Video HAL) は別の柱** | ユーザー (2026-09-30) |
| D20 | **カーネルの仮想アドレス化 (高位カーネル) は v4 以降の候補。v3 は恒等写像のまま、物理⇔仮想の変換を P2V / V2P の 1 か所に集める下準備だけ行う** (§3-4、票は T1) | ユーザー (2026-09-30) |
| D21 | **通常起動は SQLite と FEP を読む。FD 起動は FEP なし (SQLite だけ、SQLITE_ONLY)**。`install --recover-settings` のマスタ・対象 DB の SQL 照合のため `db_*` は公開し、IME は API 別 stub (§5-6) | ユーザー決定 2026-10-19 (2026-09-30 の FD=MINIMAL を改訂) |
| D22 | 目標の 2 段: **最低条件** = 8MB 機で GUI + 私有 2MB のアプリ (9801 / PEGC)、**快適さの判定** = D15、**目標** = 32〜64MB 機で前景 1 本について Windows 2000 当時のアプリの使用感。正典は [V3_GOALS.md](../../decisions/V3_GOALS.md) §3 (2026-09-30 に本案 V3_PLAN §2-2 へ昇格、2026-10-22 に移した。昇格前は草案 §2) | ユーザー (2026-09-30 確定) |
| D23 | **R2 採用** (起動時は最小量、実行中は通常文脈で借りる)。**カーネルの口は `mem_map` / `mem_unmap` の 2 つだけ** — `brk` 相当の KAPI は足さず、ヒープの伸長は libc が「ヒープ末尾に続けて map」で行う。**大きな塊の閾値は 64KB 固定** (GB 級はターゲット外)。アプリ側の allocator (TLSF 等) は実装の段で | ユーザー (2026-09-30、§3-5 R2) |
| D24 | **trim は常時ではなく、池が足りないときだけ裏のアプリへ通知して返してもらう**。処理は SDK (malloc とイベントループ) の中で行い、**アプリは意識しなくてよい** (大きなキャッシュを抱えるアプリは任意で捨ててよい)。CUI は裏にいないので対象外 | ユーザー (2026-09-30、§3-5 R2 3.) |
| D25 | **起動用の予約は置かない** — gshell・閉じる操作・CTRL+STOP は固定 (シェル帯・KHEAP・確保済みの BB) で動くので、前景が池を使い切っても閉じれば池は戻る | ユーザー (2026-09-30、§3-5 R2 5.) |
| D26 | **必須モジュール (SQLite / FEP) の読み込み失敗は MINIMAL へ移る** (起動を拒否しない。表示付き、R7) | ユーザー (2026-09-30) |
| D27 | **SQLite の MEMSYS5 は 512KB** (全機種同じ。8MB 機で 256KB に絞る案は不採用)。**FEP の SQLite 取り分は起動時に優先確保**し、アプリの接続は「プール − FEP 分」で上限。**事前確保量を超える辞書への入れ替えは再起動で再確保**。確保量は**辞書のメタ情報 `mem_reserve_kb`** に書き、**settings で上書き可** (§4-6) | ユーザー (2026-09-30) |
| D28 | **辞書のメタ情報** (形式の版・page_size・min_fep_version・dict_id・kind・language/charset・variant・source/版・license/attribution・build_tool/date・entry_count・pos_table_version・cost_scale・mem_reserve_kb・cache_pages・checksum) と、**学習データを辞書と別ファイルに分ける** — 採用。**ただし着手は v3 の後の方** (票 TASK_DICT_META) | ユーザー (2026-09-30) |
| D29 | **F3 (SQLite VFS の正直化)**: F3a (I/O の rc を捨てない、truncate 未対応は `SQLITE_IOERR_TRUNCATE`、sync / delete / access の失敗を区別) と F3c の VFS 側 (`pOutFlags`、RO 接続の write 拒否) は **T4 の受入**へ。**F3b は lock 表を作らず「同一 DB の排他 open」を 票 TASK_DICT_META の後 (v3 後半、P10) に** — P6 (同時実行しない) で lock 表が守るのは入れ子の親子 1 経路だけ | ユーザー (2026-09-30、U6_PENDING_REVIEW (アーカイブ: `docs/archive/v3/U6_PENDING_REVIEW.md`) §1-1) |
| D30 | **F2 の残り** (F2b の呼び出し側接続・F2c・F2d の隔離経路・default VFS の fail-closed・R0 / R1) は**独立票にせず T4 (`kapi_db` / `ime_dict` の接続部) と T5a (FEP の接続 2 本を起動時に RESIDENT group で) の受入に畳む**。RESIDENT group は 1 → 2 本 (辞書 RO + 学習 RW)。票 F2_OWNERSHIP の本文は書き換えない | ユーザー (2026-09-30、U6_PENDING_REVIEW §1-2) |
| D31 | **FEP_BOUNDARY は独立票にせず T2 / T4 / T5a の要件として拾う**: B1 uaccess (NUL まで 1 バイトずつ検証する bounded copy、`db_user_str_copy` を `exec/` へ共通化) → T2、B3 (旧 `db_exec` / `db_prepare` の checked copy) と B4 (エクスポート表のラッパに `enter` / `leave`、SQLite 進入中の例外は app-kill でなく kernel 異常) → T4、B2 (FEP facade: staging → finalize → copyout) → T5a。**旧 `db_exec` / `db_prepare` の SQL 1024B 超は「切捨てて実行」→「失敗」** (D7 の範囲)。票 FEP_BOUNDARY の本文は書き換えない | ユーザー (2026-09-30、U6_PENDING_REVIEW §1-3) |
| D32 | **MEMORY_RAM_INTEGRATION は撤回** (archive/settings/ (アーカイブ: `docs/archive/settings/MEMORY_RAM_INTEGRATION.md`) へ) — A / B の大半は K6 で着地済み、残り (A3 の exec 永久 claim・C・D) は D3 で撤去と決めた機構の完成形。残る 2 点は **T1 の受入**へ: 8MB / 17MB / 64MB のすべてでモデル経路 (legacy `pgalloc_init` の fallback を撤去 — 8MB 機は今も legacy に落ちる)、高位 RAM の登録源は `memory_boot_detect` (0594h + 書き込み検証、機種資料との照合は U24) | ユーザー (2026-09-30、U6_PENDING_REVIEW §1-4) |
| D33 | **DEVICE_RESERVATION は v3 P4 で拾うが改訂する**: 核 (`pgalloc_device_reserve` / `sys_device_reserve_core`) と owner 台帳は **T1 の台帳の MMIO 登録**に載せ直す (複数 span の一括 commit と永久保持は仕様として残す、試験流用)。**時期は折衷 — 副作用のない識別と予約は起動時 (§4-5)、破壊的な probe / enable は GUI 境界** (TRIDENT T8 (i) と一致)。**許可範囲は定数だけ → 検証済みの実測 BAR へ広げる** (Trident。V3_PLAN_DRAFT §7-2 X4 を Codex へ)。§5 (後発 GUI の BB) と exec arena 全域の禁止は D19 / D3 で不要。順序契約 (識別 → 予約 → 写像 → probe / enable → 面公開) と gfx バックエンドの識別 / probe 分離は P4 の票 (T2 の後、Trident 段 3 の前)。**X4 の答え (検証済み資源レコード、予約 / 写像 / 面の範囲の分離、一括 commit、永久予約とモジュール回収の分離) は §8-4 と T1** | ユーザー (2026-09-30、U6_PENDING_REVIEW §1-5) |
| D34 | **U6 の答えは「一部」**: F3a / F3c / F2 / FEP_BOUNDARY / DEVICE_RESERVATION は形を変えて拾う (多くは T 票の要件、DEVICE_RESERVATION は P4)、MEMORY_RAM_INTEGRATION は撤回、F3b は TASK_DICT_META の後 | ユーザー (2026-09-30、U6_PENDING_REVIEW §0・§2) |
| D35 | **D7 の改訂 (KAPI の整理)**: fork 時の KAPI 整理で**スロットの順を変えてよい** ([ABI] の「追記のみ」は fork 後に再開)。**条件 (P7 の必須)**: (1) **世代の識別を 4 つ別に持つ** — OS32X ヘッダの形式版・**KAPI ABI 世代**・**メモリ配置世代**・**shlib プロトコル**。互換性を切る世代は一致を要求し、その世代の内側でだけ最低機能版 (min KAPI) を使う (今の検査はヘッダ v3 以上 + データ欄の位置 `os32x_hdr.c:14` と「要求版がカーネルより新しければ拒否」の片方向 `exec.c:1697` だけで、容量を保ったままスロットを整理して版だけ上げた旧バイナリを通してしまう); (2) **拒否契約** (Codex X6): **入口へ飛ぶ前の検査は常駐シェルも例外にしない** (ロード番地の照合が `!is_shell` の内側 `exec.c:1703,1722`)、**未知の形式版を「既知版以上だから可」としない**、C / Rust の生成物と**各コンパイル単位**に ABI 識別を結び付けて最終 ELF の印・旧シンボル・配置を照合する (包装時に SDK の印を付けるだけでは旧 `.o` を新 SDK で包む経路を防げない — `clean` に `clean-external` が含まれず `.o` の依存もソース中心 `Makefile:73,91`、`apps/Makefile:75`)、**移行成果物は kernel・loader・SDK・CRT・ライブラリ・shell・shlib・モジュール・in-tree・apps/game の一組で固定** (private submodule を取得できないビルドは完全な成果物と扱わない)、**v2 の戻り先と v3 の配備先・成果物ディレクトリを分け、停止中に一組を更新してから起動する** (`hsync` は既定で `/sys` を除外し kernel / boot 配備も別経路 — 「新 kernel を先に起動して旧 shell から更新」は前提にしない)、**Rust 生成器 (`sdk/kapi_rust_gen.py:45`) は未知の非ポインタ型を `u32` に倒さず生成失敗に**する (C11 化に合わせて型や構造体返却を変えるなら引数幅・呼出規約 (戻りは EAX `exec.c:1494`) も同時に検証); (3) **旧新混在の試験** — 旧アプリ / 旧常駐シェル / 旧 shlib / 新 SDK + 旧 `.o` / v2 SDK でビルドした apps・game / HostDrv と NHD の食い違い — が入口の前で拒否されることを P7 の受入に (§7 の全構成の行)。ソース互換は SDK の名前・薄いラッパーで可能な範囲を残す | ユーザー (2026-09-30、Codex X6 の推奨を承認。V3_PLAN_DRAFT §3 P7・§5 C1・§7-1 U8) |
| D36 | **Rust の適用範囲と混在の約束** (票 RUST_VS_C11 §5 の 7 点 + (a)): 適用範囲は同 §3-1 の表どおり (IRQ の合成器と OpenType は Rust、カーネル核・FS・FEP・SDK・デコーダは C11 に揃える。V4 §7 は「純粋計算の staticlib は例外」と改訂)、**Rust で作る部品も 386 下限を守る** (最終成果物 — LTO・最終リンク後、`compiler_builtins`・依存・asm 込み — に `bswap` / `cmpxchg` / `xadd` / `cmov` / `cmpxchg8b` 等 386 に無い命令が無いことを `make check` の必須の工程に。出れば Rust で作らないかコードで避ける。`cpu=i386` の明示は前提だが合格条件にしない — LLVM #58470 でバージョンアップでは直らない。同 §7)、panic 方針 (カーネル文脈は `kpanic` 相当、gshell は CUI へ落ちるか再起動 (P6 と一緒に)、CPL=3 は `sys_exit`)、外部クレートは MIT ソースを vendor に写す (C8 は維持)、SDK ヘッダは C89 互換のまま (§5 C3 = (a))、`os32_lz4` は直してから T7a で呼び手が消えたら撤去、nightly は固定済み (更新は必要時のみ、更新時は再検査)、TCP/IP は足さない (LEGACY_LIVING_PRESERVATION に反する) | ユーザー (2026-09-30、RUST_VS_C11 §5・§7。Codex の事実確認 `x18/rustisa.md` / `x18/rustver.md`) |

---

## 1. 目的 — 何を解決するか

討論前の地図 (v2.1、§11-1) の問題は「1MB のカーネル帯に 1,041KB を詰めた」(TASK_KSTACK_USER §7-4) の再来を避けることだが、根はもう 1 段深い:

1. **PDE 0 (先頭 4MB) が満杯**で、シェル・shlib・アプリ帯・SQLite が互いの番地に縛られている (番地を付け直すだけの案 A では PDE 1 にシェルが落ちて CPL=3 起動で写像が消える、§11-2 B1)。
2. **アプリの仮想帯が物理の地図に縛られている** (デバイス窓・静的 PT・`exec_child_claim` の範囲・PEGC 窓 0xF00000 の天井)。32MB の機で 1 本のアプリに渡せる量が 3MB 級に留まる。
3. **物理の所有者が台帳に無い** (`sys_reserve_top` の引き算、`EXEC_DYN_RESERVE` の穴、V86 の 636KB バッキング、BB の全 AS 共有 USER 写像) ので、8MB 機の成立を計算で示せない。
4. 低位 640KB がフォントキャッシュ (292KB)・Unicode 表 (128KB)・BB (128KB) に使われ、V86 に渡す領域と時分割。
5. SQLite (752.5KB = 770,560B、2026-09-30 の `kernel.map`) が本体と同一リンクで固定帯 0x200000 を占め、代替スタック 128KB は本体の末尾に追従し、その上・DMA プールの手前の「カーネル予約 (下)」が 44KB (45,056B)。現行の `os32.ld` の ASSERT が許す本体の伸び代は 43.5KB (44,544B) (数字は [`02_memory.md`](../../02_memory.md) §2-1 の生成ブロックが正典)。

v3 の答え: **システム側は恒等のまま (D1・D20)、物理地図と所有権台帳を先に作り (D2)、アプリ帯だけを RAM の上 0x80000000 へ出す (D11)。** 固定帯は 3MB のカーネル帯 + 1MB のシェル帯だけにし、残りは台帳が owner 付きで配る「池」にする。SQLite・FEP・音源・LAN・NP21/W 専用はモジュールとして池へ (D12・D17)、低位は V86 に返す (D13)。

---

## 2. 最終のメモリマップ

### 2-1. 帯の表

「固定」= 起動時に決まり台帳では owner=kernel。「池」= 台帳が owner 付きで配る恒等ページ。**通常アプリ (CPL=3 の AS) の不変条件: PDE 0〜511 に USER の PTE は、トランポリン (RO) と SHM (契約で全アプリ共有) 以外に存在しない**。**V86 セッションは例外** (§2-2 の V86 の項): セッション中だけ master の低位 (ページ 0・アリーナ・VRAM・ROM) に USER を立て、終了時に復元する既存機構 (`v86_mem.c:73,99`) を保つ。

| 番地 (物理 = 仮想。アプリ帯と lease 窓だけ仮想) | PDE | 種別 | 大きさ | 中身 |
|---|---|---|---|---|
| 0x000000–0x000FFF | 0 | 固定 NP | 4KB | NULL ガード |
| **0x001000–0x09FFFF** | 0 | **V86 アリーナ** (D13) | 636KB | 起動時だけ bootinfo 0x7E00。フォント・Unicode・BB は出て行く (§5)。0x90000 の自動プレイ mailbox は残す |
| 0x0A0000–0x0EFFFF | 0 | 固定 **supervisor** | 320KB | VRAM (テキスト + 4 プレーン + PEGC のバンク窓)。**アプリには常時 USER で見せない** — CUI の TVRAM 直書き・全画面は lease 窓 (下) 経由。**V86 は低位そのもの** (ゲストの `A800:0000` は 0xA8000) なのでセッション中だけ低位に USER を立てる (§2-2) |
| 0x0F0000–0x0FFFFF | 0 | 固定 RO | 64KB | BIOS ROM |
| **0x100000–(鎖の終端)** | 0 | 固定 (浮動の鎖) | コアだけなら ≈ 826KB (推測) | 本体 (§4-4 のコア ≈ 370KB + Unicode 組表 28KB、推測) → KHEAP 192KB → KAPI 4KB → ガード → SHM 224KB (末尾 64KB GUI) → ガード。**リンカ ASSERT: 鎖の終端 ≤ 0x3E0000** (本体の予算 2,516KB)。トランポリンページ (RO+USER) と SHM (RW+USER) だけが USER |
| **(鎖の終端)–0x3DFFFF** | 0 | **池 (KERNEL_SLACK)** | 今の本体 583KB なら 1,972KB (Codex 算定)、コアだけなら ≈ 2,118KB (推測: 2,146 − Unicode 28) | 未使用ページをブート時に台帳へ RAM (source=KERNEL_SLACK) で登録。present・supervisor なので張り直し不要。モジュールの第一候補 |
| 0x3E0000–0x3E0FFF | 0 | NP | 4KB | 固定ページ表の手前のガード |
| 0x3E1000–0x3FAFFF | 0 | 固定 supervisor | 104KB | 画像外の固定 PD/PT 枠26枚。使用11枚 (PD 1 + boot PT 8 + device PT 1 + 最上位 MMIO PT 1)、予備15枚も恒久予約 |
| 0x3FB000–0x3FBFFF | 0 | NP | 4KB | ガード |
| 0x3FC000–0x3FFFFF | 0 | 固定 | 16KB | カーネルスタック |
| **0x400000–0x4FFFFF** | 1 | 固定 supervisor | 1MB | **常駐シェル帯 (1 箱)**: 画像 (gshell 219KB) → sbrk ↑ … exec_heap ↓ ← ガード ← スタック 40KB。全 PD 共有。gshell は CPL=0 なので池・VRAM 窓を直接触れる (D8) |
| **0x500000–0xEFFFFF** | 1–3 | **池 (低位側)** | 10MB | `MEM_POOL_BASE = 0x500000`。集積移動は凍結し、圧縮像は現行の低位集積へ (§4-5)。同梱域の予約は2026-10-18決定で作らない。**0x7F0000–0x7FFFFF は DMA 専用64KBを固定予約** (一般池へ配らない) |
| 0xF00000–0xFFFFFF | 3 | 固定 NP / sup+PCD | 1MB | システム空間 (PEGC リニア窓)。RAM として配らない (D6) |
| 0x1000000–RAM 上端 | 4– | 池 (高位) | 検出量 | K6 の経路。`MEM_PHYS_RAM_CEILING = 0x80000000` |
| 0x20000000 帯 | 128– | 固定 sup+PCD | BAR ごと | PCI の BAR (Ra266)。PT は列挙時 (`exec_init` より前) に作る |
| **0x80000000–0xEFFFFFFF** | **512–959** | **アプリ帯 (仮想、PD ごと私有)** | 4MB × `MEM_APP_BAND_MAX_PDES` (提案 64) | shlib 0x80000000〜 (仮想 1MB、物理は実ページ数) → exec 0x80100000 → sbrk → ガード → exec_heap → スタック (**既定 256KB、OS32X ヘッダで可変**)。master には PDE を持たない |
| **0xF0000000–0xFDFFFFFF** | **960–1015** | **lease 窓 (仮想、PD ごと私有)** | 4MB 単位、要る PT だけ | **サーフェスの別名写像**: 主記憶サーフェス (BB、OpenType の共有キャッシュ等) と VRAM (全画面 / CUI の TVRAM) を、**その AS の私有 PT に** USER で張る (V86 は対象外、低位を直接使う)。低位の恒等は supervisor のまま。同じ物理を 2 つの AS に貸せば 2 つの別名ができる |
| 0xFE000000–0xFEFFFFFF | 1016–1019 | 固定 sup+PCD | 16MB | デバイス窓の帯 (v2.1 のまま) |
| 0xFF000000– | 1020–1023 | 固定 | 16MB | ROM ミラー / MMIO |

**案5 (ユーザー承認 2026-10-16)**: DMA を低位の池へ移し、両ガードと16KiBスタックを維持する。番地は固定 `0x7F0000` を採る (8MB末尾の64KiBでRAM)。末尾に置いて低位の池を連続して使う (集積拡張は凍結、旧同梱域の予約は2026-10-18に取消)。検出RAMが終端0x800000に届かない場合はDMAを使う装置 (PCM・82557) だけを無効にし、診断を1行出して起動を続ける。一般割当前に `LEDGER_R_DMA / LEDGER_OWNER_KERNEL / WB` で16ページを恒久予約し、物理=仮想・supervisor/RWを保つ。8237A＋バンクは24bit (`docs/hw/undocumented/io_dma.md:383-386`)、[HW2] により64KiB整列・境界非跨越、1MB以上禁止は解除済み (`drivers/dma/dma8237.c:89-91`)。15〜16MBは全機種・全設定で除外する (`docs/hw/undocumented/io_mem.md:157-191`、`docs/hw/undocumented/pci_cbus.md:79-100` のシステム空間、386以上の機種が前提)。具体配置・利用側・初期化順は T3 §2-2 (票 TASK_T3_LAYOUT)。

### 2-2. lease の契約

- **lease = 台帳の SURFACE (owner、物理範囲または VRAM 範囲、幅・高さ・ピッチ・形式) を 1 つの AS の lease 窓に USER (RW/RO、PCD は物理の属性を継承) で張ること。** `addrspace_map_user_page` の「共有 PT を書き換えて PDE に USER を立てる」経路 (`paging.c:796-812`) は**廃止**し、lease 窓の私有 PT にだけ書く。
- 解放は「その AS の lease を外す」だけで他 AS に波及しない。物理の解放は全 lease が返り、かつ owner が返したとき。
- 表示面 (planar の VRAM、PEGC のリニア窓 / バンク窓、Cirrus の表示面) は**全画面 lease だけ**に貸す (G4、D19)。通常 GUI アプリには VRAM の lease を与えない (`exec.c:1932` の常時 USER 写像を撤去)。CUI アプリの TVRAM 直書き (`lconsole` 等、U20) は TVRAM (0xA0000–0xA3FFF) だけの lease。
- **V86**: V86 ゲストは実アドレス (seg<<4)+off で低位を触るので lease 窓では届かない。**V86 セッション中だけ** `v86_mem.c` の既存機構どおり master の低位 (ページ 0 は実物、アリーナ 0x1000〜0x9FFFF、VRAM 0xA0000〜0xBFFFF、ROM) に USER を立て、**終了時に supervisor へ復元する** (`v86_mem.c:73,99`、`v86.c:93`)。V86 は CUI 専用 (`exec.c:1743-1747`)。CPL=3 の `v86` コマンドが同期 KAPI を呼ぶため、**呼出元 AS は保存・停止したまま保持する例外**とし、他の通常 AS (parked・親 AS を含む) が存在すれば入場を拒否する。セッション中は呼出元を実行せず、終了時に低位状態と呼出元 CR3 を復元してから KAPI へ戻る。引数 staging・全終了経路・受入は T7 詳細 §1-1 (票 TASK_T7_AND_FOLLOWUPS) に定め、§2-1 の不変条件は「V86 セッション外」で検査する。
- BB の連続性: **ブート時 (§4-5 の「gfx の識別 + デバイス窓の予約 + BB 確保」の段、live AS = 0 — D33 で破壊的な probe は GUI 境界へ移ったので「probe の直後」ではなく識別の直後) に台帳から連続確保し、owner=boot → GUI 起動時に gshell へ移譲、GUI 終了時も返さず保持** (再確保の失敗を避ける)。**probe の前に BB の量を決める**ので、識別 (機種 / PCI ID) で決まる backend の量 (planar 128KB / PEGC 300KB / Cirrus 0) を取り、識別できない・probe に失敗して別の backend へ落ちたときも**確保済みの BB をそのまま使う** (足りない側へ落ちる組み合わせは無い: PEGC 機で planar に落ちれば 300KB の内側。Codex X7-1、T1 / T2 で定める)。`rep movs` に要るのは仮想の連続だが、gshell は CPL=0・恒等で使うので**物理連続のまま持つ**のが最も単純。スプラッシュには同じ面を lease し、終了で lease だけ返る。
- 検査 (§2-3 の ⑥ (b)(c)) は「共有種別なら可」ではなく **「その AS の台帳に lease があるページなら可」**。
- **lease の API と記述子 (Codex X3、2026-09-30、ユーザー承認)**: 内部の記述子は**台帳の SURFACE への参照**として扱う (中身: owner・面種別・物理範囲または VRAM 範囲・形式・pitch・プレーン配置・権限・キャッシュ属性・世代。全部を公開 ABI にはしない)。**lease の結果 = 呼出元 AS の lease 窓の仮想番地は、記述子とは別に返す**。今の `gfx_get_framebuffer()` はバックエンドの `bb_base` かカーネルの `bb[]` を返し (`gfx_core.c:114`)、SDK はそのポインタへ直接描く (`libos32gfx_core.c:25`) — 写像だけ lease 窓へ移して返すポインタが旧番地のままだと、3 バックエンドとも CPL=3 の描画が失敗する。**カーネル内部の仮想番地と AS に返す lease 番地を分け**、planar のカーネル側プレーンポインタ (`gfx_core.c:17`) も低位固定 BB から更新する。旧 TRIDENT §4-2 の `{virt, phys, size}` + `map_user_range_phys_keep()` (共有 PT の USER 昇格) は**この契約で置き換える** (共有 PT 経路は上で廃止)。
- **キャッシュ属性は台帳から**: 現行の `keep_cache` は書込先 PTE の PCD/PWT を読む (`paging.c:806`) が、新規の lease PTE は空なので継承できない (Cirrus の面をこの方法で写すと PCD が消える)。**SURFACE が参照する物理資源の台帳 (RAM / MMIO 登録の属性) から取り、kernel alias と一致させる**。
- **共有 PT を書く要求は通常の map / unmap API で拒否する**。V86 の例外は専用の入口と、終了・異常終了時の復元に限る。master を変更できる別の API (`paging.c:486` 系) も監査対象 — 「共有 PT の物理番号が不変」だけでは USER/RW の変更や他 AS への波及を取り逃す。
- **ページ端と寿命**: 面の末尾をページへ切り上げた結果、表示面・MMIO・別 owner の RAM が同じページに同居すると、その部分も露出する。**面はページ単位で占有する** (SURFACE の確保はページ整列、同じページを他の用途と共有しない)。解除の順は **lease 解除 → TLB 反映 → 参照数の減算 → (owner も返していれば) 物理の回収** に固定。再 init・モード変更では**既存の lease を残したまま面の意味を変えない** (先に revoke)。
- **「互いに見えない」の定義**: 同じ物理面を明示的に 2 つの AS に貸せば画素は共有される。隔離が意味するのは **未貸与の面へのアクセスと、lease 操作 (付け外し) の他 AS への波及を防ぐ**こと。§2-3 ⑥ (c) の受入と §7 (f) はこの定義で読む。

### 2-3. Codex 往復 2 の指摘への答え (設計に取り込んだもの)

| 指摘 | 答え |
|---|---|
| ① 3MB を永久占有しない | KERNEL_SLACK を池へ (§2-1) |
| ② 15〜16MB の穴 | 17MB → 11MB + SLACK、32MB → 26 + SLACK、64MB → 58 + SLACK |
| ③ shlib 184KB | 池から実ページ数、owner=shlib。text は各 AS の私有 PT に RO+USER (`shlib.c:262` の attach を AS ごとに)、data 複製は owner=そのアプリ (**私有総量 2MB の内側**) |
| ④ BB / 共有 USER / 後付け PDE | §2-2。共有 PDE の追加は最初の AS の前に全部 (池の PT、PCI BAR、デバイス窓)。lease 窓の PT は AS ごとの私有なので後付けの問題は無い |
| ⑤ ローダ | §4-5 に区間表と寿命 |
| ⑥ メモリマップ検査 | 3 段: **(a) master**: PDE 0〜池の上端と高位窓を台帳から期待値を引いて走査。USER はトランポリンと SHM だけ、デバイス窓・PCI BAR・**台帳に MMIO として登録した範囲 (PEGC のリニア窓 0xF00000〜0xF4AFFF を含む) は sup+PCD**、**15〜16MB のうち登録の無い部分は NP** (「RAM として配らない」と「NP」は別)。V86 セッション中は (a)(b) を走らせない。**(b) AS 生成時**: PDE 0〜511 が master と同一 (= USER の PTE はトランポリン・SHM だけ)。PDE 512〜959 の PTE は台帳で owner=その AS のページ (shlib text は owner=shlib を RO で許可)。PDE 960〜1015 の PTE は**その AS の lease に載っている物理だけ**。**(c) 毎起動**: (a) + 生成した試験 AS で (b) + lease を 2 つの AS に貸して互いに見えないこと (§2-2 の定義: 未貸与面と lease 操作の波及)。**(d) lease の回帰 (Codex X3、T2 の受入)**: lease の物理対応と全 alias のキャッシュ属性の一致、master と無関係な AS の権限・物理対応が不変、**3 バックエンド (planar / PEGC / Cirrus) での描画・present の回帰** (「従来と同じ PTE」ではなく)、PT / lease 台帳不足時の全体巻き戻し、片方の AS だけの revoke、終了時回収、再 init |
| ⑦ 定数の分離 | 下の一覧 |
| ⑧ 既定 exec_heap の先取り | `heap_size == 0` は MEM_EXEC_HEAP_MIN から始め、失敗時にページ単位で伸ばす。sbrk も張ったぶんだけ。**伸ばす経路 (通常文脈の KAPI、大きな塊は map/unmap) は §3-5 R2** |

**定数の分離箇所 (⑦、D4)**

| 種別 | 新定数 | 触る箇所 |
|---|---|---|
| 物理 (池) | `MEM_POOL_BASE` 0x500000、`MEM_POOL_LOW_END` 0xF00000、`MEM_HIGH_RAM_BASE`、`MEM_PHYS_RAM_CEILING` 0x80000000、`MEM_BOOT_STAGING_*` / `MEM_BOOT_BUNDLE_*` (§4-5) | `physmem.c:97`、`paging.c:406` (`reserve_table` 撤去、model 経路に統一)、`pgalloc.c:109,120`、`memory_boot.c:145,208`、`shlib.c:95`、`memory_boot.c:12,15` (legacy 経路撤去) |
| 仮想 (アプリ) | `MEM_APP_BAND_BASE` 0x80000000、`MEM_SHLIB_BASE`、`MEM_EXEC_LOAD_ADDR` 0x80100000、`MEM_APP_BAND_MAX_PDES`、`MEM_LEASE_WINDOW_BASE` 0xF0000000、`RING3_*` | `paging.c:127-133` (ASSERT を `APP_BAND_PDE >= 512`、`LEASE_END ≤ DEVICE_APERTURE_BASE` に)、`:671`、`:696,735` (master PT 要件撤去)、`:796-812` (共有 PT 経路撤去)、`exec.c:1649`、`:1822`、`:1919`、`:1932-1959` (VRAM/SHM/フォント/Unicode/BB の USER 写像 → SHM とトランポリンだけ残す)、`ring3_ptr_ok` (`exec.c:310-324`)、`sdk/link/app.ld:8`、`app_sys.ld:5`、`shlib.ld:20,64`、`tools/mkshlib.py`、`stub.rs`、`build/os32.ld` |
| 撤去 (D3・D10) | — | `exec_child_claim` (`exec.c:939`)、`ring3_band_ram_top`、`exec_cpl0_claim/release` (`:975-1000`)、`sys_reserve_top` (`sys.c:185-215`)、`EXEC_DYN_RESERVE`、`MEM_APP_BAND_DEVICE_FLOOR` (`memmap.h:350`)、`--cpl0` (`mkos32x.py:16,98`)、`kernel.mk:201` の `--sqlite-addr`、`boot_splash.c` (アプリへ、D18) |

---

## 3. 物理台帳と P2V / V2P

### 3-1. 台帳 (D2)

RAM の存在 (物理地図)・割当可否・owner・写像を**別の情報**として持つ。単位は PFN の半開区間。種別: RAM (source = BOOT / KERNEL_SLACK / HIGH)、MMIO (PEGC 窓・PCI BAR・デバイス窓 — sup+PCD で張る範囲)、予約 (15〜16MB、集積域)、SURFACE (§2-2)。owner タグ: kernel / boot / shlib / gshell / AS ごと / モジュール名。`exec_exit()` の owner 単位の回収 (CLAUDE.md の Architecture) と同じ考えを物理ページに広げる。

### 3-2. DMA (D5)

`dma_alloc(size, align, limit)` — 64KB 境界 ([HW2]) と ISA の 16MB 未満は**割当条件**であって固定帯の理由ではない。DMA プール 64KB (0x7F0000、§2-1) は固定の塊の 1 つとして残す (PCM リング・82557 CB/RFD の顧客は既にある)。

### 3-3. 15〜16MB (D6)

既定で予約。セットアップで切り離した機 (資料 `io_mem.md`) でも RAM として配らない。地図検査は「登録の無い部分は NP、MMIO 登録 (PEGC リニア窓) は sup+PCD」で見る (§2-3 ⑥)。

### 3-4. P2V / V2P への集約 (D20 — 高位カーネルは v4 以降)

- **規則**: カーネルが物理番地をポインタとして触る箇所は `P2V(phys)` を通し、ポインタを装置 (DMA・ページ表・窓) に渡す箇所は `V2P(ptr)` を通す。恒等の v3 では両方とも**何もしない関数 (`static inline`) / マクロ** (`include/memmap.h` に 1 か所)。台帳の API は**物理 PFN / 物理番地を返す**ことにし、呼び手が P2V で触る形に揃える。
- **監査の対象 (Codex 往復 2 の一覧 + 追加)**: `mm/paging.c` の PD/PT (`:717,737,794,836,889` の `(u32 *)phys`)、`mm/shlib.c:208,285` の複製、`kernel/v86/v86_mem.c:44` のバッキング、`drivers/video/pc98/backend_pegc.c:704-705` の BB、`drivers/block/fdc.c:787,816` / ATAPI / PCM の DMA バッファ (`dma_pool_alloc` の戻り値、V2P 側)、BIOS データ領域 (`backend_pegc.c:117-125` の 0000:0400h、`kbd_init` の BIOS ワーク)、VRAM 窓 (`PEGC_LINEAR_BASE`、`0xA8000` 系、Cirrus の `s_lin`)。`kmalloc` は対象外 (仮想のヒープ)。
- **票**: **T1 (台帳) の中**に置く — 台帳の API を作り替えるときに呼び手を全部触るので、同じ差分で P2V/V2P に揃えるのが最も安い。恒等なので動作は変わらず、危険は無い。**`tools/check_constraints.py` に検査を足す**: `kernel/ drivers/ gfx/ fs/ exec/` で `(u8 *)` / `(u32 *)` / `(void *)` を物理番地の変数・定数 (`*_phys`、`MEM_*_BASE`、`PEGC_LINEAR_BASE` など) に当てるキャストは P2V を通っていなければ違反 (ID は新設、例外は一覧で許可)。
- **適用範囲 (Codex X7-3、2026-09-30、ユーザー承認)**: `P2V` / `V2P` が使えるのは**恒等の supervisor 領域だけ** (カーネル帯・シェル帯・池・MMIO の恒等窓)。**アプリ帯と lease 窓は v3 でも非恒等**なので、そのポインタを恒等の `V2P` に渡すと装置へ仮想番地を渡してしまう — **AS のページと lease は台帳 (PTE / SURFACE) から物理へ変換する別の関数**にし、`V2P` には渡せないことを検査 (`check_constraints.py` の同じ検査で、アプリ帯・lease 窓の番地を持つ変数に `V2P` を当てたら違反) で分ける。**DMA には物理の記述子 (PFN 区間) を渡す** — 仮想ポインタを受け取る DMA API を作らない (`dma_alloc` の戻りは物理と仮想の組)。
- **v4 で高位化するとき**に変わるのはこの 1 か所と、lease 窓の別名 (既に非恒等) だけ、という状態を v3 の終わりに作る。Codex 往復 2 の W1〜W3 (live-AS 規則・exec の CR3 切替・監査対象の広さ) は v4 の設計で改めて解く。

---

### 3-5. 池の運用規則 (ユーザー決定 2026-09-30、Codex 往復 6 の突き合わせを反映 2026-09-30)

池 (§2-1) はカーネル側 (モジュール・boot・gshell) とアプリが同じ物理を分け合う。プリエンプティブでない (V3_PLAN_DRAFT P6 の意図: アプリは同時に起動して見えるだけ、前景が固まったらカーネルが取り戻す) ので、実行中の貸し借りは少ない前提で、**いつ・誰が・どう借りて返すか**を次の約束にする。R1〜R5 の「通常文脈」の定義と、P6 を見直すときに何が壊れるかは §3-5-3。**R1〜R7 はすべて決定** (R2 と閾値・trim・起動予約は 2026-09-30 のユーザー決定 D23〜D25)。

| 時点 | 誰が | 何を |
|---|---|---|
| 起動時 | カーネル | KERNEL_SLACK の登録、BB (owner=boot、連続) の確保、DMA プールの予約 |
| モジュール読み込み | カーネル | SQLite (code・MEMSYS5・代替スタック)・FEP 等を owner=モジュール名で。大きさは読み込み時に確定。失敗は owner ごと巻き戻し (R7) |
| アプリの起動 | exec | 私有ページの**最小量** (code/BSS・スタック・ヘッダの heap_size 分)・PD/PT (lease 窓の PT 1 枚を含む)・shlib data の複製 |
| アプリの実行中 (syscall) | exec (通常文脈) | `mem_map` / `mem_unmap` (R2、D23)。ヒープの伸長も libc がこれで行う。失敗は NULL |
| アプリの終了 | exec (通常文脈) | owner=その AS のページを全部回収 (R5)。強制脱出でも回収はここ (R1) |
| GUI の開始と終了 | gshell | BB を boot から受け取る (永続 owner)。GUI を終えても返さず保持 |
| lease の付け外し | カーネル (通常文脈) | 物理は動かさず、lease 窓への写像だけ。PT が足りないときだけ池から 1 枚 (R3-e) |

#### 3-5-1. 規則 R1〜R7

- **R1 割り込みの中では池を確保・解放しない — ISR が行うのは要求と制御移譲だけ、回収は通常文脈で。**
  - ISR (IRQ ハンドラ本体、EOI まで) は台帳を触らない。触れば kselftest / assert で止める (これで池の排他はほぼ不要)。
  - **強制脱出 (CTRL+STOP・番犬・gfx 拒否) の契約**: IRQ が行うのは `abort_req` を立てること (要求) と、割り込まれた文脈が CPL=3 のときに**割り込みフレームを捨てて exec_run の復帰点へ制御を移すこと** (制御移譲) の 2 つだけ。AS の破棄・物理の返却・owner ごとの回収 (`exec_teardown_app`、`exec_reclaim_owned` → `pcm_reclaim` …) は、復帰点で IF=1 に戻してから **通常文脈** (§3-5-3) で行う。**これは P6 (前景が固まったらカーネルが取り戻す) の必須要件**で、番犬の形 (P6 の票) はこの契約の上に載る。
  - **現行との差 (Codex 往復 6 P1)**: 今は IRQ1 スタブ (`isr_stub.asm:527-538`、EOI と V86 反射の後、CS.RPL == 3 のときだけ) → `ring3_abort_check` (`exec.c:635`) → `exec_exit` → `exec_teardown_app` (`exec.c:1125`) → `exec_reclaim_owned` → `pcm_reclaim` → `kfree` (`pcm_cs4231.c:472`) と、**回収を割り込みフレームの中 (IF=0) で済ませてから** longjmp する。割り込まれた文脈が CPL=3 なのでカーネルの台帳は中途ではなく、だから今まで壊れなかった。だが IF=0 なので tick が止まり、回収の中で tick の期限を待つもの (`pcm_poll`、`pcm_cs4231.c:127-133`) は期限が来ない — 回収に「待ち」が 1 つでもあれば固まる。R1 の assert を入れれば CUI の無限ループ中の CTRL+STOP が assert で止まる (反例)。
  - **実装**: `ring3_abort_kill` を **(a) 移譲** (状態を ABORT_PENDING にし AS は残したまま longjmp) と **(b) 回収** (復帰点で `exec_exit(EXEC_KIND_ABORT)`) の 2 段に割る。syscall 入口の `ring3_abort_check` (`exec.c:1452`) と WM の OP_WAIT からの `exec_kill` は元から通常文脈なので (b) に直行。**票 T2** (exec / AS を触る票) で行う。**票 T1** は台帳に「割り込みの入れ子深さ > 0 で確保・解放されたら数える」検査を入れ (T1 の受入は件数を報告)、T2 で経路を割ってから panic に切り替える。受入: CUI の無限ループ中に CTRL+STOP → 池の空きが戻る、PCM 再生中の CTRL+STOP → `pcm_reclaim` がリングを止めて返す (tick が進むこと)。

- **R2 アプリの私有メモリ — 起動時は最小量、実行中の追加は通常文脈でカーネルに借りる。** (§2-3 ⑧ の側に揃える。**決定 (D23〜D25、ユーザー 2026-09-30)**。出所: Codex 往復 6 P2「R2 と ⑧ の矛盾」+ ユーザーの問い 2026-09-30「エディタや起動後に開くメディアファイルの大きさ次第で乗り切らないときは再度借りるのか、返し方は」)
  1. **起動時に確保するのは最小量**: code/BSS・スタック (既定 256KB、OS32X ヘッダで可変)・ヘッダの `heap_size` 指定分 (未指定 = `MEM_EXEC_HEAP_MIN` 64KB、`memmap.h:434`)・shlib data の複製・PD/PT。これが取れなければ起動を拒否する。予算の決まったアプリ (ゲーム等) は `heap_size` で起動時に確保しきる — 旧 R2 の「起動時に確保しきる」はこの形として残る。
  2. **実行中の追加は通常文脈 (syscall) でカーネルに借りる。カーネルの口は `mem_map(size)` / `mem_unmap(ptr)` の 2 つだけ** (D23、[ABI] 追記。`brk` 相当の KAPI は足さない)。用途は 2 種類: **(i) ヒープの伸長** — libc の `_sbrk` (`sdk/crt/syscalls.c:162`、今は `kapi->sbrk_heap_limit` を見て断るだけ) が**ヒープ末尾に続けて `mem_map`** し、`exec_heap` (`exec_heap.c:28`、今は池を借りない) も同じ形で伸ばす。物理は池から owner=その AS、仮想はヒープ末尾に続ける (そのために `mem_map` は希望の仮想番地を受け取れる形にし、続きが取れなければ別の場所を返して libc は新しい塊として扱う — 引数の形は T2 で決める)。**(ii) 大きな塊** (メディアファイル・大きな文書・画像面) — **閾値は 64KB 固定** (D23): malloc は 64KB 以上をヒープではなく `mem_map` の別領域に回す。アプリ帯の中 (exec_heap とスタックの間、または帯の上側) に仮想を予約し、物理を池から owner=その AS で張る。アプリ側の allocator (TLSF 等) は実装の段で検討。**失敗は NULL / −1 (ENOMEM)** で、スワップが無いのでアプリが扱う (縮小版で開く・断る)。**失敗の条件は 2 つ: 池の物理が足りない、または (map の場合) アプリ帯の仮想に連続した空きが無い** (§3-5-4 の 1.)。**上限は機種の空き次第** — D9 の「私有 2MB」は 8MB 機の受入条件であって上限ではない (Codex 往復 6 P2)。仮想の上限はアプリ帯 `MEM_APP_BAND_MAX_PDES` × 4MB (提案 64 = 256MB)。
  3. **返し方**: (ii) の塊は `mem_unmap` した時点で**池へ即返す** (owner の台帳から外し、その AS の PTE を NP に、TLB を無効化)。(i) のヒープは**終了時にまとめて返す**のが既定。**trim は常時行わず、池が足りないときだけ** (D24): 前景の要求で池が足りなくなったら、カーネルが**裏の GUI アプリ**に「返してほしい」を通知し、SDK (malloc とイベントループ) がヒープ末尾の空きページと保持中の大きな塊のうち返せるものを `mem_unmap` で返す。**アプリは意識しなくてよい** (大きなキャッシュを抱えるアプリは通知を受けて任意で捨ててよい — SDK が任意のフックを 1 つ出す)。CUI は裏にいないので対象外。裏のアプリが動くのは WM の配送時 (P6: 協調) なので、前景の要求を同期で待てるか (失敗を返す前に WM 経由で 1 巡させるか、いったん失敗させて再試行させるか) と通知の運び方 (GUI イベント) は **T2 で決める**。アプリの終了時は owner ごと全部回収 (R5)。
  4. **起動時に確保済みのカーネル側資源 (BB・モジュール・DMA プール・KHEAP・シェル帯) はアプリの伸長で奪われない** — R3 / R4 で起動時・読み込み時に取ってあり、池の空き = 登録 − 固定 − 起動時確保 の残りだけがアプリに配られる。
  5. **8MB 機で伸長が池を使い切ったとき GUI・カーネルが巻き込まれない根拠**: gshell はシェル帯 (固定 1MB) で動き BB は確保済み、KHEAP は固定 192KB、モジュールは読み込み済みで実行中に池を借りない (R3) — 池が 0 になっても走っているものは止まらず、失敗するのは新しい伸長要求と新しいアプリの起動だけ。**起動用の予約は置かない** (D25): gshell・窓を閉じる操作・CTRL+STOP は固定の資源で動くので、前景が池を食い尽くしても**閉じれば池は戻り**、次のアプリはそれから起動できる (当時の推奨「最小起動量 ≈ 400KB の起動予約」は不採用 — 予約分だけ 8MB 機のアプリが小さくなる)。
  6. **決定済み (2026-09-30)**: (a) 大きな塊の閾値 = **64KB 固定** (D23)、(b) trim = **池不足時の通知だけ** (D24)、(c) 起動予約 = **無し** (D25)。

- **R3 カーネル側が池から取るのは起動時・モジュール読み込み時・そして通常文脈のページ表だけ。** 実行中に要るもの (ドライバのバッファ等) は読み込み時に上限を確保しておく。`kmalloc` は固定の KHEAP (192KB) からで池を借りない (Codex 確認: KHEAP 外へ伸びる経路は無い)。
  - **R3-e ページ表の例外 (Codex 往復 6 P2)**: lease 窓 (PDE 960〜1015) は私有 PT を「要る分だけ」持つので、初めて lease を張る PDE には PT の物理ページが要る。R2 (i)(ii) の伸長でアプリ帯の新しい PDE に触るときも同じ。**契約**: (1) AS 生成時に **lease 窓の先頭 4MB の PT を 1 枚事前確保** (§4-3 の「PT 4〜12」の内側。全画面 lease (VRAM 0xA0000〜、BB ≤ 300KB) はこの 1 枚に収まる)。(2) それを超える PT は**通常文脈で池から 1 枚ずつ取る** (owner=その AS)。(3) **失敗時は操作全体を巻き戻す**: PT が取れなければ lease は張らない (部分写像を残さない)、伸長は上限を動かさない。**lease 台帳は AS ごとの固定配列** (本数の上限は U1 の 16KB の内側で決める) で実行時確保はしない。
  - ドライバの**利用時の割当** (`pcm_open` の `dma_pool_alloc`、`pcm_cs4231.c:525`) は池ではなく固定プールの内側 → R4。

- **R4 連続した物理 — 池からの予約は起動時、固定プール内部の割当は利用時でよい。** (Codex 往復 6 P3 で「予約」と「利用時の割当」を分けた)
  - BB は起動時 (§4-5 の識別 + 予約 + BB 確保の段、live AS = 0、D33 — probe より前) に池から連続確保 (§2-2)。**池からの新規の連続確保はこれとモジュール本体 (読み込み時) だけ** — 断片化で後から取れなくなるのを避ける。
  - DMA プール 64KB (§3-2) は固定の塊として起動時に予約済み。**プール内部の割当 (`dma_pool_alloc` → `dma_alloc(size, align, limit)`) は利用時 (`pcm_open`、82557 の open) の通常文脈でよい** — 池を触らないので R3 に反しない。顧客は PCM リングと 82557 CB/RFD の固定サイズ 2 種なので、最悪の並びで両方入ることを T1 の kselftest (64KB 境界の検査) に加える。PCM の確保時点は変えない。

- **R5 回収の検査 — 通常 AS の終了検査と永続資源を分ける。** (Codex 往復 6 P2)
  - 台帳の owner タグを 2 種に分ける: **AS owner** (アプリの ID。終了で `exec_reclaim_owned(id)` が全部回収) と **永続 owner** (kernel / boot / shlib / gshell / モジュール名。AS の終了経路は触らない)。
  - **(a) 通常アプリ**: 終了後、AS owner=その ID のページが 0 であることを確かめる (kselftest と `mem` の拡張 — owner ごとの使用量を永続 owner も含めて出す)。
  - **(b) 永続資源**: BB は owner=boot → gshell (永続) の移譲 1 回だけで、GUI 終了 → CUI → GUI 再起動でも保持して再利用する (§2-2)。シェル自身の終了経路 (`exec.c:1367` の `APP_ID_SHELL`、`res_owner 0` の回収) は永続 owner を回収しない。永続 owner の総量は R6 の予算検査 (設計値との一致) で見る — ゼロ検査の対象にしない。

- **R6 カーネルの成長。** カーネルが育つと KERNEL_SLACK が減る。8MB 機の予算の検査 (§4 の勘定と check) が自動で検出する。

- **R7 モジュールの寿命 — 読み込み失敗の巻き戻しと、取り外しの契約。** (Codex 往復 6 P3)
  - **読み込み**: ローダが池から code/data/bss を owner=モジュール名で取り、再配置し、init を呼ぶ。init が池から取るもの (MEMSYS5・代替スタック・KCG ROM のキャッシュ・ドライバのバッファ) も**同じ owner** で取る。
  - **読み込み失敗** (init が非 0、例: MEMSYS5 確保後に代替スタックの確保が失敗): ローダは **owner=モジュール名 の台帳上のページを全部回収**する — 部分初期化の巻き戻しを init の逆順コードに頼らず owner 単位の一括回収に任せる。ただし**台帳の外の状態 (IRQ 登録・DMA の起動・装置レジスタ) は init 自身が失敗を返す前に戻す**。失敗の後どうするかは**必須 / 省略可能の区分**で決まる (下)。T1 の受入「失敗時回収」はこの経路 (EARLY同梱は2026-10-18決定で対象外) を含む。
  - **同梱域1MiBとowner=bundleの移譲計画はユーザー決定2026-10-18で作らない** (§4-5)。POST_ROOTのowner付き直接読込・prefix/bodyの回収は T4〜T6b §2 (票 TASK_T4_T6_MODULES) に従う。
  - **必須 / 省略可能の区分と失敗時の方針** (Codex 往復 7 P2、D21 との整合): **必須モジュール** = **SQLite・FEP** (D21: ユーザー決定 2026-10-19、FD 起動は FEP なし・SQLite だけの SQLITE_ONLY。recover-settings の SQL 照合のため `db_*` を公開、IME は API 別 stub)。**省略可能** = PCM・FM+snd・LAN・KCG ROM (予備)・V86・Cirrus/WAB・ATAPI/iso9660 — 失敗は「未読み込み」と同じ stub で起動を続ける (装置が無い機と同じ状態、画面に 1 行)。**必須の失敗は通常起動として続けない**: root FS (FAT/IDE/ext2はcore、HostDrvは補助マウント) の失敗は従来どおり `root panic`。**SQLite / FEP の失敗は回復構成 (MINIMAL) へ移る** (**決定 D26**、ユーザー 2026-09-30) — 画面に失敗したモジュールと理由、「MINIMAL で起動」を表示し、`db_*` は `OS32_ERR_NOSYS` 系、FEP は API 別 stub (§5-6)。辞書が `stat` で NOTFOUND のときだけ SQLITE_ONLY とし、SQLite の失敗・辞書ありの FEP init 失敗・fep.mod 欠落は従来どおり MINIMAL。理由: `/boot/sqlite.mod` の破損でも HDD 機がシェルまで上がってユーザーが直せる (拒否 = panic だと直す手段が FD 起動だけになる)。**通常構成の受入 (§7) は「必須モジュールが全部読めた」ことを条件に数える** (MINIMAL に落ちた起動を合格に数えない、[V4])。
  - **取り外し**: **v3 では行わない** (D10「当面は静的」の延長。スプラッシュ (D18) はアプリなので exec の回収)。足すときの契約は **停止 (装置停止・IRQ 解除) → 参照解除 (エクスポート表を stub に戻し、利用者 0 を確認) → owner ごと回収** の順。それまでは kselftest で「モジュールの owner のページ数は読み込み後に増減しない」(R3 の検査) を見る。

#### 3-5-2. R1〜R5 の「通常文脈」

回収・確保・lease の付け外しを許す場所 = **カーネルが自分の状態 (台帳・owner・lease の順序) を中途に持っていない点**:

| 通常文脈 | どこ | 備考 |
|---|---|---|
| syscall の入口 / wrap の中 | `ring3_syscall_dispatch` (`exec.c:1440-1452`) と KAPI の wrap | IF=1 (`int80_stub` が sti 済み)。`ring3_abort_check` はここで畳んでよい |
| exec_run の復帰点 | longjmp の着地、IF=1 に戻した後 | R1 の (b) 回収はここ |
| WM のハンドラ | gshell の OP_WAIT からの `exec_kill(宛先)` | CPL=0 だが syscall の中 (`ring3_wm_depth`)、通常文脈 |
| 起動時・モジュール読み込み | `kernel.c` の初期化列 | live AS = 0 |

**通常文脈でないもの**: IRQ ハンドラ本体 (EOI まで)、割り込みフレームの上で走る `ring3_abort_check` (R1 の (a) 移譲だけ)、V86 の反射中。

#### 3-5-3. P6 (実行モデル) を見直すときに壊れるもの

R1〜R4 はプリエンプティブでない前提をそのまま約束にしたもので、**P6 を見直すときに一緒に見直す**。「見直す」の中身: **カーネル処理中 (KAPI の wrap 実行中・台帳更新中) の強制脱出や AS の切替を許すと次の 3 つが成立しなくなる** (Codex 往復 6 P3):

1. **台帳更新の非再入** — 池の bitmap と owner / lease 台帳は排他なしで更新している (R1 の前提)。途中で抜けると「bitmap は立っているが owner が無い」「owner はあるが PTE が無い」区間が残る。許すなら台帳の更新を割り込み禁止区間か錠で囲む。
2. **owner の安定** — 確保の宛先 `res_owner_get()` は「今の AS」で決まる暗黙の値。確保の途中で AS が切り替わると、取ったページが別の owner に付く。許すなら owner を確保の引数にする (暗黙の current をやめる)。
3. **lease / 回収の順序** — 「lease を全部外してから物理を返す」「shlib detach の後に PD を捨てる」「回収より先に親の文脈へ戻す」(`exec.c:1362`) は、1 本の通常文脈が最後まで走ることで守られている。許すなら回収を再入可能な状態機械にする。

つまりこの 3 つが R1〜R4 の前提そのもの。**R2〜R4 の「起動時・読み込み時に取る」方針はプリエンプションの有無から必然的には決まらない** (Codex) — P6 を見直しても先取りの方針は変えず、変えるのは 1〜3 の守り方だけ。

**P6 の票に載せる要件 (Codex X5、2026-09-30、ユーザー承認)** — 協調モデルは維持 (決定は変えない)。P6 は「番犬の方式」だけでなく、**停止対象・停止可能点・最大応答時間・FP 状態**を決める票にする:

1. **「固まった」の自動判定と、ユーザーによる強制停止 (CTRL+STOP) を別に定義する。** 今の暴走判定は最後にカーネルへ入った時刻を syscall ごとに更新する (`appslot.c:669`、`exec.c:1445`) ので、**軽い KAPI を無限に繰り返すアプリは暴走にならず**、**KAPI 内部の永久待ちは CPL=3 へ戻らないので R1 の移譲条件に入らない**。単にタイマを足しても両方は解けない。**アプリ側の停止は安全点で保証し、長い KAPI (期限待ち・PCM・I/O) には期限・取消の確認・巻き戻し可能点を持たせる**。カーネル自身の不具合で止まった場合までアプリ単位の安全な回収を保証する、とは書かない。
2. **KAPI の中では AS を切り替えない** (上の 1〜3 の前提)。**D24 の trim は「要求を記録して安全な配送点 (WM の配送、syscall の出口) で処理する」方式を第一候補**にする。同期で配送するなら、台帳の更新完了・owner の固定・再入禁止を満たす専用の境界が要る — **`ring3_wm_depth` をその代用にしない** (それは WM が渡すポインタを信頼側に置く印であって、KAPI の再入防止機構ではない `gui.c:25`)。反例: A の `mem_map` が台帳更新中に WM を回し、B の trim フックが `mem_unmap` へ再入して同じ台帳と current owner を途中状態で扱う (IRQ 起点でなくても起こる)。
3. **x87 の状態はアプリごとに初期化・保存・復元する** — プリエンプションの有無と無関係。起動時に x87 を初期化する (`kentry.asm:21`) が、`AppSlot` と park / resume の経路 (`appslot.h:102`、`ring3_entry.asm:105`) に x87 の保存欄が無い: A が丸めモードを変えて park → B が別の設定で計算 → A が resume、で環境が混ざる。**IRQ 文脈の合成器 (V3_PLAN_DRAFT U5 の Rust) はまず整数演算に限り、生成コードに x87 / SSE / MMX が無いことを検査する** (ユーザー決定 2026-09-30。Rust ターゲットの `-sse,-mmx` `i686-os32-none.json:14` だけでは x87 不使用を保証しない)。IRQ 専用の完全な退避復元を設計するのはその後。U5 の Rust 容認は維持。
4. **受入**: CPL=3 の無限ループ、KAPI 連打、期限待ち中、PCM 再生中、trim の配送中、FP 設定の異なる 2 アプリの切替 — のそれぞれで前景を止めて WM / シェルへ戻れ、池の空きが戻ること。最大応答時間は票に数字で書く。

#### 3-5-4. 断片化 (ユーザーの問い 2026-09-30: 「A が起動後に追加確保 → B を起動 → A に戻って追加確保 → B を閉じる」で断片化しないか)

1. **アプリのメモリは物理連続を要求しない — この例は問題にならない。** アプリ帯は私有写像 (D1・D11) なので、物理ページがばらばらでも A のアプリ帯の中では仮想が連続して見える (PTE が 1 枚ずつ指す)。B の終了で池へ戻ったページも 1 枚単位で誰にでも配れるので、**ページ単位の割り当てには外部断片化が起きない**。R2 の伸長・map/unmap も同じ (物理は 1 枚ずつ、仮想だけ連続)。仮想の側はアプリ帯 448 PDE = 約 1.75GB/AS (`MEM_APP_BAND_MAX_PDES` で 64 PDE = 256MB に絞っても) で RAM より広く、仮想の断片化は AS の寿命 (アプリの終了で PD ごと消える) を超えて残らない。**ただし仮想の外部断片化は 1 本の長寿命アプリの中では起こる** (Codex 往復 7 P3): 256MB 帯で「20MB を map → 直後に 4KB を map して保持 → 20MB を unmap」を 21〜29MB へ増やしながら繰り返すと、穴の合計は 245MB でも最大の穴は 29MB で、物理のピークが約 29MB でも次の 30MB の map は失敗する。**`mem_map` は物理の空きが足りても仮想の連続領域が足りなければ ENOMEM を返す** (R2 2. に明記)。軽くする方針 (T2 で決める): 大きな塊は帯の上側から下向き、小さな塊は下側から (混在を減らす)、アプリは大きな塊を再利用する (unmap → 同じ大きさを map し直さない)、帯の枚数は PT が使う分だけ (U9 の `struct addrspace` が許す範囲で) 広めに取る。
2. **物理連続が要るものの一覧と対処** (これだけが断片化の対象):

   | 何 | なぜ連続 | 対処 |
   |---|---|---|
   | BB (planar 128KB / PEGC 300KB) | gshell が CPL=0・恒等で `rep movs` | 起動時 (live AS = 0) に確保し gshell が永続 owner で保持 (R4・R5) |
   | DMA バッファ (PCM リング・82557 CB/RFD・FDC/ATAPI) | 装置が物理を見る、64KB 境界 | 固定 DMA プール 64KB (0x7F0000、§2-1) の内側 (R4)。低位の池から起動時に予約し、実行中は一般池から取らない |
   | V86 のゲスト空間 | 実アドレス | 低位の固定アリーナ 0x1000〜0x9FFFF (D13、T7a) |
   | **恒等写像に置くモジュール** (code/data/bss、MEMSYS5、代替スタック) | 池の恒等ページ = 仮想も物理も同じ番地なので、まとまりは物理連続でなければならない | **原則、起動時に読む** (§4-5 の順: root → 台帳 → BB → `exec_init` → `/boot` のPOST_ROOT部品 → 最初のアプリ)。**v3 のモジュール (SQLite・FEP・PCM・FM・LAN・KCG ROM・NP21/W 専用) はすべて最初のアプリより前に読み、取り外さない (R7)** ので断片化に遭わない。**後から読むモジュールを足すなら** KERNEL_SLACK か台帳の予約域 (連続を保証) から取り、取れなければ読み込みを拒否する (アプリのページを動かさない)。別案「多ページのモジュールをカーネル側の仮想窓で束ねる」は恒等写像を崩す (D20 の P2V/V2P の外) ので**未確認 (U23)** |
   | shlib の text / data 複製 | — | **不要**。ページ単位で各 AS の私有 PT に張る (§2-3 ③) |
   | アプリの PD / PT | — | 1 枚ずつ (4KB 整列だけ) |

3. **アプリの中の断片化** (ヒープの内部断片化) は**アプリのアロケータの領分** (newlib malloc / kheap)。R2 で大きな塊をヒープの外の別領域 (`mem_map`) にすることで、ヒープが大きな穴を抱えて縮められなくなる問題は軽くなる。
4. **順序を R4 に結びつける**: 起動時と読み込みの順は「台帳の初期化 → 連続が要るもの (BB・DMA プールの予約・モジュール本体) → 通常 (ページ単位の配布 = 最初のアプリ以後)」。**連続が要る確保は全部、最初のアプリより前に終える** — これが R4 の「池からの新規の連続確保は起動時・読み込み時だけ」の理由で、8MB 機でモジュールが入る根拠 (§4-3) はこの順序の上で成り立つ。

## 4. SQLite・FEP・モジュール・ブート順

### 4-1. T4 前の依存 (履歴)

- リンク: `build/os32.ld:60-93` が 0x200000 に配置、`kernel.mk:190-201` が `sqlite.bin` を VK32 に同梱。カーネル側の直接シンボル参照は `kapi/kapi_db.c` (19KB) と `kernel/ime/ime_dict.c` (`:5` に「KAPI 不使用」)。
- 大きさ: `sqlite3.o` text 367,146 + data 3,760 + bss 789、`os32_sqlite_vfs.o` bss 394,628 (MEMSYS5 384KB、`os32_sqlite_vfs.c:34-39`)、代替スタック 128KB。
- **再配置の実態** (`readelf -r`): 内部の `R_386_PC32` が大半 (sqlite3Vdbe* 1,123 件など) のほか、**外部関数への `R_386_PC32`** (`memset` 175、`memcpy` 171、`vfs_validate_sqlite` …) と **外部データへの `R_386_32`** (`tick_count` × 3、`os32_sqlite_vfs.o`) がある。絶対参照の一覧にベースを足すだけでは足りない (Codex P2-2)。
- `sqlite3_config(SQLITE_CONFIG_HEAP, ptr, size)` は任意ポインタ可 (`:633-635`)。

T4後はSQLiteをowner割当のPOST_ROOT部品に分離済み。FEPは案A (core固定＋typed facade)、MEMSYS5 512KiB・既定FEP予約192KiB・既定時APP+SYSTEM上限319,488B。予約上書きの方針は§4-6。現行実績とT5入口の再測定は T4〜T6b §0・§7-2 (票 TASK_T4_T6_MODULES) を参照する。

### 4-2. モジュール形式 (D12・D17)

| 段 | 内容 |
|---|---|
| ビルド | `ld -r` で 1 本にまとめず、**ベース 0 で最終リンク** (`-Ttext=0 --emit-relocs`、モジュール用 `.ld`)。`--emit-relocs` は**解決済みの内部 PC32 も出力する**ので、`mkmod.py` は (1) 参照先がモジュール内 (シンボルがモジュールのセクションに定義) の `R_386_PC32` は**位置独立なので検証して実行時表から除外**、(2) モジュール内への `R_386_32` は実行時表へ、(3) 参照先がモジュール外のもの (未解決) と (1)(2) 以外の種別は**拒否**、の規則で表を作る。外部関数はインポート用スタブ経由なので (1) に落ちる。**メモリサイズ = text+data+bss を整列込みで確定**し、ヘッダに `mem_size` と `bss_zero` 範囲を持つ (画像長 `raw_size` だけで隣を決めない) |
| 外部関数 | モジュールは外部関数を直接呼ばない。`tools/mkmod.py` が**インポート表 (名前の並び) とスタブ (`vfs_validate_sqlite: jmp [slot_n]`)** を生成してリンクに混ぜる。`memset` / `memcpy` も同じ (モジュール内に持つか、スタブ経由、U22)。カーネルのローダは slot にカーネル側の実番地を書く |
| 外部データ | **禁止**。`tick_count` は `ktime_ticks()` のアクセサに置き換える (`os32_sqlite_vfs.c` の 3 か所)。`mkmod.py` は外部データへの `R_386_32` を見つけたら**生成を拒否** |
| 再配置表 | `R_386_32` の位置一覧 (4B × 件数。SQLite は数千件 = 十数 KB、推測)。ローダはベースを加算。**表に無い種別が残っていたら拒否** |
| エクスポート表 | カーネルが呼ぶ入口 (`sqlite3_open_v2` … `db_mem_used` が使う `sqlite3_memory_used`)。`kapi_db.c` / `ime_dict.c` は `os32_sqlite_vfs.h` のマクロ層で表を引く |
| 置き場・メモリ | 池 (第一候補 KERNEL_SLACK)、CPL=0、supervisor。**MEMSYS5 512KB** (D27、全機種同じ。T4c-1 前の 384KB (`os32_sqlite_vfs.c`) と、8MB 機だけ 256KB に絞る案 (旧 U3) は不採用) とengine stack 32KiB + NP 1頁 (深さ100のhost実測24,388B、SQLITE_MAX_EXPR_DEPTH=100のまま、ユーザー決定2026-10-18) は**モジュール init が池から取り** `SQLITE_CONFIG_HEAP` へ。stack 上端は `sqlite_engine_stack_top` 変数。**FEP の取り分は読み込み時に優先確保、アプリの接続は「プール − FEP 分」で上限** (§4-6) |
| FD 起動 (SQLITE_ONLY、D21) / 実失敗 (MINIMAL、D26) | SQLITE_ONLY は `db_*` 公開・FEP は §5-6 の**API 別 stub**。MINIMAL は `db_open` が `OS32_ERR_NOSYS` 系の 1 値 |
| 池からの勘定 | module body + MEMSYS5 512KiB + engine stack 32KiB + NP 1頁、ロード時はprefixを加算。実占有は同一一式で記録 (T4〜T6b §7-2 (票 TASK_T4_T6_MODULES)) |

### 4-3. 8MB の勘定 (D9・D21)

構成: **コアだけの本体 (§4-4) + モジュール読み込み (FEP・KCG ROM・PCM・FM+snd)** + SQLite モジュール (**MEMSYS5 512KB**、D27) + OpenType (§5-4: フォント表とキャッシュは gshell はシェル帯、アプリは私有総量の内側)。**私有総量 2,048 には shlib data 複製 40 と既定スタック 256 を含める**。固定 = 5,120KB、一般池 = 3,072 − DMA予約64 = 3,008KB + KERNEL_SLACK (T3票 §2-3 と同じ控除)。**SQLite と FEP と KCG ROM fallback は読み込んだ構成** (D14・D21) が標準。

以下は討論時の見込み (T5の予算ではない) で、T3のcore内ledger backing増分を実測済みとは扱わない。page0 snapshotの4KiB化はT5c-3で実装済みで、増分 (+2,560B、ELFページ丸めを含む占有) はT5最終一式のmapに含まれる。page0の契約と観測は T7詳細 (票 TASK_T7_AND_FOLLOWUPS) を参照。

| 池から取るもの (KB) | PEGC | planar | 出典 / 注 |
|---|---:|---:|---|
| アプリの私有総量 (code+bss+sbrk+exec_heap+スタック+shlib data 複製) | 2,048 | 2,048 | D9 |
| shlib 共有 (text 104 + data 40 + 原本 40) | 184 | 184 | Codex 往復 2 ③ (現行実測、再ビルドで変わる) |
| アプリの PD + PT (帯 1 枚 + lease 窓 1 枚) | 16 | 16 | PD 4 + PT 4〜12 |
| 台帳の bitmap (2048 PFN、4KB) + workspace 1 ページ + **owner/lease 台帳 (推測 16KB、U1)** | 24 | 24 | `pgalloc.c:87`、`memory_boot.c:15` |
| バックバッファ (owner=boot → gshell) | 300 | 128 | `MEM_GFX_BB8_SIZE` / `MEM_GFX_BB_SIZE` |
| SQLite モジュール (code 375 + **MEMSYS5 512** + 代替スタック 128 + 再配置表 ≈ 16) | 1,031 | 1,031 | §4-2、D27 (384KB のときは 903) |
| モジュール: FEP 19 + 状態 3、KCG ROM 4、PCM 7、FM+snd 22、再配置表・ページ切り上げ ≈ 24 | 80 | 80 | §4-4 の `size` 群計、切り上げは推測 |
| KCG ROM fallback のキャッシュ (LRU 64KB、§5-5、D14) | 64 | 64 | Codex 往復 4 P3 で計上 |
| フォント (OpenType): gshell の表 100 + キャッシュ 80 は**シェル帯の内側**、アプリのは私有総量の内側 | 0 | 0 | §5-4 |
| Unicode 組表 28KB: カーネル `.rodata` (SLACK が減る側で計上) | 0 | 0 | §5-3 |
| **合計** | **3,747** | **3,575** | MEMSYS5 384KB のときは 3,619 / 3,447 |
| **余り: 池 3,008 + SLACK 2,118 (コアだけ、推測) = 5,126** | **+1,379** | **+1,551** | **PEGC 約 1.38MB (D27・DMA予約控除後)**。D21 の決定時の数字 +1,571 / +1,743 は MEMSYS5 384KB・DMA予約控除前のもの |
| 参考: SLACK を今の本体で見る (1,972 − 28 = 1,944 → 池 4,952) — この列は FEP 等が本体に残るので二重計上気味 | +1,205 | +1,377 | Codex P3 の旧算定 (384KB・DMA予約控除前は +1,397 / +1,569) |
| 参考: SLACK を返さない (池 3,008) | −739 | −567 | 返却は 8MB で必須 |
| 参考: KCG 形式のキャッシュを池に置く旧案 (292KB、ページ確保) | +1,087 | +1,259 | `.kcgfont` 廃止 (D14) で不採用 |
| 参考: MINIMAL (FEP + SQLite を読み込まない、英数のみ) | +2,432 | +2,604 | 回復用構成だけ (D21)。MEMSYS5 の量に依らない |

V86 (低位を直接使う) と GUI は同時に走らない (`OS32X_FLAG_CUI_ONLY`、`exec.c:1743-1747`)。**両方式とも 1MB 級の余裕が見込める**が、余りの確定値は T3 の実測 (`pgalloc_free_pages`) に置き換える。

MEMSYS5 を 384KB から 512KB へ (D27) 増やした分 (+128KB) は、この表の余りから引いた (DMA予約64KBも控除後: PEGC +1,507 → +1,379、planar +1,679 → +1,551)。8MB 機だけ 256KB に絞る案 (旧 U3) は「構成を増やさない」「384KB は game の同時接続で枯渇した経緯がある (`os32_sqlite_vfs.c:21-34`)」の 2 点で捨てた。

### 4-4. コアとモジュールの区分 (D17) — 大きさ

T4前の `build/kernel.mk` の C オブジェクトを `size` で群に分けた履歴値 (asm・`kapi/` 生成物・整列を含まないので群の合計 558KB と 583KB の差 ≈ 25KB がそれ):

| 群 | .o | text+data | bss | 計 | 行き先 |
|---|---|---:|---:|---:|---|
| **コア** (PIC・PIT・クロック判定・DMA・ページング・8251・IDE/HDD・区画表・ext2・console・RTC・シリアル・**FDC**・exec・VFS・gfx core・9801/PEGC バックエンド・kapi) | 95 | 196.0 | 163.7 (静的 PT 40 は固定の塊へ) | **359.7** | カーネル帯 |
| コア: kselftest | 1 | 20.9 | 2.4 | 23.3 | カーネル帯 |
| M: V86 モニタ | 8 | 18.8 | 8.4 | 27.2 | モジュール (CUI のときだけ) |
| M: FM + snd_engine | 2 | 7.0 | 14.7 | 21.7 | モジュール |
| M: PCM CS4231 | 2 | 6.5 | 0.1 | 6.6 | モジュール |
| M: LAN (NE2000 / LGY-98 / link) | 4 | 19.0 | 21.6 | 40.5 | モジュール |
| M: FEP | 4 | 15.3 | 3.2 | 18.5 | 案 A (静的 + 表経由、T4) → 案 B (モジュール、T5a)。**常に読み込む** (D21) |
| M: KCG + boot_font + boot_splash | 3 | 3.6 | 0.6 | 4.2 | KCG ROM は予備として残す (D14)、boot_font は `.kcgfont` 廃止で消滅、**スプラッシュはアプリへ** (D18) |
| M: FAT / iso9660 / ATAPI / loop / diskio | 6 | 34.6 | 3.5 | 38.1 | **FATはcore維持、ATAPI/iso9660はPOST_ROOT**。loop/diskioの共有依存はT5bでcore facadeか部品内包含に固定 (§4-5) |
| N: HostDrv / np2sysp + シームレスマウス / Cirrus + WAB | 6 | 12.9 | 4.9 | 17.9 | **HostDrv/np2sysp/mouseはcore維持** (検出前の専用I/O禁止)、Cirrus/WABのみ部品へ |
| (別枠) SQLite | 3 | 374.6 | 395.4 | 770.1 | §4-2 |

コアだけの本体 ≈ 383 + 25 − 40 (PT) + 28 (Unicode 組表) ≈ **≈ 396KB** (推測 ±10KB)。鎖の終端 ≈ 0x100000 + 396 + 428 = 824KB → **KERNEL_SLACK ≈ 2,944 − 824 ≈ 2,120KB** (§4-3 は 2,118 で計算)。

「静的 PT 40」と式の「−40」は旧10枚をBSSから除く当時の見積りを保持する。現11枚・予備込み26枚の枠は §2-1 の画像外固定帯に収まり、枠の増分をコアやSLACKから再度引かない。

### 4-5. ブート順とローダの区間表 (D18)

**承認済みのEARLY計画はユーザー決定2026-10-18で作らない。** VK32の複数entryの製品利用、bootinfo 212B新形式、U19 (PG/台帳をroot前へ)、同梱域1MiB/所有移譲と対応するローダASM・hsync_bootold新対応を取り消す。VK32の形式上限4 entryは既存のまま。T4後のcore 1本の像を全媒体で共用し、FATとHostDrvはcoreに残す。

1. ローダは現行の圧縮像を集積→CRC検査→coreへ展開する。集積上限は508KiBを維持する。T6b-1/2は凍結。圧縮像が508KiBの8割の406.4KiB (≈416kB) に近づいたら起票する。
2. coreのFAT/FDCまたはIDE/ext2でrootを成立させ、PG/台帳/DMAを準備する現行順を保つ。root後にUnicode → SQLite → settings close → FEP → SERVICES_READY。起動部品は `/boot` から読みPAIR必須でカーネルと対に配る。
3. ATAPI/iso9660はFD/HDD root上からPOST_ROOTで読み、cdinst・USER_READYより前に登録する。MINIMALでもCD読取を残す。登録後に `/cd0` 自動mountとloop/hd上ISOのiso9660試行も実行する。CDはインストール元だけでrootにせず、FEP/settings/不変RO SQLite許可を接続しない。
4. HostDrvはcoreの補助マウントを保ち、hsync bootが途中で止まっても `/host` は残る。gfxの識別glue/永久予約はcore、最初のAS前に共通PDEとBBを準備し、probe/enableはGUI境界。通常部品の登録 → splash (core) → rshell/SerialFS → shellの順は維持する。

T5c-0のFS/Device登録寿命・満杯時の明示失敗をCD切出し前へ置き、IRQ/tick/DMA brokerは必要な部品に限る。MODULE_RECORD_CAPはT5c-0で生成policyの許可ID数から一度に決め、満杯拒否を試験する。T6b-M (POST_ROOT圧縮) はT5完了時点で不要 (2026-10-19、FD空き2HD 84,992 B)。集積拡張の凍結と起票条件は上記のとおり。詳細は T4〜T6b §5・§7 (票 TASK_T4_T6_MODULES)。

**現行の区間表 (集積拡張は凍結、案5の配置契約を維持)**:

| 区間 | 用途 | 上限 | 寿命 |
|---|---|---|---|
| 0x010000–0x08EFFF | 現行ローダの集積 | 508KiB | 展開・CRC完了まで |
| 0x0009FFFC 以下 | ローダのstack・FAT buffer・bootinfo | — | boot consumer退去まで |
| 0x100000–0x3DFFFF | coreと常駐鎖の配置枠 | 2,944KiB | 実際の常駐終端/SLACKを同一mapで計測 |
| 0x500000–0x7EFFFF | 池 (集積移動・旧同梱予約は作らない) | — | 通常のowner割当 |
| [0x7F0000,0x800000) | DMA専用予約 | 64KiB | 常駐、一般池へ配らない |

T6b-MはT5完了時点で不要 (2026-10-19)。8MB/17MBは最終段、実機は台帳T4T7-RHへ。

### 4-6. SQLite の予算と FEP の取り分 (D27、ユーザー決定 2026-09-30)

**T4前の事実 (履歴)**: MEMSYS5 は `SQLITE_CONFIG_HEAP` で渡す**全接続共有の 1 ヒープ** (`os32_sqlite_vfs.c:34-39`、今 384KB。200KB のころ game の順次ロードで枯渇 `:21-33`)。接続の上限は `DB_MAX_CONNECTIONS` = 8 (`os32_kapi_shared.h:47`)、既定のページキャッシュは接続あたり 10 ページ (`SQLITE_DEFAULT_CACHE_SIZE`、`os32_sqlite_config.h:66`、page_size 1KB `:67`)。FEP 辞書が常駐した状態の使用量は実測 38,784B (`settings/DESIGN.md` §6、`cfg_bench`)。FEP は辞書の接続を SQLite 直呼びで 1 本持つ (`ime_dict.c`)。

T4で以下の量と取り分保証を接続済み。DICT_META前はsettings (`system/fep_mem_reserve_kb`) と既定192KiB、APP+SYSTEM上限319,488Bは既定時の値。予約は下げる向きの上書きも可、下限は実測の最大 (T4a-4の実IPADIC 101,376Bを切り上げた100KiB程度)。このコードの直しは別依頼 (wt/fepres)、辞書meta読取は後続。受入済みの計数ラッパを維持し、cache_sizeだけで保証しない。

| 項目 | 決定 |
|---|---|
| MEMSYS5 の量 | **512KB、全機種同じ** (§4-2、§4-3)。モジュール init が池から取る (R7、owner=sqlite) |
| FEP の取り分 | 起動時SQLite → settings close → FEP、既定192KiBを優先予約。settingsで引下げも可、下限未満は診断して丸める ([下限と根拠](../../KAPI_SPEC.md#db-api-v29-v31))。DICT_META前は1接続、meta読取は同票の段 |
| アプリの接続の上限 | T4の計数ラッパでAPP+SYSTEM上限 (既定319,488B、予約の増減に追従) を守り、FEP取り分を侵す割当はNULL。合成S/M/L・実辞書の観測は T4〜T6b §7-2 (票 TASK_T4_T6_MODULES) |
| 完全分離ではない | MEMSYS5 は 1 ヒープなので、**cache_size の制限は上限であって予約ではない** — アプリの接続の一時確保 (prepare・sort・一時表) で FEP の分が食われうる。SQLite はプロセスにヒープを 1 つしか持てないので FEP 専用の 2 つ目のヒープは作れない。**実装の段 (T4) で「アプリの接続が上限まで使った状態で FEP の 1 語変換が通る」を試験し**、足りなければ `sqlite3_soft_heap_limit64` か FEP 側の最小 cache の再確保で補う (§7 に受入を足した) |
| 辞書の入れ替え | `ime_switch_dict` (S/M/L、`ime.c:882-895`) で切り替える先の `mem_reserve_kb` が起動時の確保量を超えるときは、**その場で再確保せず「再起動で再確保」** (設定に保存して再起動を促す)。超えないときはそのまま切り替える |
| MINIMAL | SQLite を読まないので取り分も無い (D21・D26) |
| 同一 DB の重複接続 (排他 open の導入まで) | D29 は排他 open を TASK_DICT_META の後へ送る根拠に「同時実行しない」を使ったが、現行 SQLite の lock は no-op (`os32_sqlite_vfs.c:286`) で、協調でも **GUI アプリ A が transaction を開いたまま park → B が同じ DB を更新 → A が再開**、で transaction は重なる (Codex X7-4、到達可能性からの推論で破損の実測ではない)。**排他 open の導入まで同一 DB の重複接続をどう禁止するかを T4 で明記し、受入に親子だけでなく parked アプリ同士を足す** (§7)。D29 の決定 (lock 表は作らない、排他 open は DICT_META の後) は変えない |

### 4-7. モジュールローダの契約 (Codex X2、2026-09-30、ユーザー承認)

P2 は「shlib ローダの流用」ではなく、**形式検査・表生成の共通部を使った専用のモジュールローダ**として作る。現行 `shlib.c` は固定番地の読み込み・ヘッダ検査・BSS ゼロ化・ジャンプ表検査・AS ごとの data 複製で、**実行時の再配置器は持たない** (`shlib.c:74`、`mkshlib.py:6`)。T4の共通検証核を `/boot` のPOST_ROOT部品へ使う。EARLY同梱経路は2026-10-18決定で作らない (§4-5)。R7 (owner 単位の回収、装置状態は init が戻す) はそのまま。

| 項 | 契約 |
|---|---|
| 生成時とロード時の検証を分ける | `mkmod.py` の合格は、ディスクから読んだ画像が同じ内容である保証にはならない。**ロード時にも**: ヘッダ最小長、形式・ABI 世代の識別 (D35)、text / data / bss / 各表の範囲が `mem_size` の内側、整数オーバーフロー、**再配置の書込先 4 バイト全体が範囲内** (位置が `mem_size − 2` なら隣を壊す)、**重複・重なる再配置の拒否** (同じ位置が二度あればベースを二度足す)、import slot・export・init の参照が範囲内 — を検査する。現行 shlib の「加算した後に比較する」サイズ検査 (`shlib.c:147`) はそのまま雛形にしない |
| 信頼の範囲 | 署名なしで保証できるのは構造の妥当性だけで、**任意の CPL=0 コードの安全性は保証しない**。**信頼する配布物 (起動一覧と対の `/boot` 部品) からだけ読む**契約を明示し、チェックサムを実行権限の証明として扱わない |
| IRQ 登録と初期化状態の結び付け | `irq_register()` は登録直後に PIC のマスクを開く (`irq.c:45`) が、owner や handler の所属範囲は見ない (`irq_math.c:31`)。**IRQ 登録成功 → 残りの init に失敗 → コードを回収**、の順で登録だけ残ると次の割り込みが解放済みコードへ飛ぶ — 取り外しを実装しなくても**起動時の失敗だけで到達する**。既存 PCI 契約の **STARTING → RUNNING** (`pci_bind.h:15`) をモジュールにも適用し、登録時点で handler と引数を使用可能にする。**通常利用者への export 公開は init 成功後**に限る。init 失敗時はローダが (init 自身の戻しに加えて) owner=モジュール名の IRQ / tick callback の登録が残っていないことを確認してから回収へ進む (R7) |
| 「戻せた失敗」と「停止を証明できない失敗」 | R7 の一括回収へ進めるのは **IRQ・tick・登録済み callback・DMA からの参照が切れたとき**だけ。装置の停止が確認できない失敗は、既存の `PCI_PROBE_QUARANTINE` (`pci_bind.h:35`) と「DMA 停止を証明できないリングは返さない」(`pcm_cs4231.c:460`) と同じく、**必要資源を隔離保持するか起動を止める**。`irq_unregister()` だけでは tick 経由のアクセスは止まらない (`pcm_cs4231.c:744`)。省略可能モジュールの「未搭載 stub で継続」(R7) は**戻せた失敗にだけ**使う |
| 実行可能として公開する境界 | コピー・BSS 初期化・再配置・import 書込を終え、必要なアーキテクチャ処理 (命令キャッシュの整合、M0 §6 の「ロードしたコードへ飛ぶ経路」) を済ませてから init / callback を公開する順序にする。x86 でキャッシュ障害を確認した所見ではなく設計上の順序。ARM の実装は v3 の完了条件に入れない |
| 受入 (T4 / T5a / T5c) | 壊れた画像 (範囲外・重複の再配置、未知の形式版、範囲外の export / import) の拒否、各確保段階の失敗、IRQ 登録後の失敗、停止不能 — を注入し、**回収後に callback と装置からの参照が残らない**こと。Rust の合成器も同じ契約に載る (IRQ 内の確保・待ち・失敗処理の制約は言語と無関係) |

---

## 5. Unicode 表・フォント・FEP・バックバッファ

### 5-1. Unicode 表の利用者 (事実)

| 利用者 | 経路 | 出典 |
|---|---|---|
| 読み込み | `/sys/unicode.bin` (131,072B) を物理 0x4A000 へ | `kernel.c:604-618` |
| 実体 | `lib/utf8.c:32` が直接索引、4 点照合 `:65-75` | |
| TVRAM コンソール | `console.c:327,420` (TVRAM は JIS) | |
| FEP の TVRAM 描画 | `ime_render_tvram.c:40` | |
| GUI 文字 | `gfx_kcg.c:98` → KAPI `kcg_read_kanji`、`lconsole.c:234`、libos32gui `draw.rs:568` | |
| KCG (ROM / キャッシュ) | 字形の索引が JIS | `kcg.c:127-` |
| アプリ | 0x4A000 を USER で直読 (`exec.c:1944-1947`) | `game/app/main.c:183-205` |
| kcg.c の LZ4 一時バッファ | 同じ番地を流用 | `kcg.c:207-216` |

### 5-2. 今のフォントキャッシュ (事実)

295,940B (`kcg.c:47-50`) を `/sys/font/default.kcgfont` (188,110B、`gen_font16.py` が IPAex から焼いた 16px 1bpp) から起動時に全字展開。**アプリの字形取得は KAPI 1 字 1 トラップ** (`gfx_kcg.c:31,50`)。ユーザ側で 0x1000 を直読する利用者は grep で見つからない (U12)。

### 5-3. Unicode 表 — 表は要るが 128KB は要らない

`lib/unicode_jis_table.h` に **7,063 組 (u16,u16) ソート済み 28,252B** が既にあり (`:2`)、`unicode.bin` はその展開。→ **カーネル `.rodata` + 二分探索**。`/sys/unicode.bin`・ready 契機・4 点照合・LZ4 流用・CLAUDE.md §4-11 の罠が消える。アプリ側は KAPI 1 本 (`unicode_to_jis`、[ABI] 追記) か shlib に置く (T7a で決定)。**KCG を予備に落としても表は消えない** (TVRAM コンソールと FEP の TVRAM 描画が JIS)。SLACK が 28KB 減るのは §4-3 に計上済み。

### 5-4. フォント — OpenType (D14: `.kcgfont` 廃止)

材料: `font_test` (ttf-parser 0.21 + ab_glyph_rasterizer、107KB) はファイル全体を `Face::parse` に渡し、ttf-parser は `glyf` のスライスを保持する (`lib.rs:255,263`) → **`lseek` 置換だけでは動かない**。サブセット TTF: 7,144 グリフ、`glyf` 3,231,617B (平均 452B、**最大 1,076B、複合 0**、Codex 実測)、`loca` 28,580B、`cmap` 40,496B、`hmtx` 28,572B。

> **注記 (ユーザー決定 2026-09-30)**: 上の数字は JIS X 0208 サブセット (`ipaexg_subset.ttf`、3.2MB) の実測で、**サブセット化は廃止した**。**日本語 OpenType はリポジトリに含めない** — ビルド時に `tools/fetch_fonts.py` が IPA の公式配布から**同意つきでダウンロード**する (同日追記: v3 の OpenType 層はそれを配布物に入れる — 同意した人がビルドした物。移植先の欧文フォントは T7b)。**CUI は内蔵フォント (KCG ROM) だけで描く**。内蔵フォントの無い移植先の GUI 基本フォントは**寛容ライセンスの欧文 OpenType** (候補: Go fonts = 3-clause BSD、DejaVu = Bitstream Vera License。選定は T7b)。参考: 無改変の原本 `ipaexg.ttf` (6,099,900B) は 12,239 グリフ、`glyf` 5,593,490B (平均 457B、最大 1,224B、複合 0)、`loca` 48,960B、`cmap` 245,775B、`hmtx` 48,914B (fontTools 実測 2026-09-30) — 作業域の上限は同梱する欧文フォントで T7b が測り直す。

| 項目 | 設計 |
|---|---|
| ストリーミング読み出し層 (**実装項目**) | **旧サブセット試作の見積**: 表 `cmap` `loca` `hmtx` `head` `hhea` `maxp` ≈ 100KB。原本にこの全表常駐見積を適用しない。`glyf` は字形ごとに `sys_lseek` + `read` (loca から offset/length)。ttf-parser には**字形 1 つ分のスライス**を `glyf` として渡す薄い層を書く (ttf-parser の `Face` 全体を使わず `glyf::Table` 相当を自前で組む、推測: 数百行)。作業域の上限は T7詳細 §2-2・§3 (票 TASK_T7_AND_FOLLOWUPS) のa1③で字形corpusの最大値を実測して決め、a3〜a5は実測最大以上、超過は代替字形とする |
| ラスタライザとキャッシュの所有者 | **v3 の最初は私有**: libos32gui (shlib、text 共有) にラスタライザを置き、**キャッシュはアプリの shlib data / ヒープに私有** (私有総量の内側、16px 1bpp 2,048 字 × 40B = 80KB)。**gshell は libos32gfx を静的リンクしている** (`gshell/Cargo.toml:12`) ので、WM も同じ Rust クレートを静的に持ち、**シェル帯の内側に**私有で持つ (表100KB+キャッシュ80KBは旧サブセット見積。原本の予算は T7詳細 §2 (票 TASK_T7_AND_FOLLOWUPS) の読込方式とT3固定分割で再検証、U15)。CPL=3 の shlib から supervisor の共有キャッシュには書けないので、**共有キャッシュ (gshell 所有、RO lease、欠けた字形は GUI op で WM に頼む) は後の最適化** (U21) |
| 予算 | 8MB: 16px 1bpp 64〜80KB/プロセス。16MB 以上: 256KB (2 サイズ or 2bpp) |
| 判定 | 1x の見た目 (罠 [gen_font16「落とし穴」](../../design/tools/gen_font16.md#落とし穴))、ラスタ時間 (U4: P100 で 1 字 0.2〜1ms、386 は 10 倍以上 — 推測)。cold の 1 画面 1,000 字 = 0.2〜1 秒 |
| `.kcgfont` | **廃止** (D14)。`gen_font16.py` / `boot_font.c` / `kcg_load_font` KAPI (スロットは残し NOSYS) は消える |
| **KCG ROM fallback (予備、D14 で決定)** | **残す (モジュール 4KB)** — フォントファイルが読めない構成 (FD 起動・`/sys` 破損) でも GUI の文字が出る唯一の手段で、コストは 4KB と JIS 表 (どのみち残る) と読み出しキャッシュ 64KB (§4-3 に計上) |

### 5-5. 低位 640KB の解放 (D13)

| 今 | v3 |
|---|---|
| フォントキャッシュ 292KB (0x1000) | 消滅 (OpenType は私有)。KCG ROM fallback の読み出しキャッシュは**モジュールが池から取る** (64KiBは§4-3の計上値、受入ではhit率を記録。別案 = キャッシュを持たず毎回 ROM から 32B 読む: I/O 34 本/字 (`kcg.c:147-165`) で遅いが 0KB、推測) |
| Unicode 表 128KB (0x4A000) | カーネル `.rodata` 28KB |
| GFX BB (9801、128KB、0x6A000) | 池へ (owner=boot → gshell、§2-2) |
| 空き 88KB (0x90000 mailbox) | mailbox は残す |

残るのは bootinfo と mailbox → **V86 は低位を直接使える** (`v86_mem.c:44` の 636KB バッキングの撤去は T7a で判断、U7)。

### 5-6. FEP (D21: 常に読み込む)

T4前の事実 (履歴): カーネル静的 (`kernel.mk:31`、`kernel.c:624`)、18.5KB、辞書 5.5MB はディスク、MEMSYS5 取り分 38KB (`DESIGN.md:166`)、SQLite を直接呼ぶ唯一の利用者 (`ime_dict.c:5`)。gshell は `ime_is_active() != 0` を「有効」と読み (`fep.rs:326`)、`ime_feed_key` の負値を「消費」と読む (`fep.rs:388-391`、`ime.c:751-758`)。

| 問い | 決定 / 案 |
|---|---|
| モジュール化 | **A**: core固定＋SQLite typed facade (T4で接続済み)。**B**: `/boot/fep.mod` (SQLite に依存、T5a)。A → B の順 |
| 依存 | FEP → SQLite (辞書)、→ 描画 (TVRAM は JIS 表、GUI は gshell の表)、→ キーボード (KAPI 経由、ISR 境界なし、推測) |
| **未搭載時の stub (API 別)** — SQLITE_ONLY・MINIMAL で効く | `ime_is_active` = 0、`ime_get_mode` = 0、`ime_set_mode` / `ime_toggle` / `ime_set_render` = 無操作、`ime_switch_dict` = `OS32_ERR_NOSYS`、`ime_feed_key(k)` = **素通し (無入力の負値もそのまま返す、T4c-2の実装契約を保持)**、`ime_getkey` / `ime_getchar` = 生のキー入力に落とす (ブロッキング)、**`ime_trygetkey` = `kbd_trygetkey()` の生キー (非ブロッキング、無ければ −1)、`ime_trygetchar` = その文字** (CUI エディタの `vz_kbhit` が `ime_trygetkey` を回している `apps/edit/sys_keyboard.c:27`、`ime.c:851`)、`ime_user_*` = `OS32_ERR_NOSYS`。スロット順は維持 |
| 読み込まない構成 | **決定 (D21)**: 通常起動は SQLite と FEP を読み込む。FD 起動は **SQLITE_ONLY (SQLite 公開・FEP stub)**、実失敗は **MINIMAL (D26)**。標準 8MB の受入は FEP 込み。**受入に「MINIMAL で英数の入力・編集 (gshell のテキストボックスと CUI エディタ)」を追加**。読み込み失敗は MINIMAL へ (D26) |
| SQLite の取り分 | **起動時に優先確保、アプリの接続は「プール − FEP 分」で上限、超える辞書への入れ替えは再起動で再確保** (D27、§4-6)。量は辞書のメタ情報 `mem_reserve_kb` + settings |
| 辞書のメタ情報・学習データ | **辞書のメタ情報 (形式の版・dict_id・license 等) と、学習データの別ファイル化は採用 (D28)。着手は v3 の後の方** — 票 TASK_DICT_META。それまで FEP は今の `fep.db` (メタ無し、学習表 `dict_user` 同居) のまま |
| 8MB への影響 | FEP 22KB、SQLite 込み 1,053KB (§4-3、MEMSYS5 512KB) |

### 5-7. バックバッファの持ち主とサーフェス層 (D19)

**事実**: 9801 = 主記憶 BB 128KB + CPU 転送 + ページフリップ (`gfx_vram.c:206-232`)。PEGC = 主記憶 BB 300KB + CPU が F00000h の窓へコピー (`backend_pegc.c:916-955`)、エンジン無し、VRAM 512KB で 480 ラインは 1 面 (`02_memory.md:51-53`)、**A8000h のバンク窓もある** (`backend_pegc.c:5-7`)。Cirrus = カード VRAM の非表示面 + エンジン BLT (`backend_cirrus.c:436-453`)。exec が BB (`exec.c:1955-1959`) と VRAM (`:1932`) を全アプリに USER で張る。WM の読み戻しはカーソルの下地だけ (`cursor.rs:90`、BB から)。ドラッグ枠は BB に描いて再合成で消す (`chrome.rs:348-352`)。VRAM は読まない設計 (gui/DESIGN §8)。

**(A) PEGC で BB を持たない案** — WM には不採用: G4 と R3 に反し、カーソル下地が VRAM 読み戻しになり、消去がちらつく。画面外 212KB はエンジンが無いので VRAM→VRAM が主記憶→VRAM より必ず遅い (推測、DESIGN §8 から)。8bpp 400 ライン (256,000B × 2 面) のフリップだけ価値があり、それは**全画面 lease (P9)** の話 → **PEGC 直描きは全画面 lease に限る** (D19)。Cirrus は「BB が VRAM の中」なので、揃えるのはサーフェス層 (置き場をバックエンドが決める)。planar の BB は池へ。

**(B) 持ち主** — **決定は (b)** (v3 の最初)。(c) はサーフェス層の票で。

| 方式 | BB | 置き場 | PEGC / planar / Cirrus | 8MB | 得失 |
|---|---|---|---|---|---|
| (a) カーネル (今) | 要 | 池、全 AS に共有 USER | 300 / 128 / 0 | §4-3 | 共有 PT の USER が残る (P1-1 の反例) — 不採用 |
| **(b) gshell** (決定) | 要 | ブート時に台帳から連続確保 → gshell へ移譲 (§2-2)。アプリへは lease 窓に別名写像 | 300 / 128 / 0 | §4-3 と同じ | exec の特例が消える。present は gshell (CPL=0) が窓へ直接、Cirrus は BLT 呼び出し。**v1 の描画モデル (R1〜R3) を変えない** |
| (c) アプリ私有サーフェス + WM 合成 | 要 (WM) + アプリ面 | アプリ面は私有総量の内側、WM の BB は (b) | 300+面 / 128+面 / 0+面 | 池 ±0、2MB の実効 −120〜300 | G4 が構造で成り、アプリに lease が要らない。Paint ごとに WM のコピー 1 回 (U16)。**サーフェス層の票で** |
| (c') (c) + WM が VRAM へ直接合成 | 不要 | — | 0 / 0 / 0 | −300 / −128 | 再合成の途中が見える (U18)。planar は不可 (4 プレーン変換が VRAM 直で 2 倍)。PEGC のみ |
| 全画面アプリ (P9) | 不要 | 表示面 / フリップ面を lease | 0 | 0 | `fullscreen.rs` の経路が既にある |

**(C) DirectDraw 的な層** — 既存の `GfxBackend` + 能力ビット (`GFX_CAP_*`、`os32_kapi_shared.h:275-277`) + libos32gfx がほぼ対応。足りないのは**台帳の SURFACE 種別と lease 契約 (§2-2)**。カーネルの最小限 = モード設定 / probe / enter / leave、窓の写像 (supervisor+PCD)、present / flip / VSYNC、能力表、HW エンジンの薄い口、**lease**。外へ出すもの = BB の所有 (gshell)、描画 (libos32gfx)、合成・カーソル・ドラッグ枠・FEP 窓 (gshell)。カーネル予算への効果は小 (gfx/ 28KB の一部)、効果は構造。**音 (PCM リング = D5 の `dma_alloc` で済む) と入力は P8、Video HAL / VESA2 的 / SDL は P9 (`docs/DESIGN_APP_FIRST.md:134-160`) — 別の柱 (D19)。**

---

## 6. 票の分割と順序 (T0〜T7)

| 票 | 内容 | 受入の要点 |
|---|---|---|
| **T0 C11** | **受入完了 (2026-09-30)**。現行規約は [CONSTRAINTS [C1]](../../CONSTRAINTS.md#c1-c11-gnu11-を内部実装の基準とする)。経緯: `docs/archive/v3/TASK_C11_MIGRATION.md` | 受入結果の記録も同じアーカイブ |
| **T1 台帳** (設計票 TASK_T1_LEDGER (アーカイブ: `docs/archive/v3/TASK_T1_LEDGER.md`)) | 物理地図 + 所有権台帳 + **SURFACE / lease の型**、池を `MEM_POOL_BASE` から model 経路で全 RAM 量に (legacy 撤去)、owner タグ、`dma_alloc`、**集積域の予約規則** (同梱計画は2026-10-18に取消)、`sys_reserve_top` 撤去、BB のブート時確保と移譲、**P2V / V2P の導入と物理ポインタ直接参照の監査 (§3-4、D20) + `check_constraints.py` の検査**、**§3-5 の台帳側: owner を AS / 永続の 2 種に (R5)、割り込み中の確保・解放を数える検査 (R1、T2 で panic に)、モジュール owner の一括回収 (R7)、DMA プール内の最悪の並び (R4)**、**DEVICE_RESERVATION の核 (`pgalloc_device_reserve` / `sys_device_reserve_core`) を台帳の MMIO 登録に載せ直す (D33: 複数 span の一括 commit・永久保持・owner を仕様として残す、`test_device_reservation.py` 流用)、Cirrus の写像 (`paging_map_phys`) を probe の前へ (識別 → 予約 → 写像 → probe の順、D33)**、**MMIO 登録の形 (Codex X4、§8-4)**: 生の `{base, size}` を予約権限にせず**検証済み資源レコード** (BDF・vendor/device/revision・BAR 番号・生値・種別・**確定した decode 幅とその根拠**・boot 世代) を台帳に持ち、glue はその参照を渡す (owner と要求集合の整合は台帳が再検査)。**予約範囲 (装置が応答する decode aperture 全体)・写像範囲 (確認済みの必要部分)・面範囲 (USER lease する面) を別に持つ**。enable が開く銀行窓・別名窓も同じ予約集合に。**全 span を検査してから一括 commit** (PFN 半開区間で境界・丸め・4GiB 終端を検査、RAM・固定用途・allocated・他 owner・既存装置資源と照合、管理上限外も完全な範囲を台帳に残し bitmap 操作は管理範囲との交差だけ、失敗時は出力も含め不変)。**永久予約 (device owner = kernel 寿命の安定 ID) とモジュール owner の RAM 回収を分離** — R7 の回収で MMIO 予約や復帰フックが依存する写像・コード・データを消さない (R7 と D33 を単一の無条件 free にしない)。**BB は識別で決めた backend の量を probe の前に確保** (§2-2、X7-1) | kselftest: 予約・割当・解放・失敗時回収 (モジュール init の途中失敗を含む)、64KB 境界 (PCM リング + 82557 の同居)、**8MB/17MB/64MB のすべてでモデル経路 (legacy `pgalloc_init` の fallback を撤去、D32)**、高位 RAM の登録源は `memory_boot_detect` (0594h + 書き込み検証) だけ、MMIO 登録の一括 commit と失敗時の全不変 (流用試験)、**MMIO 登録 (X4): 第二 span の衝突、台帳満杯、同 owner の部分一致の拒否、丸めによる衝突、map / probe 失敗後の永久保持、モジュール回収後の予約保持**、P2V 検査 0 件 (アプリ帯・lease 窓の番地に `V2P` を当てた箇所も 0、§3-4)、割り込み中の台帳操作の件数を報告 |
| **T2 アプリ帯 + lease 窓 (票 TASK_T2_APPBAND)** | **設計段で lease 契約 (§2-2) を先に決める** → 0x80000000 へ、lease 窓 0xF0000000、定数分離、claim / DEVICE_FLOOR / `--cpl0` 撤去、`exec.c:1932-1959` の共有 USER 写像撤去 (SHM・トランポリン以外)、`paging.c:796` の共有 PT 経路撤去、shlib を池 + AS ごと写像、既定 heap、**スタックを可変 (OS32X ヘッダ)**、検査 3 段 (§2-3 ⑥)、app.ld / shlib.ld / mkshlib / stub.rs、全再ビルド・旧形式拒否、**BB を gshell 所有 + lease に (b)**、**§3-5 の exec 側: 強制脱出を移譲 / 回収の 2 段に (R1)、伸長の KAPI は `mem_map` / `mem_unmap` の 2 つだけ (libc の `_sbrk` をヒープ末尾に続けて map する形へ、閾値 64KB、池不足時の trim 通知、起動予約なし — R2、D23〜D25)、lease 窓の PT 1 枚の事前確保と失敗時の巻き戻し (R3-e)**、**FEP_BOUNDARY B1 (D31): `ring3_ptr_ok` の帯判定を新しい帯で書き直す差分に「NUL まで 1 バイトずつ検証する bounded copy」を含める (`db_user_str_copy` を `exec/` へ移して共通化、`start, start+len)` の overflow 検査)**、**lease の API (Codex X3、§2-2)**: 記述子は SURFACE 台帳への参照、lease 結果の仮想番地は別に返す (`gfx_get_framebuffer` の返す番地を AS ごとに)、キャッシュ属性は台帳から、共有 PT を書く要求の拒否、ページ整列の占有と解除順、planar のカーネル側プレーンポインタの更新。全再ビルド・旧形式拒否の**世代の識別は D35** (旧新混在試験は P7 の受入と共有) | CPL=3 起動・終了・fault・複数 AS、旧バイナリ拒否、**未終端・ページ跨ぎの user 文字列を渡した KAPI は失敗 (SQLite 進入中の #PF にならない)**、**lease を 2 AS に貸して互いに見えない** (§2-2 の定義)、**lease の回帰 (X3、§2-3 ⑥ (d)): 3 バックエンドで描画・present、lease の物理対応と alias のキャッシュ属性の一致、無関係な AS の権限・物理不変、PT / 台帳不足の全体巻き戻し、片方だけの revoke、終了時回収、再 init**、通常 GUI アプリが VRAM を読み書きすると kill、**CUI の無限ループ中の CTRL+STOP と PCM 再生中の CTRL+STOP で池の空きが戻る (R1)**、伸長 → unmap → 終了で owner のページ 0 (R2・R5) |
| **T3 カーネル帯 (票 TASK_T3_LAYOUT)** | 3MB + 固定の塊 + KERNEL_SLACK + シェル 0x400000 (1 箱) + DMA 整列 + 固定PT周辺の再検証 (画像外化はT2a′で済み、T2票§1-3) + Unicode 組表を `.rodata` へ (T7a から前倒し可)。SQLite は本体の直後に連結 | 地図検査、8MB の予算検査、`pgalloc_free_pages` の実測で §4-3 を更新 |
| **T4 SQLite 分離 (票 TASK_T4_T6_MODULES)** | §4-2 (ベース 0 リンク + emit-relocs、インポートスタブ、外部データ禁止、未対応再配置の拒否)、**MEMSYS5 512KB** / 代替スタックを池へ、`kapi_db` / `ime_dict` を表経由 (FEP 案 A)、MINIMAL での `db_*`、**FEP の取り分の優先確保と `db_open` の上限 (§4-6、`mem_reserve_kb` は既定値 + settings だけ。辞書のメタ情報の読み取りは TASK_DICT_META)**、読み込み失敗で MINIMAL へ (D26)、**F2 の残り (D30): `kapi_db` / `ime_dict` の open を `os32_sqlite_group_open` 経由に (RESIDENT group 2 本)、F2d の隔離経路 (`exec_cleanup_owned_resources`、quarantine の到達)、default VFS の未所属 open の fail-closed**、**F3a + F3c の VFS 側 (D29): I/O の rc を捨てない、`SQLITE_IOERR_TRUNCATE` / `SQLITE_IOERR_FSYNC`、`pOutFlags`、RO 接続の write 拒否**、**FEP_BOUNDARY B3 / B4 (D31): 旧 `db_exec` / `db_prepare` の checked copy (1024B 超は失敗、旧 stmt の finalize より前に SQL を全コピー)、エクスポート表のラッパに `enter` / `leave` (= 全 outer 呼び出しの台帳)、SQLite 進入中の例外は app-kill でなく kernel 異常 (`isr_handlers.c` の判定順)**、**ローダの契約 (§4-7、Codex X2)**: ロード時検証 (範囲・重複再配置・世代)、信頼する配布物だけ、公開の境界 (init 成功後に export)、**排他 open (D29) の導入まで同一 DB の重複接続をどう禁止するかを明記 (§4-6、X7-4)** | `db_*` 全 KAPI、FEP 変換、`db_mem_used` の戻り、MINIMAL で起動、**アプリの接続が上限まで使った状態で FEP の 1 語変換が通る**、**F2 の T01 / T02 / T07 / T12 (親の接続の生存、後発 journal の所属、close 失敗の隔離、子の実行中の FEP 学習)、SQL 1025B の `db_exec` が失敗、truncate が `SQLITE_IOERR_TRUNCATE`、RO 接続の write が拒否**、**壊れたモジュール画像 (範囲外・重複の再配置、未知の形式版) の拒否と init の各段階の失敗注入で参照が残らない (X2)**、**parked アプリ同士が同じ DB を開く経路の扱い (X7-4)** |
| **T5-0 着手前受入** | 0a: T4一式の基準化・db fixture短縮・128KiB engine stack計測・IMEDUP-1ゲスト確認。0b: KSTK-DF | 実guardで診断→停止を確認。engine stack 32KiB + NP 1頁 (深さ100のhost実測24,388Bが収まる、SQLITE_MAX_EXPR_DEPTH=100のまま、ユーザー決定2026-10-18) |
| **T5a FEP** | 案 B (`/boot/fep.mod`、PAIR必須・カーネルと対で配布)、**API 別 stub**、**F2c (D30): FEP の接続 2 本 (辞書 RO + 学習 RW、票 TASK_DICT_META 前は辞書 1 本) を起動時 (live AS = 0) に RESIDENT group で開く、T4で撤去済みの `dict_fd_protect` を戻さず、close 失敗を隠さない reopen 拒否**、**FEP_BOUNDARY B2 (D31): `ime_user_list / delete / export` の facade を bounded copy + kernel staging → finalize → copyout に (不正 kanji で全候補削除に拡大しない、不正 path で truncate しない、上限表 §3)** | FEP 有り / MINIMAL の両方で英数入力・編集、FEP で 1 語変換、**子アプリの実行中に FEP が学習 (journal を開く) して子の終了で FEP の FD が閉じない**、**不正ポインタ・未終端の `ime_user_*` は失敗して SQLite に届かない**。T5a-3でT4B7-GUI・GUIRUNKEY・IMECAND/IMEIND・終了中STOPを回帰 |
| **T5b POST_ROOTのCD・FD回復** | FAT/HostDrvはcore、EARLYは作らない。T5b-4のFD回帰 → T5c-0の登録核/record容量 → T5b-5のATAPI/iso9660 | 全媒体同一像、書込み禁止FDとHDD起動、MINIMALでもCD読取/cdinst。/cd0とloop/hd上ISOの試行を登録後に実行。CD rootと不変RO SQLite接続は対象外 |
| **T5c その他のモジュール** | KCG → FM+snd → PCM → V86 → LAN → Cirrus/WAB → manifest一覧の統合 (splashはcore)。HostDrv/np2sysp/mouseの分離段は削除。必要なbrokerは各切出し前へ | IRQ/tick/callback/DMAの停止/隔離と永久予約を維持。FD (MINIMAL含む) でlan.modを読みFDRECOV-1回帰1本。KCGのCODE復帰口・失効口はT7a-2cで実装、V86必須復帰口とboot原本はcoreに済み。GUI=0識別/予約のみ、splash (core) → rshell/SerialFS → shell |
| **T6b 部品圧縮 / 集積拡張は凍結** | T6b-M: T5完了時点で不要 (2026-10-19)。T6b-1/2は凍結。圧縮像が508KiBの8割の406.4KiB (≈416kB) に近づいたら起票する | FD純節減と読込/展開時間・peak。途中は64MB、容量別/実機は既決の最終段/台帳へ |
| **T7a 低位解放 (票 TASK_T7_AND_FOLLOWUPS)** | BB (planar) を池へ、V86 の低位直接使用、フォントキャッシュ (0x1000) の撤去、`.kcgfont` の撤去 | V86 起動 (CUI)、GUI と交互 |
| **T7b OpenType** | ストリーミング読み出し層、libos32gui + gshell のラスタライザ、私有キャッシュ、KCG ROM fallback (予備) | 1x の見た目、cold/warm の描画時間 (D15) |

T3以降の実装分割・失敗処理・測定ゲートは T3詳細 (票 TASK_T3_LAYOUT)、T4〜T6b詳細 (票 TASK_T4_T6_MODULES)、T7と後半接続 (票 TASK_T7_AND_FOLLOWUPS) (受入完了・実機確認待ち) を参照。上の行は範囲、各詳細票は実装契約を持つ。

旧本文 (§11-2) の B1〜B7・B9 は T2/T3 で閉じ、**B8の同梱は取消、集積拡張T6b-1/2は凍結 (508KiB維持)**。順序: T0 → T1 → T2 → T3 → T4 → T5-0 → T5a → T5b (T5c-0前倒し) → T5c → T7a → T7b。T6b-MはT5完了時点で不要 (2026-10-19) (T7a の Unicode 組表だけ T3 へ前倒し可)。V3_PLAN_DRAFT §3 の P1 (この票) → P2 (モジュール = T4〜T5c) → P4 (デバイス窓の資源割当 = T1 の台帳の上) の順と一致する。

---

> 2026-10-14 ユーザー決定: 搭載メモリ量ごとの確認は v3 の最終段にまとめる (DEFERRED_TESTS の関門「v3 の最終段」)。それまでのゲスト受入は 64MB の 1 構成。以下の構成一覧は最終段用として残す。

## 7. 受入条件

| 構成 | 条件 |
|---|---|
| **NP21/W 8MB × 9801 planar / × PEGC** | 起動 kselftest 0 fail、**必須モジュール (SQLite・FEP) が全部読めていること (MINIMAL に落ちた起動は不合格、R7)**、地図検査 3 段 0 件、gshell 起動、**私有総量 2MB の試験アプリ 3 種** (内訳: (i) code 1,500KB + shlib data 40KB + スタック 256KB + ヒープ 252KB = 2,048KB、(ii) スタック 512KB (可変) + code/bss 64KB + shlib data 40KB + ヒープ 1,432KB = 2,048KB、(iii) code 200KB + shlib data 40KB + スタック 256KB + exec_heap 1,552KB = 2,048KB) の起動・描画・終了 ×20 で池の空きが戻る、FEP で 1 語変換、**MINIMAL で英数の入力・編集 (gshell のテキストボックスと CUI エディタ `edit` の両方)**、fault_kill 復帰、**CUI の無限ループ中の CTRL+STOP で回収され池の空きが戻る (R1)**、**伸長 (R2) で池を使い切っても gshell が生きて、前景を閉じると池が戻り次のアプリを起動できる (D25: 起動予約なし)**、**池不足時の trim 通知 (D24) で裏の GUI アプリがヒープ末尾を返し、前景の `mem_map` が通る**、**アプリの接続が `db_open` の上限まで使った状態で FEP の 1 語変換が通る (D27、§4-6)**、GUI 終了 → CUI で `v86`、余りを `pgalloc_free_pages` で実測して票へ |
| NP21/W 17MB | 上と同じ + 15〜16MB が池に無い + 2 枚以上の PDE を使うアプリ |
| 実機 Ra266 64MB | 上と同じ + PCI BAR の窓が sup+PCD + PCM 再生中の操作 + D15 の判定 (数字を票へ) |
| FD 起動 (NP21/W と実機) | 全媒体共通の像のcore FATで `/` がマウントでき、シェルまで上がる。POST_ROOTのATAPI/iso9660でCDを読め、T5c-4以後はlan.modでFDRECOV-1を回帰する。SQLITE_ONLY で `db_*` を公開・FEP stub。実失敗の MINIMAL では `db_*` が決まった誤りを返す |
| 全構成 | 旧形式 (load_addr 0x500000 / `--cpl0` / 旧 shell.bin / 旧 shlib / 旧 `.kcgfont`) の拒否、**旧新混在 (D35 / Codex X6、P7 と共有): 旧アプリ・旧常駐シェル・旧 shlib・新 SDK + 旧 `.o`・v2 SDK でビルドした apps/game・HostDrv と NHD の食い違い、のそれぞれが入口へ飛ぶ前に拒否される (形式版・KAPI ABI 世代・メモリ配置世代・shlib プロトコルの不一致。未知の形式版も拒否)**、DMA 64KB 境界、圧縮画像の上限508KiB (集積拡張は凍結) と非重複検査、変異 (境界を 1 ページずらす) をリンク ASSERT と地図検査が止める |
| 保護 | ring3_guard: アプリから (a) シェル帯、(b) 池の他 owner、(c) 自分の PT、(d) 固定 PT、(e) **VRAM (テキスト・プレーン・バンク窓・リニア窓)**、(f) 他 AS に貸したサーフェス (自分には未貸与の面) を触ると kill されて OS が生きる。(g) SHM・トランポリン・自分の lease は読めて生き残る。**通常 GUI アプリは VRAM に触れない** |

### 7-1. 構成ごとの観測と記録

構成を変える確認 (8MB、planar / PEGC / Cirrus の切替、PC-9801-118 の PCM、Ra266 64MB) は段ごとには行わず、v3 の最終段でまとめて行う
(ユーザー指示 2026-10-02「ハードウェア構成の変更でのテストは行わない。切りの良いところで一括」)。それまでのゲスト受入は現行の 1 構成 (64MB、`np21x64w.ini`) で、
受入記録に「構成依存は一括確認へ持越し」と書く。ゲスト側の設定 (`gfxmode` など) で済む確認は構成の変更に当たらない。

地図の検査は (a) master、(b) 各 AS、(c) exec の後の毎 boot、(d) lease の 4 段。低位の present USER は SHM/トランポリンだけ、APP/LEASE の master PDE は空、
AS 私有の PFN は owner 一致、共有 shlib text は RO、lease の全ページ・cache・refcount が一致すること。PDE USER 単独は漏れと数えない。
guard と 15〜16MB の未登録部が NP、DEVICE の永久予約があることも確かめる。

表の構成ごとに、boot の fail 0 → 通常の CUI/GUI/FEP → 高位 HostDrv の read/write → 親子 → lease の切替 → map の枯渇 → trim → fault/STOP → 次の起動 → V86 往復を記録し、
起動・描画・終了を 20 回回す。8MB の私有総量 2048KiB は上の 3 配分で、shlib data は実測分を内数、PD/PT・共有 text・BB は別勘定。
診断の番地は受入対象の kernel.elf / kernel.map / nm から毎回引き直す (`used_pages` は関数なので値の番地として読まない)。
NP21/W は物理読取りと画面、Ra266 は mem / bootlog / シリアル診断を使い、公開の任意物理 read API は作らない。

記録欄: SHA・build ID・hash・画像 size・機種 RAM・backend、実コマンドと rc、kselftest・地図、owner 別の used/free、lease 数、leftover、bad_free、IRQ/例外の深さ、
ledger_irq_ops / exc_ops、fault の終了種別、KHEAP・stack の high-water、画面の結果。broker の boot 自己診断 +1 は基準値で、操作の差分は 0。
失敗の後の次の起動と親データの一致までを 1 ケースとし、失敗・skip には担当と次の試験を書く。

### 7-2. 旧形式の拒否の fixture

旧 app・旧 shell・旧 shlib・未知の形式・世代違い・旧 CPL0 flag の専用の破損 fixture を隔離媒体に置く。正常 control の entry 差分 +1 に対して拒否の差分 0。
shell は初回 0 と停止理由、shlib は未公開で依存 app の entry 0。新 SDK + 旧 `.o` はリンク・包装で拒否して guest binary を作らないこと自体が合格で、
強制した不正世代 fixture の guest 拒否とは別に記録する。古い有効印で包装を偽造する試験を通常ビルドの証拠にしない。

---

## 8. Codex 指摘の解消 (往復 3・4)

### 8-1. 往復 3 (最終案 v1 への指摘) → v2

| # | 指摘 | 対応 | 場所 |
|---|---|---|---|
| P1-1 | 共有 PT のままでは 1 PD だけへの lease が作れない (`paging.c:796`) | **反映**: lease 窓 0xF0000000〜 (PDE 960〜1015、AS ごとの私有 PT) に別名写像。低位の恒等は supervisor のまま。`addrspace_map_user_page` の共有 PT 経路を撤去。検査は「その AS の lease なら可」 | §2-1、§2-2、§2-3 ⑥ |
| P1-2 | VRAM の常時 USER 写像 (`exec.c:1932`) が全画面 lease を迂回 (planar の A8000h、PEGC のバンク窓) | **反映**: 通常 GUI アプリへの VRAM 写像を撤去。VRAM は全画面 / CUI の TVRAM / V86 の用途別 lease。受入 (e) を「VRAM に触ると kill」に反転 | §2-1、§2-2、§7 |
| P1-3 | ルート FS モジュールの起動順が逆、T5 → T6 の順序が逆 (`kernel.c:425`) | **当時は反映、2026-10-18に取消**。EARLY/U19/代替同梱予約は作らず、root前はcore、部品はPOST_ROOT | §4-5、§6 |
| P2-1 | ローダの 8MB 以内の証明、区間と寿命 | **更新 (2026-10-18)**: 集積拡張T6b-1/2は凍結し508KiBを維持、同梱1MiBは作らない。現行の区間表は§4-5 | §4-5 |
| P2-2 | SQLite モジュールは絶対参照だけでは未完成 (`R_386_PC32` 外部、`tick_count`) | **反映**: ベース 0 で最終リンク + `--emit-relocs`、インポートスタブ、外部データ禁止 (`tick_count` → アクセサ)、未対応再配置の拒否 | §4-1、§4-2 |
| P2-3 | FEP 未搭載時の一律エラーは英数入力を壊す (`fep.rs:326,388`) | **反映**: API 別 stub、受入に英数の入力・編集 | §5-6、§7 |
| P2-4 | OpenType は lseek 置換だけでは動かない、キャッシュの所有者、WM の到達経路 | **反映**: ストリーミング読み出し層を実装項目に、キャッシュは v3 の最初は私有 (アプリ = shlib data、gshell = 静的リンク)、共有キャッシュは後 (U21)。最大字形 1,076B を採用しつつ「一般の保証ではない」 | §5-4 |
| P2-5 | BB の先行確保と gshell 所有の接続 | **反映**: ブート時に連続確保 → gshell へ所有権移譲、GUI 終了後も保持 | §2-2 |
| P2-6 | 私有総量 2MB と固定 256KB スタック、shlib data を数えるか | **反映**: スタックは既定 256KB で OS32X ヘッダから可変。shlib data 複製は総量の内側。受入アプリ 3 種 | §2-1、§4-3、§7 |
| P3 | 数値の補正 (SLACK 1,972、Unicode −28、KCG 292、二重計上)、票の分割、B1〜B9 の矛盾 | **反映**: 表を「コアだけ + モジュール読み込み」の 1 構成で作り直し (参考行に Codex 算定 1,972 も併記)、Unicode は SLACK 側で減算、KCG 形式は参考行に格下げ、票を T5a/b/c・T6b・T7a/b に分割、B8 = T5b + T6b と明記 | §4-3、§6 |
| — | KCG ROM fallback は決定済み扱いにしない | 当時「未決」に戻し推奨だけ → **2026-09-30 ユーザーが「予備として残す」を承認** (D14) | §0、§5-4 |
| — | `.kcgfont` 廃止 (ユーザー決定) | **反映**: 「焼いたキャッシュで初期充填」案を撤回、`boot_font` / `gen_font16.py` / `kcg_load_font` を撤去対象に | §5-4、§5-5 |

反論した点は無い — 10 件とも根拠の行を確認できた (`paging.c:796-812`、`exec.c:1932`、`kernel.c:425-434` と `:505/:558`、`readelf -r`、`fep.rs:326,388-391`、`ime.c:751-758`、`vk32_boot.c:83-92`)。

### 8-2. 往復 4 (v2 への指摘) → v3

| # | 指摘 | 対応 | 場所 |
|---|---|---|---|
| P2-3' | FEP 不在時も非ブロッキング API は生の入力を返す (`sys_keyboard.c:27` の `vz_kbhit` → `ime_trygetkey`、`ime.c:851`) | **反映**: `ime_trygetkey` = `kbd_trygetkey()` の生キー、`ime_trygetchar` = その文字。受入に CUI エディタを追加 | §5-6、§7 |
| P2-V86 | V86 は高位 lease 窓では届かない (`A800:0000` = 0xA8000)。通常アプリの不変条件と V86 セッションを分ける (`v86.c:93`、`v86_mem.c:73,99`) | **反映**: 不変条件は「V86 セッション外の CPL=3 AS」に限定、V86 はセッション中だけ低位に USER を立て終了時に復元 (既存機構) | §2-1、§2-2 |
| P2-map | 地図検査の「15〜16MB は NP」が PEGC のリニア窓 (sup+PCD) と矛盾 | **反映**: 台帳に MMIO 登録した範囲は sup+PCD、未登録は NP と期待値を分けた | §2-3 ⑥ |
| P2-2' | `--emit-relocs` は解決済み内部 PC32 も出す; 同梱域の余りを返す前に BSS・整列込みのサイズ (`vk32_boot.c:85` は `raw_size` だけ) | **反映**: PC32の検証/除外と未解決・未対応の拒否、部品のBSS込み占有を維持。mkvk32の同梱配置は2026-10-18に取消 | §4-2、§4-5 |
| P3-KCG | KCG ROM fallback のキャッシュ (64KB) が未計上 | **反映**: 行を足し、合計 3,619 / 3,447、余り +1,571 / +1,743 | §4-3、§5-5 |
| P3-(ii) | 受入アプリ (ii) が 2MB を超える | **反映**: 3 種とも内訳を 2,048KB ちょうどに (512KB スタックは維持) | §7 |

反論した点は無い。ユーザー判断として残した 5 点 (BB の (b)、PEGC 直描きの全画面限定、KCG ROM fallback、FEP/SQLite 省略構成、P8/P9 の別柱化) は Codex と一致し、**2026-09-30 にすべて決定** (D14・D19・D21)。v3 の最終案に対する Codex 往復 5 の判定は **Approve**。

### 8-3. 往復 6 (§3-5 池の運用規則 R1〜R6 への指摘、2026-09-30) → §3-5 改訂

| # | 指摘 | 対応 | 場所 |
|---|---|---|---|
| P1 | R1 (ISR は池を触らない) が現行の CTRL+STOP 経路 (IRQ1 スタブ → `ring3_abort_check` → `exec_exit` → `exec_teardown_app` → `pcm_reclaim` の `kfree`) と衝突。assert を入れると回復操作で止まる | **反映**: IRQ が行うのは要求 + 制御移譲だけ、回収は復帰点 (通常文脈) で。`ring3_abort_kill` を移譲 / 回収の 2 段に割る (T2)、T1 は数える検査。**補足 (反論ではない)**: 現行経路は割り込まれた文脈が CPL=3 のときだけなので台帳は中途ではなく、本当の害は IF=0 で tick が止まり `pcm_poll` の期限が来ないこと — これを根拠として書いた | R1、§3-5-2、§6 T1/T2 |
| P2-a | R2 (起動時に確保しきる) が §2-3 ⑧ (最小量から伸ばす) と矛盾 | **反映**: ⑧ の側に揃える。起動時は最小量、実行中は通常文脈の KAPI で伸長と大きな塊の `mem_map` / `mem_unmap`、失敗は NULL、unmap で即返却、ヒープは終了時。当時は推奨案 → **2026-09-30 ユーザー決定 (D23〜D25)**: 口は `mem_map` / `mem_unmap` の 2 つだけ (`brk` は libc)、閾値 64KB 固定、trim は池不足時の通知だけ、起動予約なし | R2、§2-3 ⑧ |
| P2-b | lease の初回に私有 PT の物理が要る (R3 と矛盾) | **反映**: AS 生成時に lease 窓の PT を 1 枚事前確保、超える分は通常文脈で 1 枚ずつ (R3-e)、取れなければ lease 全体を張らない (巻き戻し)。lease 台帳は固定配列 | R3-e |
| P2-c | 「私有 2MB 以内」が受入条件を一般の上限にしている | **反映**: 2MB は 8MB 機の受入条件、上限は機種の空き次第 (仮想は帯の枚数) | R2 2.、運用表 |
| P2-d | R5 のゼロ検査が gshell の永続 BB と衝突 (シェル終了も所有者回収を通る) | **反映**: owner を AS owner / 永続 owner の 2 種に分け、ゼロ検査は AS owner だけ、永続は R6 の予算検査で。移譲は boot → gshell の 1 回 | R5 |
| P3-a | R4 は固定 DMA プールの予約と利用時の割当 (`pcm_open` の `dma_pool_alloc`) を区別すべき | **反映**: 池からの連続確保は起動時・読み込み時だけ、プール内部の割当は利用時の通常文脈でよい。PCM の確保時点は変えない。最悪の並びを T1 の kselftest に | R4 |
| P3-b | モジュールの読み込み失敗の巻き戻しと取り外しの契約が無い。「R1〜R4 を見直す」では何が壊れるか不明 | **反映**: R7 (owner 単位の一括回収、装置状態は init が戻す、v3 は取り外さない、足すなら停止 → 参照解除 → 回収)。§3-5-3 に「台帳更新の非再入・owner の安定・lease/回収の順序」の 3 つを明記、先取り方針はプリエンプションと独立 | R7、§3-5-3 |
| — | 問題なしとされた点 (`kmalloc` は KHEAP 外へ出ない、shlib と BB 再利用の整合、V86 の連続確保は T7a で撤去、R6) | そのまま | R3、R6 |
| — | ユーザーの問い (同日): 実行中の追加確保と返し方、断片化 | R2 と §3-5-4 (物理連続が要るものの一覧と順序) | R2、§3-5-4 |

反論した点は無い (P1 の補足は根拠の言い換え)。当時ユーザー判断として残した 4 点 (R2 の採否、大きな塊の閾値、ヒープの trim、起動予約の有無と量) は **2026-09-30 に決定** (D23〜D25、R2)。

**往復 7** (2d3576d0 への確認、2026-09-30): 前回 7 件のうち 6 件解消、残り 3 件 → 反映 (反論なし)。

| # | 指摘 | 対応 | 場所 |
|---|---|---|---|
| P2-e | R7 の一括回収が同梱モジュール (owner=bundle をその場で使う) を扱えていない | **当時は反映、2026-10-18に取消**: 同梱域とowner移譲は作らない。POST_ROOTのowner付き割当/回収を維持 | R7 |
| P2-f | 「stub に戻して起動継続」が D21 (SQLite/FEP の省略は MINIMAL だけ) と衝突 | **反映**: 必須 (ブート FS・SQLite・FEP) / 省略可能を分け、ブート FS の失敗は `root panic`、SQLite / FEP の失敗は表示付きで MINIMAL へ移る (当時は推奨 → **D26 で決定**)、受入は必須が全部読めた起動だけ | R7、§7 |
| P3-c | 仮想が RAM より広くても、長寿命アプリの map/unmap で仮想の外部断片化は起こる (最大の穴 < 要求) | **反映**: `mem_map` は仮想の連続不足でも ENOMEM と明記 (R2 2.)、Codex の反例と軽くする方針 (大小の塊を帯の両端から、再利用、帯を広めに) を §3-5-4 に | R2、§3-5-4 |

追加のユーザー判断だった「必須モジュール (SQLite / FEP) の読み込み失敗時に MINIMAL へ移るか起動を拒否するか」は **2026-09-30 に MINIMAL へ移ると決定** (D26)。同日、SQLite の予算 (MEMSYS5 512KB、FEP の取り分、辞書の入れ替えは再起動で再確保、`mem_reserve_kb` + settings) と辞書のメタ情報・学習データの分離も決定 (D27・D28、§4-6、票 TASK_DICT_META)。

### 8-4. V3_PLAN_DRAFT §7-2 の論点 X1〜X8 (Codex gpt-6-astra、2026-09-30、基点 d0284b81) → 決定を変えない補足

Codex は読み取りのみ (ビルド・試験・実機は未実施、反例はコードと契約からの推論)。**ユーザーは 8 件の推奨をすべて承認** (同日)。決定を改めたのは **D7 → D35** だけで、残りは実装境界と受入条件の補足。原文は `docs/archive/v3/V3_PLAN_DRAFT.md` §7-2 (結論と反映先の列を足した)。

| # | 論点 | Codex の結論 | 反映 | 場所 |
|---|---|---|---|---|
| X1 | C11 を先にする根拠 | **成立しない** (「C11 が無いと検査なし」は誤り — `STATIC_ASSERT` `types.h:32`・`os32.ld` の ASSERT・`gen_memmap.py`・`kselftest.c:543` が既にある)。C11 を単独で先行させる順序は維持できる | 根拠を「**コンパイラの規格変更と配置変更を別々に受け入れ、障害の原因を分ける**」に書き直し。既存の検査は残し T1 / T2 / T3 ごとに広げる。`_Static_assert` への置換だけを受入条件にしない。P0 に型の全面改名や整形を集めない | V3_PLAN_DRAFT §3 P0・順序の案 1 |
| X2 | shlib ローダの流用でカーネル権限モジュール | **条件付き** — 流用では検証・公開・失敗回収の保証が不足 | **専用のモジュールローダ**: ロード時検証 (範囲・重複再配置・世代)、信頼する配布物だけ、IRQ 登録と初期化状態の結び付け (STARTING → RUNNING、export は init 成功後)、停止を証明できない失敗は隔離保持か起動停止、実行可能として公開する境界。注入試験 | §4-7、T4 / T5a / T5c、V3_PLAN_DRAFT P2 |
| X3 | 面公開 API の記述子化と lease | **条件付き** — 私有 lease PT の契約は成立。旧 `{virt,phys,size}` + `map_user_range_phys_keep()` (共有 PT の USER 昇格) だけでは成立しない | 記述子は SURFACE 台帳への参照、lease の仮想番地は別に返す (`gfx_get_framebuffer` の旧番地問題)、キャッシュ属性は台帳から (`keep_cache` は新規 PTE から継承できない)、共有 PT を書く要求の拒否 (V86 は専用入口)、ページ端の占有と解除順、「互いに見えない」の定義、試験 (a)〜(e) の読み替え | §2-2、§2-3 ⑥ (d)、T2、TRIDENT §4-2 の注記 |
| X4 | 実測 BAR を受ける broker | **条件付き** — 検証結果を装置の同一性・完全な decode 範囲・永久所有権に結び付ける | 検証済み資源レコード (BDF・ID・BAR 番号・確定 decode 幅と根拠・世代)、予約 / 写像 / 面の範囲の分離、全 span の一括 commit、GUI 境界での同一性の再確認 (不一致なら enable 拒否、予約の差し替えはしない)、永久予約とモジュール回収の分離。**Trident の今の採取値は未検証** (幅が未測定)。旧 DEVICE_RESERVATION の受入 3 項目 (GUI 境界で初回予約・arena 全域禁止・GUI=0 で予約ゼロ) を D33 に合わせる | D33、T1、§4-5、DEVICE_RESERVATION 状態行、TRIDENT §4-2 の注記 |
| X5 | 協調 + 固まった前景からの回収 | **条件付き** — 停止可能点・KAPI 再入・x87 の契約が要る | P6 の票の要件: 自動判定とユーザー強制停止の分離、長い KAPI の期限・取消、**KAPI 中に AS を切り替えない**、trim は要求を記録して安全点で配送 (`ring3_wm_depth` を再入防止の代用にしない)、**x87 をアプリごとに保存・復元**、受入 6 項目。**IRQ の合成器はまず整数演算** (ユーザー決定。U5 の Rust 容認は維持) | §3-5-3、V3_PLAN_DRAFT P6・U5 |
| X6 | fork 時の KAPI 整理と旧新混在の拒否 | **条件付き** — 現行 v63 型の検査 (ヘッダ v3 以上 + データ欄の位置、min KAPI の片方向) では不足 | **D35** (D7 の改訂): スロットの順を変えてよい、世代の識別 4 つ、拒否契約 (常駐シェルも例外にしない、未知の形式版を拒否、コンパイル単位の ABI 識別、成果物を一組で固定、v2 / v3 の配備先を分ける、Rust 生成器の未知型は生成失敗)、旧新混在試験を P7 の必須に | D35、§7 全構成、V3_PLAN_DRAFT P7・§5 C1・U8 |
| X7 | D1〜D34 の抜け | **「抜けなし」は成立しない** (既決方針を変えずに補える境界条件が 4 件。元の X7 の 4 項目 — デバイス窓・DMA・APP_BAND・高位 RAM の検出源 — は D32・D33・U24 で取り込み済み) | (1) BB 確保の時点を D33 に統一 (識別の直後、probe 前に量を決める)、(2) gfx の識別部はcoreに残す (早期ロード案は2026-10-18に取消)、(3) P2V / V2P は恒等 supervisor 領域だけ・AS と lease は台帳から・DMA は物理記述子、(4) 排他 open の導入までの同一 DB の重複接続 (parked アプリ同士) を T4 で明記 | §2-2、R4、§4-5、§3-4、§4-6、T4 |
| X8 | データの互換 (NHD・settings・辞書・HDD 区画・ext2) | **全再ビルドだけでは成立しない** — 再配置自体はデータ形式を変えないが、配備による上書きと後半の辞書変更には明示の保存・移行が要る | **二段移行**: (1) 既存データを保持した媒体で v3 のシステム一式に更新 (settings.db の新マスタ上書きを移行と呼ばない、`fep.db` の `dict_user` を配備で消さない)、(2) TASK_DICT_META で学習の移行 (件数・内容・再実行の二重加算防止・途中失敗の復旧、S/M/L の `dict_id` 対応)。`fep_user.db` を `hsync` の保護名に。**v2.x の戻り先は旧バイナリに加えて旧データの写しも保持**。HDD の再区画・ext2 の再フォーマットは不要 (P5 の DMA / キャッシュは別途検証) | 票 TASK_DICT_META §3・§5・§6、V3_PLAN_DRAFT §5 C7 |

反論した点は無い。X1 の「成立しない」は順序の変更ではなく根拠の言い換え (順序 P0 → P1 は維持)。X5 の FP と安全点、X6 の世代識別を **T2 / T4 / P6 / P7 のどこが受け持つか**は上の表の「場所」列と §6 の T 票に載せた (Codex の求めた対応表)。

---

## 9. しないこと

- 本体のコードを削ること (診断文字列・kselftest の圧縮は対象外)。
- SHM の GUI 予約の移動 (SDK 定数 `GUI_SHM_OFFSET` は不変)。
- カーネルの仮想アドレス化 (高位カーネル) — v4 以降 (D20)。v3 では P2V / V2P の集約まで。
- アプリ私有サーフェス + WM 合成 ((c))、Video HAL / VESA2 的層 / SDL (P9)、音・入力の層 (P8) — 別の柱 (D19)。
- 互換層・旧バイナリの救済 (D7)。
- FEP の任意省略 (D21。MINIMAL 以外は常に読み込む)。
- 辞書のメタ情報と学習データの分離の実装 (D28 で採用したが着手は v3 の後の方 — 票 TASK_DICT_META)。この票は `mem_reserve_kb` の**既定値と settings の上書き**までで、辞書からの読み取りは含めない。
- FAT の 2 系統統合 (存在しなかった)。

---

## 10. 未確認の前提と、実装の段で測って決めるもの (U1〜U24)

| # | 前提 / 測るもの | どこで |
|---|---|---|
| U1 | §4-3 は見込み: SLACK の実値、owner/lease 台帳の実サイズ (16KB は推測)、モジュールの BSS・ページ切り上げ、shlib の再ビルド後の実ページ数 | T3 / T2 の受入 |
| U2 | VK32 の圧縮器での本体だけの大きさ (≈ 208KB は `lz4 -9`) | T4 の後 |
| U3 | ~~MEMSYS5 の必要量 (8MB で 256KB に絞れるか)~~ → **決着 (D27): 512KB 固定**。残る測定: FEP の取り分の既定値 (実測 38KB から) と、アプリの接続が上限まで使った状態で FEP の変換が通るか (§4-6) | T4 |
| U4 | OpenType のラスタ時間 (P100 / Ra266 / NP21/W / 386)、cold 1 画面の時間、ヒット率 | T7b |
| U5 | 16px の unhinted ラスタの見た目 (罠 §4-10) | T7b |
| U6 | FD 起動での字形ごとの読み (2 read/字) の遅さ (`.kcgfont` を捨てたので初期充填の救済は無い — KCG ROM の予備が受け皿) | T7b |
| U7 | V86 バッキング (636KB 連続) を撤去して低位を直接使えるか | T7a |
| U8 | 「アプリ帯 < 32MB」の暗黙の仮定が Codex 往復 2 ① の一覧で全部か | T2 |
| U9 | `MEM_APP_BAND_MAX_PDES = 64` + lease 窓で `struct addrspace` が収まるか | T2 |
| U10 | PCI の BAR が 0x80000000 以上に置かれる機種 | 台帳で MMIO 登録、2GB 超は窓の帯へ |
| U11 | `sysconfig` の SQLite 依存の経路 | T4 |
| U12 | フォントキャッシュを直読するユーザ側コードが無いこと | T7a |
| U13 | kstack 16KB のリング 3 導入後の再計測 | T3 |
| U14 | 0x90000 mailbox と V86 の低位直接使用 | T7a |
| U15 | gshell がシェル帯 1MB に BB 移譲 (所有だけ、物理は池) + フォント表 100 + キャッシュ 80 + ヒープ で収まるか | T2 / T7b |
| U16 | (c) の Paint ごとの WM コピーのコスト | サーフェス層の票 |
| U17 | PEGC の VRAM 読み戻し時間、8bpp 400 ラインの 2 面フリップ | P9 |
| U18 | (c') の再合成のちらつき | P9 |
| U19 | **ユーザー決定2026-10-18で作らない**: PG/台帳をroot前へ動かすEARLY計画と代替同梱予約を取消。core FAT/HostDrvの現行順を維持 | §4-5 |
| U20 | CUI アプリ (`lconsole` 等) が TVRAM を直接書いているか → TVRAM lease の要否 | T2 |
| U21 | 共有グリフキャッシュ (gshell 所有、RO lease、GUI op で補充) の価値 — 私有 80KB × プロセス数 vs 契約の複雑さ | T7b の後 |
| U22 | モジュールの再配置表の大きさ (SQLite で十数 KB は推測) と、`memset` / `memcpy` をモジュール内に持つかスタブにするか | T4 |
| U23 | 起動後に読むモジュールが物理連続を取れないときの別案「カーネル側の仮想窓で多ページを束ねる」— 恒等写像 (D20) の外なので v3 では未確認。v3 のモジュールは全部起動時に読むので不要 (§3-5-4) | 後から読むモジュールを足す票 |
| U24 | 高位 RAM の検出源 BDA 0594h の意味 (MB 単位) を NP21/W と Ra266 以外の機種資料 (`docs/hw`) と照合する (`memory_boot_detect` の書き込み検証があるので「無かった RAM」側にしか切り詰めないが、資料との照合は未実施 — D32、旧 MEMORY_RAM_INTEGRATION §8) | T1 |

---

## 11. 経緯

記録は TASK_MEMMAP_V3_RESULTS (アーカイブ: `docs/archive/v3/TASK_MEMMAP_V3_RESULTS.md`) へ移した。

---

## 12. T4〜T6b で決めた争点 (2026-10-16〜19)

票 TASK_T4_T6_MODULES の §9 から 2026-10-22 に移した (決定の正典はここ、票は実装と受入を持つ)。3 列目の §・段の名前は票 TASK_T4_T6_MODULES の節と段を指す。D 番号の決定は変えない。

| 論点 | 決定・根拠 | 反映・確認する段 (票の節) |
|---|---|---|
| **ユーザー決定 2026-10-19: Cirrus/Trident はソフトウェアの確認で足りる** | Cirrus は NP21/W の構成、Trident は実機の構成というだけ。描画の HAL の確認が NP21/W で取れれば、構成の組合せ (64MB+Cirrus など) や実機での WAB の追加確認は求めない | T5c-5b、台帳 H-4 の Cirrus 構成別・T4T7-RH の WAB 候補 |
| **PM 決定 2026-10-19: splash は core のまま (アプリにしない)** | T5c-6 の容量プローブで、アプリ化は配布 +9,448 B (FD 空き 2HD -9,216 B)・常駐の空き差 0。得るものが無いので core の `init/boot_splash.c` を維持し、T5c-6 は policy の一覧の統合だけ | T5c-6 (`~/os32-tmp/run/t5c6/report.md`)。起動順 splash→rshell/SerialFS→shell と表示失敗でも shell は既存の試験で維持 |
| **ユーザー決定 2026-10-19: FD 起動は FEP なし (SQLite だけ)、recover-settings のため** | D21 を改訂。辞書 NOTFOUND は SQLite → settings close → SQLITE_ONLY (`db_*` 公開・IME stub・FEP予約0)。SQLite/FEP の実失敗は従来どおり MINIMAL。recover-settings の NOSYS 案内はインストール用 FD と `/boot/sqlite.mod` を確認する手順 | §3-4・本書 D21/§3-5 (必須/省略)。host は実部品起動と install の RAM backend、FD 実起動は PM が NP21/W で確認 |
| **ユーザー承認 2026-10-18: 根拠のあいまいな基準の見直し** | FINDINGS.mdの推奨を採用。stack固定、集積拡張凍結、増減記録、policyのID数でrecord容量を決定、KCG hit率記録、FEP予約の下方上書き | §0・§3-1・§5-2/5-4・§6・§7。#7のコード変更は別依頼 |
| **決定 (ユーザー 2026-10-16)**: 3 SQL入口の拒否時のstmt/slotとfinalize時期 (F1/F2) | 古い行が返るのは、戻り値を見ずに `db_step` を呼んだアプリ自身の文だけで、シングルタスクでは他のアプリや OS のデータに及ばない — **アプリ側の書き方の問題**として扱う (ユーザー)。第三案 (保留 stmt) は採らない。拒否時は「何も変えない」(`docs/archive/settings/FEP_BOUNDARY.md:140,141,213`) にそろえ、`docs/KAPI_SPEC.md:1396` の prepare_only の入口 finalize は「受け付けた入力のときだけ」と書き直す。KAPI_SPEC に「拒否の戻り値を見ずに step すると前の文の続きが返る」と注記 | 票は反映済み。KAPI_SPEC の説明同期は T4b-1 の前に行う |
| **決定 (ユーザー 2026-10-16)**: X-11の共有サービスの呼出し主体 | 端末ごと・本人ごとの**新しい権限の分離は足さない** (単一利用者)。T4b-5 で通常の親子・park/resume の順を観測し、二重消費・別 owner への副作用・寿命の不具合が出たら、そこだけ直す。攻撃者を置かないことを理由に未観測の不具合を閉じない | T4b-5の契約を維持し、GUIRUNKEY-1・IMECAND/IMEIND・終了中STOPをT5a-3で回帰。IMEDUP-1の最初のゲスト確認はT5-0a |
| **決定 (ユーザー 2026-10-16)**: HostDrv rootの管理DB配置 | **HostDrv を root にしない**。管理 DB は通常の root (NHD の ext2) に置く。§3-5 の `/persist` ext2 案と、HostDrv root のための移行手順は不要 | §3-5・§5。HostDrvはcoreの現行挙動を維持 |
| **ユーザー決定 2026-10-18: CD はインストールの元だけで起動の媒体ではない。CD の RO FEP は作らない** | インストールは FD/HDD から起動して cdinst で CD を読む。CD root の起動・CD 上の FEP・CD の settings の経路は作らない | §3-5・T4c-3・T5b-5・本書 §4-5へ反映 |
| **ユーザー決定2026-10-18: EARLYを作らない** | FAT/HostDrvはcore。VK32複数entry製品利用・bootinfo新形式・U19前倒し・同梱1MiB/所有移譲・対応ASM/hsync_bootoldは作らない。全媒体同一像、形式上限4は不変。ATAPI/iso9660はPOST_ROOTでMINIMALでもcdinst前に読む | §5、T5b-1〜3/6・T5c-5a削除、T5b-4縮小、T5c-0前倒し、T5b-5置換。本書 §3-5/4-5/6を同期 |
| **不変CDのRO SQLite** | 2026-10-24 に削除 (票 TASK_TEST_TIDY の TT5)。専用コードとhost試験を撤去 | 台帳T4B-CDの閉鎖はPM。通常CD読取はT5b-5 |
