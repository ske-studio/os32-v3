# PM の環境と道具の決まり

> 状態: **現行 (2026-11-29)** — 本線の PM の手元の環境・道具の使い方・手順の罠。2026-11-29 にユーザーの指示「ドキュメントに書いてメモリの負担を取って」で、PM の memory から移した。方針・承認・設計の前提はここに置かず、[ROLES](ROLES.md) §0・§6 と [POLICY_DEV](../../POLICY_DEV.md) §10 に置く。

## 1. 返答

- ユーザーへの返答 (途中経過・報告・質問の文、表や一行の知らせも) は必ず日本語。英語の識別子・コマンド・パスはそのまま。長い作業の中で英語に滑る事が続いた (2026-11-27〜28、ユーザーが何度も「日本語で」)。送る前に本文が日本語かを見る。
- **ユーザーへファイルを送らない** (SendUserFile を使わない。ユーザー 2026-12-27「送らないでいいし今後も送らないで。gitからダウンロードすればいいだけでしょう？」)。像は CI の run の番号・配布物の名前・sha256 を、文書はリポジトリのパスを伝える。CD-R を焼くのはこの PC でなく実機のノート。

## 2. 置き場と環境

| 物 | 所在・使い方 |
|---|---|
| リポジトリ | 現行は os32-v3 (`/home/hight/os32-v3`、github.com/ske-studio/os32-v3、2026-09-30 に v2.1 から新しい履歴で fork)。`/home/hight/os32` は v2.1 の戻り先で新機能は入れない ([VERSIONS](../../decisions/VERSIONS.md) §2) |
| codex の service tier | `fast` (ユーザー 2026-12-05「クレジットを足すがfastで動かす。」)。`~/os32-tmp/run/codex_tier` に tier と期限を置く。上限に当たったら止まった段を回し直す前にユーザーに聞く。 |
| 作業の置き場の片付け | 2026-12-05 に並列 4 本の ccache・ビルドの写し・検査の一時ファイルで `~/os32-tmp/run` が埋まり、ディスクが尽きて止まった (ユーザーが整理)。2026-12-25 には消し残しが 160 GB を超え、仮想ディスクに書けなくなる障害の後に整理した。`pm_take.sh` が受け取りの時に依頼の `tmp*` を消し (残す時は `KEEP_TMP=1`)、`push_candidate.sh` が push の後に候補の `tmp*` を消す。取り込んだ段の `art/` は PM が消す (像は GitHub から取り直せる)。大きく消す時は 20 GB ほどずつにし、間に `disk_watch.sh` で測る。 |
| 仮想ディスクの見張り (2026-12-25) | `~/os32-tmp/bin/disk_watch.sh` を `pm_status.sh` が呼ぶ。NTFS の管理表 (上限 262,144) が 65,536 で報告、98,304 で作り直しの日を相談、131,072 で作り直す。I/O エラーが出たら、書くのを止めて読むだけで状態を取り、ユーザーに知らせる。空きを作るための削除はしない。スパースは使わない。日次の控えは取らない (ユーザー 2026-12-25「控えは要らない」)。 |
| ビルドは木ごとに 1 つ (U134、2026-12-25) | `make` は `~/os32-tmp/bin/omake` で回す。枠は 2 つで、作業木 `a` はコア 0〜3、`b` はコア 4〜7 に `taskset` で固定する (`cargo` と `nproc` も 4 と見る)。`-j` の指定は 4 に置き換わる。同じ木の別の依頼のビルドは待ち、a と b は同時に走る。main など木の外で呼ぶと、空いた枠を使う。枠は `codex_run.sh` が `OMAKE_SLOT` で渡すので、検査の写しの中のビルドも同じ枠に入る。鍵は make の間だけ取る: `codex_run.sh` は `~/os32-tmp/bin/make-lock` (make → omake) を PATH の先頭に置き、検査 (`tests.infra.ci run`) の中の make も 1 回ずつ鍵を取る。検査をまとめて回す命令を omake で包まない。入れ子の omake は鍵を取り直さず、鍵の fd は子に渡さない。`codex_run.sh` は a・b 以外の作業木と、依頼が走っている木への 2 つ目の依頼を断る |
| cargo の依存 (2026-12-13) | `codex_run.sh` は `CARGO_HOME=~/os32-tmp/cargo-home` (`~/.cargo/registry` を写した物、書き込める) と `CARGO_NET_OFFLINE=true` を渡す (案 A2、ユーザー承認 2026-12-13)。通信なしで依存を取りに行く失敗 (kapi_sync の名前解決の待ち 230 秒×2) を防ぐ。依存を足した時は `rsync -a ~/.cargo/registry ~/os32-tmp/cargo-home/` で写し直す |
| 共有の ccache (2026-12-12) | 実装者・レビュー・PM のビルドは `CCACHE_DIR=/home/hight/os32-tmp/ccache-shared` (上限 10 GB) を共有する。ビルドは相対パスで `-g` も無いので、作業木が違っても同じソースは当たる (base_dir は build/config.mk で空のまま)。PM は main に取り込んだ後に main で `~/os32-tmp/bin/omake -j4 all` と `~/os32-tmp/bin/omake -j4 ARCH=ppc PLATFORM=powermac all` を回して温める。`codex_run.sh` が `CCACHE_DIR` を渡すので、検査の写しの中のビルド (変異を含む) も同じキャッシュを使う (中身のハッシュで引くので、変異の物が混じっても別の入力には当たらない)。CI (GitHub) では使わない (ユーザー決定 2026-12-12「ツリーを分ける最初の段階でメインの共有キャッシュを参照させたら？」→「OK」) |
| クロスの道具 | `/home/hight/opt/cross` (binutils 2.41・GCC 13.2.0・newlib 4.4、newlib は nano 構成が必須 — 通常構成だと各 .bin が約 3 倍で FD に収まらない)。PowerPC は `/home/hight/opt/cross-ppc` (powerpc-elf、GCC 13.2.0、tools/ppc/build_cross.sh)。ビルドは PATH に `$HOME/opt/cross/bin` と `$HOME/.cargo/bin` |
| `.env` | 本体にだけある (中身は出力しない [D3])。作業木には無いので `CROSS_DIR ?= /usr/local/cross` が効いて試験が落ちる — 作業木では `CROSS_DIR=/home/hight/opt/cross` を明示し、依頼文にも書く。codex の sandbox では 32 bit の native が SIGSYS で動かないので native は PM が回す |
| NHD の sudo | `/etc/sudoers.d/os32-nhd` (mount・umount・losetup・e2fsck・mkfs・cp・mkdir・rm を NOPASSWD、nhd_deploy.py 用) |
| 手元 NP21/W への配備 | 作業木では配備先が `/tmp/np21w` になるため、`export NP21W_DIR=/mnt/c/Users/hight/Documents/np21w` で実際の置き場を指定する。 |
| 200 MB の NHD | deploy-kernel の sync-from-hostdrv は HDI・ROM・zold まで写して容量を超える。NP21/W を止め、`tools/nhd_deploy.py` の `pull` → `sync` → `deploy` で系のファイルだけを配備する。 |
| zsnes の保持 | prune を呼ぶ make の配備には `NO_PRUNE=1` を渡し、ゲストの `/usr/bin` にある zsnes を残す。 |
| Windows の Python | `C:\WATCOM\.venv\Scripts\python.exe` (uv、pillow・pyserial)。WSL のパスは `wslpath -w` で渡す |
| WSL のネットワーク | NAT (2026-10-16、WSL 3 の mirrored は不具合とユーザー判断)。WSL から Windows の 127.0.0.1 は直接届かないので、NP21/W へは `tools/np21w_mcp/np21w_client.py` (直接 → 失敗なら `/mnt/c/Windows/System32/curl.exe`) を通す。新しい道具も urllib を直接使わない。`.wslconfig` は PC 全体の設定なのでユーザーの指示なしに変えない |
| NP21/W の ai-debug フォーク | `/home/hight/np21w-src` が正 (説明は同じ所の `docs/`)。`make build` で Windows の MSBuild まで、`make deploy` で exe を更新。Windows 側のミラーは編集しない。ソースは CP932・CRLF (新しいファイルは ASCII だけ) |
| 定期の確認 (§6) | `~/os32-tmp/bin/pm_status.sh` で依頼・CI・pc98emu の状況と `~/os32-tmp/run/PM_PENDING.md` の箇条書き (`- ` で始まる行) の数を集める。 |
| 終わった依頼の受け取り | PM が `~/os32-tmp/bin/pm_take.sh <名> [作業木の名]` を実行する。作業木 (a か b) は既定で依頼を出した木。`run/<名>/impl.log` の末尾が `rc=` で始まると最後の報告を表示する。作業木に変更があれば状態別の件数と差分の規模を表示し、`run/<名>/COMMIT_MSG.txt` (無ければ作業木名の run のもの) に帰属の 2 行を加えた文で `git add -A` と commit を行う。作業木が無いか変更が無ければ commit を省く。最後に `~/os32-tmp/run/<名>/.taken` を置く。 |
| 古い host agent のサービス | WSL に `/opt/os32/tools/host_agent.py` の常駐 (11-14 の版) が 8026 を先に取る事がある。LAN の試験の前にどちらがつながったかを log で確かめ、リポジトリの agent を使う時は先に待ち受けさせてから NP21/W を起こす。サービスの入れ替えは sudo が要るのでユーザーに頼む |
| ローカル LLM の操作役 | `tools/emu_agent/` (FLM の 127.0.0.1:52625、`gemma4-it:e4b`)。未ロードのモデル名を投げると自動ダウンロードが始まる、`qwen3.5:9b` は文字化け、無応答は flm が落ちている。合否はモデルの自己申告でなく `steps.jsonl` の obs と `obs_failures` で PM が見る |
| Claude Code の機械の関門 (`.claude/`) | フック: `protect_generated.sh` (KAPI 生成物の手編集を拒否 [ABI])・`guard_d1.sh` (NP21/W が動いている間の `make deploy-kernel`/`deploy-boot`/`nhd-*` を拒否 [D1]、`tasklist.exe` で見る)・`lint_constraints.py` (書いた C に [C2] の libc 文字列関数・[HW1] の EGC/GRCG ポート直叩きがあれば指摘、止めない)・`after_compact.sh` (開始・再開・圧縮の時に主の checkout を最新の main へ早送りし、変わった規則と PM の要点を出す、U90)。エージェント: `reviewer` (Opus)・`constraints-scan` (Haiku の制約の前段、判定の権限なし、レビュー依頼の添付用)。スキル `os32-touched-checks` が差分から「触った検査」を `tests/support/impact.py` で引く (2026-12-09) |
| ハードの資料 | `/mnt/c/WATCOM/docs/` (PC9800Bible の章、UNDOCUMENTED の `undocumented/io_*.md`)。手元はミラー `docs/hw/` (`tools/sync_hwdocs.sh`、著作物なのでコミットしない)。Bible と食い違えば UNDOCUMENTED を先に見るが、ソフトの 86 の 0Eh のように BSD の実装と照らして決める所もある |

