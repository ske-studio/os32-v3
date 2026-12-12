# 登録の印だけの候補で起動の受入だけを省く模擬の試し (設計票)

> 状態: **確定 (2026-12-12、sol 照合 3 回)** — 起草 astra (gpt-6.3-astra)。往復の稿と照合は ~/os32-tmp/run/ci-media-trial/ (r1〜r3・REVIEW.r1〜r3)。前の広い案 (媒体の入力が変わらない候補で媒体と受入を省く、~/os32-tmp/run/ci-media-skip/ の r1〜r3) は初版 690〜1,050 行で保留 (ユーザー決定 2026-12-12「安い試しだけ」)
> 完了の基準: §5 の実測と採否が埋まり、land_gate の模擬の経路の検査と §4 の変異が全部 RED
> 上位: [CI_SPEED_DESIGN](CI_SPEED_DESIGN.md) §0・[ci_v2](ci_v2.md) §4・§10


**確定事項**

- 通常の統合 push で全配布・検査・公開を済ませ、模擬判定で省くのは候補 C の両機起動だけ。
- 対象は `landing_evidence` の模擬まで。模擬成功から main を早送りする経路は設けない。
- 直前に main を B0 から B に早送りした PM の記録を `~/os32-tmp/landed/<SHA>/` に固定する。

B の起動は C の起動成功を証明しない。省略の可否と工数を測る。
専用枝、upload 条件、履歴探索、Actions 変数、ゲスト変更は不要。main push・週次・取得手順は現行どおり。

## 1　許す差分は登録の 1 行だけ

- 模擬候補の対象は `landing_evidence` だけ。未指定の `parallel_mutations = true` を追加する。既に印のある collection_contract は変更しない。文書や x86_seconds も変えた c20672aea は対象外。
- land_gate.py が取得した origin/main の完全 SHA を B、清潔な HEAD の完全 SHA を C とする。祖先確認後、パスを絞らず `git diff --raw --no-renames --ignore-submodules=none -z B C --` を読む。変更は tests/registry.toml の M が 1 件、両モード 100644 に限る。
- 両 blob を git show で bytes として読む。B で行頭から一意の `[[check]]\nid = "landing_evidence"\n` の直後に ASCII の `parallel_mutations = true\n` を挿入した結果が C 全体と一致すること。両版を tomllib と既存 validate に通し、当該 ID が host/local・python-yaml、欄なしから真への変更と確認する。
- r1 の f2279ea4c での選択結果を再現条件とする。C は full=false、通常行は registry_fields・landing_evidence・test_registration の各 local、PC-98 distribution、PPC 全 6 構成、sdk=userland=true。導入後にも再計算し、一つでも違えば対象外。
- PM は導入時、両版の revision_media_inputs に登録ファイルの一致がなく、配備宣言・Make・workflow の製品生成と環境選択がこの印を使わないことを確認する。SHA・時刻などが入る実物のバイト一致は仮定しない。

## 2　通常受入に使った B の記録

### PM の保管手順

1. 関門・検査・記録欄の導入差分は先に通常の全配布・両機起動で受ける。
   通常関門に渡す JSON 原本の bytes、媒体と起動ログを受入時に確保し、各 SHA-256 を控える。
   この時だけ、相対パスは使用時の evidence root、絶対パスはそのままで読む。
2. 通常の ACCEPTED 出力、B0 と B、同じ統合 run の VERIFIED summary を照合する。
   main の早送りと push の成功を確認後、PM が B の完全 SHA を使って固定先を一度だけ作る。
   後から成功 run を探して補ったり上書きしたりしない。
3. 固定先に ACCEPTED 出力と summary を保管する。原本は再直列化せず `evidence.json` として保存する。
   原本の boots の添字 i（0 始まり）ごとに媒体を `boots/<i>/media`、ログを `boots/<i>/log` に実体コピーする。
   コピーのハッシュが受入時の値と一致し、媒体は原本の sha256 とも一致することを確認する。
