---
name: os32-emu-remote
description: NP21/W の受入 (エミュレータの試験) を、別の機械のエミュレータ専用のセッション (pc98emu) に頼む。CI の配布物の SHA と受入の項目を渡し、pc98emu が依頼ごとの使い捨ての枠で回し、ログの実物で照合して返す。統合の枝の受入・持越しの NP21/W の確かめで使う。本線の機械の NP21/W を直に叩く時は run-os32、実機は os32-realhw-update。
---

# os32-emu-remote — NP21/W の受入を別の機械 (pc98emu) に頼む

ユーザー決定 2026-11-19 (「同じネットワーク内の別マシンに np21/w を動かしてエミュレータのテストはそちらに」「そちらにもエミュレータエージェントを用意してそちらで確認させる」「各版ごとにサブエージェントを立ち上げて実施させる」)。
目的は本線の機械 (codex とビルド) と NP21/W の CPU の取り合いを無くすことと、版ごとの受入を使い捨ての枠で確かめること。

## 0. 構成 (2026-11-19 に作った)

| 物 | 所在 |
|---|---|
| セッション | Remote Control の `pc98emu` (名前は変わり得るので毎回 `ListAgents`)。役は受付・受入・ログの照合 |
| 機械 | Windows 11 + WSL2 (mirrored)、16 コア。Smart App Control は Off (自前ビルドの無署名の NP21/W を動かすため、ユーザーが 2026-11-19 に切った) |
| リポジトリ | 向こうの `~/os32-v3` (読むだけ、push しない)。GitHub は**読み取りだけの権限** (Contents・Actions を Read-only の fine-grained token。push・PR・CI の起動はしない) |
| 像 | **restructure-build の配布物** (`os32-<枝>-<SHA7>-a<attempt>`) を `gh run download` で取る。向こうではビルドしない (クロスコンパイラは入れない) |
| NP21/W | `C:\np21w` (本線の機械から写した ai-debug 版の exe・ROM・ini)。ROM と NHD は著作権物・作業物なので**外へ出さない** (GitHub にも上げない) |
| 枠 | 枠 N (1〜8、ユーザー指示 2026-11-19「4 本でも軽いなら最大 8 枠」) = デバッグの API `aidbport=8025+100(N-1)` (8025・8125・…・8725)、LAN の口 `NP2NETSOCK=127.0.0.1:8026+100(N-1)` (8026・8126・…、host agent の待ち受けも同じ番号)、ini `np21x64w-iN.ini`、NHD・起動 FD `C:\np21w\iN\`、HostDrv `C:\os32-N`。枠 1 は `np21x64w.ini`・`C:\np21w\os32.nhd`・`C:\os32` のまま。**8025〜8028 の連番にしない** — mirrored の WSL は loopback を共有するので、枠 2 の API が 8026 で待つと枠 1 の LAN の口がそこへつながる (2026-11-19 の試しで判明)。 |
| 元の NHD | `C:\np21w\base\os32.nhd` (読むだけ、sha256 先頭 `b81e4d4254cc6eb6`、2026-11-19 の main 225c257 の手前)。枠の NHD はここから戻す |
| 本線からの ssh | `ssh pc98emu` (`~/.ssh/config`、鍵 `~/.ssh/id_pc98emu`、`hight@192.168.1.23:2222` の WSL の sshd、鍵だけ) |

## 1. PM がしてよいこと・しないこと

- **してよい**: `SendMessage` で依頼する。ssh で**ファイルを置く** (NP21/W の更新・NHD の元の写しの差し替え・依頼の文面を `~/os32pm-request-<N>.md` に置く) と**状態を見る** (ファイルの有無・ハッシュ)。
- **しない**: ssh で配備・`hsync`・再起動・受入の台本を直に流すこと。依頼の記録が向こうに残らず、何を確かめたかが追えなくなる (実機ノートで 2026-10-30 に起きた失敗と同じ、[os32-realhw-update](../os32-realhw-update/SKILL.md))。
- 承認: NP21/W の上の試験は承認が要らない (ROLES §6)。枠の NHD の上書き・戻しも同じ。枠の ini は [ROLES §6](../../../docs/tasks/agents/ROLES.md) の承認範囲に従う。向こうの機械の設定 (sshd・ファイアウォール・Smart App Control) を変えるのはユーザーの操作。

## 2. 依頼の形 (この順で書く)

> 受入の手順は利用者の入口 (シェルのコマンド・GUI の操作) で書く。他の機種と同じ機能は、同じ手順・同じ期待で頼む — 入口が無くて頼めない時は受入を飛ばさず PM に上げる ([POLICY_DEV](../../../docs/POLICY_DEV.md) §10「機種の間で UX/UI を揃える」)。

```
[os32pm → pc98emu] 依頼 <N>: <何の受入か>
開始: push と同時に pc98emu で対象の週次専用行を開始し、配布物が取れ次第、起動とゲスト項目を始める。CI 完了後に同じ run の最新 attempt の VERIFIED (計画のジョブと collect の成功) を確認し、受入の記録を揃えて land_gate を回す。CI 失敗時は受入結果を破棄して候補を組み直す。
版: <枝> <SHA> (restructure-build の run id <id>、最新 attempt <番号>、配布物 os32-<枝>-<SHA7>-a<attempt>)。使い捨ての枠を使う。
起動 FD だけの場合 (BUILD_INFO が (boot FD)): 候補の FD で起動し、ver だけを実行する。
配備 (HDD 向け): 配布物の hostdrv.tar.gz を枠の HostDrv に置く → ゲストで hsync --no-backup --fep-off → "copied=0 errors=0" まで hsync → 要れば hsync sys → reset → ver。
      ブート領域 (deploy-kernel 相当) が要る時だけ: 枠の NP21/W を止める → 枠の NHD に配備 → 起動 ([D1] の順)。
