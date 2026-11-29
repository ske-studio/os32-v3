> 出所: ~/os32-tmp/run/ppc-7400/DESIGN.final.md (astra 起草、sol・fable reviewer の 3 回の往復で確定、2026-11-29)
> 状態: **現行 (2026-11-29)** — PowerPC の CPU 7400・7410 への対応の確定設計 (ユーザー決定 2026-11-29「7450の実装を手本に7400や7410などに落とし込んで。迷う部分はBSDに」)。段 A〜C を実施し、段 D のレビュー修正を反映。7400・7410 の実機確認は未実施。段の状態は票 TASK_PPC_REALHW が持つ。

# PowerPC 7400・7410 対応 詳細設計 r3

## r2→r3 の変更

- sol 1・fable P2-2 — 両 ELF で旧分岐先を含む _start の命令差分を保存する。
- fable P3-3 — BAT の既存 14 行を維持し、新ペアだけ同期して既存 isync に合流する。
- sol 2（DR・SR・SDR1）— DR 切替の前後を補い、独立像の SR 列内部に必要な同期は専用関数を推す。
- sol 2（tlbsync）・fable P3-5 — OF 離脱からユーザー実行まで含めた DST 不在を単発監査する。
- sol 3 — 新ペアの POW 前に毎回 dssall を実行し、実機で二つの復帰要因を個別に測る。
- sol 4 — 例外ベクタの配置・分岐と変換状態・特権別の帰結を訂正する。
- sol 5 — 7410 の両構成でゲスト PVR を照合し、argv と serial を別々に交換する。
- sol 6 — 宣言順と版定数を揃え、両 ELF にヘッダ依存を登録する。
- fable P2-1 — machcfg の設定元と値を報告行で検証する。
- fable P3-4 — 段 B 冒頭で既存フラグによる dssall のアセンブルを確認する。
- fable P3-6 — 段 A の OF 到達結果で 750 の負例の範囲を決める。
- 本線 PM (1) — PVR 判定の配置と旧ファイル変更時の比較単位を明記する。
- 本線 PM (2) — 新構成を足した後も、7450/7455 を含む束を含め全束を 900 秒の上限の内に保つ。

基準は OS32 e6abba65a94c0ca377aef8975738eabe2d492260。対象は 7400・7410・既存の 7450・7455。
2026-11-29 のユーザー決定と PM のコピー方針を適用する。以下の試験・容量は実装時の計画である。

## 1. 実物の確認と統合判断

調査・r0 から訂正する食い違いは次の 4 件。OS32 のソース参照は上記 SHA の関数・マクロ・節を示す。

| 件 | 調査・叩き台の記述 | 実物と設計への反映 |
| --- | --- | --- |
| 1 | RESEARCH はゲスト起動未実施としている | 後続の qemu/RESULT では 2 CPU × 4 像で OF 引き渡し後、`sys/arch/ppc/entry.S`（ppc_stop_loop）の自己分岐に到達。`sys/arch/ppc/kernel_cpu.c`（ppc_cpu_identify）の識別式、`sys/platform/powermac/kernel_boot.c`（ppc_kernel_real_start）の識別失敗と復帰先も一致 |
| 2 | r0 は CPU ファイル内の既存関数を拡張する | `sys/arch/ppc/kernel_cpu.c`（ppc_cpu_disable_bats・ppc_cpu_power_init）に独立の旧世代ガードがある。BAT は停止し、power は即時 return する。旧関数を保存し、BAT と power をまとめて振り分ける |
| 3 | r0 は「早期」の HID0 操作を独立像にも一括して扱う | `sys/arch/ppc/cpu_setup.c`（ppc_cpu_setup）は HIGHBAT/XBSEN・予測・SLEEP を操作。TBEN/STEN と dssall は `sys/arch/ppc/kernel_cpu.c`（ppc_cpu_disable_bats）の製品経路にある。削る行を別々に指定する |
| 4 | r0 の BSP 候補には CPU 対応として機体発見処理の変更がある | `sys/arch/ppc/kernel_takeover.S`（pm_kernel_takeover）、`sys/platform/powermac/kernel_boot.c`（ppc_kernel_real_start）まで既に到達。oftree/RESULT では 7410 だけ CPU 名が異なるが device_type は cpu。今回の停止原因は PVR |

`sys/arch/ppc/kernel_cpu.c`（冒頭の takeover 契約）の「takeover 前に診断」というコメントと実行順にも注意。実際は `sys/platform/powermac/kernel_boot.c`（ppc_kernel_start）の detach 後に無言で止まる。
core/link の最終シリアル行は OF の引き渡し表示。sh/powermac の color@ 行も OS32 の停止診断には使えない。
OpenBIOS の root model は PowerMac3,1。前回 PROPOSAL の未知 PVR 共通経路と全 G4 化は採用しない。