4. 最後に PM が `ff.json` を書く。これがない B は使えない。保管先と ff.json は PM が管理する信頼の起点。
   保管者による記録自体の改変までは扱わない。

| ff.json の欄（新設） | 固定する値 |
|---|---|
| base, sha | 早送り前後の完全 SHA（B0、B） |
| run_id, attempt | 通常の ACCEPTED に出た組 |
| ci_image | 同じ VERIFIED summary の固定 ref |
| evidence_sha256 | 受入に使った JSON 原本の SHA-256 |
| log_sha256 | 原本の boots と同じ順・同じ件数のログ SHA-256 配列 |

### B の再読込（新設）

- 関門は **現在の origin/main の完全 SHA** だけで固定先を決める。
  候補 JSON、作業ディレクトリ、--evidence-root、専用環境変数や CLI で保管先を選ばせない。
- §3 の組と原本ハッシュを照合し、ログ配列の長さを確認する。各ハッシュは小文字 64 桁の十六進数。
  原本を読み込んだメモリ上の各 boot の media と log を、元の記載が絶対・相対のどちらでも上記の固定パスに置換する。
  原本のパスを固定先に連結しない。元の作業場所への再参照や欠落時の代用も行わない。
- 保管した通常ファイルだけを使い、リンクや保管先外への解決を拒否する。
  `digest(log) == ff["log_sha256"][i]` を全件に要求し、媒体は通常の verify_boot に渡す。
  これによりコピー、原本の sha256、同じ artifact 内の媒体のハッシュを照合する。
  現行のログ確認は存在のみ（tools/ci/land_gate.py の起動の記録の照合）。ログ内容の意味判定は追加しない。

### C で PM が指定するもの

通常の evidence に trial を足す。例の B・C は完全 SHA、hex は小文字 64 桁に置換する。trial は下の 4 キーだけで、パスも基点 B0 も受け取らない。

```json
{"sha":"C","run_id":222,"attempt":1,"boots":[],
 "trial":{"sha":"B","run_id":111,"attempt":2,
          "ci_image":"ghcr.io/ske-studio/os32-ci@sha256:<hex>"}}
```

## 3　関門の変更と PM の実行順

### 入口と終了値

- tests/infra/ci.py の collect に、既存 OS32_JOB_RESULTS の plan.outputs.ci_image を渡し、summary.json のトップレベルに残す。
  両製品ジョブの container に渡す固定 ref と同じ値。手元は null 可。plan・identity・impact.py・workflow は変えない。
- PM は通常の wt/int-* に C を push。清潔な候補木で origin/main を fetch し、模擬専用の新設フラグを直接指定する。

```sh
python3 -B tools/ci/land_gate.py "$C" --trial-only --evidence "$absolute_json"
```

| --trial-only | trial キー | 動作 |
|---|---|---|
| なし | なし | 現行の通常検証。成功時だけ ACCEPTED、rc=0 |
| なし | あり | 値が null、両機の boots が揃う場合も含め拒否、rc=1 |
| あり | なし | 拒否、rc=1 |
| あり | あり | 以下の模擬検証。成功時だけ TRIAL_OK、rc=0 |

tools/ci/land_gate.py の main でキーの存在を判定し、通常と模擬の一致を検証前に要求する。
模擬の成功は専用出力で直ちに終了し、通常の ACCEPTED 出力へ進まない。失敗時はどちらの成功表示も出さない。
tools/ci_fetch.sh の取り込みの判定は関門の終了値で ACCEPTED に進む。フラグを渡す機能は加えず、試行証拠は必ず通常入口で落とす。

### 共通検証と模擬の追加条件

