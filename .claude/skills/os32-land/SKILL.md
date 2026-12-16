---
name: os32-land
description: レビューを通った段 (作業木のブランチ) を push して GitHub の CI (restructure-build) を通し、通ったら main に取り込んで作業木を片付ける。PM が段・後片付け・文書を main に入れるときに使う。検査の基点 (最後の全体検査) の更新、落ちたときの直し方、台帳の閉じ方も含む。実装の依頼は os32-delegate、設計の往復は os32-design-rally。
---

# os32-land — 段の取り込み・CI・push

規則の正典は [ROLES §0](../../../docs/tasks/agents/ROLES.md) (検査の段、全体検査は節目、検査中も main を編集してよい)。
ここはその手順を 1 本にしたもの。

> 候補を push する前に [ビルド §8-6](../../../docs/08_build.md#候補の-push-前の照合) に従い、確定 SHA の構成別入力を全件照合する。文書だけ・載せ直しも対象。失敗時は push しない。

> **作り直し票の取り込み**は `wt/int-*` の候補 SHA を push し、`restructure-build` の同じ run の最新 attempt の plan で選んだジョブと検査の集計（変異込み）の成功で VERIFIED を確認する。起動受入を照合した媒体の状態は ACCEPTED。`python3 -B tools/ci/land_gate.py <SHA> --evidence <JSON>` に候補の sha・run_id・attempt・boots を渡す。boots は計画で選んだ機種の今回の媒体・sha256・artifact_id・到達点・ログ。文書だけなら文書検査の VERIFIED を確認し、`"boots": []` を渡す。再生成の一致は登録の build_identity が確かめる。[CI 設計 §4・§8](../../../docs/design/tools/ci/ci_v2.md)

U65: 毎回は FD・HDD の ver、hsync、selftest、boot.log と PowerMac の起動を確認する。PC-98 の最小一式 B1・B2・C1〜C11・S1・G1・M1 は pc98emu の週次で回す。

候補で `--gate weekly` の検査 (PowerMac のインストール・UDP を使う物など) を確かめる時は、CI に出すのと並べて pc98emu に頼む (U62、ROLES §0「週次専用の登録検査は pc98emu の仕事」)。PM の手元では回さない。

次は P4 の実測例。毎回、候補の実測値と読めるログ・媒体のパスに置き換える。PC-98 配布の HDD 起動の reached には selftest の成功数と失敗数 0 を記録する。land_gate.py は HDD 起動の boots に整数の `selftest_fail` があり、値が 0 であることを確かめる (U27・U30)。

```json
{
  "sha": "e720b21893c7fa36ad880b0b089e8cf6b2fb87fc",
  "run_id": 45763181756,
  "attempt": 1,
  "boots": [
    {
      "machine": "pc98",
      "filename": "os32_boot.d88",
      "sha256": "dde7f849697e04e92fdbf4e5cf6dc1526dc95a911efb17276be671ef002459a5",
      "run_id": 45763181756,
      "attempt": 1,
      "artifact_id": 15090358736,
      "sha": "e720b21893c7fa36ad880b0b089e8cf6b2fb87fc",
      "log": "/home/hight/os32-tmp/run/restructure/p4-3-boot-pc98/req61-report.txt",
      "media": "/home/hight/os32-tmp/run/restructure/p4-3-boot-pc98/art/os32_boot.d88",
      "result": "success",
      "selftest_fail": 0,
      "reached": "SERVICES_READY public=1, selftest 1143/0 (pc98emu req61)"
    },
    {
      "machine": "powermac",
      "image": "core",
      "filename": "boot.iso",
      "sha256": "0d2181bd4d7ef0cf779aa7e3f74333688e4777b3c886122ad6e6df7139950017",
      "run_id": 45763181756,
      "attempt": 1,
      "artifact_id": 15091051344,
      "sha": "e720b21893c7fa36ad880b0b089e8cf6b2fb87fc",
      "log": "/home/hight/os32-tmp/run/restructure/p4-3-boot-ppc/core-ci.log",
      "media": "/home/hight/os32-tmp/run/restructure/p4-3-boot-ppc/art/boot.iso",
      "result": "success",
      "reached": "KBOOT READY stage=pre-user"
    }
  ]
}
```

起動 FD だけを作った候補では、boots の PC-98 の要素を次の形で記録する（架空の値）。`ver` の表示を転記し、同じ候補の PowerMac core の記録も添える。

```json
{
  "machine": "pc98",
  "boot_kind": "fd",
  "filename": "os32_boot.d88",
  "sha": "0123456789abcdef0123456789abcdef01234567",
  "run_id": 123,
  "attempt": 1,
  "artifact_id": 456,
  "sha256": "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
  "log": "/path/to/ver.log",
  "media": "/path/to/os32_boot.d88",
  "result": "success",
  "reached": "ver",
  "ver_commit": "0123456",
  "ver_image_crc": "1234abcd",
  "ver_loader": "FD"
}
```

## 1. 取り込む前

- **検査体制と文書の変更は、実装より先に main へ入れる** (ユーザー 2026-12-02「検査体制とドキュメントの変更は実装より先にマージするようにしてください。」、DECISIONS U56)。CI・登録・検査の道具・文書の枝 (wt/docs など) が溜まっていたら、実装の候補を作る前にそれだけの候補で取り込む。実装の候補はその後の main から作る (実装の候補に文書の枝を混ぜない)。
- レビューが「取り込み可」か。要修正なら直してから (軽い指摘は PM が直すか、次の段の依頼に書いて設計票の末尾に「送り項目」として残す)。
- 作業木に未コミットが無いか (`git -C ~/wt/os32-v3/<名> status --short`)。PM が直したら作業木でコミットしてから候補を作る。
- 直しのログは**最後の変更より後**のものだけ合格に数える。PM が直したら、その直しに当たる試験を自分で回す
  (`python3 -B -m tests.infra.ci run --check <id>`、足した・触った検査は `--mutate` 付き)。

## 2. 候補の組み立て

移行後は PM が最新の origin/main の完全 SHA を基点に、清潔な detached HEAD の候補作業木を用意する。両クロス環境を設定し、候補ルート、基点の完全 SHA、適用順の `段名=完全SHA`（親が一つのコミットごとに一つ）を渡す。

```bash
~/os32-tmp/bin/build_candidate.py "$candidate" "$base" "A=$sha_a" "B=$sha_b"
```

道具は各親との差分から `tests/registry.config_sources.toml` だけを除き、順に `git apply --3way --index` する。

- 衝突が `tests/registry.toml` だけで、全ての塊で diff3 の基点が空、両側が同じ位置に行を追加しただけなら、道具が候補側、適用する段の順に両方を残す。TOML を解析し、id の重複がないことを確認して続ける。`python3 -B -m tests.infra.ci lint` は全段の適用後に生成表を再生成し、候補を確定して全件照合に成功してから実行する。条件外の衝突や検査の失敗では停止する。
- 衝突などで停止したら、候補専用の detached HEAD の作業木で破棄する変更と未追跡ファイルを確認し、`git reset --hard <基点>`、`git clean -fd` の順で戻す。
- 衝突した段の枝を前の段の先端（最初の段なら基点）に載せ直して衝突を解く。生成表は後で再生成するのでどちらを採ってもよい。解決後の完全 SHA で段の列を更新し、同じ基点から全段をやり直す。

全段の登録・補足・製品の追加削除を索引で確認し、全生成 1 回の差分を確認する（各回 `yes`）。PM は段・内容・実装者・レビュー結果と Co-Authored-By、Claude-Session を記してコミットする。文書だけでも全件照合・lint・plan が成功した末尾の `<SHA> OK` の SHA だけを §3 で使う。

## 3. 検査

GitHub の CI (ユーザー決定 2026-11-05、メインストリームを含む)。

| 何を入れたか | 検査 |
|---|---|
| 文書だけ | push 前に対象の登録検査を ID で回す。取り込みには候補の VERIFIED と空の boots を使う。 |
| すべての取り込み | 候補 SHA を `wt/int-*` に push し、計画で媒体を作る各機種の今回の起動記録を揃えて `python3 -B tools/ci/land_gate.py <SHA> --evidence <JSON>` の成功を確かめる。 |

- 待ちには上限を付ける。取り込み直しは PARALLEL_BRANCHES §3 の G と M の手順に従う。
- 並列の枝が先に main に入ったら、新しい基点から §2 の全段を組み直して同じ枝に push し、CI を通し直す。
- PM は候補作業木で `git push -f origin <SHA>:refs/heads/wt/int-<日付><記号>` を実行する。
- **候補の枝は流れごとに同じ名前を使い続ける** ([PARALLEL_BRANCHES](../../../docs/tasks/agents/PARALLEL_BRANCHES.md) §1 の 0、ユーザー指示 2026-11-28): 載せ直し・回し直しは同じ枝に force-push し、`wt/int-<日付><記号>` の記号を増やさない。コードの候補の受入中は文書だけを main に入れず、`wt/docs` に溜める。候補の取り込み後、次の候補を作る前にまとめて入れる (§1、U56)。揃った候補は続けて入れ、基点のずれによる回し直しを減らす。

## 3-1. ゲストの受入と実機は CI の成果物から

push と同時に pc98emu で対象の週次専用行を開始し、配布物が取れ次第、起動とゲスト項目を始める。CI 完了後に同じ run の最新 attempt の VERIFIED (計画のジョブと collect の成功) を確認し、受入の記録を揃えて land_gate を回す。CI 失敗時は受入結果を破棄して候補を組み直す。

PC-98 と計画の PowerMac 像 (`ppc-<image>-<SHA>-a<attempt>`) はそれぞれ `gh run download <run> -n <配布物名>` で取得する。別の attempt の記録は使わない。対象機種ごとに媒体・sha256・artifact_id・到達点・ログを記録する。

## 4. 落ちたとき

1. 失敗したジョブのログと集計結果から検査 ID・構成・失敗理由を読む。
2. 段の作業木で直し、`python3 -B -m tests.infra.ci run --check <id>` で確かめる。変異の失敗なら `--mutate` を付ける。
3. 修正コミットを含めて §2 から組み直した候補を push し、§3 の証拠を取り直す。
4. CI でだけ落ちて手元で再現しないときは、substream (Ubuntu 24.04・gcc 13・qemu 8.2、GitHub の runner と同じ) で再現する (`ssh substream`、2026-11-05 の gcc 13 の件)。

今までに踏んだもの:
- 状態行が語彙の外 (`docs/POLICY_DEV.md` §8 の表: 計画 / 設計中 / 実装中 / 受入待ち / 受入完了・実機確認待ち / 受入完了 / 撤回 / 完了記録 / 草案 / 現行。「計画中」「実装完了」は語彙の外)。
- gshell を rustc で直に組む fixture が、build.rs の作る OUT_DIR のファイルを知らない (`test_gui_desc.py` の build_fixture に足す)。
- `tests/registry.toml` の `sources`に入力が無く、変更しても試験が選ばれない。
- 作業木の `assets/fonts` に IPAex が無い (同意済みの main から写す、gitignore)。
- CI だけ落ちる: CI は 32bit の試験を native で走らせる (手元は qemu)。`HOST32_RUNNERS="native qemu"` で再現する。
- 自分が書いていない変更がコミットに紛れる: 作業木はほかのエージェントも書ける。`git add -A` の前に `git status --short` を読み、覚えの無いファイルは外して出所を確かめる (2026-11-17、`userland/diag/hw/tri_burst.hwb` の 18 行が紛れて検査が落ちた)。
- CI が起動しないときは、候補の枝名と push した SHA を確かめる。
- main への push では、同じ SHA・基点の `wt/int-*` の最新 attempt で計画と集計の成功を確認できれば、plan に候補の run ID を記録して残りを省く。`tools/ci_fetch.sh --sha <SHA>` はその候補から VERIFIED の媒体を取る。確認できなければ通常どおり実行する。
- 省いた main の run はキャッシュを保存しない。キャッシュのキーの入力 (apt の一覧・クロスの版・フォント) を変えた候補を取り込んだ後は `cache-warm --ref main` を回す。

- CI の待ち: `gh run watch` を何本も裏で回さない (3 秒ごとに問い合わせて、API の上限 1 時間 5,000 回を使い切る)。`gh run list` を数分おきに 1 回。
- 揺れる試験: 全部のジョブを回し直して (`gh run rerun <id>`) 通したら、検査の名前・落ち方・日付を `docs/tasks/DEFERRED_TESTS.md` に行で残す。同じ検査の 2 回目が出たら、直すまで行を閉じない (回し直しで通す運用を常態にしない)。

## 5. main への取り込みと CI

```bash
(cd "$candidate" && git fetch origin main &&
 test "$(git rev-parse HEAD)" = "$sha" &&
 git merge-base --is-ancestor origin/main "$sha" &&
 python3 -B tools/ci/land_gate.py "$sha" --evidence "$evidence") &&
test "$(git -C "$main_tree" branch --show-current)" = main &&
test "$(git -C "$main_tree" rev-parse HEAD)" = "$(git -C "$candidate" rev-parse origin/main)" &&
git -C "$main_tree" merge --ff-only "$sha" &&
git -C "$main_tree" push origin main
```

- main の早送りと push が成功したら、取り込んだ段ごとに `git worktree remove ~/wt/os32-v3/<名>` で作業木を外し、`git branch -D wt/<名>` で枝を削除する。
- `candidate` は清潔な候補作業木、`evidence` は絶対パス。本線からの取得は `--candidate-tree "$candidate"` と `--evidence "$evidence"` を指定する。初回取り込み前は候補版 ci_fetch.sh を本線から呼ぶ。基点が進んだら新基点の候補 push と起動証拠を取り直す。
- 変更した動作ごとに当該パスの関係行と expect を確かめる。該当行がなければ同じ候補 SHA の利用入口・構成・期待・結果・ログを記録する。比較器と PowerMac HAL の指定実行は [CI 設計 §10](../../../docs/design/tools/ci/ci_v2.md#10-変更の所属による選択u29) に従う。
- 取り消された attempt は成功に数えない。
- main の restructure-build が赤なら最優先で直す。
- 実機に入れる SHA は VERIFIED 以上のものを選ぶ (os32-realhw-update)。

## 6. 記録

- 票の状態行に段の着地と受入の証拠の所在。延ばした試験は `docs/tasks/DEFERRED_TESTS.md` に 1 行。
- 台帳の行を閉じるとき: 証拠 (RESULT.md) を確かめ、閉鎖台帳 (アーカイブ: `docs/archive/v3/DEFERRED_CLOSED.md`) の末尾へ
  `| ID | 中身 | 日付 | 証拠の所在 — 何で閉じたか |` を足し、現行の台帳から行を消して状態行を更新。
- 節目では HANDOVER の次の一手と判断待ちだけを 15 行以内で上書きする。現在地は `.claude/hooks/after_compact.sh` が git から表示する。

取り込み前に最新 attempt の plan.json で main の基点、対象の媒体・検査、対象外の理由を確認する。plan が欠けた run は取り込めない。
