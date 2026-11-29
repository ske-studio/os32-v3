# PowerPC の検査束に 180 秒の余裕を作る（設計案 r3）

> 状態: **確定 (2026-11-29、sol 3 回、決裁事項は PM の最終反映の節)** — PowerPC の束の割り振りの直し (os32powerpc との約束 b)。正典の CI の設計は [ci_v2](ci_v2.md)。

## r2 → r3 の変更点

- 基準版と候補版を交互に逐次実行し、キャッシュを温めた各3回で比較する。720秒・900秒の合否は候補版に適用する。
- 増設で全体所要が伸びた場合は配置を保留し、現行配置で校正結果を独立に検証して段3を閉じる。
- 旧 SHA の登録宣言はツールが照合し、製品入力と検査手順の同一性は担当者が差分から確認する。

現行 main（3801ec491）の登録値で、guest は今と同じ 3 束のまま最大 895 秒を 657 秒に、net の計測済み行は 834 秒を 664 秒にできる。推奨は、既存の環境ごとに重い構成から配置し、未計測行を hosted の結果から順に校正すること。以下の試算と hosted での受入を区別する。

## 現在の割り方

`tests/infra/ci.py::selection` は `tests/registry.toml` の検査順・構成順に走査する。PowerPC のうち qemu-ppc-net は net、qemu-ppc かつ L4 は guest、残りは build に固定する。各群では既存の束を番号順に見て、追加後の和が 900 秒以内となる最初の束に入れ、入らなければ末尾に束を作る。番号も本数も登録には書かない。全登録を割ってから check/config/bundle の絞り込みを行う。workflow の checks 行列は計画から受け取る。

全件時の所属を下表に示す。単位は正常と必須変異を合わせた検査・構成の 1 行。構成を略した検査は登録された PowerPC 構成の全部を指す。

| 束 | 登録秒 | 検査（共通の ppc_ 接頭辞は省略） |
|---|---:|---|
| build-1 | 727 | media_build、common_compile、build_identity、build_sources、include_layers、link_layers/core、hal_contracts、kapi_abi、kapi_sync、c_dialect、p2v、shell_switch_gate、cpu（計31行） |
| build-2 | 889 | link_layers/powermac |
| build-3～10 | 各900（未計測） | 番号順に input_policy_abi、input_exec_entry、input_work_hid、input_work_context、input_rshell_repeat、input_shell_prompt、input_shell_policy、input_policy_wrapper の各 link-sh |
| guest-1 | 871 | boot（6構成）、boot_74xx（2構成）、ata_guest/sh、boot_clock/core、hfs_cancel/link-sh |
| guest-2 | 895 | ext2_format_shell/powermac（460）、ext2_format_shell_more/powermac（435） |
| guest-3 | 201 | boot_750/core・powermac、configured_nap/powermac |
| net-1 | 834 | link_session（664）、usb_lan（80）、usb_lanq（90）。net はすべて link-sh |
| net-2 | 900（未計測） | link_overflow |
| net-3 | 155 | hwb_command |

重みは構成別の `ppc_seconds`。省略時は 900、明示値は 1～900 の整数（tests/support/registry.py）。手元の暫定値も含む。現行の更新手順は docs/design/tools/checks/registry_v2.md「PowerPC の構成別重み」にある。成功した hosted run の成功 attempt N の summary-N/summary.json で identity.attempt、mutate=true、rc=0、対象行 PASS、必須変異すべて RED を照合し、正常秒と変異秒の和を最後に切り上げて登録する。前後の全件 push 計画で行と変異を照合し、新候補の durations と差分を docs/design/tools/ci/ci_v2.md §6 に記録する。

## 900 秒に近い理由

両 SHA の hosted 秒は PACK.md の転記。どちらも run ID・attempt は依頼票に記載がなく、成果物は未照合。880f3d8 の guest-3 は ppc_product_rshell/powermac が加わり登録381秒・4行、3801ec4 は201秒・3行である。

| 束 | main の登録秒 | hosted 3801ec4 | hosted 880f3d8（依頼票） |
|---|---:|---:|---:|
| guest-1 | 871 | 714 | 497 |
| guest-2 | 895 | 889 | 809 |
| guest-3 | 201 | 記載なし | 241 |
| net-1 | 834 | 860 | 871 |
| build-2 | 889 | 763 | 624 |

