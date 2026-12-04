# OS32 の CI 準備を GHCR に移す設計案（r3）
> 出所: PM 確定版 DESIGN.final.md（ci-image-impl、2026-12-04）
> 状態: **現行 (2026-12-04)** — 段 1・2 実装中

対象は `wt/ci-cache-warm` の `8276d9f29`。まず手動の tick-s1 で、コンテナ起動を含む経過時間と生成物を比較する。改善が小さければそこで終了する。

## r2→r3 の変更

- P1 GHCR の照会を認証後の manifest GET に統一し、package 不在・タグ不在・権限拒否を別々に試験する。
- P2 移行中は候補の runner ごとに該当する warm を通す。
- P2 apt miss の各回に未使用キーを割り当て、像の digest と旧 setup の回数を検証し、段3の同一 SHA 対照を定めた。
- P2 鍵の入力一覧から専用コンテキストを作り、各 COPY の入力を列挙する。
- P2 認証情報を runner に限定し、push 前に設定・履歴・全層を検査する。
- P2 最終像のファイル一覧の余分と欠落を push 前に検出する。
- PM 決定として初回 public 化のユーザー承認を記録した。

## 1. 現行の準備
以下の B は `.github/workflows/restructure-build.yml`、C は同 `restructure-check-bundle.yml`、W は同 `cache-warm.yml`。S、P、K は順に `.github/actions/{build-setup,ppc-setup,cache}/action.yml` の各ファイル。参照先は上記 HEAD のジョブ・ステップ名で示す。
- **基本**は apt（QEMU user 含む、S の Host dependencies）、i386-elf（S の Toolchain cache key / Build i386-elf toolchain）、requirements.txt の pip（S の Host dependencies）、Rust（S の Rust toolchain）、ccache **実行ファイル**（S の Install ccache binary）、フォント（S の Font cache key / Fetch JF Dot Shinonome16）。
- **PPC** は powerpc-elf と newlib の復元・確認。miss 時だけビルド依存の apt とコンパイラ構築（P の PPC toolchain cache key / Require PPC compiler and newlib）。**ISO** は追加の apt（P の Install hybrid ISO tools）。**文書 pip** は markdown-it-py と PyYAML。
- **実物との食い違いは1件**。「3種を setup で取得」のうち、IPAex は S の Cache IPAex fonts の復元・保存だけ。miss 時の取得は必要になった make の中。他の2種は setup 自身が照合・取得する（assets/fonts/README.OS32 の「リポジトリには含めない」、S の Fetch Inconsolata / Fetch JF Dot Shinonome16）。

|ジョブと根拠|runner|実際に通る準備|
|---|---|---|
|tick-s1（B の tick-s1）|latest|手動診断だけ。基本|
|artifacts（B の artifacts）|24.04|fd は基本。distribution は基本＋PPC＋ISO（B の artifacts / ppc-setup、P の Install hybrid ISO tools）|
|powerpc（B の powerpc）|latest|各構成で基本＋PPC。private-iso を作るが P の ISO オプションは既定 false|
|plan / collect（B の plan / collect）|latest|文書 pip のみ（B の plan / collect の pip install）|
|checks-host（B の checks-host、C の checks）|24.04|文書 pip。plan に install_iso_content があれば genisoimage・hfsutils。基本なし。PPC 条件は下記と共通（pip C の checks の pip install、host apt C の Install hybrid CD inspection tools、PPC/ISO C の media / ppc-setup）|
|checks-x86（B の checks-x86、C の checks の pip install / ppc-setup）|24.04|文書 pip＋基本＋Cargo/KAPI キャッシュ。自 bundle の plan に make:iso 入力があれば PPC＋ISO（pip C の checks の pip install、PPC/ISO C の media / ppc-setup）|
|checks-ppc（B の checks-ppc、C の checks の pip install / run_checks）|24.04|文書 pip＋基本＋Cargo/KAPI キャッシュ＋PPC。make:iso 時は ISO。別途 qemu-system-ppc・seabios を apt で毎回導入（pip C の checks の pip install、PPC/ISO C の media / ppc-setup、system QEMU C の checks の qemu-system-ppc 導入）|
|warm / warm-ppc（W の warm / warm-ppc）|24.04 / latest|手動。24.04 は apt＋i386、latest は apt-only。任意の warm-ppc は 24.04 で P を実行。通常の Rust・pip・フォント・ccache 準備を省く|
C の media / ppc-setup の PPC 条件は「ppc-* または当該 bundle の make:iso 件数 > 0」。host もこの式に含む。K の shared / readonly は main・schedule・workflow_dispatch で保存可、通常の候補 push は復元専用。S の Apt cache key の apt 鍵には ImageVersion が入る。