受入の項目: 1 行に 1 つ。何を打ち・何が出れば合格か (画面の文字・ログの行・数)。変異や比べる基点があれば書く。
報告: 各項目の合否と根拠 (ログの実物のパス + 最後の行、画面の文字そのまま)、ver の Commit・Image CRC と配布物の BUILD_INFO・manifest の build= の照合、確かめられなかった物は「未確認」([V4])。
後片付け: 使った枠を止め、NHD を base に戻す。
```

- 製品像の配備前に製品の木から `hostdrv/boot/kdebug.bin` を除き、起動後の `ver` を設定に合わせて確認する。KDEBUG=1 でファイルが無ければ `kdebug: rejected 2 NOT_FOUND`、KDEBUG=0 なら `kdebug: off`。
- 受入の項目は、段の票・持越し台帳 (docs/tasks/DEFERRED_TESTS.md) の行から写す。PM の推測で増やさない。
- **手で試す項目は候補が触った所だけ** (ユーザー 2026-12-17「とりあえず１、２、で」): STOP の 10 回の試しなどは STOP の経路を変えた候補だけに頼み、それ以外は acc.sh の毎回の受入に任せる。前の依頼の項目を引き継いで増やさない。
- **PowerMac のキーの長押し (繰り返し) は QEMU を `-icount` 無しで起動して数える** (ユーザー 2026-12-17「はい」): `-icount shift=auto` は 7455 の NAP やホストの負荷の間に仮想時間を伸ばし、30ms ごとの繰り返しが前景の配りの前にまとまる (OS の不具合ではない、os32powerpc の調べ・候補 int-1217j)。押し方は QMP input-send-event で down → 1.5 秒 → up、合格の目安は 30 文字以上。pc98emu の台本は `~/art/lp-hold.sh ISO CPU OUTDIR [TRIAL]` (既定は -icount 無し、比べの時だけ MODE=a)。回すのは 7450・7455 を 1 回ずつ (ユーザー 2026-12-18「はい」、-icount auto の比べや 2 回目は回さない)。
- **QEMU は週次の PowerMac の行を先に回し切り、手で試す PowerMac の項目はその後** (同じ決定): 同時 2 本の枠を手の項目が塞いで週次が待たされたため。
- 候補 SHA を `wt/int-*` に push し、`restructure-build` の同じ run の最新 attempt が選択計画の集計まで成功したことを確かめる。選択計画の対象機種の起動記録を揃えて `python3 -B tools/ci/land_gate.py <SHA> --evidence <JSON>` を回す。 依頼の run 番号と成果物名を指定して gh run download で取得し、同じ run の verified-<SHA>-a<n> の札の有無と、配布物の artifact_id・媒体名・sha256・到達点とログを報告する。
- 文書だけで媒体の無い main の受入では、依頼元で `tools/ci_fetch.sh --sha <SHA> --media-ancestor --dry-run` を使い、表示された媒体 SHA・run・attempt を渡す。PowerMac 像を使う場合は指定 run に対象の像があることも確かめる。
- **PowerMac の起動の記録も pc98emu に頼む** (ユーザー 2026-12-03「PPCもpc98emuで回せるはずでが。」)。同じ依頼に、選択計画にある `ppc-<image>-<SHA>-a<attempt>` の像 (core は KBOOT READY、powermac は LINK HEAP) を QEMU の 7450 と 7455 で起動する項目を入れ、媒体の sha256・artifact_id・到達点・ログの所在を返させる。PM の手元の QEMU は、pc98emu が使えない時の予備。
- **pc98emu は複数の候補を並列で回せる** (ユーザー 2026-12-03「複数の候補をpc98emuは並列で回せます。」)。候補の受入は push 時に、前の依頼の返事を待たずに出す (依頼番号は別々に)。main への取り込みは順に行う。
- **依頼には並列に回せる範囲を明記する** (ユーザー 2026-12-16「受け入れは並列で回せることを pc98emu に伝えて」)。受入 (req) は並べて回し、NP21/W を使う項目どうしだけ順に回す。QEMU (下の同時 2 本までの枠の中で)・週次・成果物の照合・land_gate は、それぞれの開始条件が揃い次第、他の項目と重ねてよい。並列の負荷で期限切れになった項目は単独で回し直し、並列時と単独時の両方の結果を報告する。
- **定型の受入は pc98emu の台本 `[SLOT=N] ~/art/tools/acc.sh <reqNN> <run> <前の reqNN> [d88 の sha256] [core の sha256] [powermac の sha256]`** (SLOT は 2〜5、既定 2、bootrec108b.sh・fullinstall108b.sh も同じ SLOT に従う) (2026-12-03 に pc98emu が作成): 取得 → FD の ver → PowerMac 2 像 × 2 CPU → HDD の起動記録 → CI 完了後に VERIFIED の確認、の順で頼む。台本が先に VERIFIED を待つ場合は取得と起動を分けて先に行う。core・powermac の sha256 にはそれぞれの boot.iso の値を渡す (req186)。push 時は req 番号・候補 SHA・対象行を渡し、run・attempt・配布物名・sha256 は判明次第同じ依頼に追記する。ほかの道具: `~/art/tools/d88tonfd.py`・`nfdcheck.sh` (NFD の像と全セクタ照合)、`~/art/tools/v86mouse/` (V86 のバスマウスの試験の IPL、D88 と NFD、`v86mouse.py` で /api/mouse から照合、HDD 起動で v86 -b)。
- **QEMU は同時に 2 本まで** (ユーザー 2026-12-03「qemuの枠を減らしましょうか。2にします」— 並列にした時間帯に PowerMac の時間に敏感な検査が 7 本、QEMU の観測の期限切れや USB の待ち時間切れで落ち、HDD のインストールの 1 本が約 1,850〜2,030 秒と 1 本ずつの時の約 3 倍): acc.sh の PowerMac の段は core の 2 本 (7450+7455) → powermac の 2 本の順。週次の自動も既定の並列は 2。負荷の目安はユーザー「QEMUでの並列に比べて余裕がある、並列数をもっととっても良い、QEMU1枠に付きPC98は6枠ぐらい割り当てても良い」。PM の解釈では QEMU を使わない時は NP21/W の枠 2〜8 を使える。時間に敏感な検査 (QEMU の観測の期限・USB の待ち) は、並列の負荷で落ちたら 1 本ずつで回し直して環境かコードかを決める。
- 時間を比べる走行は操作ごとに同じ並列本数に揃え、開始から終了まで本数が一定の試行だけ採用する。req189 の char・方式 0 の outer p50 は 2 本で +0.084%、単独同士の差は 0.015%。4 本で差が 0.5% を超えたら採時は 2 本にし、方式の選定では 0.5% 未満を差なしとする。
- **週次の登録検査も pc98emu で回す** (ユーザー 2026-12-03「本来は週次のCIもpc98emuで回すべきです。」、DECISIONS U62): `--gate weekly` の検査 (PowerMac のインストール・UDP の要る物など) は、PM の手元でなく pc98emu に候補の SHA と検査の id・構成・通常/--mutate の一覧で頼む。実行条件は 08_build §8-4。PC-98 の枠は同時に動く QEMU の本数に合わせる。
- **日曜の深夜の自動の週次** (U63、2026-12-03 に pc98emu が作成): 台本 `~/art/weekly/weekly.sh` (origin/main の先端を `~/ppc-wt/weekly` に detach → plan `--gate weekly --mutate` → bundle ごとに run (並列 2、ppc の bundle は `~/art/tools/.qemu.lock` の flock で 1 つずつ) → collect)。Windows タスクスケジューラ「pc98emu weekly」はユーザーが登録済み (12-04)。毎週月曜 01:00 JST (初回 12-07)、ログオン中だけ実行し、スリープは解除しない。`wsl.exe -d Ubuntu-26.04 -u hight -- ~/art/weekly/weekly_task.sh` が weekly.sh を呼ぶ。結果は `~/art/weekly/<日付>/` (STATUS・summary.md・failures.txt・bundles.tsv・logs/)。止め方: 次の回は `touch ~/art/weekly/DISABLED`、走っている回は `~/art/weekly/stop.sh`、二重の起動は flock で断る。知らせ: 月曜に pc98emu のセッションが STATUS を見て PM に送る (FAIL は回し直しでの切り分け付き、外向きの issue は使わない)。
- **PC-98 の枠 2〜5** (2026-12-03 に pc98emu が用意、U62): どれも rev108β1・clk_mult=100・標準の構成。枠 N の aidbport は 8025+100(N-1)、NP2NETSOCK は 8026+100(N-1)、ini は `C:\np21w-rev108\np21x64w-iN.ini`、NHD・起動 FD は `C:\np21w-rev108\iN\` (base は `C:\np21w-rev108\base\os32.nhd`)、HostDrv は `C:\os32-N`。ソフト 86 の c41 の ini は枠 2 だけ。pc98emu の道具: `~/art/tools/s108.sh N` (枠 N の URL・HOSTDRV_DIR)、`~/art/tools/fdslot.sh N <d88> <out>` (枠 N で FD 起動の ver → 停止 → NHD を base に戻す)。

毎回は FD・HDD の ver、hsync、selftest、boot.log と PowerMac の起動を記録する。B1・B2・C1〜C11・S1・G1・M1 の最小一式は週次で回す (U65)。以下は変更箇所に応じた追加受入の目印。

| 変更箇所 | pc98emu に頼む項目と合格の目印 |
|---|---|
| 起動 FD だけ（BUILD_INFO の `(boot FD)`） | 候補の os32_boot.d88 を FD 起動し、`ver` だけを実行。Commit・Image CRC・FD loader をログに残し、媒体の sha256・artifact_id を記録する。 |
| PC-98 配布の HDD 起動 | 候補媒体で起動し、`ver` の Commit・Image CRC を照合。媒体の sha256・artifact_id、`SERVICES_READY public=1`、selftest の成功数と `selftest_fail=0` をログに残す。 |
| FEP / SQLite | `ime info`、Shift+Space の候補表示と復元。sqlite.mod・fep.mod をそれぞれ欠いた時は利用不能の表示と `ver` の応答を確認。SQLite は `db_test` 9/9。 |
| V86 | `v86 -t` は OK。`v86 -g -t` は kdebug on で OK、off で `could not start`。 |
| kdebug | on・off の各設定が再起動後も保たれ、on で pair の CRC が像と一致し、mem・peek が応答する。 |
| exec | `math_test` 110/110 の後にシェルへ戻り `ver` が応答。t5a_display から kbd_echo・kbd_echo.bin を起動し、打鍵が表示され、q で戻る。 |
| FAT | ファイルを作成・更新し、各時刻と操作時刻の差が 2 秒以内 (FAT のディレクトリ項目の時刻は 2 秒刻みで記録されるため)。 |
| GUI / 端末 | 打鍵、GUI の出入り、端末 2 つの起動・切替・終了を確認し、終了後の leftover・audit_fail がともに 0。 |

週次の PC-98 段は `pc98min.sh`・`acc_min.py` で 16 項目を実行 (項目約 85 秒、段全体約 330 秒)。STATUS の 2 行目は `pc98-min`、`NOPC98=1` で省略。S1 は鍵盤で打ち、シリアルの owner-exit で判定する。週次診断は `tools/ops/kselftest_weekly.sh` で導入済み HDD の複製に印を置き 1 回起動する (約 37 秒、[設計](../../../docs/decisions/kdebug/KSELFTEST_SPLIT_DESIGN.md))。

hsync の終了は印のファイルを待って判定する (12-03 修正、HDD 段の実測 23 分から 3.5 分)。

## 3. pc98emu の中の流れ (向こうの型。依頼に毎回は書かない)

1. 依頼は 1 件ずつ受ける。使い捨ての 2 枠を使い、枠 1 は ef00a5f のまま保つ。
2. 使う枠の NP21W_AIDEBUG_URL と HOSTDRV_DIR を設定し、候補媒体を起動して依頼の項目を確かめる。
3. pc98emu が各項目をログの実物と照合し、ログのパスと結果を本線に返す。
4. 使った枠を止め、NHD を base の写しに戻してから次の依頼を受ける。

## 4. 結果を受けた後 (PM)

- 合格: 統合の枝の取り込み (os32-land) に進み、持越しの行は台帳から消す。受入の記録は取り込みのコミット本文か票の状態行に書く (記録だけの別のコミットは作らない、PARALLEL_BRANCHES §3)。
- 不合格: 落ちた項目の画面・ログを根拠に、astra に原因調べと修正を頼む (os32-delegate、U69)。直しのレビューは Opus の reviewer。NP21/W の側の問題 (枠の不調・道具) なら pc98emu に枠の立て直しを頼み、同じ版で回し直す。
- 未確認が残った: 持越し台帳に行を立てる (未確認のまま合格にしない)。

## 5. 今わかっている落とし穴

- 1 回目の `hsync` は出力が途中で切れることがある (`[aidebug: timeout waiting for EOT]`)。2 回目の `copied=0 errors=0` で揃ったと見る (本線の機械でも同じ)。
- 自前ビルドの NP21/W は署名が無い。Windows の Smart App Control が On だと起動できない (CodeIntegrity 3077)。
- NP21/W の ai-debug 版を更新したら、本線の `~/np21w-src` で組んだ exe を ssh で `C:\np21w` に置き、pc98emu に枠の立て直しを頼む。
  - **ssh (pc98emu、192.168.1.23:2222) がつながらない時** (2026-11-24 は時間切れ): 本線で組んだ exe を非公開のリポジトリ `ske-studio/np21w` の pre-release に添付し、pc98emu が `gh release download <tag> -R ske-studio/np21w` で取って sha256 を照らし、**別名** (例 `C:\np21w\np21x64w-keyedge.exe`) で置いて使い捨ての枠にだけ `--exe` で使う (ユーザー承認 2026-11-24「非公開 release に置く」)。pc98emu の機械には NP21/W を組む道具 (VS Build Tools・yasm・nasm) が無い。受入の台本は `np21w_ctl.py start/stop` に同じ `--exe` を渡す。一時の ini は書いて閉じてから渡す (開いたままの一時の ini は drvfs 越しに NP21/W が読めず aidebug 無しで上がる、依頼 48)。
- 新しく写した HostDrv の置き場は mtime がゲストと合わないので、最初の `hsync` は内容の比べで長くなる (1 回で揃う)。base の NHD (b81e…) は 225c257 の手前の中身なので、使う前に `hsync --no-backup` が要る。
- 負荷 (2026-11-19 の実測、Ryzen 7 7730U・16 論理): 待機中は 1 本で 1 コアの 11〜21%、`hsync -n` 中は 40〜78% を数秒。2 本同時で全体の CPU は最大 16.8%。重い試験と NHD の同時書き込みは未測定。
- 枠を切り替える時は NP21W_AIDEBUG_TOKEN_FILE を外すか、その枠の token に書き換える。
- 起動中の 1 本の写しを取ると壊れた写しになる。NHD を写す時はその枠を止める。