* 3801ec4 の guest-2 の余裕は 11 秒。登録との差はわずか 6 秒で、主因は約 450 秒の 2 行を一緒に置ける規則にある。guest-3 に残る登録上の余裕は 699 秒。
* net-1 は同じ SHA の登録より 26 秒長い。別候補でも余裕は 29 秒。§6 の行別実測では link_session 単体で 663.9 秒を使う。net-3 に小さい 2 行を動かせば同じ環境で分担できる。
* build-2 は 1 行で登録 889 秒、同じ SHA の実測は 763 秒。ほかの束へ移してもこの 1 行の時間は縮まらない。guest-1 は登録より 157 秒短い。候補間でも 217 秒動くため、束全体の差を各行へ一律に配分しない。
* 900 秒予約の9行のうち、build の8行が初測対象。net の ppc_link_overflow/link-sh は push・main とも正常・変異が承認済みの DEFERRED。単独束の秒は記録し、行の標本と性能受入の分母からは除く。台帳 PPC-P3OVF-QEMU の解除条件を満たし、承認後に正常と必須変異を再測定する。提示の 2 回だけではこれらの速さも、ジョブ準備にかかった時間も確定しない。受入では summary.durations（実行器内の束秒）と hosted ジョブ開始～完了の秒を別々に記録する。

## 推奨する配置と更新

1. 群を維持し、未計測行と 720 秒超の行をそれぞれ単独に置く。残る行は総重みを 720 で割って切り上げた本数から始める（0 行なら 0 束）。重み降順、同値は id・config の辞書順で、合計が最小の束に置く。同率は若い番号を選び、最小の束でも 720 を超す場合だけ束を足す。単独束は末尾に id・config 順で付ける。割り当てを決めた後、行は従来の登録順で返す。
2. 900秒は実行器内の設計予算、workflow のジョブ期限は150分。720秒は複数行の登録重みを詰める上限で、180秒を実測の変動に充てる。ci_v2.md §6 では link_session が575.1秒から663.9秒に動き、net-1 は908.7秒に達した（run 46121377310 attempt 2、46139622097 attempt 1 の summary に基づく記録）。3801ec491 での試算は guest 654・657・656、net 664・325 と延期1束、build 364・363 と単独9束。build の軽量31行を727秒から2束に割るため全体は16 → 17束となる。最大の単独行の登録889秒は配置では縮まらない。
3. 校正ツールには、担当者が hosted の成功を確認した最新 attempt の記録（run ID、attempt、SHA、gate）と、対応する取得済み summary-N/summary.json を対で渡す。各項目と summary.identity の一致、mutate=true、rc=0 を必須とする。ツールは標本 SHA の tests/registry.toml を読み、対象版と id/config・実行条件（環境、コマンド、gate、延期等）・適用される必須変異の全宣言（操作と引数を含む）を照合する。担当者は旧 SHA の標本を採用する前に、両 SHA の差分から、その行の製品入力（make:all・make:iso が取り込むソース・構成・ビルド規則を含む）と検査手順の同一性を確認し、行別に根拠を残す。登録を取得できない行、入力・手順に変更がある行、影響を判定できない行は理由を記録し対象版で再測定する。
   対象行 PASS、必須変異が各1件すべて RED、正常・変異の秒が揃った行のみ採る。同一 run は1標本とし、直近3 run の行合計の中央値を最後に切り上げる。初測1～2件は秒と暫定扱いを示す。欠測では旧値を維持し、900秒超は分割対象として報告する。取得と採否は担当者が行い、ツールは標本・旧値・候補値・移動先の差分案まで出す。初回の8行は registry_v2.md の手動手順でも一括校正できる。
4. 単独でも実測が長い場合は G13 に沿って正常・変異の内訳を測り、独立した場合を既存の登録構成へ分けるか、隔離できる反復だけを内部並列化する。変異だけを別ジョブへ送る案は正常行との証跡結合、欠落・二重実行の検出が増えるため保留する。まず link_layers/powermac の 763 秒を再測定する。

## 実装段と受入

各段は試験・登録・文書込みで変更 350 行以内。計測後の個別検査の分割は対象ごとに別段にする。

| 段 | 触るファイル | 受入と変異 |
|---|---|---|
| 1 配置 | tests/infra/ci.py、tests/infra/collection_contract.py、tests/registry.toml、docs/design/tools/ci/ci_v2.md | 異なる重み、同重み、720・721、未計測、空群で群・単独・再現性を確認。重い順を逆にする、未計測を同居させる、選択後に再配置する変異を各々 RED にする。 |
| 2 校正 | 新規 tools/ci/ppc_weights.py とその登録試験、tests/registry.toml、docs/design/tools/checks/registry_v2.md | 人工 summary で正常＋全変異、中央値、切り上げ、欠測、重複、失敗・異なる attempt を検証。変異秒を除く、別 attempt を許す変異を RED にする。 |
| 3 適用 | tests/registry.toml、docs/design/tools/ci/ci_v2.md §6 | 実標本から更新し、登録・配置の差分、前後の束別秒・全体最長・束数を記録。単独長時間行には内訳と次の処置を記す。 |

