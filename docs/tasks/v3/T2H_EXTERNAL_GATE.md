# T2h — 外部 apps / game の再開時ゲート

> 状態: **現行 (H-7 再開、2026-12-17。S1〜S3 の移行分は通し受入前)**

ユーザー決定「R-1 が通ったら再開で良い」を受け、R1 が main に入った
`003a0dcbb` を基点に apps / game を再開した。PM が再構築・監査・guest 受入を行う。
持越しは [DEFERRED_TESTS](../DEFERRED_TESTS.md) H-7 に記録する。

### 今回の範囲

- x86-pc98 の SDK v103 で apps 6 本 (hello32・demo1・gfx_demo・spr_test・vdpview・mgxview) と
  game の描画 demo 3 本 (text_demo・map_demo・chem_demo) を gfx2 に移し、描画なし 12 本も新しいビルドに移した。計 21 本を再構築済み。
- game 本体も描画を gfx2 に移した。音声以外の 7 オブジェクトはコンパイル・刻印照合済み。
  `libos32snd.h` がなく音声のコンパイルで停止し、リンクは未確認。
- 後継機能がない edit・ekakiuta・vbzview・mdview・ui_demo と game の音は、今回扱う範囲が決定待ち。
  raster は今回組まない。`pc98_raster` は再生後に元の 16 色へ戻り、次の再生まで最低 1 画面の単色が挟まる。
  本体に連続再生の段を設けるかは決定待ち。
- zsnes は今回対象外で `apps/Makefile` から除外済み。PowerMac は SDK の対象外。

記録は `~/os32-tmp/run/` 配下の `h7-s1/RESULT.md`、`h7-s2a/RESULT.md`、
`h7-s2b2/RESULT.md`、`h7-s3/RESULT.md` と `GAPS.md` の 2026-12-17 の h7 各項。

## 再開前に揃える 8 項目

| # | caller の追随・再開条件 | 確かめる証拠 | S3 までの状態 |
|---|---|---|---|
| 1 | 面は query / lease / bundle から取得する。旧 token の VA を保存して再利用しない。RO 面へ書かず、部分取得失敗では全返却する | caller の監査、取得失敗・古い token の拒否、終了後 lease / owner の回収 | 移行した描画では借用画面を使い、画面 VA を保持しない。取得失敗・返却の全件監査と guest 確認は残る。 |
| 2 | TVRAM / GVRAM / font / Unicode の低位直読を撤去する。描画・文字・フォントは授権された入口を使い、Unicode は SDK / shlib の `unicode_to_jis` KAPI 経由にする | 低位ポインタの検索・caller ごとの監査、日本語表示、未取得時の代替表示 | 移行分の画面 VA の直書きと game の旧 setter を撤去し、文字変換は SDK に移した。日本語・代替表示の実機能は未確認。 |
| 3 | 高位アドレスを符号付き整数で比較・加算しない。範囲・overflow・整列を検査する | 高位ポインタの境界負例と caller 監査 | game の 0x90000 の観測を撤去した。高位ポインタの監査・境界負例は未確認。 |
| 4 | OS32X ヘッダの 4 世代 (`os32x_format` / `kapi_abi` / `memory_layout` / `shlib_protocol`) を再開時の SDK と一致させる | [世代の正典](../../../sdk/kapi.json)・[生成定義](../../../sdk/include/os32/os32_generations.h) とヘッダ刻印の照合、旧形式・世代不一致の入口前拒否 | 21 本で刻印 [5,5,4,3] と ELF SHA256 が一致。ABI 4 のコピーはリンク時に拒否。外部一式のロード時拒否は未確認。 |
| 5 | 私有 heap / map / unmap と C / Rust allocator、整列、可変 stack に追随する。SDK CRT の `libos32nano.a` は `-lc` より前にリンクする | 65535 / 65536 / 65537B と整列の対照、枯渇時失敗、解放後 owner 回収 | 両 Makefile で `-los32nano` を `-lc` の前に置いた。確保境界・枯渇・回収は未確認。 |
| 6 | backend / 面世代変更時に再 attach する。park / resume と trim 通知・TRIM_DONE に追随し、失敗後に古い面を描かない | 200 ライン化・backend 切替・park / resume・trim の guest 往復 | 描画を gfx2 に移した。切替・復帰・trim の guest 往復は未確認。 |
| 7 | 外部 Makefile を `link_guard.py` 経由のリンク・入力刻印へ移し、旧 `.o` / archive を残さず staged SDK だけで再構築する。配備物を自層 `deploy.yaml` に登録する | 新 SDK + 旧 `.o` のリンク拒否、正常再構築、build ID / hash / 世代 / リンク入力と配備集合の記録 | 両 Makefile に target_profile・unit stamp・link_guard を導入し、対象の入口を `int main` に、edit・mgxview を `os32_ls` に変更。残る対象の再構築と本体の deploy-set・nhd_deploy への外部層の追加が残る。 |
| 8 | 再開時の一式を配備し [D1][D2][V1]、対象構成で実 guest 受入を行う。外部未ビルドを外部 PASS に置き換えない | 起動・描画・入力・STOP / fault・終了・次起動、lease / owner 回収、反映した版・hash の確認 | 外部一式の配備・通し受入は未実施。 |