## 2. linux/amd64 用の単一イメージ
`ghcr.io/ske-studio/os32-ci`。Dockerfile の FROM は公式 ubuntu:24.04@sha256:<実装時に検証・記録する digest>。同じベースから builder と実行段を作り、prefix を同じ絶対パスへ COPY。取得物・中間オブジェクトを実行層に残さない。

|対象|焼く内容・方法|展開後 MB の仮置き|
|---|---|---:|
|Ubuntu とホスト道具|S の Apt cache key の build-essential nasm genisoimage xorriso liblz4-1 e2fsprogs qemu-user clang libclang-dev llvm-dev python3-clang。ISO 用は genisoimage=9:1.1.11-3.5、libfaketime=0.9.10-2.1、hfsutils。PPC 用 qemu-system-ppc、seabios、OpenBIOS が使用可能か確認|900–1,900|
|最小ベースとの差|bash、coreutils、git、jq、curl、ca-certificates、tar、gzip、bzip2、xz-utils、zstd、unzip、file、python3、python3-venv を明示。apt-get update と install --no-install-recommends、索引削除を同じ RUN に置く|80–180|
|クロス2組|builder に libgmp-dev libmpfr-dev libmpc-dev texinfo bison flex を追加。同一 src-dir を使い build_cross.sh と build_cross_ppc.sh を順に --prefix /opt/cross と /opt/cross-ppc で実行。実行段に libgmp10 libmpfr6 libmpc3 を含める。両台本の BINUTILS_VER / GCC_VER / NEWLIB_VER の binutils 2.41、GCC 13.2.0、newlib 4.4.0.20231231 の原本を SHA-256 照合して使う|400–1,200|
|Rust|rust-toolchain.toml の toolchain の nightly-2026-04-29＋rust-src。検証済み rustup-init、minimal profile、RUSTUP_HOME=/opt/rustup、proxy は /opt/cargo/bin。実行時 CARGO_HOME は job の HOME/.cargo とし registry/git を復元可能にする|600–1,100|
|Python・ccache|/opt/venv を --system-site-packages で作り apt の clang bindings を見せる。requirements.txt のホスト側依存 と markdown-it-py を導入（Windows marker は pip が評価）。S の Install ccache binary と同じ静的 ccache 4.14.1 と SHA を使い /usr/local/bin へ|130–320|
|Inconsolata、JF Dot 東雲16|fetch_fonts.py の family 指定で原本＋OFL（著作権表示込み）、東雲の LICENSE を /opt/os32/fonts に組で置く。setup で assets/fonts にコピーして各 --check。根拠 assets/fonts/README.OS32 の「Inconsolata Regular」「JF ドット東雲ゴシック16」|約3|
|IPAex|原名・未改変・許諾文同梱なら再配布可（同「再配布のしかた」）。本案の公開像には焼かず、現行の利用者同意、ttf のキャッシュ、make による取得と照合を使う。同意記録や生成済み派生フォントを焼かない|0|
|実行時のデータ|checkout、plan・製品・結果の artifact、Cargo registry/git、KAPI target、コンパイル結果は run 側。ccache の本体と結果を分け、新たな永続キャッシュは設けない|0|