- 入口を通った C は現行 verify と planned_boots（tools/ci/land_gate.py）の共通検証を通す。対象 repo・workflow・統合 push・SHA・run・最新成功 attempt、plan と VERIFIED の一意性・期限・ZIP digest、現 main からの再計算、base・identity・selection・行、rc/errors、PASS・適用除外、必須変異集合と全 RED を照合する。
- 入口の確認後はフラグだけで分岐する。通常は既存の機種集合比較へ進む。模擬は厳密に boots=[] と §1 が必須。null や余分な起動記録も拒否。以下の全条件が成立した場合だけ、今回の機種集合比較で空を許す。計画の機種は消さない。
- §2 の ff.json の sha=B と trial の組の完全一致（ID・attempt は number で正整数）、原本 SHA-256、原本の sha/run_id/attempt と記録の一致、原本に trial がないことを要求する。B と C の summary の ci_image はその記録と完全一致する固定 ref に限る。タグ、VM、欠落は拒否。
- 照合済み原本の run_id・attempt で B の通常検証を共用する。前回だけ内部で previous=B0、rows=B の検証済み登録を渡す。B0≠B、祖先関係、B0→B の再計算と計画・集計の一致を確認する。§1 により関門と選択コードは B と C で同一。両製品・SDK・userland の全選択と通常の両機 verify_boot（媒体 digest、ログ、HDD selftest 等）を要求し、例外も戻り値の失敗も拒否する。
- **B・C 各々**について pages で当該 run の全 artifact を取得。枝名の / を - にした値を ref、当該 attempt を N とし、次の 7 名を生成する。各名に該当する行がちょうど 1 件で expired=false を求める。旧 attempt や別構成で補えない。未起動像は一覧で確かめ、ZIP の再取得は既存の起動照合分に限る。
  - `os32-<ref>-<SHA先頭7桁>-a<N>`
  - `ppc-<image>-<完全SHA>-a<N>` の core、link、sh、link-sh、powermac、neg1

### 模擬の終了

全条件を満たすと、次の 1 行を実値で記録して終了する。

```text
TRIAL_OK C run=222 attempt=1 boots_skipped=pc98,powermac baseline=B base=B0 baseline_run=111 baseline_attempt=2 ci_image=<固定ref>
```

- ci_v2.md §4 の起動 NOT_RUN 表と §10 の空 boots 拒否の両方に、模擬でのみ起動を省けることを書く。
  通常受入の条件と検査行の NOT_RUN の扱いは維持する。§8 に保管・照合・ログと早送り禁止を記す。
- 失効・再実行での attempt 変更・API エラー・不一致・判定不能なら模擬失敗。通常判定への自動切替は行わない。
  main が進んだら候補から作り直す。模擬結果を ff.json の根拠にはできない。

## 4　維持する配布検査と変異

workflow の distribution では programs と all（SDK を含む）をビルドする。独立の SDK・単体 programs 一式を out/ に収録するとはしない。
deploy-u3 dist-iso、空の別出力への boot_media.py unified、compare_install_iso.py、世代・配備 manifest、FD・D88・HostDrv・配備元の照合を維持する。
out/ のカーネル類、FD、ISO、配備情報、fmtone.img、PKG、hostdrv.tar.gz 等を現行どおり収録し、BUILD_INFO.txt と SHA256SUMS 自身を除いてハッシュする。PPC 全構成の all private-iso、ハッシュ、公開と比較器の週次指定も保つ。

landing_evidence/local で一時 Git、偽 API、テスト内で差し替えた固定保管先を使う。正常な模擬の rc=0、TRIAL_OK の全欄と ACCEPTED の不在を確認する。
原本に絶対・相対パスを混在させ、元の作業場所を削除しても成功することを確認する。
元の場所に正しいファイルを戻しても保管コピーの欠落・リンク・媒体改変・ログ配列の過不足は拒否する。
入口は §3 の全組合せを CLI で検査し、通常成功では TRIAL_OK が出ず、拒否では両成功表示が出ないことも確認する。
偽 API で ci_fetch.sh --evidence にも試行証拠を渡し、非ゼロ終了と state の ACCEPTED 不在を確認する。

通常入口の拒否を外す変異では、両機の boots がある反例を先に実行し、誤った ACCEPTED を検出する。
各行を独立した replace 変異と固有の fail で登録する。無変異で反例を拒否し、変異時に誤受入を検出して検査 rc=1、対応 ID が RED になることを要する。構文エラーや別の失敗では代用しない。