## 3. 実機 (Ra266) の道具

- 正典は [RA266](../../decisions/realhw/RA266.md) (基準構成 §1-1 — 2026-10-15 のスナップショット、ユーザー指示「しばらくカードの差し替えが無いのでこの構成でスナップショット」。結果が基準と違えば、先にユーザーへ構成を変えたかを確かめる) と、スキル os32-realhw-update。
- ホストは Ubuntu のノート (つけっぱなし、ユーザー 2026-11-14)。Remote Control のセッション名は変わるので `ListAgents` で確かめてから頼む。シリアルは `/dev/ttyUSB0` (FTDI)、`tools/rshell_serial.py` (9600 8N1・クロス、`--fast 115200`、最初に `sync`)。
- **実機に置くユーザーのデータ (ゲーム・動画・セーブ) は、USB メモリか `/home/user` に置く。** `/` の直下には置かない (ユーザー 2027-01-02)。
- 画面はノートのカメラ (`http://hight-pc-vj24lfwz1srg:8080/api/frames` → `/frames/<名前>`)。ユーザー決定 (2026-10-31)「崩れがわかったり写った写ってないが分かれば十分」— 画面確認の要る受入は PM がカメラで判定してよい ([RA266](../../decisions/realhw/RA266.md) §3-1)。ノートに残った証拠 (写真・ログ) は ssh で取らず、ノートの報告で判定する (U76、スキル os32-realhw-check)。
- 観測のページの音は、ノートの録音の装置の権限が要る (2026-11-29: 遠隔のログインだけだと `/dev/snd` の ACL が付かず無音。`sudo setfacl -m u:hight:rw /dev/snd/*` で一時に、恒久は `usermod -aG audio hight` と再起動 — どちらもユーザーの操作)。