- 展開約 2,100–4,700 MB、圧縮転送約 700–1,800 MB の予算。いずれも未測定。段1で amd64 manifest の layers[].size の和と docker image inspect の Size を記録する。
- builder の作業領域は一組ごとに片付ける。両 prefix の gcc、cc1、ld の共有ライブラリ解決と stdio.h を使うコンパイル・newlib リンクを**最終像**で試す。
- builder には tools/check_nano_inputs{,_target}.py と sdk/allocator/{nano_inputs.json,nano.LICENSE} を repo と同じ相対配置で COPY（両 builder の末尾で使用）。最終像の試験には同じ checkout を読み取り専用で渡し、各 prefix の os32-nano-build.json / os32-nano-build-powerpc.json の存在と、対応する台本の --cross-dir 検査が build receipt で PASS することを確認。
- /usr/share/doc/os32-ci/NOTICE 一枚に名前・版・公式 URL・配布アーカイブ SHA-256・構築台本のリポジトリパスとコミットを記載。apt は base の既設分を含む dpkg-query の版を apt の配布元・同版 .deb の SHA256 に結合する。実装時に base digest と対応する Ubuntu snapshot の日時・配布元を確定して Dockerfile に固定。初回 build 時に署名付き索引で base 既設分の同版・arch も照合し、必要な過去 snapshot を固定する。追加分は固定索引から導入し、配布元・版・arch・.deb SHA256 の欠落は公開前に失敗させる。フォントの許諾原文は各 TTF に添える。
- pip は PyPI の初回 install --report から依存を含む URL・解決版・SHA256、Rust は static.rust-lang.org の指定 nightly の manifest・component 版とハッシュを記録。最終像で pip check、主要 import、rustc -Vv、cargo -V、rust-src の存在を確認。

