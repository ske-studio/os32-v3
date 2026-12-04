# S1 設計票（r3 起草）　PC-98 PLANAR4 のページ復元と転送量

> 状態: **確定 (2026-12-04)** — S1 は方式 0 で閉鎖。選定結果は末尾の「結論」、元の対象と条件は [親設計](GFX_ACCEL_HAL_DESIGN.md) §4 を参照。

## r2 → r3 の変更点

- P1　復元と当回描画を bit ごとに判定し、混在する byte も復元下限に含める。
- P2　入力外の flip まで採取・照合し、比の分子と分母は同じ本番 50 入力の GOP1 窓にそろえる。
- P3　採時と集計の実装を B1b、選定後の最終受入を C に割り当てる。

**結論**　現行の矩形転送では、当回の描画を出した後、描画要求が空でも次のページに前回矩形を書き、もう一度 flip する。char の典型入力ではこの二つの転送が正確に同量である。ページを正しい絵に戻す責務はあるが、矩形の全ワードが変わった証拠はない。現時点では合格値 1.5 を維持し、まず同じ flip 列で必要な書込の下限を測る。

## 1　何を数えたか

req129 の基準識別子 6d568c208、計測ツール枝 wt/gfx-g4m bfc813f9d、NP21/W rev108β1、clk_mult=100。出所は gfx-s1-result の README.md、summary_table.{md,json}、下記 on/run.json。配布像は PLANAR4 menu/desktop が v1（f47d2756）、他 4 操作が v3r。PACKED8 は scroll が v2r、他 5 操作が v1。warmup 10、本番 50。次表の時間は GOP1 の入力全体。

|PLANAR4|ΣP基準 px|ΣT px|実書込 B|比|p50 / p95 ms|
|---|---:|---:|---:|---:|---:|
|move|33758208|52384256|26192128|1.552|2709 / 2710|
|scroll|9759744|19562240|9781120|2.004|2508 / 2566|
|menu|2201600|4403200|2201600|2.000|22 / 22|
|desktop|12800000|26880000|13440000|2.100|15 / 15|
|char|9759744|19562240|9781120|2.004|2496 / 2498|
|list|9218560|18453632|9226816|2.002|850 / 880|

全組有効 50、失敗 0、hw_ops 0。PACKED8 は desktop 1.250、他 5 組 1.000。PLANAR4 は 8 画素を 4 plane 各 1 B で表すため T=2×実書込 B。増幅を示す比較は T と P（ともに px）である。

1. WM の userland/gshell/src/damage.rs は矩形を拡大・結合する。その費用は P に既に入る。計測枝 tools/gfx_measure.py は同じ present イベントを draw と present に入れる。WM 内部の raw/snap/merge の実測ではない。
2. sys/hal/gfx/gfx_present.c は packed 処理の後に planar を振り分ける。sys/platform/pc98/video/gfx_vram.c は現 dirty を present、前回の現 dirty を previous として別々に記録する。P は前者のフレーム内和集合。
3. 同 :140–150 は現 dirty を保存し、previous を併合して非表示ページに転送し、保存した現 dirty を次回の previous にして flip。現 dirty が空でも previous が残れば実行する。sys/hal/gfx/gfx_dirty.c の横 32px 丸めは最初の P にも入る。P 確定後は previous の追加、併合時の外接矩形化、重複矩形の反復で書込が増える。
4. gfx_vram.c は各行の plane 別 RAM を VRAM に 16bit 単位で写す。計測枝 decoder は矩形イベント 1 件を 4 plane に展開し、GOP1 present_bytes と総和を照合する。従って P 確定後に加算される段は PC-98 の併合・転送である。

|採用 on/run.json の第 0 入力|present → previous の実例|
|---|---|
|char/v3t1|頁 1 に (0,36,608,320)、各 plane 24320 B。次は present 空、同じ previous を頁 0 に同量転送。P=194560、T=389120、2 commits、2497630 µs。|
|desktop/t1|最初に全面とその内側の下端 640×40 を同じ頁に書き、次は previous の全面を反対頁に書く。全 50 回で現 dirty の書込 7040000 B、previous だけの書込 6400000 B。重複 640000 B をすべて省いても比は 2.000。|
|list/v3t1|最初は 608×128、38912 B を頁 0、同じ矩形を頁 1 に復元。全 101 フレーム中、現だけ 50、前だけ 50、混在 1。char は 102 中 50/50/2。|