## 4. codex の実装者・レビュアーの出し方の罠 (PM が踏んだ物)

正典の手順はスキル [os32-delegate](../../../.claude/skills/os32-delegate/SKILL.md) §2-1 (起動は `~/os32-tmp/bin/codex_run.sh`、見張りは `~/os32-tmp/bin/watch_any.sh` を裏で、PM_BRIEF §8)。

- **モデルは正式な ID** (表は [ROLES](ROLES.md) §2、確かめ方は `codex debug models`)。略称は rc=1。`resume` も `-m` を付ける (ユーザー指摘 2026-11-18)。
- **見張りは watch_any.sh** (名前の一覧なし、2026-12-16 承認): 終わった段 (impl.log の最後が `rc=`) を知らせて終わる。知らせが来たら中身を見て、まだ走る段があれば張り直す。**途中も見る** (ユーザー指示 2026-11-04): 伸びない段は定期の確認 (`pm_status.sh` の「N 分更新なし」) で見つけ、`~/os32-tmp/bin/progress.sh <段>` で差分の量とログの最後を見て、ずれていれば止めて出し直す。
- **nohup で切り離した codex は終わっても知らせが来ない** (2026-11-04 に 2 時間半気づかなかった) — 必ず codex_run.sh と watch_any.sh を使う。ログの `rc=` を grep する待ちは、試験の出力の `rc=0` と取り違える。
- **`--add-dir` は書き込みも許す** (2026-11-04、照らすために渡した別の段の作業木が書き換えられた)。渡すのは書いてよい場所 (自分の run の置き場) だけ。読ませるだけなら merge するか `git show <枝>:<パス>` で読めと書く。メーカー資料のミラーも渡さない (読むだけなら渡さなくても読める)。
- **codex の sandbox は api.github.com に届かない** — CI の実測など GitHub の run・artifacts を読む段は、PM が `gh` で取って run の置き場に置き、依頼に「gh は叩かない、このデータを使う」と書く。
- **merge と codex の起動を同じ Bash で続けない** (2026-11-20 に 2 回、衝突したままの作業木で起動した)。merge は単独で回し、`git diff --name-only --diff-filter=U` が空・`git status --short` が 0 行を確かめてから、別の Bash で起動する。
- **codex の段が走っているかは `--add-dir <run の置き場> ` で数える** (2026-11-29): 依頼のファイルを別の段の置き場に置いた時 (レビューの段 `<段>-rev` に `<段>/PACK-rev.md` を渡すなど)、`ps | grep "codex exec.*run/<段>/"` は 0 を返し、走っているレビューを「途中で終わった」と取り違えて二重に起動した (2 本が同じ報告に書く)。数えるのは `ps -eo args | grep -c "[c]odex exec.*--add-dir /home/hight/os32-tmp/run/<段> "`、終わったかは impl.log の最後の `rc=` で見る。
- **文書を足したら docs_* の登録の検査を全部回す** (2026-11-29): docs_status と docs_links だけを回して設計を 3 本足し、候補の CI で docs_navigation (辿れない文書) と docs_source_refs (源の行番号の参照) が落ちた。回すのは `python3 -B -m tests.infra.ci run --check <id>` を registry の `docs_*` の全部。
- **コミットの対象を絞りすぎない** (2026-11-29、`tools/` を外して生成の元の定義 1 行が候補から漏れた)。`git add` の前に `git status --short` の全部を読み、覚えの無い物は外して出所を確かめ、要る物は残さず入れる。

