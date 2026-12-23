# 票の冒頭の経緯の控え (2026-12-23)

現行の票の状態行が経緯で埋もれたので、2026-12-23 の時点の冒頭と再照合・レビューの節をそのまま移した。今の状態は各票の状態行。

## TASK_T7_AND_FOLLOWUPS の冒頭

> 上位: [V3_PLAN](../../tasks/v3/V3_PLAN.md)

> 状態: **受入完了・実機確認待ち (2026-10-20、T7a・T7b の全段が main に着地し NP21/W で受入、残りは実機 Ra266 での確認 = 台帳 T7B-REALHW)** — **T7b-b5 受入 (`~/os32-tmp/evidence/2026-10-20/t7bb5a/RESULT.md`・`t7bb5b/RESULT.md`)**: b5a で Latin-1 を半角・前景移動の EV_FOCUS。b5b で ①計測 (NP21/W: cold 1000 字 seq 2.9 秒・scatter 6.8 秒、最初の text() 0.14 秒、gshell の main→最初の合成 0.29 秒、FD peak 5/16、gshell stack 10,184/40,960 B) ③FD 起動 (SQLITE_ONLY・MINIMAL で lease は NOTFOUND→KCG、CUI で確認) ④破損・短読・上限超過で操作継続 ⑤x87 復帰 (fp_scope が呼び手の例外フラグを消していたのを FNSTENV/FLDENV に直して合格) ⑥trim・設定変更・終了 各 20 回で増加 0、S7 の残り (頁戻り 16 頁、STOP) 合格。未確認は ② D15 (P100 で)・FEP の半角カナ・gshell の guard callback 中の STOP → 台帳 T7B-REALHW。論点: 16px slot 682 に 1000 字の画面は入らない。 — **T7b-b1/b2 受入 (S3b、`~/os32-tmp/evidence/2026-10-20/t7bs3b/RESULT.md`)**: lease・limit・other/子、leak20+fault 後 FD は fep.db 1 本で lease 全 FREE、fixture=OK、probe は INVAL、GUI 中の hsync 置換は BUSY。**T7b-b3/b4 受入 (S7、`~/os32-tmp/evidence/2026-10-20/t7b34s7/RESULT.md`、main の S7 取り込み)**: b3①②③④⑦・b2⑥・b4①〜⑥ 合格 (③④⑥ は条件付き)、受入中に U+00A5 が `\` に見える誤りを直した。未確認 (b5 で回す): b3⑤ のゲスト、b3④ の頁戻り、b3⑥ の STOP と 20 回、FEP の半角カナ。**b5 で直す (PM 決定、推奨どおり)**: Latin-1・Latin 拡張 (U+00A0〜U+024F) を半角 8px にして Inconsolata で描く (U+00A5 は ROM の ¥ 8px、ギリシャ・キリルは全角のまま) — 今は 2 バイト UTF-8 が全角の枠で「Å ngströ m」と隙間が出る。字を持つ app の終了で前景が移ったら EV_FOCUS を出す (NOSPC の app の再試行)。 — **T7b-a6 (2026-10-20、`~/os32-tmp/evidence/2026-10-20/t7ba6/RESULT.md`、NP21/W clk_mult 140、P100 の値ではない)**: a5 の 50 秒超は東雲の open 29 秒 (cmap format 4 の 4 配列が read cache 2 枠を奪い合い read_at 16,479 回) — `READ_CACHE_SLOTS` 16・`READ_CACHE_SLOT_BYTES` 1024 にして open 0.13 秒、1000 字 seq 2.8 秒・scatter 11.7 秒 (旧 17.9・18.6)、FONTCHK は不変。FD は待機中 1 本 (fep.db)、アプリの SQLite 書込みで最大 3 本。**PM 決定 (Fable の指摘でアプリの平文 open 2 本を足す)**: `VFS_FONT_FD_RESERVED`=9・`_MAX_SHELL`=2・`_MAX_APP`=2・`_MAX_APP_TOTAL`=2 (9+2+2=13、park 中と前景の両方が font を開けば後の方は NOSPC→KCG)。**採る (PM の推奨、票の「a6 で決める」の範囲)**: (a) 製品の Face は値で返さず static/arena にその場で開く (17KB、gshell の stack 40KiB、試作で 32×2KiB が stack あふれ) (b) cmap を常駐 (東雲 +33.5KB、未 cache 字 11.7→約 6ms の見込み)。(a)(b) は b1 S1 の前の小段 a7 で入れる。未測: FEP 学習の journal・`<` redirect・入れ子 loader (exec.c:2030-2046 で main 前に close するので同時 1)、shlib の open。帯は shell 枠 741,376B に gshell 271,552B + font 見込み 154KB で約 185KB 残る。 — **T7b-a5 受入 (2026-10-20、main 4c3b633、`~/os32-tmp/evidence/2026-10-20/t7ba5_np21w/RESULT.md`)**: ホストで受入①〜⑤ (東雲 16ppem は EBDT 原本 7,059 字と全一致、全 corpus で代替 0、変異 15 本 RED、386 命令検査、x87 と SSE で 1bpp 反転 0)、NP21/W で `font_test -c` の FONTCHK 3 行が期待値と一致し見本 16/32px を目視。観測: 3 書体 1,483 字の逐次読み raster に 50 秒超 → a6 で測る。持越し: t5a_display.elf の bswap 1 件と `check_isa386.py` を全成果物へ広げる件、短い dst を倍化前に断る改善・SSE 綴りの明示禁止 (Fable の軽 3・4)。**一時体制 (2026-10-20、ユーザー指示)**: 設計は Fable が書き Opus がレビュー、実装は Opus が書き Fable がレビュー (Fable の枠を節約、sol/astra の枠切れ)。b1・b2 の詳細設計は §3 の表の後。b2 S3a 着地 (aef747a、Fable レビュー可)。 — **ユーザー決定 2026-10-19: GUI の標準フォントは 1bpp** (グレー・KCG ROM の 16px 和文は採らない。きれいさの目安は Win98 相当)。**ユーザー決定 2026-10-19: GUI の標準の和文フォントは JF ドット 東雲ゴシック 16** (配布セット 20150527、TTF 1,954,728 B、sha256 `5e265e45…7cc`、東雲 0.9.11p1 由来で実質 public domain、JF は独自の権利を主張しない)。16ppem・unhinted・閾値 128 で原本 BDF と画素一致 (JIS 6,879 字中 ¢£¬ の 3 字だけ cmap が半角形を選ぶ)、上限超過 0 (輪郭最大 24・点 184)、JIS X 0208 100%。**32px は 16px の 1bpp を最近傍で 2 倍** (輪郭を 32ppem で描き直さない — 半画素の境目が黒く入る)、字形 cache の 32px slot は使わず arena を 16px slot に回す (設計 T2)。欧文は Inconsolata (東雲の半角は `\`→円・`~`→上線の旧 JIS 割当のため採らない)。IPAex は標準ではなくなる (配布を続けるかは b3 で)。調べと比較の見本は `~/os32-tmp/run/shinonome/`。IPA を選んだ理由は経産省のフォントという以外に無かった (ユーザー)。**字形の bitmap cache の設計は確定** (astra 起草・Opus 3 往復、`~/os32-tmp/run/glyphcache/DESIGN.final.md`): owner ごと (gshell と前景アプリ、「KCG 相当 64KiB × 2 系統」) に 64KiB を一括確保する arena、中は 16px 用・32px 用の固定 slot (20×21・36×37、1bpp) と age による近似 LRU、key は (font_set, codepoint, px) で hit なら cmap を通らない、KCG/代替へ落ちた字も印の entry、face/設定の変更や age の満了は arena 全体を無効化、gshell は trim で arena を手放さない (app は返す)、slot を超えた字は uncached で描いて数える。a5〜b3 はこの設計に従う。システムフォントは入れ替えても成立させる — 条件は TrueType glyf・cmap 4/12・字ごとの上限内 (超える字は KCG/代替)・配布してよいライセンス、切替は §2-3 の安全点の手順と face 世代で。埋め込みビットマップ (EBDT) の対応は範囲外 (後から足せる)。 **ユーザー決定 2026-10-19: font の読み込みは逐次読み (案 A) の系譜 + キャッシュ** — 一度は「小さい表だけ常駐」(案 B) を選んだが、A が実装・全符号位置の対照試験済みで B でも glyf の切出しと directory の自前は残る (差は数百行) こと、B は IPA 1 書体で約 336KB 常駐することを見直して A に戻した。速さはキャッシュで補う: read cache は LRU で枠の数を定数 1 か所で変えられる形にし、cmap を常駐させるか枠を増やすかは T7b-a6 の cold/warm 1000 字の実測で決める。IPA は 2 書体とも扱える。 — **ユーザー決定 2026-10-19: 欧文フォントは Inconsolata Regular 3.000** (SIL OFL 1.1、108,684 B、sha256 `127875d2…12b7c`、取得元 googlefonts/Inconsolata v3.000 の fonts_ttf.zip)。候補 5 本 (Inconsolata・Vera Sans Mono・DejaVu Sans Mono・JetBrains Mono・Source Code Pro) の表・実測・1x 見本は `~/os32-tmp/run/t7b-a1/report.md`。16ppem の送りがちょうど 8px で横縮小が要らない。T7b-a1 の調べ: Latin 191 字と JIS X 0208 6,879 字 (IPAex) の上限案 (点 512・輪郭 32・component 8/深さ 4・span 2KiB・bbox 40px、作業域 32KiB+出力 2KiB) を超える字は 0。ttf-parser は既存 0.21.1 を MIT で vendor 化し、公開の loca/glyf API に字形単位の一時 table を渡す薄層で read_at の読み込みが作れる (自前 reader 約 900〜1,400 行)。**残る設計点**: EM=16px を 16px セルに入れると全候補で Å の上・ç の下が欠ける — line-height と EM の扱いを a5/b4 で決める (縦縮小や個別補正を黙って入れない)。**T7a の節目の受入 — T7a 完了** (dea3edd、`~/os32-tmp/evidence/2026-10-19/t7a_milestone_np21w/RESULT.md`): T7a-1a〜2e の合格項目を最終版で 1 回ずつ回して全部合格 (HDD 通常・kcg.mod 無し・planar・Cirrus・FD 2HD 書込み禁止)、T5 の最小の回帰と IME の約束も合格、製品の異常 0。FD 空き 2HD 82KB / 1.44MB 295KB。記録: NP21/W の `[display] A9 code=28 dot=28 restored=28 vsync=0/0/0` (CODE/dot の差は実機で)、GUIRUNKEY の通知まで 16.6 秒 (T5 は約 7 秒、原因未調査)。全体検査 b6a686b。台帳 E10-4・T7-V86CTX・H-6b は閉鎖。**T7a-2e・KBDMOD-1 受入** (dea3edd、`~/os32-tmp/evidence/2026-10-19/t7a2e_np21w/RESULT.md`): 通常の V86 が直接低位で `-t`・`-g -t`・STOP とも成功、session の間の空き頁は不変 (旧 backing 159 頁を取らない、V86 時の peak −636KiB — 起動直後の空きは前と同じ)、GUI→CUI→V86→GUI 20 回で空き頁・KHEAP・leftover・restore_mismatch・shift 状態が不変、生成地図の V86_LOW (160 PFN、FIXED/kernel/WB、eligible 0) とゲストの区間表が一致。KBDMOD-1: V86 の前の STOP と V86 中の SHIFT の後も OS32 の shift 状態は 0。未実行: `v86 -b` (DOS の NHD 無し)、09A0h の直読み (API に I/O 読みが無く mode2=01 で代用)。最後の全体検査は b6a686b (T7a の節目)。**T7a-2d 受入** (ebed6de、`~/os32-tmp/evidence/2026-10-19/t7a2d_np21w/RESULT.md`): 採取 active 印 (rec!=0・keep_if=1・g/tv 差 2) を読んでから V86 中に CTRL+STOP → HOTKEY で戻り kills 0、g/tv 差 0・rec/ops/owned/tv/keep_if 0・CR3 復帰、直後の `v86 -t`・`-g -t` 成功、正常の `-g -t` は表示に触らない。hostdrv の名札は build/out の版。未実行: #PF/#GP → kills+1 (ゲストで採取中に例外を起こす口が無い、host で確認済み)。**STOP が V86 の外で届くと ABORT 経路で kills+1** (後始末は同じく効く) — ② はこの 2 経路。**見つけた不具合 KBDMOD-1**: V86 の外の STOP の後、CTRL の離しだけが次の V86 ゲストへ渡り OS32 の shift 状態に CTRL が残る (kbd_deliver が V86 中は修飾キーも全部ゲストへ回す) → 修正中。**T7a-2c 受入** (cbb79d4、`~/os32-tmp/evidence/2026-10-19/t7a2c_np21w/RESULT.md`): 新 ABI の kcg.mod が PAIR rc=0、V86 3 回 (通常・STOP・-g -t) の後に kcg の cache が全失効し、読み直しで misses +100・字形の hash は前と同一 (CODE 復帰)、GUI の日本語の再描画も正常、kcg.mod 無しは CODE だけ戻る、9821 相当 (045Ch=40・GRCG/EGC あり) の PEGC 480 と planar で V86 後の画面が正しい。NP21/W の固定診断 `[display] A9 code=00 dot=00 restored=00`・CG 窓 WB・VRAM UC (記録)。⑤ 9801 の gui_gate は確かめない (ユーザー決定 2026-10-19: 9821 は後方互換があり 9801 構成の互換は担保しない、台帳 H-6b は閉鎖)。気づき: 固定診断の A9h が 'A' の空白のラインを読んでいて CODE/dot を見分けられない → 実機の回の前に字とラインを変える。**T7a-2b 受入** (27296d3、`~/os32-tmp/evidence/2026-10-19/t7a2b_np21w/RESULT.md`): 通常の page0 は NP (PTE[0]=0x2) のまま起動・GUI⇔CUI・FEP・filer・edit_gui・hsync・PEGC/planar で fault 0、page0 を読んでいた sysclk・memory_boot・kbd・crt_diag の値は前と同じ、V86 3 回 (通常・STOP・-g -t) の後で空き頁/KHEAP/leftover 不変・restore_mismatch 0・物理 page0 は原本と一致 (NP21/W 本体の書く 4B を除く)。気づき: hostdrv sync の名札が build/out ではなく git HEAD を出す (道具)。**T7a-2a・T7a-1 の後追い 受入** (e51b5b8、`~/os32-tmp/evidence/2026-10-19/t7a2a_np21w/RESULT.md`): CPL3 から `v86 -t`・`-g -t` が成功し後の KAPI も正常、OK→STOP→OK の 3 回で空き頁・KHEAP・leftover が前後で不変 (pin/staging 残り 0)、STOP 直後の再入 2 回とも OK。KHEAP は mailbox で常駐 +880 B、`-g -t` の peak +9,352 B (見込みどおり)。KCG 無しの理由の 1 行が GUI を求めたとき画面とシリアルに残り、断った描画アプリは exit 1 で fault 0、旧 mincho.kcgfont は prune で消えた。気づき: prune_stale.py が知らない引数を黙って捨てて dry-run になり NHD をマウントしたまま残す (道具の癖)。**T7a-1b・T7a-1c 受入** (d6fc417、`~/os32-tmp/evidence/2026-10-19/t7a1bc_np21w/RESULT.md`): 旧 font は配備の prune で NHD・HostDrv から消え、KCG 部品だけで日本語 (File Manager の名前・IME の変換) を表示、実 ROM の固定 1000 字は cold 37.0ms (hit 90%)・warm 31.1ms (100%)、kcg.mod 無しは起動継続・os32gui と描画アプリは描画せず CUI へ、KCG 部品で常駐 +17 頁。PEGC/planar の識別・boot-sync の値は前と同じ、V86 3 回 (通常・STOP・-g -t) の後の物理 page0 は原本と一致 (NP21/W 本体が書く 0x4F1-0x4F3・0x5BB を除く — エミュレータの仕様、⑥ の照合から除外)。後追い: KCG 無しの理由の 1 行がシェルの起動で消える・断った描画アプリが [Process crashed] になる・HostDrv に旧 mincho.kcgfont が残る。未実行: boot2/DOS (DOS の NHD 無し)。**T7a-1a 受入** (fdb7783、`~/os32-tmp/evidence/2026-10-19/t7a1a_np21w/RESULT.md`): planar の BB を boot の連続 pool 32 頁 (0xED0000) に、gshell への移譲は最初の GUI 入りの 1 回だけ (BOOT→GSHELL)、GUI⇔CUI 2 往復で空き頁の増減 0・leftover=0、KDEBUG=1 の selftest 229/229 (test_gfx_ledger 含む)、PEGC・Cirrus の往復も回帰なし。既定構成の起動直後の空きは T5 節目から −32 頁。気づき (合否外): planar の起動ログ `[mem] bb=64` (planar 分 32 頁の 2 倍、数え方未確認)、配備直後の最初の起動だけ exec_peak 65544。全体検査で旧 BB 前提の host 試験 2 本の追従漏れ (fdb7783 で直し)。以下は設計の版の記録 — 本文を全部持つ実装用設計案。本版は **r6 (2026-10-19、T5後の再照合反映)**。共通依頼の状態行は維持し、旧版の Opus 5.5 第3回 Approve は本版の承認・実装・受入とは区別する。
> **T5後の再照合 r6 (2026-10-19)** — 基点 `846dbeb`、VK32 220,607B・core raw 362,288B・常駐末尾0x18c000。照合記録は `~/os32-tmp/run/t7recheck/RECHECK.md`。部品枠10/10、T7は既存部品・gshell静的リンク/shlibを使い、診断は既存kdebug/試験像、splashはcoreのまま。低位番地・頁数は一致し、NP化・予約統合・backing撤去はT7に残る。T7bの既存ゲートは維持し、shell1MiB/stack40KiB・私有2MiB・FD peak・P100/32MB性能は未測定。engine stack32KiBのhigh-water 4,668B・残28,100Bは入口実績で、T7経路の深さを保証しない。T7a-2cの9821再描画・6Ah/68h/CODE・CG窓WB、-2eのRa266 -g/boot2/DOS/page0原本引渡しと実機計測はT4T7-RHへ送り、段のNP21/W受入を止めない (D15は最終段、Ra266値と別)。台帳の10月19日実績 (LAN hsync・実音・v86 -t・GUI・FD SQLITE_ONLY) は維持し、#DF試験像・STOP後再open・-g -t/DOS/boot2/page0は残件、PCMCRACKLE-1は別件延期。LANFS/L-F完了はT7の入口条件にせず、CDはFD/HDD起動後のインストール元だけとする。
> **ユーザー決定 (2026-10-17)**: 「T4 から T7 までは実機でテストを行わず、エミュレーター上だけで確認を取れれば大丈夫」。真意は「ソフトウェアのコード変更はエミュレータでの確認で十分。ハードウェアに触るカーネルの変更は実機のテストをまとめて行う」— 各段の合否は NP21/W (64MB) で決める。本文で実機の観測を求めている項目 (T7a-2c の 9821 実機の再描画と H-5 の CG 窓、T7a-2e の Ra266 `-g`/boot2/DOS、T7 §3-2 の Ra266 の計測) は、ハードウェアに触る変更がある程度たまった所でまとめて行う実機の回 (台帳 T4T7-RH) へ送り、段の受入を止めない。本文の「実機未確認を NP21/W だけで閉じない」系の記述は、この行が上書きする。
> **レビューの経過 (PM、2026-10-16)**: astra が起草 (r2・r3) → Opus 5.5 が独立レビュー 2 往復 (r1「直してから」、r2「確定してよい (未決の争点はユーザーへ)」)。往復の記録は `~/os32-tmp/run/t3design/T7_AND_FOLLOWUPS/` (`opus_r1.md`・`astra_r2_response.md`・`opus_r2.md`)。F5 は return PC 検査を維持、F7 は CPU 命令だけならメーカー資料必須・既存実装任意に決定済み (§7)。本文へ反映済み、実装と未測定ゲートは残る。
> 設計: Codex。再照合基点 `846dbeb` (2026-10-19、main、作業木差分なし)。旧調査基点 `3c4171a`、元の設計レビュー基点 `59c4285`。D1〜D36・契約・順序は変更しない。file:line はこの再照合基点、相対リンクは正典の `docs/tasks/v3/` 配置を基準とする。
> 決定本文は [MEMMAP_V3.md](../../decisions/MEMMAP_V3.md)、柱/範囲/順序は [V3_PLAN](../../tasks/v3/V3_PLAN.md)。前提は `TASK_T3_LAYOUT` と `TASK_T4_T6_MODULES`。後半の既存票を置換せず、接続契約と未起票項目の着手ゲートを定める。

## TASK_T7_AND_FOLLOWUPS §0

## 0. 再照合

単一利用者・単一タスク・協調切替、攻撃者を想定しない。検査はバグ・装置の誤動作からの復元と像の予算のためで、認証・暗号・権限分離強化は追加しない。性能は P100/32MB で D15 を満たす範囲に限る。上位決定は `MEMMAP_V3.md:17-54`、再照合規則は `DOCS_REORG_T3.md:60-63,86-93`、装置の根拠は `docs/CONSTRAINTS.md` [HW3] に従う。

| 元票の前提・着手条件 | 分類 | 今の根拠 / r6 での扱い |
|---|---|---|
| T2 の e5〜e12 の再init/revoke/再attach・200行・Unicode橋は引渡し待ち | 吸収済み | T2e 受入済み (`TASK_T2D_T2H.md:190-227`、閉鎖台帳 (アーカイブ: `docs/archive/v3/DEFERRED_CLOSED.md`))。公開leaseを基盤として引継ぐ |
| f2〜f13/g の map・allocator・trim は引渡し待ち | 吸収済み | 閉鎖台帳 (アーカイブ: `docs/archive/v3/DEFERRED_CLOSED.md`) の F/G 各行。通常文脈の安全点を再利用し、font独自の借用guardは追加する |
| h の V86/STOP 復元が未確定 | 要改訂 | 既存session/正確なPTE復元・通常文脈回収は `sys/platform/pc98/legacy/v86_mem.c`、`sys/kern/mm/paging.c`。未観測は台帳に残し §1 で受ける |
| T3→T4→T5-0→T5a→T5b→T5c→T7a→T7b | r6で更新 | T5-0はstack計測・KSTK-DF。engine stack 32KiB + NP 1頁で決定済み (深さ100のhost実測24,388Bが収まる、SQLITE_MAX_EXPR_DEPTH=100のまま、ユーザー決定2026-10-18)。T5bはcore FAT回帰とPOST_ROOT CD、登録核T5c-0をCDより前へ。EARLY/HostDrv分離段は削除。T7はT5c-1のKCG facade/cache・T5c-3の原本/V86復帰口とT5最終一式を受ける |
| planar BB の旧低位 backing をpoolへ移す | 維持 | `sys/include/memmap.h`、`sys/kern/mm/memory_boot.c`。CLIENT/SURFACE契約は維持してbackingを替える |
| Unicode の暫定RO leaseをT7まで残す可能性 | 要改訂 | 撤去はT3の組表/KAPI化と同時 (経緯: `docs/archive/v3/DOCS_REORG_T3.md`)。T7aは撤去済みを照合する |
| `.kcgfont` 廃止とKCGのpool cache (64KiBは計上値) | 維持 | 旧低位cache/boot読込は `sys/dev/video/kcg/kcg.c` に存続。T5c module化とT7a caller撤去の境界を照合 |
| 旧font KAPIをNOSYSにする | 吸収済み | boot終了後のNOSYSは `sys/dev/video/kcg/kcg.c`。T7aはboot読込も撤去し旧slotのNOSYSを保つ |
| CUI表示復帰と両ページ消去 | 吸収済み | `sys/platform/pc98/legacy/v86_io.c`、`sys/hal/gfx/gfx_core.c` とT2受入。KCG CODE/cache、6Ah標準/拡張、CG窓WBの残件とは別 |
| page0 snapshot は0x600、全ページ化に+2560B | 吸収済み | `kernel/v86/v86_snapshot.c:9-26`、`sys/platform/pc98/legacy/v86_mem.h` は既に4096B。+2560Bは再計上しない |
| 起動時不変snapshot・page0通常NP・BIOS直読撤去 | 一部吸収済み | 起動時原本は保存済み (`sys/platform/pc98/kernel.c`、`kernel/v86/v86_snapshot.c:9-26`)。T7は原本不変の回帰と、残る3経路 (`sys/platform/pc98/video/backend_pegc.c`、`sys/hal/gfx/gfx_core.c`) の直読撤去・NP化・直接低位化を担当 |
| 636KiB backing撤去とmailboxの全session排他 | 未測定 | `sys/platform/pc98/legacy/v86_mem.c`、`sys/include/memmap.h` (868B)。U7/U14は §3 の実証後だけ閉じる |
| KCG cold 1字34 I/O | 要改訂 | `sys/dev/video/kcg/kcg_body.c` はOUT34+IN32=66回、さらに `kcg_wait` 34回 。時間は未測定 |
| 診断・gcapの所在は旧kernel一体 | 要改訂 | DBGREF S0〜S3受入済み (`TASK_DBGREF.md:3`)。gcap本体は `sys/platform/pc98/kdebug/v86_gcap.c`、`sys/platform/pc98/legacy/v86_gcap.c` はops呼出し/NOSYSの受け口。結線契約も §3 で引継ぐ |
| PEGCの低位直読撤去で既存port probeを残す | 維持 | R7FIX2後の窓はFFF00000h (`sys/include/memmap.h`、閉鎖台帳 R7-1)。F00000hへ戻さず、保存BIOS値との比較だけ差し替える |
| font read leaseと使用中の更新拒否 | 更新 | FD/owner世代は検証する。FEP辞書と同様に使用中のhsyncはBUSY、新フォントは次の起動で読む (§2-4) |
| parser公開API・欧文選定・corpus実測上限・1MiB/2MiB・FD peak・x87 | 未測定 | `userland/rust/font_test/Cargo.toml` と `userland/rust/font_test/src/lib.rs` は全ファイルread/Face::parseの試作。製品streamingの証拠ではない |
| P3/P5 NIC とnetwork /hostは後続のみ | 要改訂 | LAN LB-3・LANFS/L-Fの実機hsync受入済み (`docs/tasks/realhw/TASK_LAN_82557.md`)。§4の接続先として記録し、T7の入口条件にしない |
| 8MB/17MBを各段で受入 | 要改訂 | V3_GOALS §3 (確かめる時期)、台帳:17。途中はNP21/W 64MB、容量別はv3最終段。Ra266固有の観測とD15目標は免除しない |

**2026-10-15時点の実測 (履歴、T7の現予算ではない)**: `build/out/kernel.map:1576-1578,4452,8011` は load=0x100000、max=0x99000=626,688B、`__bss_end=0x1940C0`。像=text/data/BSS/整列込み **606,400B**、残り **20,288B** (=0x199000−0x1940C0)、ページ切上げ後の余白は16,384B。DBGREF後の30,176B (`TASK_T2D_T2H.md:547`) から正味 **9,888B増**。LANだけの増分とは断定しない。map更新日時2026-10-15 23:47:40 JST、SHA256=`b83f79dff899041aba6070037e620f14bdae5baf4e5cec06deb1e6e03d9c4a23`。
同時に存在する `build/out/vmkernel.lz4` は500,430B、`boot/boot_defs.h` の508KiB上限まで19,762B、`build/out/kdebug.bin` は44,840B (file長、常駐量ではない)。再ビルドはせず読取計測のみで、配備像・同一設定の再現性は未確認。済み (入口の値は 同ファイル内)。core・module・私有領域・圧縮像は別勘定にする。予定の撤去益を先取りしない。

T7への引渡しはT5c-1のKCG facade (`sys/dev/video/kcg/kcg_module.c`)・ROM/cache (`sys/dev/video/kcg/kcg_body.c`、64KiBは部品内訳) と、T5c-3のbootinfo/page0原本・V86必須PTE/例外復帰口。page0通常NP・低位FIXED統合・旧font撤去はT7で行い、coreのCODE復帰口と搭載時cache失効は既存T7a-2cで実装する。T5aのB2受入だけでX-1全体を閉じない。

## TASK_T7_AND_FOLLOWUPS §6

## 6. Opus 5.5 第1回所見への対応 (2026-10-01)

判定Request changesを受けた設計修正であり、以下は再レビューや実装試験の合格記録ではない。

| 所見 | 採否と理由 |
|---|---|
| B1 | callerを拒否する旧文は修正済み。共有低位PT/master CR3/pin/全出口を補強。親CUI集合まで許す提案は不採用: T2の例外は停止中callerであり、親対応は必須と確認できない。入れ子を副作用なく拒否する案を明記 |
| B2・N6・N7・N13 | 採用。WMはcaller ownerのまま、generic readはFD世代を検証しない実コードを確認。shell文脈open/protect、世代付きread lease、内容変更前失効、1 face/ownerとclose先行を具体化 |
| B3・N5・N12 | 採用。68h pass-through/起動時のみCODE設定を確認。未確認HW値を断定せずCODE復帰/cache失効、KCG失敗時CUI、性能参考測定、4入口とRa266回帰を追加 |
| B4・N8〜N11 | 採用。G2固定cellを維持しface/token/metricsを追加。x87全状態guardとpanic帰属、作業域/索引の上限、loca局所検査/cmap検証、T3後の画像増分再評価を明記 |
| N1〜N4 | 採用。4つのpage0 consumerを保存済み写しへ変更した後NP化。台帳は新型でなく単一FIXED/kernel用途へ統合。mailbox保存/復元+host排他、guestゼロ化と試験語を明記 |
| N14 | 採用。U21・microUIマウスキー・移植アプリを補いP7同時着手を明記 |


#### 第2回所見への対応 (2026-10-01)

第2回はB1〜B4/N1〜N14をclosedとし、新規R1のみblocker。以下は第2回時点の記録。第3回確認は下記で完了、実装・実測の受入とは別。

| 所見 | 採否と理由 |
|---|---|
| R1 (P2) | 採用。app KAPIと非公開shell専用入口/registryを分離。WMのownerがappのままでもshell readは固定shell ownerを検証し、shell text/登録世代を要求。`ring3_call_from_user()==0`やdepthだけで許可する案は採らない。return/longjmp後の権限消去と偽token拒否を受入へ追加 |
| R2 (P3) | 採用。現行0x600のsnapshotをpage0全体へ拡大する設計を選択。追加BSSを計上しboot2/DOS回帰へ0x600〜0xFFFを明記 |
| R3 (P3) | 採用。欧文幅超過は横縮小・中央配置、筆位置はG2維持。1xの可読性/字形の欠けを判定し不合格ならfont再選定 |
| R4 (P3) | 採用。FD/MINIMALはKCGのみ、OpenTypeのcold I/Oは管理下ext2 sourceに限定。起動媒体とfont source媒体を別記 |


#### 第3回・最終設計レビュー (2026-10-01)

Opus 5.5 (`claude-opus-5-5`) は **Approve**。第2回R1〜R4は全てclosed、残るblockerなし。文書設計の承認であり、実装・実機の受入完了ではない。WM呼出区間の印は既存 `ring3_wm_enter/leave` とlongjmp/dispatchでの解除機構の再利用を優先し、T7b-bの実装レビューで確認する。

現在の未測定ゲートはD15の速度、ext2 sourceのcold性能、corpusに基づく作業域実測、shell 1MiB/私有2MiB予算、FD peak本数、Ra266の `v86 -g`、68h=0Bh時のA9hの値、page0全体の保存・復元へ変更した後のboot2/DOS回帰。これらは本レビューのApproveで合格に置き換えない。

## TASK_T4_T6_MODULES の冒頭

> 後続: [TASK_T7_AND_FOLLOWUPS](../../tasks/v3/TASK_T7_AND_FOLLOWUPS.md)

> 状態: **受入完了・実機確認待ち (2026-12-20)** — T4・T5 は NP21/W で受入完了 (T5 の節目の受入 def391c)。節目の受入で残るのは実機の回 (台帳 T4T7-RH・KSTK-DF) だけ。項目ごとのゲストの証拠の照合は台帳 T4C1-GUEST・T4B-EXT2・T5A2-GUEST に残る (2026-12-18 照合。T5B5-GUEST は 2026-12-18 に pc98emu req348 で閉じ、閉鎖台帳 `docs/archive/v3/DEFERRED_CLOSED.md` へ)。後続は [T7](../../tasks/v3/TASK_T7_AND_FOLLOWUPS.md)。
>
> それまでの状態: **実装中 (2026-10-19、T5 完了・次は T7)** — T4 受入完了。**T5-0a 受入** (1514b83、`~/os32-tmp/evidence/2026-10-18/t5-0a_np21w/RESULT.md`): 基準 = 像 253,256 B・sqlite.mod 398,424 B・常駐の終わり 0x19d000・stack_guard 0x300000・SERVICES_READY、FD 空き 2HD 155,648 B / 1.44MB 372,736 B。db fixture は 132 秒 (stop は leave 後に 1 回)。high-water は全負荷で 4,668 B。IMEDUP-1 は CUI/GUI で重複なし・学習語が先頭。**T5-0b 受入** (dcfe5b1、`~/os32-tmp/evidence/2026-10-18/t5-0b_np21w/RESULT.md`): #DF を専用 TSS の task gate で受け、kernel/engine のガード注入とも `DOUBLE FAULT: prev EIP/ESP/CR2/CR3 kernel|engine` の 1 行を画面とシリアルに出して hlt で停止 (リセットなし・回収なし)。engine stack 32KiB で同じ全負荷の high-water 4,668 B (残り 28,100 B)、通常の例外・V86 (`v86 -t`)・db の回帰と FEP 予約の上書き (128・64→99KiB・既定) も合格。実機は T4T7-RH。**T5a-1 受入** (c1cd452、`~/os32-tmp/evidence/2026-10-18/t5a1_np21w/RESULT.md`): 学習の list/delete/export、256B の拒否と再実行、不正パスの export でファイル不変、IME の回帰。受入中に見つけた ext2 の既存不具合 **EXT2DIR-1** (通常ファイルを途中のディレクトリとして扱いデータを壊す) を直した。**T5a-2・EXT2DIR-1 受入** (e18d239、作り直した NHD、`~/os32-tmp/evidence/2026-10-18/t5a2_ext2dir_np21w/RESULT.md`): fep.mod 24,392 B・像 245,248 B・SERVICES_READY fep_pages=6、fep.mod 無しは全体 MINIMAL で SQLite 231 頁・FEP 6 頁を返す、FEP の回帰、ext2 で非ディレクトリ経由の作成・削除・rename を全部断り元ファイル不変 (FAT は FD が無く未実行)。MINIMAL の GUI では Shift+Space が FEP の切替に回り空白は入らない (CUI は入る — 期待値)。**T5a-3 受入 — T5a 完了** (e18d239、`~/os32-tmp/evidence/2026-10-18/t5a3_np21w/RESULT.md`): GUI 端末の db done/stop と区間中の log stop (試験ビルド)、端末と起動の連鎖だけへの配送と Run 直起動の窓なしアプリの終了、IME の前景切替の確定と入力先消滅の取消、終了処理中の子への STOP、通常/MINIMAL の編集。GUILAUNCH-1 は道具の側 (NHD 作り直し後の Settings MISSING のモーダルに打鍵が吸われる)。**T5b-4 受入** (e18d239、`~/os32-tmp/evidence/2026-10-19/t5b4_np21w/RESULT.md`): 書込み禁止 FD の起動、HDD 起動後の /fd0、全媒体で同じ像と部品、FD 空き 2HD 139,264 B / 1.44MB 356,352 B、hsync 中断後も /host、FAT 上の非ディレクトリ経由の拒否 (EXT2DIR-FAT)。FD 起動は fep.db が無く常に MINIMAL — **FD はインストールと復旧の媒体で MINIMAL が期待値 (PM 決定 2026-10-19)**、辞書が無いときは部品を読まない直しと install --recover-settings の NOSYS の表示の直しを出した。未実行: CD 像の照合・配布世代門。**T5c-0 着地・受入** (e430f76、`~/os32-tmp/evidence/2026-10-19/t5c0_fdboot_np21w/RESULT.md`): 5 つの FS の登録に NG なし、/host・/cd0・/fd0 の自動 mount、MODULE_RECORD_CAP=10。**FD 起動は SQLITE_ONLY** (ユーザー決定 2026-10-19、D21 を『FD 起動は FEP なし』に): 2HD・1.44MB とも SQLite 公開・FEP stub・予約 0、install --recover-settings はマスタを ext2 に写して照合し隔離 NHD で N/Y とも合格。FD 上の db_test は 8/9 (FAT 上の DB は開かない決まりどおり)。mem に状態が出ない件を直し中。**T5b-5 受入** (2feb19e、`~/os32-tmp/evidence/2026-10-19/t5b5_np21w/RESULT.md`): cd.mod 11,616 B を root の後に読み /cd0 を自動 mount、空トレイで起動しても後から CD を入れて cdinst できる、cd.mod 無しは CD だけ使えない、壊れた PVD は診断して root 継続、FD (SQLITE_ONLY) から CD で隔離 NHD に Normal を入れて起動。FD 空き 2HD 130,048 B / 1.44MB 347,136 B。**T5c-1・T5c-2a 受入** (a0f2e03、`~/os32-tmp/evidence/2026-10-19/t5c12_np21w/RESULT.md`): 漢字は旧 font と ROM 部品の両経路で表示 (cache hit 95.2%)、MML の再生と STOP で 0.4 秒で全 ch Key-OFF、部品が無いときはその機能だけ止まり起動は続く。旧 font も kcg.mod も無いと GUI の文字が空白になる件は T7a-1b へ。窓を持つアプリの BGM は in-tree のアプリが無く未実行 (H-7)。**T5c-2b・T5c-3 受入** (28f7db1、`~/os32-tmp/evidence/2026-10-19/t5c23_np21w/RESULT.md`): CS4231 の実転送 (44.1kHz・under=0) と STOP 後 1 秒以内の停止・IRQ 解除・再 open、pcm.mod 無しは NOSYS で起動継続。`v86 -t` 3 回と `-g -t` が OK・leftover=0、v86.mod 無しは入場失敗でシェル継続。未実行: 実音の聴取・`v86 -b`/`-d` (実機の回 T4T7-RH)。気づき: `/api/cmd` 中の pcm_test で debug API 全体が止まる、STOP 経路で pcm_diag_stop_calls が増えない (合否に影響なし)。**T5c-4 (lan.mod)・T5c-5b (cirrus.mod)** は 2800bf3 に取り込み、全体検査 rc=0 (7a0613e で push)。**T5c-6** (policy の一覧を module_schema.py の 1 表に統合、11 番目を生成時に拒否、splash は core のまま — §9) は 3531778 に取り込み。**T5c-4・T5c-5b・T5c-6 受入 — T5c の段は全部着地** (844ea0f、`~/os32-tmp/evidence/2026-10-19/t5c456_np21w/RESULT.md`): 部品 10 個とも PAIR rc=0、FD 2HD/1.44MB 起動で lan.mod rc=0・SQLITE_ONLY・FD から /hd0 の hsync errors=0。lan.mod 無しは SerialFS の hsync 継続と LAN の口で 1 行の案内。Cirrus (t2h_cirrus.ini、16MB) は GUI=0 で enable 0、GUI⇔CUI 2 往復で境界ごとのモード切替 1 回、cirrus.mod 無しは PEGC に退く。splash→rshell→SerialFS→shell の順、fep.mod 無しは MINIMAL で SQLite も非公開。FD 空き 2HD 84,992 B / 1.44MB 304,128 B (下限 64KB、2HD の余裕約 20KB)。未実行: NIC の成功 (実機 T4T7-RH)。Cirrus はエミュレータの構成・Trident は実機の構成というだけで、ソフトウェアの確認が取れれば足りる (ユーザー 2026-10-19) — 64MB+Cirrus や実機の WAB の確認は求めない。気づき: lan.mod 無しの LAN の口で「no host answered」が続けて出る (文言だけ)。**T5 の節目の受入 — T5 完了** (def391c、`~/os32-tmp/evidence/2026-10-19/t5_milestone_np21w/RESULT.md`): T5-0a〜T5c-6 の合格項目を最終版で 1 回ずつ回して全部合格、最後の HDD 起動は部品 10 個 PAIR rc=0・SERVICES_READY・selftest 229/229・db_test 9/9・db_v50_test 42/42、IME の約束 (IMECAND/IMEIND/IMEDUP/GUIRUNKEY) は CUI/GUI とも合格。省略: #DF 注入・log stop (試験像が要る、段で合格済み)。**実機 Ra266** (2026-10-19、ed9aa37/def391c、`~/os32-tmp/evidence/2026-10-19/realhw_update/`・`realhw_visit/`): LAN 版 hsync (lan.mod) で更新して SERVICES_READY、PCM が鳴る (ブツブツいう音は台帳 PCMCRACKLE-1)、GUI 可、`v86 -t` OK、FD 起動は SQLITE_ONLY。次は T7。
>
> **T5 着手前の再照合 r5 (2026-10-18)** — EARLY は作らず FAT/HostDrv は core、CD は POST_ROOT、不変 CD の RO SQLite は2026-10-24 に削除 (票 TASK_TEST_TIDY の TT5)。T5 の段・受入・予算を更新 (決定は §9)。
> それまでの状態: **設計中 (2026-10-18、再照合 r4)** — main `952f16b`、T3受入完了 (2026-10-18)、KAPI v76・memory_layout 4。圧縮余裕18,165 B。本票の実装・受入は未実施。
> **ユーザー決定 (2026-10-17)**: 「T4 から T7 までは実機でテストを行わず、エミュレーター上だけで確認を取れれば大丈夫」。真意は「ソフトウェアのコード変更はエミュレータでの確認で十分。ハードウェアに触るカーネルの変更は実機のテストをまとめて行う」— 各段の合否は NP21/W (64MB) で決める。本文で実機の観測を求めている項目 (T5c-4 の 82557 の回帰 — NP21/W は 82557 を再現しないのでホスト試験と LGY-98 の経路で代える) は、ハードウェアに触る変更がある程度たまった所でまとめて行う実機の回 (台帳 T4T7-RH) へ送り、段の受入を止めない。本文の「実機未確認を NP21/W だけで閉じない」系の記述は、この行が上書きする。
> 改訂: **r4 (2026-10-18)** — RECHECK_r4とOpusレビュー・PM判断F1〜F6を反映。T4a-1着手可、T4全体の受入を意味しない。r3までのレビュー経過は§8。
> 上位契約: [モジュールの契約](../../design/kernel/module/module_runtime.md)・[現行決定](../../decisions/MEMMAP_V3.md)。前提: `TASK_T2_APPBAND`・`TASK_T3_LAYOUT` 受入完了。この票は形式、状態、移行と失敗処理の実装契約を補う。D番号の決定を変更しない。

## TASK_T4_T6_MODULES §0

## 0. 再照合

r5 は main `4bb31fe` の再照合 (`~/os32-tmp/run/t5recheck/RECHECK.md`・`TICKET_PATCH.md`) に対する Opus レビューとユーザー決定を反映。T5 の現基準は T4 受入一式であり、以下の T3 数値と旧設計の `file:line` は履歴として区別する。根拠の `file:line` はmain `952f16b`の `/home/hight/os32-v3/` からの相対位置。[実測] は現物の値、[推] は設計見積もり、未測定は受入前の関門。単一利用者・単一タスク・協調切替を前提とし、バグ・装置の誤動作・資源不足から戻れる範囲を明記する。認証・暗号・権限分離の追加は行わない。性能判定は P100/32MB の前景1本 (上位票:31)、装置の新しい扱いは [HW3] の資料＋BSD/MIT実装を根拠にする (`docs/CONSTRAINTS.md`)。

| 元票の前提・着手条件 | 判定 | 今の根拠と本票での扱い |
|---|---|---|
| T2c〜h の map/allocator・trim・owner/STOP 待ち | 吸収済み (T2) | `docs/archive/v3/TASK_T2D_T2H.md`、`docs/tasks/agents/HANDOVER_2026-10-25.md`。受入済み機構を使い、台帳の未採取を完了扱いにしない |
| T2 → T3 → T4 → T5-0 → T5a/b/c → T7 | r5で更新 | 上位§6と本票§7-1。T3配置は受入済み。本票各段で差分を再計測する。既存S4とLAN受入範囲を後続の正常対照にする (§2・§6) |
| e11 公開版・4世代を後で照合 | 吸収済み (T2/DBGREF) | `sdk/kapi.json`、同ファイル内: format=4、KAPI ABI=1、memory=4、shlib=2、機能版76。更新時は生成値で照合する |
| 専用module核・生成器・リンカ | T4で実装済み | `sys/kern/module/module_runtime.c`・単一schema・mkmod・PAIR必須のPOST_ROOT SQLiteを拡張する。核の再新設はしない (§2) |
| SQLite分離とroot順 | T4実績へ更新 | SQLiteはowner割当の部品へ移行済み。root → PG/台帳の順は維持、U19の前倒しは作らない (§5) |
| B1 checked copy と B3/B4・F2/F3 は別 | 維持 | `docs/archive/v3/TASK_T2D_T2H.md`。`db_exec` の切捨て・finalize先行は `sys/kapi/kapi_db.c`。旧SQL入口も含む拒否時不変契約は§3-1・§9 |
| 512KiB単一MEMSYS5・FEP優先取り分 | T4実績・予約方針更新 | FEP予約は既定192KiB、下げる向きの上書きも可、下限は実測の最大。APP+SYSTEM上限319,488Bは既定時の値。全outerの代替stackとRESIDENT groupを維持 |
| FEP予約量・S/M/L最大負荷 | T4実績を継承 | §7-2のhost値と受入一式を区別。T5-0aでゲストstackを測定し、未測定経路を記録 |
| LAN/82557の移設範囲 | 更新 | TX/RX/IRQ・BOUNDとLB-3・LAN版/host実機受入済み (`sys/dev/net/e82557/e82557.c`、`docs/tasks/realhw/TASK_LAN_82557.md`)。T5c-4で移設回帰 |
| gfx資源識別・予約をcoreに残す | 維持 | R7FIX2後はPEGCのFFF00000h窓 (`sys/include/memmap.h`)。旧F00000h固定期待へ戻さず、永久予約とmodule回収を分ける |
| HostDrv rootの管理ext2 DB配置 | 不採用 (2026-10-16 決定) | §3-5・§9。HostDrv は補助マウント、管理 DB は通常 NHD ext2 root に置く |
| 8MB/17MB/実機の構成別受入 | 要改訂 (実施時期のみ) | `docs/tasks/DEFERRED_TESTS.md` の10-14決定で最終段へ。途中は64MB、D9/D21の最低条件・必須サービスは維持 |
| 像・RAMの基準 | T4受入後に再採取 | T3値は履歴。T5-0aで同一SHA・設定のcore/module/guard/FD残量を基準化 (§7-2) |

**T3引渡し値 (履歴、T5の予算には使わない)** (`docs/archive/v3/TASK_T3_LAYOUT.md`)：既存成果物のbuild IDは `ab020da` (`build/out/kernel.map:3833`)。main `952f16b` との差は文書3本と `test_nano_adapter.py (旧版 f86f6c836656)` のみ。再ビルド値ではない。
`__bss_end=__sqlite_start=0x198000`、`__sqlite_end=0x254200`、`__kernel_resident_end=0x276000` (`build/out/kernel.map:4473,4477,8033,8038`)。core BSS→SQLite→guard→128KiB stackのリンク時連結配置で、KHEAP192KiBはresident終端から算出する (`build/os32.ld`、`sys/include/memmap.h`)。常駐像上限0x275000 B、resident占有0x176000 B。鎖末尾0x2E1000からSLACK終端0x3E0000まで0xFF000=1,044,480 B (255頁) だが、連続空きの保証ではない。
案5の配置はDMA=0x7F0000/64KiB、PT26頁 (使用11)、guard=0x3FB000、kstack=0x3FC000から16KiB、shell=0x400000 (`sys/include/memmap.h`)。後続の配置期待はこの基準から導出する。
`kernel.bin`=390,340 B、`sqlite.bin`=374,968 B、`vmkernel.lz4`=502,027 B、508KiB上限まで **520,192−502,027=18,165 B**。T3受入時のSLACK free=236/busy=19、KHEAP peak=3,784 B、kstack peak=4,348 Bは観測範囲の値。各段で同構成のmap・圧縮長・最大連続空きを測り直す (§7-2)。

## TASK_T4_T6_MODULES §8

## 8. レビュー経過

元設計はOpus 5.5の独立レビュー3往復でApprove。r2/r3は2026-10-16に再照合し、独立レビュー2往復後に§9の方針を決定した。過去のApproveは本票の実装・受入を意味しない。
r5材料は `~/os32-tmp/run/t5recheck/RECHECK.md`・`TICKET_PATCH.md`、Opus所見と2026-10-18のユーザー決定を本票へ直接反映。元案のEARLY/HostDrv分離は採らない。実装・ゲスト受入の完了とは区別する。
r4材料は `RECHECK_r4.md` と `opus_r1.md` (Approve、PMはF1〜F6採用)。設計本文・担当・受入条件は本票に保持する。

## TASK_TRIDENT_DRIVER の冒頭

> 上位: [実機の計画](../../tasks/realhw/PLAN.md)
> CUI からの目視診断は [TRI_CUI_DESIGN](../../decisions/realhw/TRI_CUI_DESIGN.md) を参照。段 1〜3 実装済み・実機の受入待ち。

> 状態: **実装中 (2026-12-22)** — チップの描画機能 (GE) は [TRIDENT_GE_DESIGN](../../decisions/realhw/TRIDENT_GE_DESIGN.md) の S1〜S4 が main (既定は切)、実機の結果は §7-1。gfx2 (gfx-lib2) の層と描画の検査は main。[BWCE の直し](../../decisions/realhw/TRI_BWCE_DESIGN.md) は main (dceb49193)。実機 Ra266 で 0x53 は 0x8F→0x8D→0x8F、sweep 0 は欠け 0・11,930us。ユーザー決定「トライデントは画面で確認して通っていれば受け入れで」。画面の確かめ (端末の文字・スクロール・Backspace、mode の切替) が通れば受入完了。専用後端の段 E・GE は BWCE の後の実測で前提を照らし直してから設計する。
>
> 2026-11-08 の経緯。手本の全経路の確定設計 [TRIDENT_FULL_DESIGN](../../decisions/realhw/TRIDENT_FULL_DESIGN.md) を main に入れた。実機 Ra266 で CPU の LFB への連続書きが消える (32 ビットは burst を切っても回ごとに途中で切れ、8 ビットは burst を切れば全部残る、HW-BASIC の tri_burst2) ため、ユーザー決定「退避の構成にして調べを続ける」で、RAM の CLIENT と byte の present・PCI burst を切る (手本の NoPciBurst) を既定にした (main 1f68ba92)。実機で hello_gfx と GUI (窓・端末・Backspace・行の流れ・CUI への戻り) に欠けなし、体感の遅さなし。案 3 (VRAM 直接) は TRI_RAM_FALLBACK_DEFAULT=0 で戻せる。残り: 画面モードの切り替えの実機確認 (GUI に口が無い、`tri mode`)、カーソルの移動、Opus の P3 (案 3 の Close 後の暫定 pitch、起動時の割込み停止中の 1.2MB のゼロ埋め、overlay の packed の変異)。 連続書きの調べ: tri_burst3 で幅の設定 (CR2A/CR2F)・GE の待ち・CR39 の無視の仮説は外れ。tri_burst4 (2026-11-08、実機 3ffdcd22、CR39=0x01 のまま) で画面の深さ 8/16/32bpp × 書き込みの幅 8/16/32 を試し、**深さに依らず 3 つの深さで書き損じの数が完全に同じ** (8 ビット 0x354/0x1000 = 4 バイトごとの先頭のバイトが主に消える、16 ビット 0x1FE/0x800 = 8 バイト境界の語が消える、32 ビット 0x3FE/0x400 = 先頭と 0x800 以外のほぼ全部) — 「深さと書き込みの幅を合わせる」仮説は外れ。消えた所は前の値 (0xA5) が残る。tri_burst2 の「8 ビットは burst を切れば全部残る」とこの回の 8 ビットの書き損じは食い違う (書き方の間隔の差か、未確認)。ログ `~/os32-tmp/evidence/2026-11-08/upd-3ffdcd22/tri_burst4.log`。 **tri_burst5・6 (2026-11-08、8bpp、CR39=01) で原因の形が分かった: 間を空けずに続けた書き込みは、続きの最初の 1 回だけが残り後は消える** — 32 ビットを N 個続けて書くと (N−1)/N が消え (N=2/4/8/16/64 で 0x200・0x300・0x380・0x3C0・0x3F0 / 0x400)、続きの後に読みを 1 回挟んでも消えた分は戻らない。書くたびに読みを挟む (同じ番地の読み戻し、または入力状態レジスタ 0x3DA の読み) か、台本のループで間を空けると 8/16/32 ビットとも 0 件。set_depth の後も同じ数 (深さの設定は関係なし)。ログ `~/os32-tmp/evidence/2026-11-08/tri-burst{5,6}/`。 **描画の書き方 (2026-11-08、tri present、640x480x8 の全画面 8 回、欠けは全部 0)**: dword_plain (ドライバの関数を通した 32 ビット書きを続けるだけ) 26.5ms・dword_sync (書くたびに 0x3DA の読み) 81.3ms・byte 104.1ms・dword_wait (書くたびに 0x5F) 134.4ms。消えるのは HW-BASIC の mmioblock の詰まった連続書きだけで、関数呼び出しを挟む間隔では消えない (tri_burst7 も 0 件) → 退避の描画の既定を dword_plain にした。 **書き込みの間隔 (2026-11-08、`tri gap sweep`、実機 29ec6f44)**: 直接の 32 ビット書きに較正したループの間隔を入れると、0〜30ns は 54〜59 万バイトが消え、40ns 12.8 万・50ns 約 1000・60ns 48・**70ns から 0** (100〜600ns も 0)。1 枚の時間は 0ns 12.9ms・70ns 19.8ms・100ns 25.0ms・300ns 64.1ms。当時の既定は 80ns (1 枚 21.5ms、約 46fps)。境目 70ns に 10ns の余裕 — 間隔の間は CPU が空回りで演算できないので短くする (ユーザー 2026-11-08「できないのであれば80nsにしたほうが計算資源をアプリに渡せます」)。
>
> それまでの状態: **調査・設計票 v5 (2026-09-29)** — 実装なし。Codex 設計レビュー 4 回目 (Request Changes、P2 × 5。3 回目の P1 と D6 は解消) と PM による docs/hw/undocumented の横断結果を反映 (第 4 回レビュー (アーカイブ: `docs/archive/realhw/TRIDENT_DESIGN_HISTORY_2026-09.md`))。5 回目 (差分の確認) 待ち。
> 版: v1 (2026-09-29、初版、コーダー `claude-opus-5-5`) → v2 (同日、Codex 1 回目の所見 1〜9 と段・T1〜T7 への意見を反映、コーダー `claude-fable-5-1`) → v3 (同日、Codex 2 回目の所見 1〜4・D1〜D8・T8・帯の配置とユーザー決裁 2 件を反映、同コーダー) → v4 (同日、Codex 3 回目の所見 2 件と、FreeBSD → X.Org 参照実装の調査 §3-6 を反映、同コーダー) → **v5 (同日、Codex 4 回目の P2 × 5 と undocumented の横断を反映、コーダー `claude-opus-5-5`)**。依頼 PM。
> 対象: 実機 PC-9821Ra266 の内蔵アクセラレータ (PCI 0:8.0 `1023:9660`)。**NP21/W では動かせない** (§3-3)。
> 関係: [RA266.md](../../decisions/realhw/RA266.md) §1・§7、`TASK_PEGC480_REALHW`、`TASK_LAN_82557` §6 (PCI 列挙の実測)、
> `DEVICE_RESERVATION`、[MEMMAP_V3.md](../../decisions/MEMMAP_V3.md)、
> `TASK_HAL_WIRING` §1-4 (PCI の結線表)、`gui/DESIGN` §2・§3・§6、[05_drivers.md §5-5](../../05_drivers.md)。

## TASK_LAN_82557 の冒頭

> 上位: [ROADMAP](../../ROADMAP.md)・[実機の計画](../../tasks/realhw/PLAN.md)

> 2026-12-17 の起動手順変更。82557 の probe は前回の起動の印や連番を読み書きしない。旧版の印が残っていても削除は不要。PC-98 側が `/etc/system.cfg` の `E82557=0` で probe を見送り、省略時は有効にする。`E82557_PHYVENDOR=0` の指定も引き続き有効。kdebug の段階ログは win から始まり、連番と像の CRC は付けない。

> 状態: **受入待ち (2026-12-20)** — ゴール (LAN 経由の `hsync`) は達成済みで、実機の更新は LAN 版 hsync で日常的に行っている。L-A・L-D・L-B の LB-1〜LB-3・LAN 版 /host の L-F1・L-F2 は main。実機 Ra266 の合格: R5 (EEPROM から MAC 00:00:4c:07:21:0e、`~/os32-tmp/evidence/2026-10-15/lb_r5_realhw/RESULT.md`)、LB-1 (`lb1_realhw`)、LB-2c (DP83840A の PCR 0x17 を FreeBSD と同じ `old | 0x0562` に初期化、ノートの tcpdump で HELLO 0x88B5 を受信、`lb2_realhw`)、LB-3 (`lb=ok cmp=ok irq=ok(swi) bound irq=3`、main 149ecb7、`~/os32-tmp/evidence/2026-10-16/lb3_realhw/RESULT.md`)、LAN 経由の hsync (外部受信・/host の読み・サーバ停止時の有限の失敗・`hsync boot`、シリアルの約 4 倍で boot 74→20.7 秒、`~/os32-tmp/evidence/2026-10-16/lanfs_realhw/RESULT.md`)。使い方: OS32 で `sfs lan peer <ホストの MAC>`・`sfs lan on`、ノートで `~/os32-r7/py-raw tools/lanfs_host.py --iface enp1s0 --root <hostdrv> --peer <OS32 の MAC>`、操作は `tools/rshell_serial.py --sfs-lan ... cmd "sfs run hsync boot"`。その後 (2026-12-18 照合): T5c-4 で lan.mod に移設、表示の `nic=82557` は Ra266 で確認 (33533f4)、起動の印と連番は廃止 (151911107)。印刷 (`userland/cmds/lpr.c`)・ダウンロード (`userland/cmds/wget.c`) は main。残りは実機 Ra266 の 82557 での L-E 受入。設計 `~/os32-tmp/run/lan/LB_MAIN_DESIGN.r3.md`・`LB_R5_DESIGN.r3.md`・`~/os32-tmp/run/lanfs/LANFS_DESIGN.r1.md`。
> 2026-10-14: 代わりに IEEE 1284 双方向パラレル (Ra266 はハーフピッチ 36 ピン) + マイコン (Pico 2) の USB ドングルでホスト転送する案を検討した (OS32 側のドライバは 1〜2KB、部品 2〜3 千円)。ドングルの製作に時間がかかるため**ユーザー判断で取りやめ**、LAN の計画のまま。調べた資料と部品は undocumented io_prn.md (0140h〜014Eh、0000:05B3h) と、3M MDR 36 極はんだ付けプラグ + シェル 10336-52F0-008。 実機 Ra266 の確認 (2026-10-14 d14f、6e07268): `[prn] bios05b3=80 bios0458=02` — **IEEE 1284 対応** (05B3h bit7=1)、起動時は互換モード (bit6,5=00b、0458h bit2=0)。再開するときはこの値から。
>
> 発行: PM (Claude Code `claude-fable-5-1`、2026-09-22) / それまでの状態: **L-A (PCI 列挙、KAPI v58) と L-D (Linux の橋) を着地 (2026-09-22)。**R1〜R4 は実機で取得 (2026-09-23、§6)**: 82557 = `0:11.0`、Interrupt Line **3** / PIN A、I/O BAR **0x6000** (BIOS 割当済み)、Command 0x0147 (IO/MEM/BM 有効)、PCMC = 82441FX (メカニズム #1 で可)。次は L-B (EEPROM 読み = R5)**。決裁: §3 の 1 は (b) 推奨案、2 は Ubuntu ノート、3 はスイッチ直結 (ユーザー、2026-09-22)。
> ユーザー指示 2026-09-22: 「シリアル転送が実用的な速度になったので、次は内蔵 LAN によるホストサービスの稼働を目指す」
> **ゴールの改定 (ユーザー決定 2026-10-15)**: ゴールは **`hsync` が LAN 経由で動くこと** — 実機の `/host` (今はシリアル越しの SerialFS、ノートの `tools/serialfs_host.py`) を LAN 越しにも出せるようにし、`hsync` 自体は変えずに LAN の速度で配備できるようにする。**印刷 (`lpr`) とダウンロード (`wget`) は後回し** (L-D2・L-E のうちその部分)。新しい段 **L-F (LAN 版の `/host`)** を本命に置き、L-C は L-F に要る分に絞る。L-F の設計は L-B の後に起こす (astra が書き Opus がレビュー、規則 [HW3])。
> **通信の安全の方針 (ユーザー決定 2026-10-15)**: PC-9821 とホスト (ノート) のあいだの LAN は**平文でよい** — 家庭内のローカルで、狙う者はいない。OS32 の側に暗号・認証は入れない。**ホストから外へ出ていく通信の暗号化はホストの側が担う** (ダウンロード等を再開するとき)。相手の MAC の固定 (`SFS_LAN_PEER` / `lanfs_host.py --peer`) は取り違えを防ぐための設定で、防御ではない。キーによるペアリング (ホストがキーを出す → OS32 で入力 → 0x88B5 で MAC を交換して保存) は使い勝手の改善として後の段に残す。

## DEFERRED_TESTS の状態行

> 状態: **現行 (2026-12-22)** — 2026-12-22 に揺れの行 FLAKY-B04-LIFETIME-PPC-MUT-1 を立てた (os32-land §4 の決まり)。2026-12-21 に 86 の音源の保留 3 行 (SND86-FAIL-REASON・SND86-MATEX-PCM・SND86-14-FM-RC10) を §2 に立てた (ユーザー 2026-12-21「86の件はとりあえず置いておいて」)。2026-12-18 午後に HALV2-I3-GUEST を閉鎖 (残りの診断像での gfx2_i1 を Ra266 で trident・geforce とも PASS、NP21/W PEGC で gfx2_i1・i2・i3 PASS)。2026-12-18 に実機の記録の照合で GF-DRIVER-P0・GF-L2-Ra266・SLIM-S2-GUEST・GF4A-S1-FIXTURE・GF-L4-Ra266-* (8 行)・GF-STOPREF-R3・R6・GF-L5-Ra266・GF-L5-ENOTSUP を合格で、GF-STOPREF-R5D を host 試験の閉鎖決定 (実機合格扱いしない) で、LGY98-L12 を保守外で閉鎖台帳へ (§6・§7 は空になり削除)。KPEEK-SYM (Ra266 d952d33 で記号名の peek が ver と一致)・CI-APT-404・PPC-CDINST-BOOTPKG-IO (pc98emu req347 で再発なし) を閉鎖。T5B5-GUEST (req348、d952d33 で 1.44MB FD から起動 → cdinst で MINIMAL の 39 本 → HDD 起動)・WM-CHORD-CLICK-1・SHLIB-NEWER-NP21W (req348)・SND-WAVE-COLDSTART (req349、冷えた起動 2 回で再現せず) を閉鎖。PPC-P3-QEMU・CI-EARLY-PPC-WEEKLY・INPUT-CUI-BYTES に req348 の結果を足し、PPC の時間切れ 3 行の秒を最終の値に直した。PCI-MECH1-REALHW・HALV2-I3-GUEST・LAN-4MB-SLOW-1・PPC の時間切れ 4 行・VERIFIED-SYMBOLS-DISK に今日の結果を足した。 2026-12-17 に SFS-LAN-NIC-LABEL (Ra266 33533f4 で `sfs: transport=lan nic=82557 …` を確認、証拠はノートの `~/os32-tmp/evidence/2026-12-17/realhw-r12-gfxdiag/`) と RA266-LOADER-STAGE2 (Ra266 の第二段を 4ca3e258 に更新し HDD 起動を確認) を閉鎖。 GFX2-K0B-ORIGIN-FOLLOWUP・GFX2-K0B-SCAN-PROVIDER を対象消滅で閉鎖 (R1-4 で raw 親の退避・復帰と session_read_scan を撤去)。 2026-12-16 に GFX2-D4-PROXY-TO-PRODUCT を閉鎖（[gfx2 の票](../../tasks/gui/TASK_GFX_LIB2.md) に製品への結線の根拠を記録）。 2026-12-15 に GFX2-L0-PIXEL-GOLDEN を完了 (M2c-2 の gfx2_sdk_golden で標準 4 面と of_fb の回転・論理 200 行・行ごとの色を確定画素で照合)。2026-12-14 に GFX2-L0-MODE-STALE の完了を記録 (M2-準の gfx2_draw_l0 で mode 成功後の旧 screen と借用 GX の STALE、新 screen への描画を確認)。2026-12-12 に GF-DATA-RA266 を足す (ユーザー「持越しの台帳に残す」)、GFX2-D3-C4-PPC を閉鎖台帳へ。2026-12-13 に GFX2-START-PRESSED を閉鎖台帳へ (req259)。2026-12-11 に GFX2-K1A-GUEST・GFX2-K1A-RA266 を閉鎖台帳へ (ユーザー「受け入れ済みはアーカイブ」)。2026-10-24 に BUILDDEP-1・MCPPUT-1・CI-FLAKY-1・T4B-CD を閉鎖台帳へ、LGY98-L12 は保守外 (TASK_TEST_TIDY)。T7BB1-GUEST は閉鎖台帳へ (S3b の受入)。 — T5完了後の証拠照合。T4C1-CORE・T4C1-FD・T4B7-GUI・IMEDUP-1・E11-A2bは 閉鎖台帳 (アーカイブ: `docs/archive/v3/DEFERRED_CLOSED.md`) へ移した。未証拠の項目と実機の残件は下表に残す。

12-15 取り下げ: GFX2-TRI-SELECT-CLOSE (Trident の選択の失敗をわざと起こす確かめ) はユーザー決定 U72 で外す (装置の故障への手当てをしない、U71)。

12-15 取り下げ: ARCH-KAPI-SPLIT (設計② の実装) はユーザー決定 U70 で取り下げ。PowerMac の像の上限は DMA の池を像の外へ移す設計で別に解く。

12-04 閉鎖: SND-SOFT-GAP と NP21W-CS4231-RATE はユーザー「これは問題がなくなっていると思います」。窓 1 の追加採取 2 回は未実施のまま打ち切り、DMA レートの追加の切り分けも終了した。既採取分は pc98emu の `~/art/zs4e/out/samples.json`。zsnes の起動時の途切れは zsnes 側の A2 で扱う。

## TASK_HAL_WIRING の冒頭

> 後続: [TASK_LAN_82557](../../tasks/realhw/TASK_LAN_82557.md)・[pcm_cs4231 の設計書](../../design/drivers/sound/cs4231/pcm_cs4231.md)

> 状態: **受入完了・実機確認待ち (2026-09-23)** — NP21/W 受入、Codex 実装レビュー Approve、v2.1 に同梱。実機は W0 と W4 が合格 (W4: `timetest` TIME PASS・`clamped 0 of 10000`、archive の HANDOVER_2026-09-22 §次の実機の回)。残: W7 (キャッシュ整合、実機)。(2026-09-29 の棚卸しで更新)
>
> 発行: PM (Claude Code `claude-fable-5-1`、2026-09-23) / それまでの状態: **実装済み・NP21/W 受入済み (2026-09-23、§3-1)。Codex の実装レビュー往復 1 = Approve (非 blocker 5 件、うち 2 件はコード修正、3 件は本文に反映)。**実機 (Ra266、2026-09-23): W0 合格 (120 秒で uptime +120 秒、修正前は +148 秒相当)、82557 は Interrupt Line 3 / PIN A**。W4 (2.4576MHz の `ktime_clamp_count`、`time_test`) と W7 は次の実機回 — FD に `time_test` を **`/bin/timetest.bin`** として足した (`build/image.mk`。FAT12 は 8.3 のみ = `time_test` は NOTFOUND になる)、kselftest の行は画面で読む**。
> ユーザー指示 2026-09-23: 「結線の土台の票の設計を先に起こす」。
> 往復記録: v1 → Codex 往復 1 (B1〜B14、Request changes) → v2 → Codex 往復 2 (R1〜R9、Request changes) → v3 → Codex 往復 3 (B1〜B7、Request changes。R2/R3/R4/R6 は閉、R1/R5/R7/R8/R9 は部分) → v4 → Codex 往復 4 (R1〜R6、Request changes。B3/B6/B7 は閉、B1/B4/B5 は部分、B2 は未閉) → v5 → Codex 往復 5 (B1〜B4、Request changes。R1〜R6 は閉、R4 は残件移管) → v6 → Codex 往復 6 (R1〜R3、Request changes。B1/B3 は閉、B2/B4 は部分) → v7 → Codex 往復 7 (B1〜B3。R2 は閉、R1/R3 は部分。B1/B2 = 実装前に決める設計判断、B3 = 実装レビューで可) → v8 (PM の決定を固定) → Codex 往復 8 (R8-1〜R8-3、Request changes。B1〜B3 は閉、1-2/1-3 に新規 blocker 無し) → v9 → Codex 往復 9 (R9-1〜R9-3、Request changes。R8-1 は閉、R8-2/R8-3 は部分。1-1 の dispatch/EOI/storm と 1-2/1-3 に新規 blocker 無し) → v10 → Codex 往復 10 (R10-1 の 1 件のみ、Request changes。R9-1/R9-3 は閉。L-B 持ち越し無し) → v11 (PM の決定で固定) → Codex 往復 11 (R11-1 の 1 件。競合・shlib 属性・COW は新規無し) → v12 → **Codex 往復 12: Approve** (新規 blocker 無し、注意 7 点) → v13。

## TASK_GEFORCE6200 の冒頭

> 上位: [ROADMAP](../../ROADMAP.md)

> 状態: **実装中 (2026-12-18)** — 層 4・層 5 は Ra266 で合格 (GF-L4-Ra266-*・GF-L5-Ra266、2026-11-07〜08、2026-12-18 に閉鎖台帳 (アーカイブ: `docs/archive/v3/DEFERRED_CLOSED.md`)へ)。熱停止の GUI への通知は HAL の gfx_display_failed 経由 (50b5ac1da)。残りは台帳の GF-DATA-RA266・GF-BOX-RESIDUE などの個別の行。
>
> それまでの状態: **実装中 (2026-10-29)** — **段 4c の映像を実機で目視 (2026-10-29)**: 640x480 8bpp の模様 (8 色の縦帯・左上の市松・白枠) が RGB-IN に出た (写真 `~/os32-tmp/evidence/2026-10-29/gf-c-run4/visual_C.jpg`、位置のずれはモニタ側の調整とユーザー判断)。4 回目で C が完走 — 読み返せないビット 3 か所 (50C bit28・680A24・CR1A bit3/5) を照合から外した版 (作業木 gf-c-50c、debd2ad5)、経緯は [POLICY_DEBUG §4-63](../../POLICY_DEBUG.md#4-63-レジスタの読戻し)。abort で 98 に戻り、reboot で既定値。版は取り込み前 (astra のレビュー中)。それまで: 段 0〜3 は観測済み。段 4a は S1〜S6 が main (S6 は 59ba733)、GeForce の部分は HWDEV の分離 (M3c 92153ea) で `/boot/hwdev.mod` へ移った。S7 (shell の `gfinit`、S7a・S7c、実機の S7b は合格) と BARLEN (他装置の BAR の長さ) も main。次は S8 (実機の立会い、台本 `tools/ops/gf_s8.md`)、順序は `TASK_HWDEV` §3-1。実機の書込みは段ごとにユーザー承認・立会い。

## TASK_HWDEV の状態行

> 状態: **持越し・保留 (実機 Ra266 待ち、12-04)** — GeForce 6200 段 4a は Ra266 で合格 (2026-10-27、§3-1 の T5 → … → A4 の行)。次は VIDEO PLL の係数が効かない件 (680578h=0x80000E02) の調べ、4b の前 — 調べは**結論済み** (2026-10-28、記録はアーカイブ): 係数の書込みは受け付けられていて、読出しの像が 68050Ch bit9 (VPLL_PROG) に従って切り替わる (bit9=0 では固定の源の値が見える)。4a の不具合ではなく、PLL を表示に使う選択 (50Ch に bit9・bit28、係数 → 50Ch の順) は 4b/4c の表示の設定に入れる。それまでの状態: M1〜M5・BARLEN・T4b・T5 の無書込み・route-test・S8 は済み (2026-10-23 に順序を見直した §3-1、ユーザー承認)
