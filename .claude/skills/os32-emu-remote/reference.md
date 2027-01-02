# os32-emu-remote の参考 — pc98emu の構成・台本・負荷

PM の手順と依頼の型は [SKILL.md](SKILL.md)。ここは pc98emu の側の構成・台本・実測で、依頼のたびには読まなくてよい。

## 1. 構成 (2026-11-19 に作り、2026-12-03 に枠 2〜5 を rev108 で作り直した)

| 物 | 所在 |
|---|---|
| セッション | Remote Control の `pc98emu` (名前は変わり得るので毎回 `ListAgents`)。役は受付・受入・ログの照合 |
| 機械 | Windows 11 + WSL2 (mirrored)、16 コア。Smart App Control は Off (自前ビルドの無署名の NP21/W を動かすため、ユーザーが 2026-11-19 に切った) |
| リポジトリ | 向こうの `~/os32-v3` (読むだけ、push しない)。GitHub は**読み取りだけの権限** (Contents・Actions を Read-only の fine-grained token。push・PR・CI の起動はしない) |
| 像 | **restructure-build の配布物** (`os32-<枝>-<SHA7>-a<attempt>`) を `gh run download` で取る。受入に使う像は配布物だけ。クロスコンパイラは入っていて、週次の行と試験用のプログラムは向こうで組む |
| NP21/W | `C:\np21w-rev108` (標準は rev108beta8、本線の機械から写した ai-debug 版の exe・ROM・ini。2026-11-19 の初めの置き場は `C:\np21w`)。ROM と NHD は著作権物・作業物なので**外へ出さない** (GitHub にも上げない) |
| 枠 | 受入に使うのは枠 2〜5 (下の §2 の「PC-98 の枠 2〜5」)。枠 N の デバッグの API は `aidbport=8025+100(N-1)`、LAN の口は `NP2NETSOCK=127.0.0.1:8026+100(N-1)` (host agent の待ち受けも同じ番号)。**8025〜8028 の連番にしない** — mirrored の WSL は loopback を共有するので、枠 2 の API が 8026 で待つと枠 1 の LAN の口がそこへつながる (2026-11-19 の試しで判明)。 |
| 元の NHD | `C:\np21w-rev108\base\os32.nhd` (読むだけ)。枠の NHD はここから戻す |
| 本線からの ssh | `ssh pc98emu` (LAN、`hight@192.168.1.23:2222` の WSL の sshd、鍵だけ) と `ssh pc98emu-ts` (tailscale、同じポート)。どちらも `~/.ssh/config`。LAN が時間切れの時は `pc98emu-ts` を使う。使ってよいのは git を通せない物を置く時だけ (DECISIONS U83) |

## 2. 台本と枠