| 落とす条件 | 反例（他の条件は正常） |
|---|---|
| 全パスの確認 | 正しい追加と別ファイル変更。改名・削除・submodule 更新も試す |
| blob 全体の一致 | 印と x86_seconds、sources、mutations、別の印、空白変更を各々併記 |
| モードの一致 | 印と実行ビット変更 |
| PM 記録への結び付け | 下の原本一式の差し替え |
| 原本のハッシュ | 組を保って原本の空白だけ変更 |
| ログのハッシュ比較 | 片機の保管ログだけ同じパス・同じ長さで 1 byte 変更。元のログは正常 |
| 通常入口での trial 拒否 | 正常な通常証拠に trial だけ追加。両機の boots は残し通常検証を通せる形にする |
| 固定 ref の一致 | C だけ別 digest。別途 VM・欠落も拒否 |
| B の 7 件照合の呼出しだけ | B の未起動 PPC core だけ欠落。C は全 7 件正常 |
| C の 7 件照合の呼出しだけ | C の未起動 PPC core だけ欠落。B は全 7 件正常 |
| B の通常検証の失敗の反映 | 片機種の起動だけ欠けた通常原本とその保管記録 |
| 試行時の C の計画照合 | C の plan.selection だけ改変し ZIP digest は更新。summary は正常 |
| 試行時の C の RED 照合 | 必須 ID を残し結果 1 件だけ UNDETECTED。別途 ID 欠落も拒否 |
| 独立再生成の呼出し | unified の行だけ削除して比較行は残す |
| ISO・HFS 比較の呼出し | 比較行だけ削除して再生成は残す |

**7 件照合の独立性**　B では powermac を起動し、C でも通常比較用の起動対象を powermac とする。
各反例では当該 attempt の core の一覧行だけを除き、計画・VERIFIED・必須 RED は変えない。
共通関数の本体を残し、B と C の呼出しを別の変異 ID で外す。C の変異では B 欠落を拒否した上で C 欠落が誤って TRIAL_OK となり、その ID が RED になる。
失効・重複・旧 attempt のみも両側で別途拒否する。

**差し替えの実演**　同じ B・B0・固定像で run 111 と 333 の双方が通常検証に通るよう、各々に全 7 件、計画、VERIFIED、両機の媒体・ログを用意する。両組のログは機種ごとに同一 bytes とし、ログ照合で先に落ちないようにする。PM の ff.json は 111 のまま固定する。
trial と原本を丸ごと 333 に替え、配下の媒体・ログも 333 に揃える。trial と原本の相互照合は通る。ff.json と組・原本 digest を束ねて照合する関数の判定だけを真にする変異で、この反例が通って検査が RED になることを確かめる。この反例を空白だけの変更より先に検査し、ハッシュ比較だけを落とす変異では組の不一致で 333 を拒否してから空白変更で RED にする。別途 accepted/root の注入も拒否する。

- 最後の 2 行と比較失敗の伝播・collect の ci_image の照合は collection_contract/local から landing_trial_workflow/pc98 に移す。distribution の実行ステップ中に同じ別出力を使う再生成→比較が順にあり、片方だけ省けないことを検査する。FIXED_MUTATIONS と登録を同期。実媒体でも隔離した rebuilt.iso の Apple_HFS 起動ブロックだけ 1 byte 変え、ISO 内容不変で比較が rc=1、changed boot/HFS blocks と出ることを有効化前に確認する。
- 通常の空 boots 拒否、文書成功、FD/HDD、対象外 ID、無差分、古い基点・attempt、試行連鎖も検査。変更入力の検査と landing_evidence・landing_trial_workflow・collection_contract・collection_contract_regress・registry_fields・test_registration の登録変異を最後まで回し、既存の RED も維持する。

## 5　実測と採否

