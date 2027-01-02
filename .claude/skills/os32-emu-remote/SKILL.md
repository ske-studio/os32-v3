---
name: os32-emu-remote
description: NP21/W の受入 (エミュレータの試験) を、別の機械のエミュレータ専用のセッション (pc98emu) に頼む。CI の配布物の SHA と受入の項目を渡し、pc98emu が依頼ごとの使い捨ての枠で回し、ログの実物で照合して返す。統合の枝の受入・持越しの NP21/W の確かめで使う。本線の機械の NP21/W を直に叩く時は run-os32、実機は os32-realhw-update。
---

# os32-emu-remote — NP21/W の受入を別の機械 (pc98emu) に頼む

ユーザー決定 2026-11-19 (「同じネットワーク内の別マシンに np21/w を動かしてエミュレータのテストはそちらに」「そちらにもエミュレータエージェントを用意してそちらで確認させる」「各版ごとにサブエージェントを立ち上げて実施させる」)。
目的は本線の機械 (codex とビルド) と NP21/W の CPU の取り合いを無くすことと、版ごとの受入を使い捨ての枠で確かめること。

## 0. 構成

セッションは Remote Control の `pc98emu` (名前は変わり得るので毎回 `ListAgents`)。機械・NP21/W の置き場・枠・ssh の別名 (`pc98emu`・`pc98emu-ts`)・台本・負荷は [reference.md](reference.md)。

## 1. PM がしてよいこと・しないこと

- **してよい**: `SendMessage` で依頼する。ssh・scp で **git を通せない物を置く** (NP21/W の更新・NHD の元の写しの差し替え) ことだけ (DECISIONS U83)。依頼の文面・状態の確認・進み・結果 (RESULT・evidence・land_gate のログ) は SendMessage でやり取りし、置いた物の sha256 も向こうに照らして返させる。
- **しない**: ssh で配備・`hsync`・再起動・受入の台本を直に流すこと、ssh で向こうのファイルを読むこと (U83)。依頼の記録が向こうに残らず、何を確かめたかが追えなくなる (実機ノートで 2026-10-30 に起きた失敗と同じ、[os32-realhw-update](../os32-realhw-update/SKILL.md))。
- 承認: NP21/W の上の試験は承認が要らない (ROLES §6)。枠の NHD の上書き・戻しも同じ。枠の ini は [ROLES §6](../../../docs/tasks/agents/ROLES.md) の承認範囲に従う。向こうの機械の設定 (sshd・ファイアウォール・Smart App Control) を変えるのはユーザーの操作。

## 2. 依頼の形 (この順で書く)

毎回の項目と land_gate は pc98emu に頼む。それ以外で手元の NP21/W で確かめた項目は頼まず、済んだ項目を 1 行で挙げて残りだけを頼む (DECISIONS U192)。

> 受入の手順は利用者の入口 (シェルのコマンド・GUI の操作) で書く。他の機種と同じ機能は、同じ手順・同じ期待で頼む — 入口が無くて頼めない時は受入を飛ばさず PM に上げる ([POLICY_DEV](../../../docs/POLICY_DEV.md) §10「機種の間で UX/UI を揃える」)。

```
[os32pm → pc98emu] 依頼 <N>: <何の受入か>
開始: ROLES §0「取り込みの順」の流れ (U150 で起動が要る時は配布物が取れ次第に毎回の項目、CI 完了後に VERIFIED と land_gate。main に入れた後に手の項目と週次専用の行)。
版: <枝> <SHA> (restructure-build の run id <id>、最新 attempt <番号>、配布物 os32-<枝>-<SHA7>-a<attempt>)。使い捨ての枠を使う。
起動 FD だけの場合 (BUILD_INFO が (boot FD)): 候補の FD で起動し、ver だけを実行する。
配備 (HDD 向け): 配布物の hostdrv.tar.gz を枠の HostDrv に置く → ゲストで hsync --fep-off → (hsync・ファイルシステムを触った候補だけ、もう 1 回で "copied=0 errors=0"、U186) → 要れば hsync sys → reset → ver。
      ブート領域 (deploy-kernel 相当) が要る時だけ: 枠の NP21/W を止める → 枠の NHD に配備 → 起動 ([D1] の順)。
依頼は 2 つに分けて書く: **A 取り込みの条件** (毎回の項目 + land_gate。通り次第 ACCEPTED を返してもらう) と **B 入れた後** (手の項目。出た物はすぐ知らせてもらう)。並べる順は、どの候補の物でも **A が必ず先**。**C 週次専用の行**は、機能の最後の候補で、触った行を 1 回頼む (U184)。main の先端で和集合をまとめて回す 1 日 2 回の物は、ユーザーが止めている間は頼まない。落ちた行だけ、間の版を二分して原因の候補を探す (U100・U101・U130)。
毎回の項目の要/不要: GUI <要/不要>・hsync 2 回目 <要/不要>・7455 <要/不要> (U186)。
受入の項目: 1 行に 1 つ。何を打ち・何が出れば合格か (画面の文字・ログの行・数) と期待の出所 (設計の節・U 番号・ユーザーの言葉の日付)。変異や比べる基点があれば書く。
繰り返す項目 (試験・測定): 内容 / 1 回の単位 / 回数と止める条件 (回数の根拠も) / 時間 (測っていなければ「未確認」) / 何を決めるか (DECISIONS U92)。
ini の変更が要る項目: os32-emu-config の派生の操作の名前 (例 `ram-8mb`) で書き、原本の sha256 の一致を記録させる。
報告: 各項目の合否と根拠 (ログの実物のパス + 最後の行、画面の文字そのまま)、ver の Commit・Image CRC と配布物の BUILD_INFO・manifest の build= の照合、確かめられなかった物は「未確認」([V4])。
後片付け: 使った枠を止め、NHD を base に戻す。
```