## 5. シェル・CI の待ちの罠

- **プロセスを止めるのと起動するのを同じ Bash の呼び出しに入れない** — `pgrep -f`・`ps | grep` の型が自分のコマンド行に一致して自分が止まる (exit 144、2026-10-31〜11-01 に 3 回)。止める時は PID を見てから別の呼び出しで `kill`。待ちに `until [ "$(pgrep -fc …)" = 0 ]` を書くと待ちの bash 自身に一致して永久に回る。コミットを待ちの仕掛けに任せず PM が手で行う。
- **CI の待ちはスキル [os32-ci-read](../../../.claude/skills/os32-ci-read/SKILL.md) の「候補の run を待つ」の手順で** (2026-12-08、ユーザー「待ち方はスキル化されてませんか？」): 自前のループを書かない。手元に jq が無く、`| jq` の待ちは何も返さないまま空回りした。絞り込みは `gh … --jq` を使う。
- **`gh run list --commit SHA` は run があっても空を返す事がある** (2026-11-19〜20、待ちが 18 時間回っていた)。SHA は `--json headSha --jq` で絞る (手元に jq は無い)。待ちの形は os32-ci-read の 1 本 (`gh run watch` を何本も回さない、API の上限)。毎時 `ps` で古い待ちが残っていないかを見る。
- NP21/W のキーの注入は、窓を前に出さないと届かない事がある。`/api/key` は `hold=250` 程度。