**POLICY_DEV §1 の統合判断**

1. 既存機能との重複を避ける。CPU が書ける SPR と選ぶ電力モードだけを世代別に所有し、OEA のメモリ管理・時計・例外は既存品を呼ぶ。
2. HAL の責任を維持する。識別は CPU の生 PVR、機体情報は既存の OF 採取、ユーザーへの時刻と入出力は既存の共通契約を使う。
3. 開発計画と整合させる。前景 1 本、同じシェル・GUI・エラー表示を維持し、CPU ごとの設定画面、SMP、実行時の再選択を追加しない。

**根拠の読み方**

- N は NetBSD 36eddebcc36cb0775aa2962005b9c05419a6ff01 の sys/arch/powerpc/oea/ 配下。
- O は OpenBSD b907757ada4db4a459aada3573abacab97184813 の sys/arch/macppc/macppc/cpu.c。
- M74 は MPC7400UM Rev.0、M741 は MPC7410/MPC7400 Reference Manual Rev.2。両書の節番号は指定の RESEARCH.md による。
- M75 は MPC7450UM Rev.3.1、PEM は MPCFPE32B Rev.2。版間の差は M75 §1.4 表1-4 も参照。
- 既存ソースを派生させる際は元ファイルの著作権表示・再配布条件を継承する。参照実装は上記 BSD 系に限る。

## 2. コピー・共有・振り分けの境界

| 手本／部品 | 扱い | 7400・7410 の仕様と根拠 |
| --- | --- | --- |
| ppc_cpu_identify | コピーして削る | ppc_family_of は引数の PVR 上位 16 bit が 000c または 800c の場合に新世代を返す。旧版値と SPR の二度読みを除く。N cpu_subr.c:249–252 |
| ppc_cpu_disable_bats | コピーして削る | HID0 読み書き、TBEN/STEN、高位 BAT の節を除く。IBAT0–3U/DBAT0–3U をゼロにし sync/isync。M74 ch.5、N cpu_subr.c:355–374 |
| ppc_cpu_power_init | コピーして変更 | NAP/SLEEP を消し DOZE/DPM を立てる。他の HID0 ビットを保存し手本の同期順を使う。O:350–359、M741 ch.9 |
| ppc_cpu_power_apply | 共有 | 7450 専用の既存ガードで新 CPU は即時 return。machcfg の nap7450 を転用せず、新しい空関数も作らない。`sys/arch/ppc/kernel_cpu.c`（ppc_cpu_power_apply）、O:350–374 |
| ppc_cpu_setup | コピーして削る | 独立像は reset(4)、既存定数で BAT0 を設定。7455 の上位 BAT と旧予測設定・7450 BTIC 回避を除去。M741 ch.5、O:350–374 |
| 製品の identify→BAT→power | 振り分け | 1 回の起動時分類から旧または新関数列を直接呼ぶ。停止は両方に入る前。`sys/platform/powermac/kernel_boot.c`（ppc_kernel_real_start） |
| 独立像の setup 入口 | 振り分け | 同じ分類定義を使い、旧 setup または新 setup に入る。別リンク像なので実行入口は二つ必要。`build/ppc.mk`（MMU_C・MMU_S・mmu） |
| ppc_bat_reset / ppc_bat_set | 共有 | 独立像で count=4 に固定。reset の 8 専用節を通らず、set は BAT0 の L→U。`sys/arch/ppc/mmu.S`（ppc_bat_reset・ppc_bat_set） |
| ppc_cpu_load_segments / ppc_cpu_load_sdr1 | 共有 | 全 SR と SDR1 の書き込み・同期・全 TLB 失効を既存順序で実行。`sys/arch/ppc/kernel_cpu.c`（ppc_cpu_load_segments・ppc_cpu_load_sdr1） |
| ppc_tlb_flush_all / ppc_tlb_flush_one | 共有 | 両像それぞれの既設掃引と個別 tlbie を継承。世代別の第三実装は作らない。N pmap.c:552–574,746–756 |
| ppc_hpt_init と PTE 更新 | 共有 | ハードウェア検索と既存 SDR1 の形式に従う。M74 ch.5、M75 §5.5.5、N pmap.c:479–487 |
| ppc_cache_copy と例外入口 | 共有 | 低位ベクタをコピー・同期後に例外を許可。AltiVec 例外や thermal のための新サービスは設けない。M74 §4.6、`sys/platform/powermac/kernel_boot.c`（ppc_kernel_real_start） |
| 命令公開／DMA cache | 共有 | 32 B 単位の既存 clean/invalidate とバリアを使用。M741 ch.3、NetBSD 同版 sys/arch/powerpc/powerpc/bus_dma.c:607–660 |
| ppc_cpu_nap / DEC・TB | 共有 | POW を立てる命令は共通。選ばれる状態は上記 HID0 で DOZE。既存 EE 条件と OF 時基準を維持。`sys/arch/ppc/mmu.S`（ppc_cpu_nap）、N cpu_subr.c:432–440 |
| pm_kernel_takeover / ppc_kernel_exception_enable | 共有 | real-mode への遷移と例外の有効化は共通。`sys/arch/ppc/kernel_takeover.S`（pm_kernel_takeover・ppc_kernel_exception_enable） |