move・scroll・menu の採用 on ディレクトリにはこの配布時点で run.json が無い。表は採用集計。scroll は char と P/T/bytes/commits が一致するが、各入力のページ列まで一致するとは断定しない。段 A で採用ログと照合する。

## 2　下限を判定する手順

計測枝 tools/gfx_measure.py の restore_bytes は面積 |previous ∪ draw|−|draw| を半分にした値。char 全体で 4879872 B、desktop 6400000 B、list 4609280 B。これは「前回だけが覆う候補」であり、古いページと今回の CLIENT の値が等しい場所を含む。on だけからは真の下限を決定できない。

### A の採取・再現が成立する条件

- 現行の FLIP イベント（gfx_vram.c）はコピー後、kdebug_main.c の snapshot は本番入力中に限られ、既存 decoder は FLIP detail の頁だけを残す。診断の pixels 走行に独立した書込前イベントを新設する。初期表示の期待像と両物理頁を保存し、読出のため変更した A6（描画頁）を戻す。A4（表示頁）は維持する。
- 通常・raster とも各転送の最初の store 前、描画頁を選択した時点で対象頁の全 plane と CLIENT を直接採る。コピー後の FLIP 記録と実際の切替後の走査面も対にする。各点で初期像 ID、warmup/本番/入力間の区別、入力番号、サイクル、flip 通番、表示頁・対象頁・scroll 原点を記録。区間外の時計 flip も識別する。原点ごとに論理走査行と物理行の対応を記録し、折返し・横端・全 plane を照合する。
- 診断 before で時計表示値と invalidation の発生サイクルを記録し、pixels/reference/after に同じ列を供給する。各 flip の走査面を同時点 CLIENT と全面 reference の双方に独立照合する。compare の位置・件数照合を ID・頁・原点まで拡張し、時計を含む全画素差 0 を要求する。
- **基準の改め (2026-11-29、PM の判断、pc98emu req135 の止めへの答え)**: req129 の raw は旧形式で時計の列 (S1 initial-clock・S1 clock) と WM cycle が無く、旧 on の再現を立証できない。照合の基準は段 A の before (今回の採取) とし、P基準・頁列は before から取る。時計の列は before から s1clock.bin を作り pixels・reference・after で再生する (4 走行が同じ時計の列を共有するので RTC を戻す必要は無い)。初期画面の一致は 4 走行の間で照らす。req129 の集計は参考として before と並べて返す (合否に使わない、大きく違えば報告)。下の「採用 on と before の突合」はこの改めで before 同士の突合に読み替える。
- 操作ごとに採用 on と before の入力別 P・頁列を突合し、before/pixels/reference の入力・flip 列を一対一対応させる。欠落、重複、バッファあふれ、同数でも頁・原点ずれ、開始状態不一致なら当該走行を棄却し再採取する。旧 req129 の時計列は未確認。採用 on が手元にない 3 操作は原本を回収し、旧基準の再現を証明できない組は PM に戻して同条件の新基準の採否を決める。補間や分母の差替えをしない。A1・A2 の照合を通った組だけを集計し、6 組揃ってから B に進む。

### 下限の計算（各 flip、単位 B）

対象頁の書込前を D、直前に表示済みの期待像を H、今回の全面期待像を E とする。各時点の原点から同じ表示座標を引き、今回の物理配置にそろえて比較する。plane byte ごとに `diff = D ^ E`、`new = H ^ E` を求める。復元マスク R は `diff & ~new`、当回描画マスク N は `diff & new`。diff が 0 の bit は既に期待値である。

|粒度 g|全差 Lg|排他的な 3 欄（単位 B）|
|---|---|---|
|8（plane byte）|diff 非零の byte 数|R のみ、N のみ、両方非零の各 byte 数|
|16（plane word）|差を含む word 数×2|word 内で R・N の bit の有無を調べ、同じ 3 欄の各個数×2|
|組（同位置の 4 plane word）|差を含む組数×8|組内で同じ判定をし、各個数×8|

各粒度で全差は 3 欄の和。復元を満たす下限は R のみ＋混在、当回描画を満たす下限は N のみ＋混在。当回描画に追加される復元費は R のみ。操作・入力・頁別に全欄と P基準を残す。
warmup・入力間も全 flip の順序と走査面を照合し、各 E を次の H に引き継ぐ。これらの書込量と下限は別掲する。操作別の比・1.5 判定・実書込量比較では、分母の P基準と同じ本番 50 入力の GOP1 BEGIN から END までに属する flip だけを分子に足す（窓内の P=0 も含む）。

