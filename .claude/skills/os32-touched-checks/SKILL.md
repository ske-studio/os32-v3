---
name: os32-touched-checks
description: 変更したパスから回すべき登録検査の id を出す (CI と同じ tests/support/impact.py の選択を手元で引く)。実装者が完了前に「触った検査」を決める時、依頼文に回す検査を書く時、PM が取り込み前に選択の規模を見積もる時に使う。読むだけで検査は走らせない。
---

# os32-touched-checks — 触った検査を引く

[ROLES §0「検査」](../../../docs/tasks/agents/ROLES.md) の「対象の登録検査を `python3 -B -m tests.infra.ci run --check <id> [--check <id> ...]` で回す」の対象を、手で `tests/registry.toml` を探さずに決める。

```bash
python3 -B .claude/skills/os32-touched-checks/touched_checks.py            # merge-base(origin/main) からの差分 + 未追跡
python3 -B .claude/skills/os32-touched-checks/touched_checks.py <パス ...>  # パスを名指し
python3 -B .claude/skills/os32-touched-checks/touched_checks.py --base <REV> --all
python3 -B .claude/skills/os32-touched-checks/touched_checks.py --base <REV> --weekly-rows   # main に入れた後にまとめて pc98emu に渡す週次専用の行 (<REV> は前に回した版、ROLES §4-2)
```

## 出力の読み方
- **■ 直接**: 検査の `sources`・本体 (`tests/<subsystem>/<id>.py`)・変異の `replace` がそのパスを名指しし、ci_v2 §10 の分類による選択に残る物 (`direct_checks`)。通常の回で実行できる構成がある検査を 1 行の命令にまとめる。足した・触った検査は `--mutate` も付ける (os32-delegate)。
- **■ KAPI の生成物だけが理由**: `sdk/gen_kapi.py` が書くファイルに触れた事だけで選ばれた検査。実装者は回さない。CI に任せる (DECISIONS U185)。
- **■ 組み立ての入口だけが理由**: `build/**`・`*.mk`・`Makefile`・`userland/deploy.yaml` に触れた事だけで選ばれた検査。手元で回さず CI に任せる (DECISIONS U99)。旗・リンク・順の規則を変えた段だけ、関係する物を名指しで回す。旗の変更は道具が見つけて命令を出す (U127。旗を変えても古い部品は組み直されないので、先に make clean)。
- **■ 週次専用** には直接の構成がすべて `weekly_only` の検査を表示する。実装者は回さず PM に報告する。通常と週次の両方がある検査の週次構成も含めて見るには `--weekly-rows` を使う。
- **■ CI の影響選択**: 候補の `restructure-build` が選ぶ全件 (`comparison` → `select_checks`)。候補で `full` のパスに触れると、直接の行と構造の行を選ぶ。媒体の判定は従来どおり。間接の破損は月曜の週次で拾う (U29)。`.claude/` の文書 (`.md`) は文書の扱い (`tests/support/impact.py` の `claude_doc`)。手元で全部は回さず、CI と PM の節目の全体検査に任せる。全件の行は `--all`。
- 直接と週次専用がともに 0 件でカーネル・装置のコードに触っているなら、検査の登録漏れを疑い PM に上げる (os32-test-basis)。

## 注意
- PowerMac のドライバの処理の道を変える時は、`tests/support/ppc_fixture.py` をそのドライバの名前で引く。ソースの文を探して差し込むので、文が変わると週次専用の検査だけが後で落ちる。
- 診断などの共有のヘッダ (`diag_wait.h` など) に関数の呼び出しを足した時は、そのヘッダを取り込む検査の台 (`tests/support/fixtures/`) を `git grep` で引き、台のリンクが通る事を手元で 1 回確かめる。代役が足りないと、週次専用の検査だけが後で落ちる。回す台が週次専用なら `--gate weekly` を付ける。
- 選択の正典は `tests/support/impact.py` と CI。このスクリプトはその関数を呼ぶだけで、規則を持たない。結果が CI と違ったら CI を採り、スクリプトを直す。
- 作業木で回すときは作業木の中で実行する (`git rev-parse --show-toplevel` を根にする): `cd /home/hight/wt/os32-v3/<a か b> && python3 -B .claude/skills/os32-touched-checks/touched_checks.py`。