各段の前後で全件の `python3 -B -m tests.infra.ci plan --full --gate push --mutate` を取り、行の (id, config) と行別必須変異を重複込みで照合する。許容差分は段1の collection_contract への上記3変異、段2の校正試験1行と上記2変異だけ。段3の追加・削除はゼロ。既存の製品検査と変異は全段で保持する。追加・変更した登録試験は --mutate で通す。

段1は CLI の check/config/bundle 絞り込みと差分計画をそれぞれ全件計画の該当行と照合する。残った行の束が一致し、空束が行列から消えることを確認する。collect に別束へ移した行、欠落行、重複行を別々に渡し、すべて拒否させる。段2は同じ変異 ID で操作が違う旧版、DEFERRED、成功記録と summary の不一致も棄却させる。

### 段3の性能受入

1. 基準版と候補版にはそれぞれ専用の固定 ref と SHA を用意する。共通の比較元 SHA を workflow_dispatch の kapi_base に指定し、各 run の ref・実行 SHA・解決済み kapi_base を記録して照合する。同じ gate・全件・変異付きの restructure-build を使う。両版を各1回予備実行してキャッシュを温め、本計測は基準→候補を3組、毎回直前の run の完了後に起動する。各版で使用する全キャッシュキー（束名付きのキーを含む）の完全一致ヒットを採用条件とし、キーと復元結果を記録する。ミス・状態不明・取消しがあった組は両回とも集計外として理由を残し、同条件で組ごとに採り直す。各版で異なる3 run ID を使う。各 run の成功した最新 attempt で plan の全件選択と登録上の全行・必須変異を照合し、summary と plan の identity（run、attempt、SHA、gate、mutate、kapi_base）が一致し rc=0、予定した結果が揃うことを確かめる。承認済み延期は台帳どおりの記録を照合する。
2. 各回の summary.durations を束の所属行と併記する。基準版の束秒は比較値として記録する。候補版では実行対象の全 PowerPC 束（初測8行を含む）は各回900秒以内、各束の3回の中央値は720秒以内を合格とする。超過した複数行の束は再校正・再配置する。単独行は正常・変異の内訳を採り、上記の個別段で短縮して新しい候補 SHA で3回採り直す。link_layers/powermac は build-2 から試算上 build-11 に移る。同じ単独構成の763秒・624秒だけでは合否未定であり、この分岐を解決して段3を閉じる。
3. 基準版・候補版の各回で run 作成から最終ジョブ完了までの秒、各ジョブの開始～完了、起動待ち・依存導入・束名を含むキャッシュのヒット状況を記録する。17束案の採用条件は上記の性能合格と、待ち・準備込みの全体所要の中央値が基準版以下であること。条件を満たせば新配置・校正値・測定記録を採用して段3を閉じる。
4. 増設で全体所要の中央値が伸びた場合は、新配置とその専用試験を保留する。段2の校正ツール・試験と測定記録を残し、現行の割り当て規則に校正値だけを適用した候補を別 SHA で検証する。前後の全件計画の行・必須変異が一致し、全件・変異付き hosted run が予定どおり成功した重みを採用する。失敗時は重みの適用を保留する。採否、現行規則での束数・束秒、未達の性能目標と対象行を §6 に記録して「配置保留」で段3を閉じる。校正後も17束以上となる場合に同じ配置案を再提出する必要はない。

## PM の最終反映 (2026-11-29、sol の 3 回目のレビュー review-3.md の決裁事項)

- **KAPI の比較の基点 (P2)**: workflow は変えない。基準と候補は同じ main の SHA から作った専用 ref で採り、両方の `git merge-base origin/main` が同じ間だけを比較の期間にする。測定中に main が進んで基点がずれた組は捨てて採り直す (記録には各 run の基点を残す)。
- **校正値だけの採用 (P2)**: 現行の規則を保つ — 重みの更新に使う run は、実行した各束が 900 秒以内であることを採用の条件に残す (collect の終了コードには足さず、校正の道具が照合して超えた run を棄却する)。
- **キャッシュの条件 (P3)**: 判定に使うのは束ごとのキャッシュのキーだけ (apt のキーは対象外)。予備の実行で作られないキーは「未作成」と記録して比較に入れる。組を 2 回採り直しても条件を満たせない時は、その条件を記録して測定を閉じ、PM に戻す。