- 製品像の配備前に製品の木から `hostdrv/boot/kdebug.bin` を除き、起動後の `ver` を設定に合わせて確認する。KDEBUG=1 でファイルが無ければ `kdebug: rejected 2 NOT_FOUND`、KDEBUG=0 なら `kdebug: off`。
- 受入の項目は、段の票・持越し台帳 (docs/tasks/DEFERRED_TESTS.md) の行から写す。PM の推測で増やさない。期待には出所を付け、設計に無い期待 (他の OS・IME の慣習) は頼まない (DECISIONS U78、スキル os32-ledger §1)。
- **ini の変更が要る項目**: 試験のための一時の変更は、1 件ごとの確認が要らない (ユーザー 2026-12-24、pc98emu で直接)。写しで行い、原本の sha256 を前後で記録し、終わったら戻す。恒久の変更は含まない。派生の操作に無い構成は頼まない (os32-emu-config)。
- **手で試す項目は候補が触った所だけ** (ユーザー 2026-12-17「とりあえず１、２、で」): STOP の 10 回の試しなどは STOP の経路を変えた候補だけに頼み、それ以外は acc.sh の毎回の受入に任せる。前の依頼の項目を引き継いで増やさない。
- **PowerMac のキーの長押し (繰り返し) は QEMU を `-icount` 無しで起動して数える** (ユーザー 2026-12-17「はい」): `-icount shift=auto` は 7455 の NAP やホストの負荷の間に仮想時間を伸ばし、30ms ごとの繰り返しが前景の配りの前にまとまる (OS の不具合ではない、os32powerpc の調べ・候補 int-1217j)。押し方は QMP input-send-event で down → 1.5 秒 → up、合格の目安は 30 文字以上。pc98emu の台本は `~/art/lp-hold.sh ISO CPU OUTDIR [TRIAL]` (既定は -icount 無し、比べの時だけ MODE=a)。回すのは 7450・7455 を 1 回ずつ (ユーザー 2026-12-18「はい」、-icount auto の比べや 2 回目は回さない)。
- **main に入れた後の順は、手の項目 → まとめた週次専用の行** (U101・U130): 手の項目は新しい機能の不具合を早く見つけるため先に。QEMU の同時 2 本の枠は、手の項目が空いた所から行に渡す。
- land_gate を pc98emu で回す時は、依頼の run 番号と成果物名を指定して gh run download で取得し、同じ run の verified-<SHA>-a<n> の札の有無と、配布物の artifact_id・媒体名・sha256・到達点とログを報告する。
- 文書だけで媒体の無い main の受入では、依頼元で `tools/ci_fetch.sh --sha <SHA> --media-ancestor --dry-run` を使い、表示された媒体 SHA・run・attempt を渡す。PowerMac 像を使う場合は指定 run に対象の像があることも確かめる。
- **起動が要る時は PowerMac の起動の記録も pc98emu に頼む** (ユーザー 2026-12-03「PPCもpc98emuで回せるはずでが。」)。同じ依頼に、選択計画にある `ppc-<image>-<SHA>-a<attempt>` の像 (powermac。到達点は `Loading shell` の行) を QEMU の 7450 で起動する項目を入れ (7455 は CPU の判定・起動の土台を触った時だけ、U186)、媒体の sha256・artifact_id・到達点・ログの所在を返させる。PM の手元の QEMU は、pc98emu が使えない時の予備。
- **pc98emu は複数の候補を並列で回せる** (ユーザー 2026-12-03「複数の候補をpc98emuは並列で回せます。」)。候補の受入は push 時に、前の依頼の返事を待たずに出す (依頼番号は別々に)。main への取り込みは順に行う。
- **依頼には並列に回せる範囲を明記する** (ユーザー 2026-12-16「受け入れは並列で回せることを pc98emu に伝えて」)。受入 (req) は並べて回してよい。NP21/W は枠 2〜5 を並べ、QEMU は同時 2 本まで。**NP21/W と QEMU は同時に動かさない** (週次の QEMU の行も同じ)。成果物の照合と land_gate は、揃い次第ほかと重ねてよい。**回し直すのは、並列の負荷で期限切れになった項目だけ**で、単独で 1 回にし、両方の結果を報告する。ほかの FAIL は回し直さずに報告する。依頼の文に違う指示があれば、そちらに従う。
- **QEMU は同時に 2 本まで** (ユーザー 2026-12-03「qemuの枠を減らしましょうか。2にします」)。定型の受入の台本 (`acc.sh`)・枠 2〜5・負荷の目安・日曜の自動の週次は [reference.md](reference.md) §2。
- **週次の登録検査も pc98emu で回す** (ユーザー 2026-12-03「本来は週次のCIもpc98emuで回すべきです。」、DECISIONS U62): `--gate weekly` の検査 (PowerMac のインストール・UDP の要る物など) は、PM の手元でなく pc98emu に、SHA と検査の id・構成の一覧で頼む (上の C)。**変異の回は月曜の週次にまとめる** (DECISIONS U98)。実行条件は 08_build §8-4。PC-98 の枠は同時に動く QEMU の本数に合わせる。