## 3. 入力を識別し、公開する
- `tools/ci/image/key.sh` は repo root で固定の入力ファイル名を LC_ALL=C 順に並べ、各 `sha256sum "$path"`（パス名込み）の全行をもう一度 sha256sum に渡す。欠落はエラー。タグは `env-<64桁>`。Dockerfile、apt.txt、key.sh、NOTICE 生成台本、build_cross{,_ppc}.sh、上記 nano の4入力、rust-toolchain.toml、requirements.txt、tools/fetch_fonts.py とビルドに COPY する許諾原文を含める。ビルド引数は台本コミットの出典以外 Dockerfile に固定する。
- 鍵計算と共通の入力一覧から空の専用ディレクトリへ各ファイルを相対パスのまま配置し、そこだけを build context にする。.dockerignore は不要。Dockerfile の各 COPY は必要な入力ファイルを個別に列挙し、ディレクトリ一括・ワイルドカードは使わない。段間の COPY --from も転送するツールの収録目録に合わせて入力を列挙する。
- ci-image.yml は push.branches=[main] の paths に上記と公開 workflow 自身を列挙し、workflow_dispatch も受ける。job を refs/heads/main に限定し contents: read、packages: write。ubuntu-24.04、checkout（persist-credentials: false）、鍵計算、GITHUB_TOKEN で GHCR login、既存タグ照会、manifest 不在時のみ build・起動試験・収録物および認証情報の検査・push の順。組織の package 作成許可と既存 package への書込権を確認。公開 job は直列化し既存タグは上書きしない。手動再走は失敗の再試行。再解決したい時は base digest 等の入力を更新する。
- GHCR の資格情報は runner の照会と push にだけ使用する。認証設定は context の外に置き、Dockerfile・build-arg・ENV に渡さない。push する像をローカルに export し、設定（Env・labels 等）、省略なしの履歴、削除済みファイルを含む各層の tar のパスと内容を調べる。トークン・認証設定の混入または検査不能なら値をログに出さず停止する。
- 初回はpackage 不在から push し、private のまま再走して login 済み照会が同じ digest を返し build/push とも0回であることを確認。PM が承認済みの決定に従って public 化し、資格情報なしの digest pull が通ってから consumer を有効にする。OCI source/revision label と NOTICE を保存する。
- publisher と consumer は curl で GHCR の Bearer challenge の realm・service・scope に従って token を取得する（publisher は runner の資格情報、public consumer は匿名）。Bearer 付きで /v2/ske-studio/os32-ci/manifests/<tag> を GET し、OCI・Docker v2 の manifest/index を Accept に含め、HTTP 状態とヘッダーと本文を別々に取得する。
- 受入は (1) 初回 publisher の 404＋errors[].code が NAME_UNKNOWN のときだけ package 作成へ進む、(2) 既存 package の 404＋MANIFEST_UNKNOWN は publisher が新タグを構築、consumer は空文字で VM へ戻る、(3) token 交換失敗・401/403・UNAUTHORIZED/DENIED は失敗とし build も fallback もしない、の3ケースを個別に試す。曖昧な404、混在するコード、通信障害等は不在扱いせず、通信の一時障害は短く再試行して原因を報告する。
- consumer は plan の checkout で候補 SHA の鍵を計算。200 なら index は linux/amd64 の子 manifest を取得し、単体でも config の os/architecture を確認する。対象 manifest の生バイトの SHA256 と Docker-Content-Digest の一致を確かめ、ghcr.io/ske-studio/os32-ci@sha256:… を ci_image に出す。publisher の既存タグ照会にも同じ検証を使う。
- 照会は plan の選定後、段2は像を試す tick のみ、段3は tick または artifacts・powerpc・x86/PPC bundle のいずれかが像を使う時だけ。文書のみで host だけなら空文字を出す。plan/collect は VM と pip を維持。tick は needs: plan。consumer のイベントは main・wt/** push と dispatch の現行どおり、PR は追加しない。

## 4. 利用側の変更
道具のコピー方式では apt の共有ライブラリや QEMU の firmware まで VM に展開する必要がある。準備を使う job は job container に入れ、ホストも ubuntu-24.04 にそろえる。軽量な plan/collect と通常の checks-host は VM のまま。次は既存 job に差し込む断片。

```yaml
# B: tick-s1 / artifacts / powerpc（既存の if、matrix、artifact 名は維持）
runs-on: ubuntu-24.04
container: ${{ needs.plan.outputs.ci_image }}
defaults: {run: {shell: bash}}
steps:
  - uses: actions/checkout@v4      # 各 job の既存 with は引き継ぐ
  - if: needs.plan.outputs.ci_image != ''
    uses: ./.github/actions/image-setup
  - if: needs.plan.outputs.ci_image == ''
    uses: ./.github/actions/build-setup
  # P を呼んでいる job のみ、既存 if に「かつ ci_image == ''」を加える
```
- image-setup は GITHUB_ENV に CROSS_DIR=/opt/cross、GITHUB_PATH に /opt/cross/bin を登録。PATH の venv と rustup proxy は Dockerfile の ENV で設定。P の元の条件が成立した時だけ PPC_CROSS_DIR=/opt/cross-ppc と OS32_REQUIRE_PPC=1 を書く。B の artifacts / ppc-setup の distribution、B の powerpc / ppc-setup の全構成、C の ppc-setup の判定後に短い env 設定 step を置く。PPC を使わない行で強制フラグを立てない。
- B の checks-{x86,ppc} の with に `ci_image: ${{ needs.plan.outputs.ci_image }}`、checks-host は既定の空文字。C の workflow_call に string 型、required: false、default: '' を追加する。
```yaml
# C: checks。container はスカラー式。入力省略時は空文字となり VM で走る。
runs-on: ubuntu-24.04
container: ${{ inputs.ci_image }}
defaults: {run: {shell: bash}}
# image-setup は inputs.ci_image != '' で実行。
# C の checks の pip install / build-setup / ppc-setup / qemu-system-ppc 導入 の pip・基本・PPC・QEMU 導入は元の条件 && inputs.ci_image == ''。
# C の Install hybrid CD inspection tools の host ISO、C の Cache KAPI layout check dependencies の cache、C の media の媒体判定・artifact 入出力を維持。
```
- image-setup は IPAex のみ S の Font cache key / Cache IPAex fonts と同じ鍵・パスで K を呼び、残り2種を配置。既存 OS32_ACCEPT_IPA_LICENSE の適用範囲を維持。apt 用の sudo は VM fallback に限る。
- コンテナの run 既定 sh では B の Build distribution prerequisites の配列、B の Artifact name の文字列展開、C の media の [[ ]] が失敗するため bash を明示。checkout・cache・artifact action は runner が渡す Node を使う。Ubuntu の glibc、git、tar、zstd を段2で実動確認する。
- job container は既定 root、workspace・HOME・RUNNER_TEMP は Actions の mount を使用。像の構築時に checkout 先や /root/.cargo を埋め込まない。checkout 後に id、stat、git rev-parse、各 mount に作成・削除を試し、post action の保存と後続 job の取得まで観測する。
- C の Cache KAPI layout check dependencies の registry/git と runner.temp/kapi-targets はコンテナ内から cache action を呼ぶ。像側の鍵は `kapi-layout-v2-<環境入力hash>-<bundle>-<従来のRust入力hash>` とし VM と分離。CCACHE_DIR は setup で "$RUNNER_TEMP/ccache" にして作成し、job 内だけで再利用。
- 段1で /usr/share/qemu/openbios-ppc の実体を読み、qemu-i386 と qemu-ppc で各 arch の Linux user-mode ELF を実行。段3では tests/support/ppc_vm.py の guest_args の TCG と tests/infra/ci.py の prerequisites の firmware・loopback UDP 条件で ppc_boot と ppc_link_session を現行構成・登録変異込みで実行する。sudo・KVM・privileged の追加は不要かをそこで確かめる。

## 5. 移行、計測、取り消し
|段|変更と受入条件|失敗時|
|---|---|---|
|1 公開のみ|main で像を作る。push 前に最終 rootfs の全パスを、固定 base の一覧と承認済みパッケージ／ツールの収録目録に、明示した削除・生成物を反映した許可一覧と突合する。余分・欠落は各々差分を出して停止。§3 の資格情報検査も必須。NOTICE と2種の許諾原文、匿名 pull、両 cross のリンク、rust-src、Python imports（clang.cindex 含む）、QEMU user/system と ISO ツールの版・実行を確認。入力1バイトの変更で別タグ、同一入力は §3 の認証済み再走で build/push を省略し同じ digest|consumer は現行のまま。版・欠落を直して新しい鍵で再試験|
|2 tick-s1|同一 SHA・24.04・cross hit の VM apt hit／VM apt miss／像を各3回。dispatch の試行入力で tick の経路と試験専用 apt 鍵を選ぶ。checkout と IPAex post の成否、配備ファイル一覧、展開した bin と対応 map を比較する。差の説明・合意と下記の時間基準を満たせば段3へ（比較用の VM 選択は段3の判定まで維持）|未達なら下記の終了差分を適用し終了|
|3 通常 job|artifacts の fd/distribution、powerpc、x86/PPC bundle に順次適用。wt/** の実タグ miss と reusable workflow の入力省略で VM 起動を確認。hit は旧 setup 0回、miss は元の条件で S/P が走ることを確認。distribution は root で 0444 の ISO を hmount/hcopy/humount して HFS 内容と再作成 ISO のバイト一致を確認（tools/ppc/boot_media.py の unified、B の Deploy set）。計画的な失敗でログ・plan・媒体・collect summary を同一 attempt にそろえる|GHCR 障害時は下記の復帰差分を適用|
|3 cache|保存可能な同一 ref・同じ鍵の2 run で、空の Cargo/KAPI cache の post save → 次 run の restore と実データを確認。mount された HOME から /opt/cargo/bin の proxy で cargo check -Zbuild-std を既存 target・nightly で通す。ccache は job 内のみ|保存・復元を確認するまで移行を保留|
|4 定着|候補入力 miss で native build が要るため S/P を残す。通常の hit では apt・pip・rustup install・cross build が0回であることをログで確認。cache-warm は fallback 用の手動救済として残し、全 consumer の latest 利用が消え、24.04 で復元した両 cross の起動・リンク確認後に latest apt-only 行だけ削除。旧 cross 鍵で動かない場合は該当する S/P の鍵を24.04用に世代更新して warm・復元を再確認|移行差分を段単位で revert。main の cache-warm で apt/i386 を再準備|
- 段1から入力変更のたび、候補が使う runner ごとに main の cache-warm の該当行を通し（24.04 は apt/i386、powerpc が latest の間は latest の apt-only、必要な PPC cross も準備）、候補は旧経路で受け入れる。旧経路が完走できなければ取り込みを保留。取り込み後は main の公開 workflow 完了を待ち、同一 SHA の main 通常 CI を全 job 再走して像を使う job の hit を確認する（段1は consumer 未導入のため digest pull まで）。
- 段2終了差分は B の tick 用 needs・container・試行入力・試験鍵・条件と plan の照会／出力を外し、tick を元の VM/S に戻す。試行専用の S の変更、新設 image-setup、ci-image.yml と tools/ci/image/ も撤去する。cache-warm と旧経路を維持し段3以降は実施しない。
- 運用中の障害では plan の照会を止めて空文字を出し、B/C の container と image-setup を無効化して VM 上の元の setup 条件を同じ差分で復元。pull 失敗を再試行するときは全 job を再走し、当該 run_attempt の plan・媒体・summary がそろったことを確認。
- 時間の事実は、候補で apt の取得約40 MB が遅延し通常の Host dependencies の上限1,200秒に達した PM の記録。S の Host dependencies の warm 上限は3,600秒。hit でも restore・ローカル deb 導入・pip が残る。成功時の時刻資料は PACK に無い。
- 比較用の仮説（cross hit 前提）は従来準備が apt hit 1–4分、miss 3–20分以上、像は 700–1,800 MB ÷ 実効 10–50 MB/s＋展開15–90秒で約0.5–4.5分。cross miss は別集計。S の Build i386-elf toolchain と P の Build powerpc-elf toolchain は各構築の上限3,600秒で、実測所要には使わない。
- 各 run の job 開始→最初の make 開始（Initialize containers の pull/展開、checkout、setup を含む）、job 全体、各 setup step 秒数、転送 MB、digest、cache-hit、run/attempt を同じ表に記録。実際の apt・cross hit と IPAex の開始状態を記録し、条件外は別集計。workflow 開始→tick 終了も採り、像のために増える plan 待ちを含める（VM 対照の tick は従来どおり独立起動）。VM は apt hit/miss を区別し、miss 試験は各回に未使用の試行用鍵（run_id・run_attempt を含む）を使い restore miss を確認。像の各回は予定した linux/amd64 digest と実際の起動 digest の一致、旧 setup 0回を必須とする。旧 timeout は失敗として数える。
- 次段に進む目安は、像3回全て成功、従来 hit 比で準備中央値の増加30秒以内、miss 比で中央値50%以上短縮（timeout は1,200秒の下限で比較）、job 全体と workflow 開始→tick 終了の各中央値の増加5%以内。段3では全 matrix の合計 runner 分と workflow 開始→collect 終了の経過も比較し、pull の多重化でどちらかの中央値が同一 SHA の24.04 VM 対照比で5%超増えたら段2へ戻す。 段3の比較用 dispatch では同一 SHA・plan・24.04・同じ matrix と cache 開始条件で、全対象を VM に固定する入力と通常の像経路を各3回走らせる。比較を終えてから試行入力と試験鍵を外す。

## 6. 実装差分の見積もりと検査
|ファイル|種別・概算差分行|担当|
|---|---:|---|
|tools/ci/image/Dockerfile、apt.txt|新規 各65、30|共通 base、builder と実行段、依存一覧|
|tools/ci/image/key.sh、notice.py|新規 各15、55|入力鍵、実版とチェックサムから NOTICE を生成|
|.github/workflows/ci-image.yml|新規 65|main 公開と smoke|
|.github/actions/image-setup/action.yml|新規 35|env、フォント、cache の接続|
|.github/workflows/restructure-build.yml|変更 +45/−8|plan の照会・出力、段2は独立した VM 対照 tick と plan 待ちの像 tick を排他的に選ぶ試行用入力、段3の全対象 VM 対照、3 job と caller、runner 統一|
|.github/workflows/restructure-check-bundle.yml|変更 +22/−5|入力、container、既存条件・キャッシュ鍵|
|.github/workflows/cache-warm.yml|変更 −5 前後|段4で runner matrix 縮小|
|S / P / K / tests/registry.toml|変更 +4 前後 / 原則0 / 0 / 0|段2だけ S にmiss 各回に未使用の apt 鍵 suffix を渡す（既定空、段3比較後撤去）。段4で旧 cross 不適合なら S/P の該当鍵を更新|

- 段2・3の workflow 差分後は `python3 -B -m tests.infra.ci lint` と `python3 -B -m tests.infra.ci run --check collection_contract --mutate`。tests/registry.toml の collection_contract が B/C を直接入力とし、omit_evidence_upload 等の変異が意図どおり落ちることを確認。
- 段3は同じ run コマンドで `--check collection_contract_regress --gate weekly --mutate`、`--check install_iso_content --gate weekly --mutate`（distribution 媒体）、`--check landing_evidence --mutate` を実行（tests/registry.toml の collection_contract_regress / install_iso_content / landing_evidence）。accept_stale_attempt・accept_failed_summary 等と実 CI の C の run_checks の変異を維持。像の経路そのものは段3の実走で別途確認する。
- 段1の smoke、段2の cache post、段3の QEMU・証跡は実装後の受入項目。この設計作業ではリポジトリ・CI・GHCR を変更せず、ビルド、時間計測、登録検査は実施していない。

## 7. 公開の決定
2026-12-04、ユーザーは「パブリック」と決定。ghcr.io/ske-studio/os32-ci の初回 public 化は承認済み。PM が §3 の初回公開手順で実施する。

反論は0件。

## 確定 (2026-12-04、sol 第 3 回の条件付き承認、PM が反映)

- R3-P1 (§3 初回公開): 段 1 の先頭で、同じ組織・publisher 権限の認証経路を使い、未作成 package・既存 package の未使用タグ・権限拒否のそれぞれで、token 交換と manifest GET の状態とエラーコードを実測する。3 分岐が成り立てば現行案で進める。成り立たなければ自動公開を保留し、PM が組織の管理画面で不在と作成権限を確かめる初回限定の作成手順にする。既存タグの照会での権限エラーは、引き続き停止とする。
- R3-P1 の実測は外した (2026-12-04、fable reviewer が流れを引き継いだ時): ske-studio は組織でなく個人のアカウントで、実測の相手に要る 2 つの package (publisher が読める既存の物・読めない非公開の物) と repository variables が用意されていない。上の「成り立たなければ」の側を採り、初回は package 不在を publisher の照会 (`NAME_UNKNOWN`) で受けて作る。照会が権限で拒まれた時は今までどおり停止し、既存のタグは上書きしない。初回の公開の後は `CI_IMAGE_KNOWN_DIGEST` に確かめた digest を入れ、package 不在を新規作成として扱わない形に切り替える。
- R3-P2a (§3 成功応答): 子の manifest は index の descriptor の digest で取得し、本文の SHA-256 と照合する。config は blob の転送先から取得し、manifest の config digest と照合したうえで linux/amd64 を確かめる。
- R3-P2b (§3 全層検査): push 対象のローカルイメージ ID を固定し、`docker image save` のアーカイブで設定・履歴・全層を検査する。`docker export` は使わない。最終 rootfs の一覧も、同じイメージ ID から取る。
- R3-P2c (§5 warm): 候補と main の鍵が同じなら、main で warm する。鍵が変わった時は、候補と同じ ref の cache-warm を該当の runner で通し、候補の CI で必要な鍵の復元と旧経路の完走を確かめる。apt は runner の ImageVersion まで照合する。
- ユーザー決定 (2026-12-04、原文「パブリック」): ghcr.io/ske-studio/os32-ci は public にする (r3 に反映済み)。
- ユーザー方針 (2026-12-04、原文「期待せず」): 段 2 の比べで効かなければ段 3 以降に進まず、§5 の外す差分を当てて終える。