対象が確定したら一式について、再開時の SDK で `make clean-external` → `make external` を実行する。
外部の手書き構造体・Rust binding のフィールド配置と大きさ、caller が渡す `size` を
[SDK の MemStat 定義](../../../sdk/include/os32/os32_kapi_shared.h) に照らして監査する。
4 世代の正典・リンク規則は [KAPI_SPEC](../../KAPI_SPEC.md) §3-1 と
[SDK README](../../../sdk/README.md)。

## 本体の段 (S5) に渡すこと

- `userland/lib/tilemap` の `tilemap_init` は確保の失敗を呼び手に返さない。
- `userland/lib/filer/filer_core.c` の `filer_open` は present の失敗を ESC と同じ 0 で返す。
- game から撤去した観測 mailbox (0x90000) の案内を `docs/02_memory.md`、
  `sys/platform/pc98/platform_boot_layout.h`、`tools/emu_agent/README.md` で見直す。

## T2h の配備集合と配備元の照合

`make all` の最後に世代表の後で `tools/gen_deploy_set.py` が
`build/out/deploy-set.json` を生成する。`make deploy` / `deploy-fd` / `deploy-kernel` /
`deploy-nhd` と `nhd_deploy.py sync` の成功時にも、その配備に使った成果物から
再生成する (配備で kernel の build 日時が変わるため)。`format=1` の表は L-h の
`generations-manifest.json` の `build_id` を `generation_build_id` に保持し、
`kernel_commit` / `kapi_version` / `generations` も保持する。`files` の各行は
プロジェクト相対 `host` → 絶対 `guest` / `size` / `sha256`。並びは guest・host 順、
時刻を含めない。同じ木なら同じ JSON となる。

集合は `deploy_manifests.py` の本体 merged 定義 (`build/core.yaml` と
`userland/deploy.yaml`、assets を含む) を glob / exclude / 宛先名の規則で展開したもの。
`vmkernel.lz4` / `unicode.bin` / `.shlib` と配備するデータも含む。
非配備成果物の `kernel.bin` / `sqlite.bin` / SDK、install が LBA に書く raw boot の
`boot_hdd.bin` / `loader_hdd.bin`、H-7 の apps / game はファイル集合に入れない。
`allow_list` は `/etc/settings.db`、`/etc/settings.db-journal`、`/etc/settings.db.new`、
`/etc/settings.db.new-journal`、`/etc/system.cfg`、`/var/log/*` で `check=optional`。
存在してもよく、無くてもよく、内容 hash は照合しない。旧 `exists` は拒否する。
ログの wildcard は同じ階層の 0 本以上を許し、再帰しない。世代表の既存集合・形式は維持する。

名札照合は host で実施する (配備元ルートを明示する):

```sh
python3 tools/deploy_source_check.py --root <HostDrv-or-SerialFS-root> \
  --deploy-set build/out/deploy-set.json --guest-paths <managed-paths.txt>
```

`.deploy/manifest.txt` の全ファイル行 (format 1 / 2) を配備元の存在・size・CRC-32 で
照合する。count 不一致・不正行・重複・管理対象行の欠落も列挙して rc≠0。
外部など期待集合外の名札行も照合を省かない。mtime は内容照合に使わない。
期待集合の size/sha256 も配備元と比較し、古い期待表を検出する。
hsync の全体同期 + 明示 sys 同期が配る全範囲 (根直下・data も含む) の名札外ファイルを
列挙し rc≠0。名札自身・allow-list・hsync が配送しない設定保護対象と
予約名 `.hs~*` (ディレクトリ経路も含む) は除外する。
`sys` や host_only は hsync の 2 段配送から外れないので、余剰検出からも外さない。
既存 `prune-stale` はシステム側直下の `.bin` だけ。その他は同じ道具の
`--prune-extra` (dry-run) で確認し、`--prune-extra --delete` で名札外の通常ファイルだけ
を掃除できる (`make prune-source-extra` / `prune-source-extra-delete`)。
名札や期待表に欠損・内容差があれば掃除も拒否し、設定保護対象には触れない。
予行・更新・復旧の先頭で配備元の余剰 0 を確認し、余剰があれば掃除して再照合する。
成功時は deploy-set の guest 列を並べた管理対象一覧を stdout と指定ファイルへ出す。
失敗時は同期・HDD 起動へ進まない。旧一式を使う復旧時も旧一式の名札と管理対象集合で
同じ照合をする (新一式の deploy-set を旧一式の照合に流用しない)。

この結果に続き、PM は `hsync --root /hd0 --no-backup --verify` と
`hsync --root /hd0 sys --verify` の両方で変更 0 / errors 0 を確認し、管理対象一覧と
HDD の `ls -R` を突き合わせ、allow-list 以外の余剰を列挙する。
NP21/W の隔離 NHD では stop → umount → pull → `verify-set` により
deploy-set と集合・size・hash 一致、余剰 0 を確認する (h4b / PM の受入)。
host の名札照合だけを HDD 内容一致の証拠にしない。