両機種の Full でカーネルの試験は、文字のシェルで `source /test/kernel.sh`（GUI の端末では子を起こす試験が断られて FAIL になる。遠隔は `python3 tools/rshell.py --timeout 120 --status cmd 'source /test/kernel.sh'`）。終了値 0 と末尾の `kernel: PASS 本数` を照合する。

PM が `land_gate.py --needs-boot origin/main` で不要と確認した時は両機種の毎回の項目を省く (U150)。必要な時は FD・HDD の ver、hsync、selftest と PowerMac の起動 (7450) を記録する。GUI の出入りは GUI・シェル・描画、2 回目の hsync は hsync・ファイルシステム、7455 は CPU の判定・起動の土台を触った候補だけ。起動の記録の比べと温度の記録はしない (U186)。B1・B2・C2・C4〜C11・S1・G1・M1 の最小一式は週次で回す (U65)。以下は変更箇所に応じた追加受入の目印。

| 変更箇所 | pc98emu に頼む項目と合格の目印 |
|---|---|
| 起動 FD だけ（BUILD_INFO の `(boot FD)`） | 候補の os32_boot.d88 を FD 起動し、`ver` だけを実行。Commit・Image CRC・FD loader をログに残し、媒体の sha256・artifact_id を記録する。 |
| PC-98 配布の HDD 起動 | 候補媒体で起動し、`ver` の Commit・Image CRC を照合。媒体の sha256・artifact_id、`SERVICES_READY public=1`、selftest の成功数と `selftest_fail=0` をログに残す。 |
| FEP / SQLite | `ime info`、Shift+Space の候補表示と復元。sqlite.mod・fep.mod をそれぞれ欠いた時は利用不能の表示と `ver` の応答を確認。SQLite は `db_test` 9/9。 |
| V86 | `v86 -t` は OK。`v86 -g -t` は kdebug on で OK、off で `could not start`。 |
| kdebug | on・off の各設定が再起動後も保たれ、on で pair の CRC が像と一致し、mem・peek が応答する。 |
| exec | `hello` の KAPI OK 表示 の後にシェルへ戻り `ver` が応答。t5a_display から sndl_test・sndl_test.bin を起動し、PASS 表示後に戻る。 |
| FAT | ファイルを作成・更新し、各時刻と操作時刻の差が 2 秒以内 (FAT のディレクトリ項目の時刻は 2 秒刻みで記録されるため)。 |
| GUI / 端末 | 打鍵、GUI の出入り、端末 2 つの起動・切替・終了を確認し、終了後の leftover が 0。KDEBUG=1 では audit_fail が 0、KDEBUG=0 では `unmeasured` で可。 |

週次の PC-98 段の台本と所要は [reference.md](reference.md) §2。

## 4. 結果を受けた後 (PM)

- 合格: 統合の枝の取り込み (os32-land) に進み、持越しの行を閉じる (os32-ledger §3)。受入の記録は取り込みのコミット本文か票の状態行に書く (記録だけの別のコミットは作らない、PARALLEL_BRANCHES §3)。
- 不合格: 落ちた項目の画面・ログを根拠に、原因調べと修正を sol に頼む (os32-delegate、U86)。直しのレビューは Opus の reviewer。NP21/W の側の問題 (枠の不調・道具) なら pc98emu に枠の立て直しを頼み、同じ版で回し直す。
- 未確認が残った: 持越し台帳に行を立てる (未確認のまま合格にしない)。

落とし穴 (hsync の切れ・署名・exe の置き場・NHD の写し) と pc98emu の中の流れは [reference.md](reference.md) §3・§4。
