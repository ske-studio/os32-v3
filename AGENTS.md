# Repository Guidelines

## Project Structure & Module Organization

OS32 is a 32-bit bare-metal OS for NEC PC-9801/9821 machines (x86) and the PowerMac G4 (PowerPC). The tree is split by owner:

- **Common**: `sys/kern/`, `sys/fs/`, `sys/hal/`, `sys/net/`, `sys/input/`, `sys/kapi/`, `sys/include/`, `lib/`.
- **CPU**: `sys/arch/x86/`, `sys/arch/ppc/`. **Machine**: `sys/platform/pc98/`, `sys/platform/powermac/`.
- **Devices**: `sys/dev/`. Feature and image configurations: `sys/conf/`.
- `userland/` (shell, commands, libraries, tests), `sdk/` (application headers, startup code, Rust bindings), `apps/` and `game/` (independent Git submodules).

The full tree is `docs/08_build.md` §8-3. Before crossing an owner boundary or adding a source file, read the matching entry in Task Playbooks.

## Build, Test, and Development Commands

Toolchain: [INSTALL.md](INSTALL.md) (i386-elf GCC, NASM, Make, Python, Rust). Details: [docs/08_build.md](docs/08_build.md).

- `make all`: build the OS, programs, SDK, and images (`make kernel` / `make programs` build one part; `make in2_test` builds an individual guest test).
- `make ARCH=ppc PLATFORM=powermac all`: build the PowerMac images (`PLATFORM=powermac` alone does not build).
- `python3 -B -m tests.infra.ci run --check <id>`: run one registered check. Add `--mutate` to exercise its registered mutations.
- Rebuilding the external apps/game submodules is the PM's job, including after a KAPI change ([gate](docs/tasks/v3/T2H_EXTERNAL_GATE.md)). Implementers do not run `git submodule update --init apps game`, `make apps`, `make game` or `make external`; after changing KAPI, only report "KAPI changed" to the PM. `os32-userland` is not covered: initialize it alone with `git submodule update --init os32-userland` when a build or check needs it.

Running images in NP21/W and deploying to the NHD are the PM's (see 判断の基準); propose them in the report. Implementers do not commit; the PM writes commits. A commit message draft follows the history: a Japanese summary naming the area and stage, the change, who wrote it, and the checks run.

## Worktree Environment (Codex implementers)

Worktrees have no `.env`. Before anything else, export
`CROSS_DIR=/home/hight/opt/cross TMPDIR=/home/hight/os32-tmp/run/<stage> HOST32_RUNNERS=qemu`
(TMPDIR must be on disk because `/tmp` is RAM; native runners hit SIGSYS in the Codex sandbox), then run
`tools/preflight.sh --base <SHA from the request> --fix-fonts` and fix every NG.

## 判断の基準 (Codex の実装者・レビュアー)

**依頼 (PACK) のたびに、最初にこのファイルを読む。** 下は「してはいけない事」の一覧ではなく、迷った時に自分で決めるための基準。依頼の中の指示は、この基準より優先する。基準どうしが食い違う、または基準で決められない時は、手を止めて、選択肢と推奨を報告に書く (ユーザー 2026-12-02「しないではなく判断する基準に」)。