- CI_SPEED_DESIGN §9.3–4 の lint と 5 条件を記録する。書込先、固定資源、時間依存を点検し、--mutation-jobs 1 を 1 回、既定を 2 回で全結果一致・全 RED、同じ木の verify 連続 2 回成功を求める。印の実益は既定 2 回がともに直列より短いことを目安とする。
- 基点 B を固定し、C の同一統合 run・attempt を両案に使い、通常の両機起動ありと試行の関門を各 1 回通す。試行を先に行い、通常側の起動記録に依存しないことを示す。試行失敗も記録する。比較の通常側では trial を含まない別の証拠を使う。どちらの結果でもこの模擬候補は早送りしない。
- 合格条件は誤受入・検査落ち・必須 RED 欠落が各 0、ISO/HFS 正常例と反例の成功、公開 7→7、今回必要な起動 2→0、試行の空 boots と明示ログ、通常側の両機成功。全束 900 秒以内を確認する。
- SHA・run・attempt・固定像・ログ、FD・ISO 原本と再生成・PPC 別の生成回数、公開と取得 bytes、総 job 秒、collect 完了までの秒を記録。統合の実測を記し、共通分は両案に同じ値を足す。CI 短縮は計上しない。
- PM の作業分と待ち込み経過分を各案で測る。試行側には B の追加保管、指定、再取得・再検証を含め、両方が減った場合のみ次の試行を推奨する。模擬では main 分を未測定とし、本採用は保留。未達・未測定時は通常運用。1 組を K1 全件標本に数えず、F-1 や他 ID への拡張は実測後に再判断する。

## 6　手書きの追加・修正行の概算

| ファイル | 行 |
|---|---:|
| tools/ci/land_gate.py（通常検証共用、保管コピーの読込、模擬入口） | 85–100 |
| tests/infra/ci.py | 3–5 |
| tests/infra/landing_evidence.py（既存 fixture 共用、入口と保管の反例） | 65–85 |
| tests/infra/collection_contract.py、tests/registry.toml（変異・固定表・別候補の印） | 28–38 |
| docs/design/tools/ci/ci_v2.md §4・8・10、同 CI_SPEED_DESIGN.md | 15–20 |
| 合計（実測ログを除く） | **196–248** |

§9.3 時点で landing_evidence の並列化の利は小さい。今回の対象と範囲は確定済み。
将来の実取り込みは §9.4 と実益を確認した ID について別途判断する。

## r2 からの変更

- P2①　§2・4 で原本のパスにかかわらず保管コピーを使い、各ログの SHA-256 を固定。元の場所の削除と同一パスでの改変を検査する。
- P2②　§3–5 で --trial-only と TRIAL_OK を模擬専用にし、通常の関門と ci_fetch.sh では trial 付き証拠を拒否する。
- P2③　§4 で C だけ未起動の PPC core を欠く反例と、C の 7 件照合だけを外す変異を追加した。
- 起動だけの省略、landing_evidence は模擬まで、保管先は `~/os32-tmp/landed/<SHA>/` の 3 件を確定した。

今回は設計と読み取り照合のみ。実装、変異の RED 確認、媒体生成、CI、起動、所要測定は未実施。

## 実装の後の送り項目 (Opus reviewer、2026-12-12、66d7e4f3c)

| # | 重さ | 何を | 扱い |
|---|---|---|---|
| R1 | P3 | 配布の比較のステップに `continue-on-error: true` を足すと、比較器が 1 で終わっても artifacts のジョブが success になる。landing_trial_workflow の検査は `run` と `if` しか見ない | 試しを広げる時に、元のステップの `continue-on-error` を拒む check と変異を足す |
| R2 | P3 | workflow の配線 (plan の outputs の `ci_image`、collect の `OS32_JOB_RESULTS`) を静的に見る検査が無い。消すと summary の ci_image が None になり、試しは全件拒否 (閉じる側) | 任意。landing_trial_workflow に存在の check を 2 行 |
| R3 | P3 | landing_trial_workflow の sources に、検査が読まない `tools/ci/land_gate.py` と `tools/ci_fetch.sh` が入っていて、それだけを変えた候補でも checks-x86 が 1 本起動する (Opus reviewer、85d9052b0) | sources を workflow と tests/infra/ci.py に絞り、固定の計画の 2 行の `\| trial` を外す |