**SPR ごとの境界条件**

- DOZE は 7400/7410 の HID0 の 0x00800000。7455 の同値は HIGHBAT。新ファイルに世代名付き定数を置く。
- 古い HID0 を一度読み、(old & ~(NAP | SLEEP)) | DOZE_7400 | DPM を書く。sync → mtspr → sync → isync。
- 新 CPU の分岐予測・L1 の ICE/DCE・L2CR は OF の状態を維持。設定情報のない外付け L2 の構成・全 invalidate は行わない。O:454–480。
- HID1・MSSCR0・ICTC は保存。L3CR、745x の ICTRL/LDSTCR を参照しない。M741 §2.1.5、M75 §1.4、O:352–403。
- 7450 の BTIC rev 判定は既存式を丸ごと保存。7400/7410 に対応する回避策として流用する根拠はない。O:362–374。
- 独立像は初期 MMU 設定だけ行う。元の setup の SLEEP clear も省き、POW に入る製品側でのみ電力モードを決める。
- 製品側は RAM BAT を設置しない。低位 U 書き込み 8 回は手本どおり。独立像専用の BAT0 設定を共有入口に移さない。

**引き渡し・同期・例外の条件**

- entry.S は PPCMMU.ELF と PPCBOOT.ELF に入る。OF 引数・保存 MSR を温存し、作業レジスタと CR で版を検査する。新ペアのみ mtmsr 0 の前に dssall → sync、直後に sync を追加して既存 isync に合流。`sys/arch/ppc/entry.S`（_start）の BAT 14 行をそのまま通り、末尾で新ペアだけ sync して既存 isync に合流する。mtmsr 8 による DR 復元も新ペアだけ前に dssall → sync、後に sync を置き既存 isync に合流する。旧経路は追加同期をすべて迂回する。
- 最終 OF 呼出し後、製品は kernel_boot.c で新ペアのみ dssall を実行して kernel_takeover.S の既存 sync → mtmsr → sync → isync へ入る。独立像は takeover.S の ppc_disable 後、新ペアだけ dssall を既存 sync の前、sync を mtmsr 3 と既存 isync の間に置く。いずれも DR を落とす前に停止する。
- 新ペアは製品の低位 BAT 失効と独立像の reset(4)・BAT0 設置の各操作を sync と末尾の sync → isync で囲む。製品 SR・SDR1 は既存の個別関数に必要な同期がある。独立像で DR を再び立てる際も新ペア側で mtmsr 後の sync → isync を確保する。
- **PM 選択 1 件**。`sys/arch/ppc/pmap.c`（ppc_select_context）が呼ぶ `sys/arch/ppc/mmu.S`（ppc_sr_sdr1_load）の ppc_sr_sdr1_load は SR 列と mtsdr1 が一関数の内部にあり、呼出し前後からは間に isync を挿入できない。推奨は新ペアだけ別の関数を呼び、sync → SR 16 本 → sync → isync → sync → mtsdr1 → sync → isync とする。もう一案は共有関数を補い 7450/7455 にも同期を足す。後者には旧同期列の受入例外が必要。[メーカー表 2-22](https://www.nxp.com/docs/en/reference-manual/MPC7410UM.pdf)
- 7400 erratum 17・7410 rev 1.3 未満の erratum 7 は、最終 OF 呼出し後の dssall と、以降すべての特権 tlbsync までストリームを再開しない条件で既存失効列を共有する。MSR[VEC]=0 でも DST は実行可能。整数カーネルと同梱ユーザー像は -mno-altivec で組み、手書き命令も含め、両起動経路・ロード可能なユーザー実行コード全体の逆アセンブルをまとめて一度だけ grep -Ew 'dst|dstt|dstst|dststt' し、該当 0 件を記録する（登録検査にはしない）。監査外のユーザー像を許す場合は不在を保証できず、該当 tlbsync の直前で停止する対策が必要。[7400 errata](https://www.nxp.com/docs/en/errata/MPC7400CE.pdf)・[7410 errata](https://www.nxp.com/docs/en/errata/MPC7410CE.pdf)
- `sys/arch/ppc/kernel_dec.c`（arch_cpu_idle）の EE=1・割込み外の待機で新ペアだけ毎回 dssall を実行し、共有 ppc_cpu_nap の sync → MSR[POW] 設定 → isync を使う。DEC／外部割込みは保存 POW を消し、rfi 後に isync・blr を経て呼出し元が仕事を再確認する。
- `sys/arch/ppc/kernel_vectors.S`（ppc_kernel_vector_source）が 0x1600（AltiVec assist）・0x1700（7400 thermal）を配置し、同ファイルの .Lvector_1600・.Lvector_1700 が共通入口へ分岐する。非変換時は .Ldispatch → ppc_kernel_vector_fatal・ppc_kernel_vector_stop で停止。変換済みで監督モード由来なら kernel_trap.c の既定 fatal → ppc_trap_stop、ユーザーモード由来なら ppc_user_fault_kill の経路に入る。7400 erratum 19 の前提として DEC 使用中の thermal／performance monitor 割込みを無効に保つ。

## 3. 境目と呼出し順

ppc_oea.h のアセンブラ可視部に PPC_PVR_7400・PPC_PVR_7410 を既存の版定数と並べる。cpu_family.h の C 部では ppc_boot.h の ppc_stop と ppc_oea.h の全原型（新設 void ppc_cpu_setup(void) を含む）を全 inline より前に読む。
以下は PPC 内部だけに公開する宣言案。ホスト試験でも同じ製品制御フローを呼ぶ。

~~~c
enum ppc_family { PPC_UNKNOWN, PPC_7400_PAIR, PPC_7450_PAIR };
/* cpu_family.h: 両リンク像で同じ分類。 */
static inline enum ppc_family ppc_family_of(u32 raw)
{
    u32 ver = raw >> 16;
    if (ver == PPC_PVR_7400 || ver == PPC_PVR_7410)
        return PPC_7400_PAIR;
    if (raw >> 16 == PPC_PVR_7450 || raw >> 16 == PPC_PVR_7455)
        return PPC_7450_PAIR;
    return PPC_UNKNOWN;
}
void ppc_7400_disable_bats(void);
void ppc_7400_power_init(void);
void ppc_7400_setup(void);
~~~

製品は `sys/platform/powermac/kernel_boot.c`（ppc_kernel_start）の TAKEOVER 出力前に ppc_family_of(ppc_read_pvr()) を検査し、未知なら kb_stop(e.out, "FAIL:KB:CPU\r\n")。`sys/arch/ppc/kernel_cpu.c`（冒頭の takeover 契約）の診断契約を満たす。
離脱後は raw を再読・分類し、未知なら ppc_stop()。成功時のみ pm_ver_note_pvr(raw) を既存の引数形式で呼び、BAT 前に記録する。

~~~c
/* cpu_family.h */
static inline void ppc_boot_cpu_init(u32 raw)
{
    switch (ppc_family_of(raw)) {
    case PPC_7450_PAIR:
        ppc_cpu_disable_bats(raw);
        ppc_cpu_power_init(raw);
        return;
    case PPC_7400_PAIR:
        ppc_7400_disable_bats();
        ppc_7400_power_init();
        return;
    default:
        ppc_stop();
    }
}
~~~

旧 ppc_cpu_identify の定義・既存テスト用入口は保存する。製品では分類後の旧 BAT・power にある防御的再確認も保存する。
独立 PPCMMU.ELF の takeover.S は PVR を検査し、7400/7410 だけ bl ppc_7400_setup を実行する。7450/7455 は従来の bl ppc_cpu_setup を通り、両経路は pmap 初期化の前で合流する。

- 旧 setup 内部の PVR 再読はバイト保存のため許容する。
- 独立像は `sys/platform/powermac/mmu_boot.c`（fail・powermac_mmu_boot）の fail(e.out,"FAIL:KB:CPU\r\n") を TAKEOVER 前の同じ判定で呼ぶ。離脱後の停止先は `sys/arch/ppc/entry.S`（ppc_stop・ppc_stop_loop）。
- OF ノード名を分類に使わない。QEMU 7410 の cpu-version=800c1104 でも下位 16 bit は診断値として残す。

## 4. PowerMac 常駐量の見積もり

| 構成 | 製品カーネルの差分予算 | 測定対象 |
| --- | --- | --- |
| kdebug なし | .text+.rodata 約 0.2–1 KiB、永続 .data/.bss 追加 0 B | 新旧の同一構成で size -A と nm -S |
| kdebug あり | 同じ CPU 部分で約 0.2–1 KiB、診断用常駐状態の追加 0 B | 診断構成を個別に再リンクし map を比較 |
| kdebug.bin | CPU 初期化をリンクしない構成の増分予想 0 B | 対応する基準成果物とサイズ・SHA を照合 |
| 独立 PPCMMU.ELF | 数十〜数百 B の起動コード | 独立 ELF の PT_LOAD を別計上 |

- 上記は差分の予算。常駐変化は PT_LOAD の memsz とページ丸めで別に求める。境界をまたぐと 1 ページ増え得る。
- 分類表の常駐ポインタ・CPU ごとの idle フラグは不要。idle の版判定と新ペアの dssall を逆アセンブルで数え、割込み入口の追加命令は 0 を確認する。

## 5. ファイルごとの変更一覧

CPU ディレクトリは sys/arch/ppc/。行数はコメントを含む概算。以下の CPU 外の項目はすべて **本線のレビュー**。

| 所有ファイル | 新規／変更と規模 | 一つの責務 |
| --- | --- | --- |
| cpu_family.h | 新規 20–30 行 | 生 PVR の分類・両像の static inline 振り分け |
| cpu_7400.c | 新規 35–65 行 | 製品の新世代 BAT 失効と HID0 初期化 |
| cpu_setup_7400.c | 新規 12–48 行 | 早期 RAM BAT0 設置。派生元の表示を保持 |
| ppc_oea.h | 内部宣言 | 新 BAT・power・独立 setup の関数原型。DOZE_7400 は cpu_7400.c 内だけ |
| entry.S / takeover.S | 早期同期と独立像入口 | 最初の DBAT の前後同期、setup 呼出し先 |
| pmap.c / kernel_dec.c | 新ペア呼出し | 独立像 SR・SDR1 の選択と製品 idle の POW 前停止 |
| kernel_cpu.c / cpu_setup.c | 旧関数の変更 0 行 | 現行実装を比較の基準に維持 |
| sys/platform/powermac/kernel_boot.c | 変更、本線のレビュー | TAKEOVER 前の診断と製品初期化入口へ接続 |
| sys/platform/powermac/mmu_boot.c | 変更、本線のレビュー | 独立像の OF 診断 |
| build/ppc.mk | 変更 1–4 行、本線のレビュー | 独立像に early 用翻訳単位を追加し、entry.S が読む版定数ヘッダを HEADERS と MMU_HEADERS（HEADERS を継承）の両方に含め、両 ELF を再生成 |
| 製品 PPC source set・build/sources/ownership.mk | 変更 3–10 行、本線のレビュー | 製品用 1 単位を登録し全新規 C の所有・コンパイル構成を宣言 |
| tests/system/ppc_boot.py | 変更 2–15 行、本線のレビュー | CPU 行列と証拠の整合確認 |
| tests/registry.toml | 変更 6–20 行、本線のレビュー | 行列・時間・変異・依存を登録 |
| PPC CPU ホスト試験 | 変更／追加 50–90 行、本線のレビュー | 両入口の分類・SPR 順序・停止の検証 |

推奨案では mmu.S の共有関数を保存し、新入口を独立像用に追加する。machcfg.c の表と kernel_mmu.S を維持する。公開 SDK、KAPI、共通 HAL 契約の差分は 0。

## 6. 受入・試験・変異

| 受入項目 | 検査と証跡 | 検査を落とす変異 |
| --- | --- | --- |
| 新 PVR 2 種と revision | host で 000c0209/800c1104 と各上位値の別 revision を両入口に入力 | 下位まで一致を要求 |
| 未対応版 | 750 の上位値と未知値で停止を捕捉。750 が段 A で OF に達した場合だけ両像で FAIL:KB:CPU が 1 行、TAKEOVER がなく、世代別 setup への到達 0 件 | default を 7400 経路へ変更 |
| 製品 BAT | 各新 CPU で I/D 0–3U のゼロ 8 回と末尾同期、RAM BAT 設置 0 件を比較 | DBAT3U を削除 |
| 独立像 BAT | reset(4)、set(0,既存 L,既存 U) の順を trace。全 4 CPU で独立像の PROBES-PASS と DEC-PASSを確認 | count を 8 に変更 |
| 電力設定 | HID0 初期値を複数与え DOZE/DPM、NAP/SLEEP、他ビットの保存と同期順を比較 | DOZE を消す |
| 新 CPU への旧 SPR 混入 | 両像で旧 HID0 初期化・上位 BAT・L2/L3 書き込み が新経路に無いことを確認 | 最初の DBAT とストリーム停止の同期順を壊す |
| 7400 の起動 | ppc_boot_74xx の core・powermac で argv と CPU 別 serial を照合 | core の 7400/boot-serial.log を除去 |
| 7410 の起動 | 同じ CPU 経路を通る core と powermac を -cpu 7410 で起動し 各 run の argv と同じ run の serial にある既存 MACHCFG HID0 pvr= の生値上位 0x800c を共に要求 | ① argv だけ 7400 と交換 ② serial だけ 7400 と交換し、個別に失敗 |
| 7450/7455 の回帰 | 同じ QEMU・ISO 条件で各 6 構成、順序・負例と既存変異を維持 | boot_wrong_config / missing_7455 |
| 新 CPU の実効 HID0 | ppc_boot_74xx は既存 MACHCFG HID0 行（`sys/platform/powermac/ppc_kernel.c`（apply_machine_config））で DOZE と DPM が共に 1、NAP と SLEEP が共に 0 を照合（同表示に到達する構成） | DOZE を NAP に置換 |
| machcfg | 両 CPU で MACHCFG の報告行が seed=plat … nap=0/n-a。nap7450 を有効にする設定ファイルを置いても同じ値・出所 | 新ペアで nap7450 を許すと n-a が def/file に変わり失敗。power_apply は 7450 以外で戻るため HID0 は判定に使わない |
| 旧 SPR と同期 | 両像で 7450/7455 の SPR 操作・同期の順序と値を基準ホスト trace と完全照合 | 同期を入れ替える |
| 旧関数のバイト | 同一コンパイラ・フラグでkernel_cpu.o・cpu_setup.o の全生バイトと relocation の完全一致 | 旧 NAP マスクの 1 bit を変更 |
| 時計と操作 | OF timebase-frequency、TB 前進、DEC tick と入力後の復帰、既存シェル出力を観測 | 新 CPU で待機からの復帰を抑止 |

**完成像の比較手順**

1. 基準と候補を同じツール・設定・再現可能なビルド条件で生成。基準の二重ビルドで自然差を先に調べる。
2. 各 ELF の map、ELF ヘッダ、section、PT_LOAD、逆アセンブルと ISO 内ファイル一覧・digest を保存する。
3. 新規追加コードと入口の変更範囲をシンボル・アドレス・長さで列挙。旧領域の対応付けと生バイト比較を別々に記録する。
4. 完成像の旧 PT_LOAD と ISO 内の旧ファイルの差は配置・分岐変位・管理情報を含め参考として報告。リンカ配置は操作しない。合格条件は (a) 旧 2 オブジェクトの完全一致。旧 2 ファイルの変更が必要なら (a) を「7450/7455 の関数ごとの逆アセンブル（再配置の記号名で正規化）の一致」に置き換える。(b) 旧 SPR・同期列の一致。(c) 旧起動 12 組・既存変異の成功と下記の束の時間。
5. 両 ELF の entry.S の 7450/7455 経路を逆アセンブルで基準と差分比較する。追加した PVR 検査・分岐以外の命令と順が同じで、各分岐先が基準の対応命令に着地することを示す。両 takeover と新ペアの DR・BAT・SR・SDR1・POW も実行順で照合する。

**実行単位**

ユーザー指示（2026-11-29）「これは起動の部分だけを分けてシェル以降は統一して」。`ppc_boot` は 7450/7455 の 12 組、`ppc_boot_74xx` は 7400・7410 各 2 構成（core・powermac）の起動を照合し、シェル到達後の打鍵・機能試験は全 CPU 共通の台本にまとめる。

- `tests/system/ppc_boot.py` に各検査の CPU 集合を渡し、同ファイルの build の同時 2 台を維持。1 構成の ISO は 1 回生成して 対象 CPU で共有する。
- 同ファイルの missing_marker の core READY、link READY→LAN→HEAP、シェル系 Loading→EOT→HEAP、neg1 の既定 trap と READY 禁止を維持する。
- 2 + 2 + 12 = 16 組に argv、ISO digest、CPU、case、serial を残す。各ゲスト 40 秒と CI 全体の実時間を別々に測る。同じ runner の構成別実時間で registry の ppc_seconds を更新し、CI の束割りを再生成して、7400・7410 を足した後も 7450/7455 を含む束を含め全束の重みが 900 秒の上限の内であることを要求する (本線 PM 2026-11-29: 意図は「束が詰まって G13 の分割が要る状態にしない」で、旧い束の重みを増やさないことではない)。証跡: 段 C の実測で ppc-guest-1 は 672→704 秒 (余り 196 秒)、全 13 束が 900 以内。段 F の分割後の束割りは [ci_v2 §6](../../design/tools/ci/ci_v2.md#6-全件の所要) に記録する。
- cpu_7400.c は `sys/arch/ppc/kernel_cpu.c`（PPC_CPU_HOST_TEST）の置換マクロをコピーし、旧ファイルは変更 0 行。ホスト試験は privileged 操作のみ差し替え、製品の分岐を通す。独立像も同じ分類入力で試す。
- -mcpu=7450 の既存フラグを維持し、新 CPU で到達する命令列を照合。コンパイラ変更による旧バイト差を混ぜない。
- 段 A（0.5 日）基準の再現性・map・旧 12 組と独立像の基準を採取。mac99 -cpu 750 の OF 到達を確認し、到達不能なら 750 はホスト負例だけとする。
- 段 B（0.5–1 日）最初に entry.S の dssall を既存 -mcpu=7450 -mno-altivec でアセンブルし逆アセンブルを確認する。その後、分類、製品、独立像を実装し、各入口とホスト変異を同時に結線。入口仕様確定後は両像を並列実装可。
- 段 C（0.5–1 日）B 後に 20 組・ホスト試験・変異を実施。独立像と製品像の検証は別出力先で並列可。
- 段 D（0.5 日）最後の変更後に src_owner、build_sources、include_layers、link_layers、ppc_common_compile、影響する登録検査を通す。
- 新規・変更検査は --mutate を実施。旧バイト差・常駐量・未実施の実機項目を PM へ渡す。

## 7. PowerMac3,3 実機の確認手順（ユーザー実施）

1. OF バナーと root の model/compatible、/openprom、/chosen、devalias、show-devs を記録する。
2. 実際の CPU パスで .properties を採取。cpu-version、reg、CPU/bus/TB 周波数、cache-block-size、L2 プロパティの有無を記録する。
3. 既存の起動媒体と復帰方法を用意し、試験像の SHA と構成、シリアル接続、電源投入時刻を記録する。
4. takeover 前後、PVR、ベクタ設置後、READY またはシェルまでを連続採取。停止時は最後の行と到達段を保存する。
5. 診断像で初期 L2CR（有効ビットを含む）、7400 の THRM1–3 と PM 割込み禁止状態を EE 許可前に採取し、TB の連続読みで前進を記録する。HID0 の DOZE/DPM、TB の増加、DEC tick の経過を観測。待機後のキー入力・時計の継続・再起動を確認する。
   診断像で POW 直前・idle 復帰後の時刻と割込みベクタ、入口の保存 SRR0/SRR1 を採取する。CPU 電源電流の同期波形を同じ機体の POW を飛ばす対照試行と比較し、待機区間の低下と復帰時の回復を記録する。DEC 試行は外部入力を止めて期限で 0x900、外部試行は DEC 期限を延ばし待機中に入力を与えて 0x500 と MPIC 要因を確認。各試行で DOZE 設定・電流の遷移・対応する割込み・呼出し元への復帰を同一時系列で示す。進入を判別できない記録は未確認とする。
6. 既存シェルで同じコマンド・描画・入力を確認。機体依存の失敗は OF の該当ノード、BAR、IRQ、画面条件と共に別記する。
7. 実機の PVR と一致する機種だけを確認済みとする。7410 実機の成績、外付け L2 の健全性を QEMU 成績から推定しない。

## 8. 未決（ユーザー判断 1 件）

1. PowerMac3,3 のチップセット・画面・NIC・割込みの機体差は、実機記録を取得してから別段を開くか判断することを推奨。

## 反論

なし。

## 確定 (2026-11-29、sol 第 3 回「条件付きで確定可」・fable reviewer 第 3 回「確定してよい」、PM が反映)

往復: r1 (sol P1 1・P2 多数、fable P2 4・P3 6) → r2 (sol 条件付き、fable 確定可で P2 2) → r3 (sol 条件付き、fable 確定可で P2 1・P3 3)。3 回で確定。本線 PM の条件 2 件は DECISION.md の末尾。

**PM の決定 (本文に優先)**
1. 独立像の SR・SDR1 (sol r3・fable P3-3): 新ペアだけ専用の関数 `ppc_7400_sr_sdr1_load` を新しいアセンブラのファイル `sys/arch/ppc/mmu_7400.S` に置き (sync → SR 16 本 → sync → isync → sync → mtsdr1 → sync → isync)、`pmap.c` の呼び出しで新ペアだけこちらを呼ぶ。`mmu.S` の既存 `ppc_sr_sdr1_load` は変えない。§5 の新規は 4 つ (cpu_family.h・cpu_7400.c・cpu_setup_7400.c・mmu_7400.S)。
2. 独立像の DR の再有効化 (sol r3): `takeover.S` の末尾ではなく `sys/platform/powermac/mmu_start.c` の `arch_mmu_enable()` の呼び出しで新ペアを分け、mtmsr の前の sync と後の sync → isync を保証する (共有の `arch_mmu_enable` (mmu.S) は変えず、新ペアは cpu_7400 側の入口か前後の同期で)。
3. 例外と exec の DR の切替 (sol r3): 両像のベクタ (`vectors.S`・`kernel_vectors.S`) と製品の `exec_resume.S` の mtmsr を同期の監査に入れる。新ペアで前後の sync が足りない所は、新ペアの経路だけで補う。7450/7455 の経路の命令を変える必要が出たら、その所を列挙して PM に返す (段 B で止める)。
4. DST と tlbsync (sol r3・fable P2-1): 逆アセンブルの単発監査は「監査した像」の証跡に限る。製品は `exec` が VFS から監査の外のコードを読み込むので、新ペアでは該当の特権 `tlbsync` の前に `dssall` を必須にする。DR の切替の前の省略の可否も同じ条件で判定する (監査の外のコードが走った後の切替は省略しない)。待機の側も、監査の外のユーザーのプログラムが DST を動かし得るので、新ペアは POW の前に毎回 dssall (表 2-22 の POW の行)。
5. 新ペアの判定の方法 (fable P2-1・sol r3): 待機・tlbsync の前・DR の切替の前の新ペアの判定は、その場で mfpvr を読んで上位 16 bit を比べる (常駐の変数は足さない)。dssall は機種の層に直に書かず `cpu_7400.c` の 1 関数 `ppc_7400_stream_stop()` (C から呼ぶ所) にまとめ、アセンブラの所 (entry.S・takeover.S・ベクタ) だけ命令のまま。§4 の目標の文は「7450/7455 の待機・該当の経路は、mfpvr・比較・分岐の 3〜4 命令の増。永続の .data/.bss は 0 B」に直す。
6. 常駐量と工数 (fable P3-4): 共有のファイルの変更が増えたので、常駐の見込みを 0.5–2 KiB、段 B を 1–1.5 日に見直す。実測は段 C。
7. 7410 の照合 (sol r3): core は READY の約 2 秒後に MACHCFG HID0 と PVR の行を出すので、ppc_boot_74xx の起動の判定に同じ run の PVR 行まで待つ条件を入れる。argv と serial の個別の取り違えの変異はそのまま。
8. 7450/7455 のバイトの合格条件 (本線 PM 了承): (a) 変更 0 行の旧 2 ファイル kernel_cpu.o・cpu_setup.o の生バイトと relocation の完全一致 (b) ホスト試験で 7450/7455 の SPR と同期の列が基準と同じ (c) 既存の 7450/7455 の起動 12 組と既存の変異が通り、7400・7410 の構成を足した後も束の重みが上限 900 秒以内。新ペアの分岐が入る共有のファイル (entry.S・takeover.S・kernel_boot.c・kernel_dec.c・pmap.c・mmu_start.c・ベクタ・exec_resume.S・mmu.S を呼ぶ側) は、7450/7455 の経路が「足した検査と分岐のほかは命令と順が基準と同じ」ことを関数ごとの逆アセンブル (再配置の記号名で正規化) の差分で示す。旧 2 ファイルを変える必要が出たら (a) を同じ方法に置き換える。完成像の比較は参考で合否にしない。
9. 未決 1 件 (PowerMac3,3 の機体の違い) は推奨どおり: 実機の記録が取れてから別の段を開くかを判断する (ユーザーへの諮りは本線 PM)。

## 段 B1 の実装で設計者が決めたこと

- PM 追記 2 に従い、共有 C の旧経路は呼出し順・引数・SPR 操作と同期を照合し、命令の並べ替えと同じ行き先の分岐反転を許容する（本線 PM 了承。枠外への書込み順も照合）。
- ppc_boot_cpu_init は製品の旧識別結果と生 PVR を受け取り、識別失敗時だけ新ペアを分類する。PVR の記録は製品と同じ BAT 初期化前に行う。
- 製品の初回 paging 有効化は既存の ppc_enable_translation 入口で製品だけ版を判定し、新ペアは kernel_mmu.S の専用命令列へ分岐する。独立像の arch_mmu_enable は B2 で扱う。
- pmap.c は独立像だけで使うため B2 で扱い、製品の HPT 失効と root の全失効にはそれぞれ stream 停止を入れる。

## 段 B2 の実装で設計者が決めたこと

- PM の決定に従い、takeover.S の旧ペアの直接呼出しを保存し、新ペアだけ専用の setup に分岐する。
- 独立像のビルドでは PowerMac のヘッダを PC-98 より先に探索し、mmu_start.c が使う PowerMac の platform_kernel_entry.h を再ビルドの依存に含める。
- 独立像の DR 再有効化入口 ppc_7400_mmu_enable は、新ペアの SR・SDR1 操作と同じ mmu_7400.S に置く。
- 独立像の全 TLB 失効にも mmu.S の製品用 PVR 検査を適用し、7400/7410 だけ tlbsync の直前に dssall を実行する。

### 段 D の取り込みで決めたこと (PM、2026-11-29)
- 比べる道具 (seqcmp.py、置き場は ~/os32-tmp/run/ppc-7400-d2/) の既知の限界: 合流点で比較の式を集合にまとめるため、先行分岐の両腕で比較の値を入れ替え合流後の分岐で呼び先を選ぶ形の変更は一致と判定し得る (sol の第 3 回の確認)。実際の段 B1・B2 の変更にこの形は無く、関数 47 件・アセンブラ 24 件の比較は一致。道具は本線 PM の条件 (1) の補助なので、この形の作り込みはここで止める。

ユーザー指示（2026-11-29）「これは起動の部分だけを分けてシェル以降は統一して」。`ppc_boot` は 7450/7455 の 12 組、`ppc_boot_74xx` は 7400・7410 各 2 構成（core・powermac）の起動を照合し、シェル到達後の打鍵・機能試験は全 CPU 共通の台本にまとめる。