- ΣP基準>0 では全差と復元それぞれについて 2ΣLg/ΣP基準 を出す。親設計 §468 の合格値再決定を PM に諮る条件は **復元のみの byte 下限**が 1.5 超の組。全差だけが超える場合は固定 flip 列で総量目標が成立しないと PM に報告して前提を検討する。word 下限だけが超えれば byte store の正しさと時間を評価し、組粒度だけの超過は細かい方式の検討に使う。
- P=0 は比を作らず、N が空であること、実 store のアドレス・回数が採用粒度で R を覆う最小集合と一致することを確認する。外側・重複・欠落を別掲し、ΣP基準=0 の組は余分な書込 0 B と全画素一致で判定する。

## 3　製品方式を選ぶための診断と時間の切り分け

既存の gfx_planar_present_dirty(int sync) と gfx_planar_present_raster(GFX_RasterPalTable *table)（gfx_vram.c）の flip 経路で、物理行・開始 byte・転送元行・長さを渡す行処理を試す。各行の原点折返しを保存する。非 flip・全面 reference は従来経路で照合する。

|診断像で同じ列を再生する方式|測る費用|
|---|---|
|現行の矩形コピー／現・前の候補を行別の和集合に一度絞ってコピー|重複削減、区間作成、全幅コピーの費用|
|候補を一度に絞り組・word・byte 別に比較し相違の連続区間だけコピー|密な行の VRAM 全読＋ほぼ全書込、疎な行の短いコピーの回数|
|現 dirty は一度コピー、前回のみの候補を比較してコピー|現描画の比較を節約した時の余分な書込と時間|

各方式・操作・頁で RAM/VRAM 別の読書 B、比較した長さ、コピー区間数、比較・コピー・区間作成の時間、転送全体と入力の p50/p95 を採る。画素走行と採時走行を分ける。全組で画素・量の受入を満たし、入力 p50/p95 が現行より悪化しない方式から単純なものを選ぶ。候補がなければ数値とともに PM に戻す。

VRAM 読みが支配的なら後段の候補は頁別の RAM 影。全面なら 640×400×4 bit×2 頁で 256000 B に加え有効範囲の管理が要り、毎 store に影への書込も増える。初期化、モード・頁割当変更、直接 VRAM 書込、raster・非 flip・全面転送など影を経ない書込で該当頁を無効化する。原点変更は物理対応を検証し、不明なら無効化。無効な部分は実頁の再読か完全転送で同期してから省略する。RAM の費用・再同期込みで再測定する。
- 代案の空 dirty 時の flip 延期は、previous を次の実描画まで保持すれば書込をまとめられるが、GOP1 の完了が commit 増を要求し、ラスタ・ページ選択・期待 flip 列にも影響する。今回の推奨は各 flip の意味を保存する。前ページの矩形を一律破棄すると交互のページに古い絵が残る。
- char 第 0 入力は 194560 B / 2.498 s ≈ 78 kB/s。一方 desktop 平均 268800 B/入力、p50 15.286 ms。同じ装置で量と所要の順位が逆になる。比は入力全体の見掛け速度で、転送が支配的かはこの比較から決まらない。
- 計測枝 userland/gshell/src/typical_ops.rs は注入前から WM dirty・issued・configure・入力・ring が空で commit が進んだサイクル末までを測る。move/menu は二相。描画や INDEX8→plane 展開があれば flush より前の費用である。flush 自体には変換がなく、sys/arch/x86/arch_copy.h の rep movsw を各行 4 回行う。char 典型 2 flip で320 行×4 plane×2 flip＝2560 回の inline rep movsw 実行。flip 有効時は gfx_vram.c の display_wait_vsync を通らない。
- 診断像で入力ごとに「クライアント処理・描画/plane 展開」「present 内の比較＋コピー」「flip/bridge」「残る協調待ち・WM サイクル」を同一時計の差で区分する。入れ子は差し引き、待ちを残差だけで断定しない。採時走行中は RAM 集計、終了後に出力。trace off/on で観測費用を測り、製品像（kdebug 無し）と診断像（有り）の同条件の入力から表示までの外部応答 p50/p95 も並べる。予算は製品像で判定する。S1 は転送量とその変更が時間に与える影響まで。描画変換や応答待ちが支配的なら別票に時系列と p50/p95 を渡す。2.5 秒を閾値延長で合格にしない。