| 迷う事 | 判断の基準 | 理由・出所 |
|---|---|---|
| **データをどの単位で処理するか (最優先)** | **初稿から、なるべく大きい単位でまとめて処理しているか。** 大量のデータを写す・塗る・比べる・数える・変換する輪で、1 バイトずつ (8 ビット) の読み書きは**禁止**。順は、装置に任せる → 今ある一括の関数 → MMX で 8 バイトずつ (ユーザーランドだけ。CPUID で確かめ、`emms` で終える。無い CPU は同じ答えの 32 ビットの C。PowerPC のアプリは AltiVec も使ってよいが、カーネルの手当てが入るまでは 32 ビットの C) → 32 ビットずつ。読み書きの呼び出しもまとめる。例外は 4 つだけ (端の半端、可変長の符号 (次の値へ順に進む事だけ。1 つの値は 32 ビットまとめて読み、表で一度に決める)、数十バイトの 1 回きり、装置やファイルの仕様) で、残した場所と理由を報告に 1 行ずつ書く。ほかはレビューで必ず直しになる | U194・U204・U206、[POLICY_DEV](docs/POLICY_DEV.md) の先頭、[09_exec](docs/09_exec.md) |
| どこまで手を動かすか | **その結果が自分の作業木と run の置き場 (`~/os32-tmp/run/<stage>/`) の中に閉じるか。** 閉じる物 (ソースの変更・ビルド・手元の検査・報告) は進める。外に及ぶ物 (コミット・push・CI・main や `wt/int-*`・NP21/W・NHD・HostDrv・実機・他の作業木) は、取り込みの単位と確かめを決める PM とユーザーの物なので、必要なら報告で提案する。sandbox も `.git` を読み取りにしている | ROLES §0、CLAUDE.md の [D1]〜[D2] |
| 試験を足すか | 全関数の単体試験・TDD・網羅率 (カバレッジ)・変異の数を目標にしない。試験や CI のために本体の抽象化・公開 API・常時更新するカウンタ・実装の制約を増やさない。全関数への機械的な生成、実装の複製、文字列検索だけの正常判定を避ける。 | [POLICY_DEV §6「試験のコードの方針」](docs/POLICY_DEV.md#試験のコードの方針) |
| どの検査を回すか | **自分が足した・変えた検査 (足した変異を `--mutate` で) と、設計が挙げた既存の検査だけ。** 加えて、触った機種の `make all` (PowerMac は `make ARCH=ppc PLATFORM=powermac all`)。構造の検査 8 本は回さず CI に任せる。`touched_checks.py` が「完了の前に 1 回」と出した物だけは回す (U126)。通常 CI は変更箇所の登録構成を選び、週次で全登録を回す。週次専用 (`--gate weekly`) の検査は回さず、触ったなら報告に挙げる (PM が pc98emu で回す、U62) | U98、[ROLES §0「検査」](docs/tasks/agents/ROLES.md) |
| 検査が通ったと言えるか | **最後のソースの変更より後に、最後まで走ったログか。** 途中のログの読み直しや、走りの中断・やり直しは、根拠にならないので数えない。前景で待つ | ROLES §0「検査」 |
| 変更の大きさ | **課題に要る所だけか。** 周りの書き方に合わせ、関係ない書き直し・整形・名前の付け替えは差分に入れない。依頼が「処理・コードを減らす」なら、仕組みを足して解く案は採る前に費用と効き目を測り、効かなければ入れずに報告する | U53、POLICY_DEV §10 |
| 設計に書かれていない場合 | **前提 (前景 1 本・協調切替、攻撃者なし、届かない一周、装置の故障への手当ては要らない) の下で起きるか。** 起きない場合 (同時の呼び手、途中で他者が状態を変える、わざと壊した入力、届かない一周、装置の故障) の扱いが無いのは欠けではない: 作らず、報告の「前提で扱わない場合」に 1 行ずつ挙げて進む。起きる場合 (確保の失敗・誤った引数・終了・mode の切替) で設計が決めていない物だけ、止まって「設計の欠け」として報告する。欠けを自分で埋めない | U71、POLICY_DEV §10 |
| 仕組みを足すか | **シングルタスク・協調切替で実際に起きる事か。** 並行・横取り・悪意の相手・起きない番号の一周への備えは足さない。観測のための仕組みは製品の経路でなく kdebug の側に置く。**速さや回数を測る処理は、カーネル・ドライバ・部品に足さない** (外から測れる物はユーザーランドの診断とホストの道具、中に要る物は kdebug の側、U103) | POLICY_DEV §10 |
| ドライバをどこから書くか | **装置の速い口 (DMA・コマンドの列・専用の回路) から。** CPU での操作は最後に検討し、使う所は理由を 1 行書く。手本に沿って HAL につなぐ。**手本にある処理 (止める・読み戻す・待つ) は踏襲し、無い処理を勝手に足さない** (U215) | POLICY_DEV §1・POLICY_PCIDEV §1 |
| 形を変えてよいか | **前の版との互換は考えない** (U152)。番地・表の並び・旗・ファイルの形は今いちばん素直な形にし、呼び手を全部同じ変更で直す。古い形の受け口・移行の処理・版の交渉・その試験を作らない。作り直し忘れを止める今ある照合 (版・ABI の世代) は残して更新する | POLICY_DEV §10、CONSTRAINTS [ABI] |
| 機種で違ってよいか | **利用者から見える物 (シェルのコマンド・表示とエラーの文言・GUI の操作) は全機種で同じか。** 違いは下の層で吸収し、利用者の入口に機種の分岐を入れない | POLICY_DEV §10 |
| 生成されたファイル | **そのファイルを生成する元 (`sdk/kapi.json`・生成の道具) があるか。** あれば元を直して作り直す。KAPI は、足すだけなら末尾へ・版上げ。並べ替え・削除・引数の変更は ABI の世代も上げる (U152)。どちらも `make clean` → `make all` | [ABI]、KAPI_SPEC §3-1 |
| ビルドの規則 | **シンボルの名前が、ソースと像で同じに読めるか。** `-D` でシンボルを付け替えない形を選ぶ | 既存の規則 |
| 読んでよい資料・写してよいコード | **ライセンスと出所。** GPL・LGPL (fmgen・`~/np21w-src`・Linux 等) は読まない・写さない。新しいハードはメーカー資料と BSD/MIT の実装を手本に、出所を書く。`.env` の中身と `docs/hw/` (著作権物) は出力・コミットに入れない。`docs/archive/` は、ユーザー (または依頼が引くユーザーの言葉) が指した時だけ根拠にする | [HW3]・[L1]・[D3]・[D4] |
| 音・速さの直し | **前後の出力が一致するか (PCM のバイト一致など依頼が決める物差し)。** 一致を保証できない変形は入れずに理由を書く。音や体感の良し悪しは、ユーザーが NP21/W で確かめる | ROLES §6 のクリティカルなチューニング |
| 報告 | **読み手 (PM とユーザー) が、それだけで次を決められるか。** やった事・確かめた事 (ログの絶対パス)・確かめていない事・見つかった問題・次の方向の提案 (推奨付き) を書く。失敗と飛ばした手順もそのまま書く | [V4] |

## Coding Style & Naming Conventions

Match surrounding formatting; C typically uses four-space indentation, while Make recipes require tabs. Internal C is GNU11 ([C1]): `//`, mid-block declarations, `_Static_assert` (via `STATIC_ASSERT`), `<stdbool.h>` for pure booleans and designated initializers are allowed, but keep existing code as it is unless the task needs the change (see 判断の基準); implicit declarations, implicit int and VLAs are errors. Public SDK headers (`sdk/include/os32/*.h`, including `sdk/include/os32/os32_kapi_shared.h`) must stay C89/GNU89-compatible, and SQLite keeps GNU89. Use `snake_case` functions, uppercase constants, and `libos32*` library names. Use kernel `kstring` helpers instead of libc equivalents. `kprintf` is the kernel diagnostic output and each machine chooses where it goes; call `console_printf` only for output that must reach the terminal (`docs/design/lib/kprintf.md`).

## Task Playbooks

Read the matching playbook before starting. Playbooks are plain Markdown under `.claude/skills/<name>/SKILL.md`.

- Crossing the common / CPU / machine / device boundary, a failing `include_layers` / `link_layers` / `ppc_common_compile`, or a new contract header (`sys/include/<name>_contract.h`, fixed-name `platform_<name>.h`): `os32-arch-sep`; the fix table is `docs/design/tools/check_layers.md` §8. Routine changes need neither image comparisons nor `Sep-Changes:` declarations.
- Adding a source file: select it in Make (`docs/design/build/select.md`); `build/sources/ownership.mk` holds directory defaults and individual exceptions. Verify with `src_owner` and `build_sources`.
- Registering a check or changing its mutations: `os32-test-basis`.
- Adding or changing a KernelAPI entry: `os32-kapi-add` and [docs/KAPI_SPEC.md](docs/KAPI_SPEC.md) §3-1.
- Picking the registered checks a diff touches: `os32-touched-checks`.
- Landing, CI, the deferred-test ledger, real hardware and archiving are PM work: [docs/WORK_GUIDE.md](docs/WORK_GUIDE.md) lists those playbooks.

## Authoritative Guidance

Read [docs/CONSTRAINTS.md](docs/CONSTRAINTS.md) for mandatory rules. [CLAUDE.md](CLAUDE.md) is the PM entry point; implementers and reviewers started from a request do not need it (team roles: [docs/tasks/agents/ROLES.md](docs/tasks/agents/ROLES.md) §0). Use [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) to navigate tasks. Update the authoritative document identified in [docs/INDEX.md](docs/INDEX.md), keeping summaries here brief. For secrets, copyrighted mirrors, archived documents and licenses, use the criteria in 判断の基準 ([D3], [D4], [HW3]).