- **定型の受入は pc98emu の台本 `~/art/tools/acc.sh`**。毎回の項目は SKILL.md §2 と U186。`GUI=0`・`HSYNC2=0`・`CPU7455=1`・`NOCORE=1` で要る段だけを選ぶ。配布物の取得と SHA256SUMS の照合 → NP21/W の段 → 枠を止めて base に戻す → PowerMac の段 (合格の目印は `Loading shell` の行) → evidence.json と land_gate の順。**NP21/W の段と QEMU の段は同時に動かさない**。
- **週次の行の台本 `[MUT=1 SFX=r2] ~/art/tools/weekrows.sh <出力先> <候補の複製>`** (行は `<出力先>/rows.txt` に「check config」、2026-12-19): 2 行ずつ並べ、席ごとに私用の複製を持つ。QEMU は**1 台 = 1 席で同時に 2 席まで**、席は `~/art/tools/qseat.sh <0|1|2> <命令>` で取る (acc.sh・weekly.sh・lp-hold.sh・run.sh とも同じ席)。期限切れ (QEMU observation deadline expired) の行は最後に単独で 1 回やり直し、`expired-<SFX>.txt` に 1 回目の時刻・その時の枠と QEMU の数・両方の結果を残す。やり直しで通った行は PM が持越し台帳に揺れの行として立てる。変異の回 (MUT=1) は月曜の週次だけ (DECISIONS U98)。 前もって作業木で `git submodule update --init os32-userland` をする。main に入った後に回す時は `OS32_KAPI_BASE=<1 つ前の main>` を渡す (無いと自分自身と比べる)。PowerMac のクロスは `PPC_CROSS_DIR` で今の組を指す (古い組は `receipt builder differs` で断られる)。
- **QEMU は同時に 2 本まで** (ユーザー 2026-12-03「qemuの枠を減らしましょうか。2にします」— 並列にした時間帯に PowerMac の時間に敏感な検査が 7 本、QEMU の観測の期限切れや USB の待ち時間切れで落ち、HDD のインストールの 1 本が約 1,850〜2,030 秒と 1 本ずつの時の約 3 倍)。週次の自動も既定の並列は 2。負荷の目安はユーザー「QEMUでの並列に比べて余裕がある、並列数をもっととっても良い、QEMU1枠に付きPC98は6枠ぐらい割り当てても良い」。使う枠は NP21/W が 2〜5、QEMU が 2 本で、両方を同時に動かさない (ユーザー 2026-12-19「それならばpc98とqemuを直列に」)。時間に敏感な検査 (QEMU の観測の期限・USB の待ち) は、並列の負荷で落ちたら 1 本ずつで回し直して環境かコードかを決める。
- 時間を比べる走行は操作ごとに同じ並列本数に揃え、開始から終了まで本数が一定の試行だけ採用する。req189 の char・方式 0 の outer p50 は 2 本で +0.084%、単独同士の差は 0.015%。4 本で差が 0.5% を超えたら採時は 2 本にし、方式の選定では 0.5% 未満を差なしとする。
- **自動の週次** (**2026-12-28 からユーザーの指示で休み**。再開もユーザーの指示、U63、2026-12-03 に pc98emu が作成): 台本 `~/art/weekly/weekly.sh` (origin/main の先端を `~/ppc-wt/weekly` に detach → plan `--gate weekly --mutate` → bundle ごとに run (並列 2、QEMU は qseat.sh の 2 席) → collect)。Windows タスクスケジューラ「pc98emu weekly」はユーザーが登録済み (12-04)。毎週月曜 01:00 JST (初回 12-07)、ログオン中だけ実行し、スリープは解除しない。`wsl.exe -d Ubuntu-26.04 -u hight -- ~/art/weekly/weekly_task.sh` が weekly.sh を呼ぶ。結果は `~/art/weekly/<日付>/` (STATUS・summary.md・failures.txt・bundles.tsv・logs/)。止め方: 次の回は `touch ~/art/weekly/DISABLED`、走っている回は `~/art/weekly/stop.sh`、二重の起動は flock で断る。知らせ: 月曜に pc98emu のセッションが STATUS を見て PM に送る (FAIL は回し直しでの切り分け付き、外向きの issue は使わない)。
- **PC-98 の枠 2〜5** (2026-12-03 に pc98emu が用意、U62): どれも rev108beta8・clk_mult=100・標準の構成。枠 N の aidbport は 8025+100(N-1)、NP2NETSOCK は 8026+100(N-1)、ini は `C:\np21w-rev108\np21x64w-iN.ini`、NHD・起動 FD は `C:\np21w-rev108\iN\` (base は `C:\np21w-rev108\base\os32.nhd`)、HostDrv は `C:\os32-N`。ソフト 86 の c41 の ini は枠 2 だけ。pc98emu の道具は `~/art/tools/slot2/slot` (枠の鍵、ini の仮の写し、NHD を base に戻す事までを受け持つ)。`slot` で打てるのは 1 行 64 字まで。NP21/W の鍵の押し続けは、くり返しを出さない。

週次の PC-98 段は `pc98min.sh`・`acc_min.py` で 14 項目を実行 (項目約 85 秒、段全体約 330 秒)。STATUS の 2 行目は `pc98-min`、`NOPC98=1` で省略。S1 は鍵盤で打ち、シリアルの owner-exit で判定する。週次診断は `tools/ops/kselftest_weekly.sh` で導入済み HDD の複製に印を置き 1 回起動する (約 37 秒、[設計](../../../docs/decisions/kdebug/KSELFTEST_SPLIT_DESIGN.md))。

hsync の終了は印のファイルを待って判定する (12-03 修正、HDD 段の実測 23 分から 3.5 分)。

## 3. pc98emu の中の流れ (向こうの型。依頼に毎回は書かない)

1. 依頼は並べて受けてよい (SKILL.md §2 の並列の範囲)。依頼ごとに使い捨ての枠 (2〜5) を割り当てる。NP21/W と QEMU は同時に動かさない。
2. 使う枠の NP21W_AIDEBUG_URL と HOSTDRV_DIR を設定し、候補媒体を起動して依頼の項目を確かめる。
3. pc98emu が各項目をログの実物と照合し、ログのパスと結果を本線に返す。
4. 使った枠を止め、NHD を base の写しに戻してから次の依頼を受ける。

## 4. 今わかっている落とし穴

- `echo $?` は調べる命令のすぐ後に打つ。間に `cls` などを挟むと、その終了値を読む。下稽古で、失敗する命令の後に 0 以外が読める事を 1 回見る。
- NP21/W の Cirrus では `gfxmode list` が `640x480 8bit` の 1 行だけで、`gfxmode test 8` (浅い色) は試せない。QEMU の PowerMac は of_fb なので、Rage 128 の画面も見られない。どちらも実機で見る。
- PC-98 の動画の速さと飛ばしは、PM が手元の hal-emu で見る。pc98emu の毎回の項目には入れない。
- 1 回目の `hsync` は出力が途中で切れることがある (`[aidebug: timeout waiting for EOT]`)。その時はもう 1 回打ち `copied=0 errors=0` を確かめる。毎回の 2 回目は hsync・ファイルシステムを触った候補だけ (U186)。
- 自前ビルドの NP21/W は署名が無い。Windows の Smart App Control が On だと起動できない (CodeIntegrity 3077)。
- NP21/W の ai-debug 版を更新したら、本線の `~/np21w-src` で組んだ exe を ssh で pc98emu の NP21/W の置き場 (§1) に置き、pc98emu に枠の立て直しを頼む。
  - **ssh (pc98emu、192.168.1.23:2222) がつながらない時** (2026-11-24 は時間切れ): 本線で組んだ exe を非公開のリポジトリ `ske-studio/np21w` の pre-release に添付し、pc98emu が `gh release download <tag> -R ske-studio/np21w` で取って sha256 を照らし、**別名** (例 `C:\np21w\np21x64w-keyedge.exe`) で置いて使い捨ての枠にだけ `--exe` で使う (ユーザー承認 2026-11-24「非公開 release に置く」)。pc98emu の機械には NP21/W を組む道具 (VS Build Tools・yasm・nasm) が無い。受入の台本は `np21w_ctl.py start/stop` に同じ `--exe` を渡す。一時の ini は書いて閉じてから渡す (開いたままの一時の ini は drvfs 越しに NP21/W が読めず aidebug 無しで上がる、依頼 48)。
- 新しく写した HostDrv の置き場は mtime がゲストと合わないので、最初の `hsync` は内容の比べで長くなる (1 回で揃う)。base の NHD の中身は古い版のことがあるので、使う前に `hsync` が要る。
- 負荷 (2026-11-19 の実測、Ryzen 7 7730U・16 論理): 待機中は 1 本で 1 コアの 11〜21%、`hsync -n` 中は 40〜78% を数秒。2 本同時で全体の CPU は最大 16.8%。重い試験と NHD の同時書き込みは未測定。
- 枠を切り替える時は NP21W_AIDEBUG_TOKEN_FILE を外すか、その枠の token に書き換える。
- 起動中の 1 本の写しを取ると壊れた写しになる。NHD を写す時はその枠を止める。