## 6. PM の定期の確認 (30 分ごと)

ユーザー決定 2026-12-16「最初の処理を機械的に処理することを考えて」。次の 1〜2 は §2 の `pm_status.sh` で集める。毎回の順はスキル os32-pm-tick。

1. 直近 12 時間に更新された依頼の `impl.log` で起動 (`model:` 行)、更新からの分数、末尾の `rc=` を見る。終了済みは未処理のものだけを並べ、終了記録が無ければ `codex_run.sh` のプロセスの有無を見る。
2. CI の直近 8 件から `main` と `wt/int-*` の run を最大 5 件見る。
3. pc98emu の受入の進みは、pc98emu が節目ごとに送る SendMessage で見る。最後の知らせから時間が空いていれば pc98emu に聞く (ssh で progress.txt を読まない、U83)。
4. `ListAgents` で別の機械のセッション (pc98emu・実機ノート・os32powerpc) の状態を見る。向こうで承認待ちなら、その場でユーザーに知らせる (道具からは呼べないので PM の手順)。
5. 実装枠 (作業木 a・b) を `pm_status.sh` の「実装枠」で見る。空いていて、`~/os32-tmp/run/QUEUE.md` に条件が揃った仕事があれば上から出す。触るファイルが重なる物は並べず、ユーザーの「始めて」が要る物は出さない。2 時間以上空いた枠は理由を書く (U178)。

終わった依頼は §2 の `pm_take.sh` で受け取る。レビューに出すか、どの段を候補に組むか、受入の合否、取り込みは PM が判断する。

### 時刻で回す仕事は 5 種類 (U178・U179・U213)

| 種類 | 中身 | 起動 |
|---|---|---|
| 30 分ごと | 上の 1〜5 (進みと実装枠) | PM のセッションの定期実行 |
| 4 時間ごと | 「まだ無い」コードの調査 (`stub_report.sh`)、前の回の後に変わった所の文書の整合の確認、控えの整理 (PM_PENDING は 100 行以内。済んだ行は `~/os32-tmp/archive/pm/` へ移す) | PM のセッションの定期実行 |
| 1 日 1 回 (午前) | 各セッション (os32powerpc・実機ノート・pc98emu) と文書のすり合わせ。前の回から変わった決まり・手順のうち相手に関係する物を送り、手元の控えとの食い違い・文書どおりにできなかった手順・文書に無い事実を返してもらう。main の文書と実物に照らして古い方を直し、決められない物はユーザーに聞く。実機・エミュレータの操作は頼まない | PM のセッションの定期実行 |
| 週 1 回 (月曜の朝) | 読む量を減らす文書の整理。直近 7 日の記録から、文書と節ごとに「読んだ依頼の数・読まれた量」を機械で数えて選ぶ。畳むのは、減らせる割合が 20% 以上で、減る量が週 30 万字以上の物だけ、1 回 2 本まで。届かない物は、冒頭の案内と小見出しだけを足す (本文は変えない)。終わった仕事の文書は、sol がアーカイブへ移してよいか (未実施の受入が残っていないか) を判定する。fable が裏打ちし、書き換えは fable の中の Sonnet、差分は別のモデル (Opus) が読む。該当が無ければ何もしない | PM のセッションの定期実行 |
| 日・週ごと | 週次専用の検査と変異の全件 | ユーザーの指示があるまで休み。触った分は候補ごとに 1 回回す |

4 時間ごとの仕事は、調べて報告するのは sol (読むだけ)、直すのは PM が振り分けるサブエージェント。機械的に直せる物は Sonnet、判断が要る物 (設計の畳み直し・アーカイブの要約など) は Opus。差分は PM が見て次の候補に入れる。

定期実行はセッションが終わると消え、30 日で切れる。新しいセッションでは張り直す。