- **B1b の外部応答の決め (2026-12-04、PM の判断、Opus のレビューの P3-1・P3-2)**: 外部の比較は製品・診断 trace off・診断候補の 3 条件に同じ外部台本と参照画面を当てる。desktop は製品の操作で全面再合成を起こせないので、外部では「最小化・復帰」を対照にする。全面再合成 (composite_full) の量と時間は内部の outer の走行で測る。desktop の判定はこの 2 つを並べて行う。予算の判定は製品の像の外部応答で行うので、外部で trace on の条件は採らない。観測費用は「製品」と「診断 trace off」の外部応答の差として読む。内部の outer (注入の経路) と外部 (実キー) の差は、観測費用と読まない。候補だけが行う画素単位の計数の加算は outer の窓の中に残るので、方式の時間の差を読む時はそれを注記する。

## 4　実装順・受入・変異

各段の行数は試験・登録込みの変更見積もり。診断は診断像だけ、製品の増分は PC-98 側の行処理のみ（text 目安 1 KiB、全面バッファ追加 0）。両像の map と起動 FD の差を確認する。

|段|触る場所と完了条件|行数上限|
|---|---|---:|
|A1　下限の採取|sys/platform/pc98/kdebug/gfx_snapshot.c と診断イベントに転送直前の描画頁を追加。計測枝 tools/gfx_measure.py で期待 CLIENT と頁を照合し L8/L16/L組 を集計。採取は pixels 走行だけ。tests/gfx/gfx_measure.py と tests/registry.toml に頁を逆に読む変異、等値の前回矩形を全量復元とする変異。§2 の初期像・書込前・切替後の採取と 3 分類を確認。診断走行は warmup・入力間も採取し、kdebug_main.c の次の BEGIN による破棄前と走行末に区間タグ付きで排出する。試験の (D,H,E)=(0,2,3) は R=2,N=1 の混在 1 B、(1,2,3) は R=2,N=0 の復元専用 1 B (§2 の式 diff=D^E・new=H^E・R=diff&~new・N=diff&new で計算 — 2026-11-29 PM の直し、起草の例 H=1・0 は式と合わなかった)。両例とも復元下限は 1 B。|330|
|A2　再生の時計|診断版 userland/gshell/src/taskbar.rs (時計の表示) と typical_ops.rs の計測入口で時計表示値・時計 invalidation を保存済み入力/サイクルにそろえる。before/after/reference で同じ時計更新を再生。製品の時計と操作は通常通り。診断 reference は kdebug_main.c の入力外抑止を再生区間全体で解除し、全 flip で全面転送する。入力間に時計 flip を挿入し、その画素・頁・順序、次の入力の H、窓外の復元 B が別掲され 50 入力の分子に入らないことまで照合する。時計の 1px 差、flip 欠落、件数を保つ頁・原点ずれ、reference だけ一致して CLIENT が違う変異を落とす。|190|
|B1　書込の計数|sys/include/gfx_measure_wire.h、PC-98 kdebug 診断、tools/gfx_measure.py、対応する登録試験。計測イベントで頁・plane 別の実 B をフレームごとに累積し、細切れ区間ごとのイベントで RAM を溢れさせない。旧 kind 3 の 4 plane 展開は旧ログ用。新形式は各 plane の総量を一度だけ加算し GOP1 と照合。restore_bytes の矩形推定と実測値を別項目にし、旧 compare の necessary ≤ bytes 判定に推定値を渡さない。|310|
|B1b　方式比較|PC-98 診断部品とホスト集計、診断版 gshell (userland/gshell/src/typical_ops.rs の計測入口と WM サイクル — GOP1 を補うユーザーランド側の採時点。製品の gshell には入れない) で §3 の採時・集計を実装し、各方式の時刻内訳を測り、操作別の表と選定結果を B2 に渡す。|340|
|B2　転送|sys/platform/pc98/video/gfx_vram.c の flip 時の行処理、tests/support/fixtures/gfx2/ の host 試験・登録。実際に書いた区間だけ present_bytes と B1 の診断に加算。全一致、1 plane のみ、横端、物理行折返し、前回だけ、重複、交互頁、raster、非 flip を照合。変異は previous 破棄、plane 3 の比較欠落、折返し 1 行ずれ、全幅の架空計上。|330|
|C　最終受入|B2 の選定方式を B1b と同じ計測・集計で再生し、下記の量・画素・応答時間の最終受入結果を操作別に記録。同じ像・動作設定で転送が減っても p50/p95 が悪化する組は PM に比較費用を添えて実装を戻し検討。|220|

- B2 は候補あり・全一致なら 0 store でも commit 1、現 dirty を次の previous に保存（空なら空）、表示頁と次の描画頁を交替する。raster では交替後に table を再生する。候補なしでは現行の通常・raster 各経路の commit・table 呼出順を照合する。
- host fixture がコピー先への実 store をアドレス・幅・回数付きで独立記録し、期待集合・診断カウンタ・番兵・全画素を検算する。P=0 の同じ前回矩形に要復元と等値を混ぜる。差分 0 の早期 return で flip を消す、片 plane の片 byte だけ異なる入力を全組書込に戻す（word/byte 方式）、store は維持してカウンタだけ減らす変異を各々落とす。
- POLICY_DEV §10 に従い、前景 1 本で同期処理する。gshell の入口・両機種の GUI 操作を共通に保つ。damage.rs・共通 gfx_present.c に PC-98 ヘッダや asm を持ち込まない。既存 gfx_measure の sources と変異（ignore_previous、plane_as_index8、skip_present 等）を新旧ログ双方に対応させる。変更検査を --mutate、include_layers、link_layers、ppc_common_compile、src_owner、build_sources、PC-98 製品像・診断像で確認する。
- 採用 NHD・初期画面・入力・配置・時計列を固定し各操作 warmup 10＋同じ 50 入力。比較の分母は req129 の ΣP基準。再取得した before の P と時計イベントがその基準を再現することを先に照合する。ずれたら分母を差し替えず差を PM に返す。scroll は方向別も出す。before/after の P,T,bytes,commits,hw_ops,p50,p95,有効/失敗を残す。
- 対象 6 組を個別に、2ΣT ≤ 3ΣP基準（変更承認の組だけその値）、実 B が基準より減、失敗 0 で判定。P=0 の入力も別掲し、組の ΣP基準=0 なら真に必要な復元以外の書込 B=0。PACKED8 全 6 組も同じ入力で bytes と p50/p95 を併記。Trident・GF SHADOW の実機分は親設計の別枠に残す。
- 各 flip の走査面と同時点の CLIENT および全面 reference を時計を含む全画素で比較し差 0。PC-98 の C14 は既存 gfx2_guest_i2 の v2 HOSTDATA → v1 fill/present の CRC・done を確認し、PLANAR4 でも同じ混在描画を交互頁へ present して各 flip を照合する。req129 の時計外 0・自己差 0 は参考値で、時計込みの別走行には差がある。時計 flip の除外、画素マスク、flip 数違いを合格にしない。別の PACKED8 retry 走行で意図した失敗 1 回、キュー途中で失敗させ、次回の先頭が最初の未完了矩形で完了済み分を重送しないことと全面一致を確認する。

## 5　ユーザーに諮ること

現時点の採決事項は 0 件。段 A の結果 (pc98emu req135、2026-11-30、証拠は pc98emu 側の ~/os32-tmp/evidence/gfx-s1a-5a09872/summary_6ops.md) では、復元だけの byte 下限の比は 6 組とも 1.5 以下 (最大は menu の 0.527)。段 A で復元のみの byte 下限が 1.5 超と確認された組についてのみ、PM から「当該組の実測下限に基づく合格値」を諮る。対象・実測・実現できた書込量を揃えて提示する。

## 結論 (2026-12-04)

ユーザー「今の書き方のまま閉じる (推奨)」。pc98emu req189 の outer では move・scroll・menu・desktop・char・list の 6 操作すべてで方式 0 (現行の矩形コピー) が最速だった。

| 方式 | outer の所要時間 (方式 0 比、6 操作) |
|---|---|
| 0 | 基準。6 操作とも最速 |
| 1 | +3〜283% |
| 2〜4 | +6〜904%。書込バイトは減少 |

§3 の選定条件を満たす候補がなく、B2・C は行わず、pixels の残り 11 組の採取を終了した。証拠は pc98emu の `~/os32-tmp/evidence/gfx-s1b-fix/` の `c_selection.json` と `step1_vs_stageA.md`。Ra266 での方式 0 と方式 2〜4 の比較は、撤去前の main `c81d5323a` の診断像と同版の CI 製品配布物（run 47243649873、attempt 3）が揃う回に行う。[持越し台帳](../../tasks/DEFERRED_TESTS.md) の GFX-S1-RA266 を参照。

req189 では段 A と同じ warm 308 回で揃えた。診断版 gshell の `s1_measure` は `gf_accept` の計時を止め、`s1_phases` が採時していたため、GFW1 の増加を終了条件に使えなかった。段 A・B1・B1b 専用の診断コードと検査はこの段で撤去済み。
