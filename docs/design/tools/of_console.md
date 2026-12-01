# G4 Open Firmware の 1 行 HTTP 制御（PowerPC 設計案 r2）

> 出所: PowerPC 担当 DESIGN.final.md（2026-11-30、PM 確定版）。
> 状態: **現行 (2026-11-30)** — OF 制御器の確定設計。

ユーザーの目的地は PC-98 と同じく HDD に入れて HDD から起動 (決定一覧 U49)。PM の解釈では、この道具は経過措置の OF telnet を HTTP から 1 行ずつ操作する確認・導入の足場。

## r1→r2 の変更

- P1・§0／§7　依頼側が承認区分と出所を指定する。
- P1・§4　既知の語だけを表で照合し、追加の網診断を逐次送れるようにした。
- P1・§2／§4／§7　HDD・網の boot は通常送信とした。
- P1・§3／§6　OF 専用起動、UART0 と QMP の分離、プロセス終了判定を定めた。
- P1・§0／§2／§5　同じ ID の結果を返し、障害時の sent を固定した。
- P2・§4　装置別の write と各語の根拠、実機確認状況を記した。
- P2・§0／§6　同期前と ready の両方で拒否時の送信増分を測る。
- P2・§6　変異の失敗条件と 900 秒の束への配分を記した。
- P2・§2／§3／§5　排他的カーソル、分割一致の位置、世代切替の応答を例示した。
- P3・§1　現行ツリーを参照し、emu_agent の経路と期限を追記した。

## 0. 拒否の応答と要求単位の承認

1. 拒否は HTTP 403。入力した行をそのまま返し、理由と送信結果を区別する。
   判定は接続確認用の改行を含む一切の要求由来の送信より先に行う。

```json
{"id":"r7","line":"setenv boot-device hd","error":"policy_denied","reason":"起動先を NVRAM に保存する","sent":false}
```

2. 依頼側が PM の依頼文に承認区分と出所を明記し、ノート担当が該当要求の JSON に転記する。次は形式例であり、U49 の承認範囲は HDD 導入と起動である。

```json
{"session":"s4","id":"r8","line":"setenv boot-device hd","allow":["nvram"],"approval_ref":"〈この設定変更を承認した依頼〉"}
```

§4 の表に当たった全区分が allow に含まれ、approval_ref が空白だけでない文字列なら送る。省略時は空配列・空文字として扱う。拒否判定は接続状態の確認より先に行い、同期改行も再接続も起こさない。

## 1. 既存の入口と統合の判断

|調べた入口|実物|今回使う形|
|---|---|---|
|tools/np21w_ctl.py|GET /api/status に期限を設けて起動を待つ|接続状態と待ちの期限を公開|
|tools/np21w_mcp/server.py|POST /api/cmd に命令本文、/api/key にフォームを送る|操作は POST。OF は行と承認区分・出所を JSON で一緒に渡す|
|tools/emu_agent/agent.py|GET /api/status、POST /api/cmd（既定 90 秒、非同期待ちは 900 秒）、POST /api/key（既定 20 秒）|観測と送信の双方に期限を設ける|
|tests/support/ppc_vm.py|UART0 は file または双方向 pipe、UART1 はログ、QMP は stdio|双方向試験では既存 pipe を利用|

- POLICY_DEV §1（既存の役目）。NP21/W にはエミュレータ制御、ppc_vm にはゲスト起動と期限付き観測がある。
- 1 実装にする範囲。実機・QEMU は同じ HTTP ハンドラ、行判定、待ち、ログを共有する。PC-98 の制御器は別のまま使う。
- 計画との整合。PPC_FD_BOOT_DESIGN §0・§3・§6 の順で、同じ操作を QEMU で先に確認する。
- G4 では enet から LOADER の入口を確認し、NIC の再 open・load・後始末が可能か観測する。失敗時の方式は自前 TFTP。
- 受入の終点は仮想 CD → HDD 導入 → 一度の HDD 起動。telnet 接続や OF の load 上限測定を終点にしない。
- 参照元は /home/hight/wt/os32-v3/ppc-2s の docs/decisions/ppc/PPC_FD_BOOT_DESIGN.md と tests/support/ppc_vm.py。

## 2. HTTP の契約

接頭辞は /api。ループバックで待ち受け、応答は UTF-8 JSON。POST は application/json を受ける。

|経路|要求|成功応答の例|
|---|---|---|
|POST /send_line|下記|下記|
|GET /read?session=s4&after=18|当該世代の受信イベントを即時取得|{"events":[{"seq":19,"text":" ok"}],"next":19}|
|POST /wait_for|下記|{"matched":true,"seq":19,"offset":3}|
|GET /status|本文なし|{"session":"s4","target":"g4","backend":"telnet","state":"ready","last_seq":19,"pending":null}|
|POST /reconnect|{"session":"s4"}|{"session":"s5","state":"syncing"}|
|GET /log?after=18&limit=100|全世代の監査イベント|{"events":[{"seq":19,"kind":"rx","session":"s4","text":" ok"}],"next":19}|

```json
{"session":"s4","id":"r9","line":"printenv boot-device","timeout_ms":5000}
{"session":"s4","id":"r9","sent":true,"completion":"prompt","after_seq":19,"from_seq":20,"to_seq":24}
```

```json
{"session":"s4","after":19,"match":{"prompt":true},"timeout_ms":5000}
{"session":"s4","after":19,"match":{"text":"LOADER"},"timeout_ms":12000}
```

- 入力行は印字可能 ASCII 1〜1024 バイト。CR、LF、制御文字、空白だけの行は 400。終端は後端が一度付ける。
- timeout_ms は 1〜120000、既定 5000。読み直しで期限を延長せず time.monotonic() で測る。
- send_line は ready でのみ受理。送信直前の受信境界を採り、書込みから新しいプロンプトまで 1 要求を占有する。
- 通常はプロンプト到達で 200。これは OF が入力待ちに戻った意味であり、OF のエラー文字列も全文取得できる。
- 同じ世代で同じ id の再要求には保存した結果を返し、送り直さない。
- after_seq は送信直前の排他的境界、from_seq と to_seq は受信範囲の両端（受信なしは null）。504 後も遅着プロンプトまで次行を止める。

|事象|HTTP|sent|接続と要求の扱い|
|---|---|---|---|
|送信前のログ失敗|500|false|書込みを開始せず停止|
|部分送信、または書込み量不明で例外・EOF|502|null|接続を閉じる|
|全行と CR を書いた後の EOF／待ち満了|502／504|true|EOF は切断、満了は pending|
|書込み前の EOF|503|false|切断|
|明示 reconnect・サーバ再起動で旧世代へ要求|409|false|今回の要求は送信せず、新世代を返す。旧待機中の送信結果は中断時点で未着手 false、部分・不明 null、全量完了 true|
- boot は制御を渡す。書込み完了時に 202 と completion=handoff_pending を返し、OF への次の入力を閉じる。
- boot が OF に戻れば受信で ready に復帰。起動成功は LOADER 等の別の証跡から判定する。
- wait_for は prompt または空でない text の片方だけ。after は排他的、分割受信を連結し最初の一致末尾を返す。
- 未一致で期限に達した場合は 504 と末尾 seq。read は空配列でも 200。読取りは送信状態を変更しない。
- 例：seq 20 の "LO" と seq 21 の "ADER!" に after=19 から一致すると {"matched":true,"seq":21,"offset":4}。offset は終端イベント内の Telnet 復号後のデータ先頭から一致末尾直後までのバイト数。待機中に世代が替われば HTTP 409 {"error":"session_changed","session":"s5","previous":"s4"}。
- 世代違い・送信中への別行は 409。切断中の送信は 503。単独 read/wait 中も status を返せる。

## 3. 後端と接続状態

|後端|接続と行終端|受信|
|---|---|---|
|実機ノート → G4|socket.create_connection、Telnet NVT の CR LF|IAC を除き CR LF と CR NUL を復号|
|QEMU UART0|ppc_vm が作る uart.in に書き uart.out から読む、終端 CR|直列のバイト列を直接取り込む|

- ppc_vm に OF 専用起動関数を追加し、既存 guest() と CD 起動検査は維持する。mac99 は -nographic -prom-env auto-boot?=false -monitor none、UART0 は CI で双方向 FIFO、QMP は専用 stdio とする。
- OF プロンプト、printenv の本文、次のプロンプトを UART0 で確認する。O_RDWR の FIFO を開いたままでも子プロセスの終了を検知して reader と HTTP 待機を起こす。
- OpenBIOS が画面にしか出ていない場合は試験失敗。シリアルログにカーネルが出ても OF 疎通とは数えない。
- Telnet パーサはチャンク間に IAC、交渉引数、SB〜SE、保留 CR の状態を保持。IAC IAC はデータ 1 バイト。
- ECHO・SGA の相手側 WILL に DO、未対応の WILL に DONT、DO に WONT。状態の変化時だけ返す。
- reader は接続ごとに 1 本。復号後の列を順序付きで記録し Condition で待機者を起こす。
- disconnected → syncing → ready → waiting または handoff。EOF は受信末尾を記録し disconnected。
- 接続時はプロンプトを待つ。既に表示済みなら明示 reconnect の同期処理で空行を一度だけ送る（OF 復帰確認後）。
- 初期同期の空行と通常要求の検査を分離する。拒否、status、read、wait_for は同期を起動しない。
- 実機の ok は応答末尾の独立したプロンプトとして認識し、大文字小文字・空白・直後の入力記号は採取した機種別書式に固定。
- OpenBIOS では採取した行頭のスタック表示と入力記号まで照合。本文中の ok、命令エコー、既読の末尾は除く。
- 最初の実装で両機の生ログを固定 fixture にする。待ち期限は文字が少しずつ来ても固定。
- reconnect は旧 reader を閉じて join し、一意な新世代を採番。旧世代の待機・カーソルは新世代へ引き継がない。
- 再起動後はオペレータが OF 復帰を確かめて reconnect。起動中ゲストへ再接続の改行を繰り返さない。

## 4. 既定で断る語と承認の範囲

語は ASCII の大文字小文字を区別せず、実行語の単位で照合する。各行の当該 G4 での提供は未確認。

|語・呼出形|既定で断る理由|区分と資料の該当箇所|
|---|---|---|
|setenv、$setenv|指定変数を保存する。nvramrc の設定も含む|nvram・IEEE 1275 の各語と nvramrc 項|
|set-default、set-defaults|指定変数／全変数の既定値を復元する|nvram・IEEE 1275 の各語|
|nvalias、nvunalias|永続別名を追加／削除する|nvram・IEEE 1275 の各語|
|nvedit、nvstore|編集モードに入る／編集バッファを nvramrc に保存する|nvram・IEEE 1275 の各語、NetBSD nvedit Editor|
|reset-nvram|不揮発設定を初期化する|nvram・Apple「To continue booting, type 'mac-boot' and press return」Solution|
|write、write-blocks|既知のブロック装置への write または write-blocks の呼出し|block-write・IEEE 1275 §3.7.2、§3.7.4|

対象は行に明示したディスクパス、または既知のブロック装置インスタンスへのメソッド呼出しで識別する。NIC の write、対象不明の呼出し、照会、表に当たらない Forth は通常送信する。boot は HDD・網とも像を読む操作として送信し、引渡し後は §2 に従う。U49 に現 G4 の HDD 起動の承認がある。

[IEEE 1275](https://www.openfirmware.info/data/docs/of1275.pdf)・[Apple の OF 初期化手順への案内](https://www.una.edu/art/images/events/resetting-PRAM-or-NVRAM.pdf)・[NetBSD の nvramrc 編集と保存](https://www.netbsd.org/ports/macppc/nvedit.html)・[NetBSD/macppc ofwboot(8) の OF 起動例](https://man.netbsd.org/macppc/ofwboot.8)。

## 5. 証跡

- ローカル JSONL に seq、UTC 時刻、接続世代、要求 ID、kind を付ける。seq はファイル内で単調増加。
- tx/rx は改行前の断片も保存。生バイトは base64、表示用 text は復号後とし、交渉バイトも復元できる。
- 判定、書込み開始・完了、待ち満了、EOF を別イベントにする。拒否は元の行、理由、sent:false を policy イベントに記録する。
- 送信予定の行と approval_ref（省略時は空文字）を flush してから書き、実際の送信結果を同じ世代・ID に記録する。
- /log の limit は 1〜500、既定 100。next を after に渡して続きを取得。ファイルは実行単位で新規作成。


## 6. QEMU と登録 CI

|試験|刺激|合格条件|
|---|---|---|
|拒否|ready と未同期の各状態で setenv と既知ブロック装置の write-blocks を提出|元の行、具体的理由、403、sent:false が一致し、同期改行・交渉を含む後端送信バイト増分 0|
|承認|同じ行で区分違い、正しい区分＋空の出所、正しい区分＋出所を別 ID で送る|前二者は 403・増分 0、最後は 1 行送信し元の行と出所を記録|
|待機|エコー・本文中の ok・分割プロンプトを順に返す|最終断片までは次行が 409、受信後だけ ready|
|障害|期限切れ後の遅着、部分送信と EOF、HTTP 応答消失|期限が延びず、再要求でも書込みは高々 1 回|
|実 UART|mac99 を起動し HTTP で printenv、次に pwd|両行の応答範囲が分離し、OF の本文とプロンプトが残る|
|復帰|VM を再起動し reconnect|新世代で照会成功、旧待機は 409|

- 登録名案 ppc_of_console。小さい決定的な偽後端試験の後、実 OpenBIOS で UART 往復を必須にする。
- QEMU 起動待ちも全体期限に含め、失敗時は HTTP 結果、UART 生ログ、QEMU 終了状態を保存する。
- 登録案は core。通常実行の仮配分は偽後端 5 秒、VM 起動・往復・復帰 25 秒。全体期限 60 秒、ppc_seconds = { core = 30 } と見積もる。L4・qemu-ppc として登録末尾に追加した場合、ppc-guest-4 の既登録分 182 秒との束合計は 212／900 秒（登録時に通常実行を計測し重みと配置を再計算）。
- 変異 1 は拒否表の NVRAM 判定を外し、403 の具体的理由または送信数の違いで検出する。
- 変異 2 は approval_ref の非空判定を外す。正しい区分だけを付けた行が 403 を失い、送信増分が正になる条件で失敗する。
- 変異 3 はプロンプト前に ready にする。最後のプロンプト断片を保留して第 2 行を送り、409 以外または送信増分が正なら失敗する。
- 実装時に python3 -B -m tests.infra.ci run --check ppc_of_console --mutate を実行する。
- 実機の網起動、HDD 内容、G4 の再起動は QEMU の合格から推定せず、§7 の依頼で証跡を得る。

## 7. 置き場と本線 PM への引渡し

|提案ファイル|責務|
|---|---|
|tools/of_console/server.py|HTTP 経路と起動引数|
|tools/of_console/session.py|状態、プロンプト判定、待ちと期限|
|tools/of_console/telnet.py|G4 接続、Telnet 復号・交渉|
|tools/of_console/uart.py|QEMU pipe の入出力|
|tools/of_console/policy.py|行の分類、対象と承認範囲の照合|
|tools/of_console/journal.py|時刻付き送受信記録、カーソル検索|
|tests/ 以下の登録検査|§6 の後端試験と mac99 試験。ppc_vm の起動処理を利用|

os32pm への依頼文の骨子（PowerPC 担当 → 本線 PM → 同じスイッチの Ubuntu ノート）。

実機ノートでは G4 の電源を入れた後に holder を一度だけ起動し、その後で server を起動する。更新時は holder を動かしたまま server だけを入れ直す。起動コマンドは §9 を参照。

1. 「G4 の OF 制御器を main の〈SHA〉で配置してください。U49（2026-11-30）、対象は現内蔵 HDD です。」
2. 配布物は標準 Python 3 のホストツール。検証済み像の SHA、CI 結果、対象 G4 と媒体識別情報を添える。
3. ノートで指定 SHA を確認し、同じ版のツールを起動。HTTP は localhost、後端は依頼記載の G4。
4. 初回配置では G4 のプロンプトを含む生ログを保存し、fixture 用に返す。status → printenv boot-device → 拒否試験 → /log を確認。拒否試験は未承認行、送信 0 を確認する。
5. 指定の enet 起動を観測し、導入後に依頼先の HDD から一度 boot する。表に当たる操作を別途依頼するときは PM が allow と approval_ref を依頼文に記す。
6. 切断時は送信を繰り返さず、状態・末尾 seq を報告。物理操作はユーザー、再起動後は OF に再接続する。
7. 証跡は ~/os32-tmp/evidence/〈日付〉/〈名札〉/。SHA、各段の結果、プロンプト、送受ログの所在を返す。

## 8. 未決

ユーザー判断を要する項目は 0 件。プロンプトの正確なバイト列と UART の OF 入出力設定は実装時に §6 で確定する。

反論：0 件。

## 確定 (2026-11-30、sol 第 2 回の条件を PM が反映)

- P1 (§0・§2・§6) 同じ id の再要求: 現世代の同じ id を、ready・承認の判定より先に照会する。処理中なら初回の結果を待って同じ結果を返し、完了済みなら保存済みの結果を返す (どちらも送り直さない)。409 は別の id の要求が処理中の時だけ返す。障害試験に「初回が完了する前に同じ id が届く」を足す。
- P2 (§0・§3・§6) 拒否の試験: 偽の後端で相手から始まる telnet の交渉を止め、同期の改行も含めて、後端に送られたバイトの総増分が 0 であることを測る (未同期・ready の両方)。
- P2 (§2・§6) boot の 202: 偽の後端で、全量を書いた直後に 202 を返すこと、引き渡し中に別の行を送ると 409 で送信増分が 0 であること、新しい OF のプロンプトを受けた後に ready に戻ることを試験に足す。

## 実装の段で PM が埋めた欠け (2026-11-30)

- §4 の write の判定: インスタンスハンドルを装置に対応付けない。行の中に `write-blocks`、または `write` を `$call-method`・`call-method` で呼ぶ形が含まれれば、呼び先にかかわらず区分 block-write として扱う (allow に block-write と approval_ref が要る)。NIC への手入力の write はまれで、要る時は allow で通す。事故の防止には足りる。
- §3 のプロンプトの根拠: QEMU mac99 の UART0 で観測した `\r\n0 > ` (応答の末尾) を初版の判定と fixture の根拠にする。判定は `\r?\n[0-9]+ > ` と ` ok\r?\n` の両方を受ける。G4 の生ログは、実機ノートへの最初の配置の時に道具のログとして採り、その後で G4 の fixture を足す (配置の依頼に書く)。
- CLI の UART は方向別に FIFO を開き、最後の書き手が閉じた時に EOF を検知する。起動側が別に書き手を保持する場合は、全量送信済みの保留要求は期限に 504・sent:true を返す。

## 8. ページャへの応答

受信末尾の行が `More [<space>,<cr>,q] ?`（前後の空白・改行を許容）なら、
`GET /api/status` は `state="pager"` と `pager=true` を返す。
同じセッションの `POST /api/pager` は JSON の `session` と `key` を受け取る。
`key` は `"q"`、`" "`、`"\r"` のいずれかで、他の値は 400。ページャ待ち以外は 409 で送信量はゼロ。
受理時はその 1 バイトを送り、journal の tx に記録して waiting に戻る。
次の More で再び pager、ok プロンプトで ready となる。プロンプト到着時に待機中の
send_line は 200 で完了し、期限切れの要求は 504 を保持する。

## 9. G4 の Telnet 接続を保持する holder

OF 3.4f1 は電源投入後に Telnet 接続を一度だけ受け付ける。実機ノートでは G4 の電源を入れた後、先に `python3 -m tools.of_console.holder --telnet G4_HOST` を一度だけ起動する。別の端末で `python3 -m tools.of_console.server --holder 127.0.0.1:8091 --journal of.jsonl` を起動する。server は起動ごとに新しい journal ファイル名を指定して、いつでも入れ直せる。その間も holder は起動したままにする。

holder はループバックで server を一つ受け付け、新しい接続が来たら前の接続を閉じる。Telnet のバイトを双方向に中継し、交渉への応答・復号・プロンプト判定は server が行う。server に未送信の出力は最新 64 KiB を保持し、古い分を捨てたときはバイト数をログに残す。API の reconnect は holder につなぎ直す。G4 側が切れたら holder は理由を記録して終了する。

切断・交代時には旧 server の未送信コマンドを捨てる。G4 に届いたコマンドの断片はそのまま残る。旧 server に一部を渡した出力は残りを捨て、そのバイト数を記録する。次の server にはまだ送信を始めていない出力だけを渡す。server が読み止めても G4 の受信を続け、満杯のときも EOF で終了する。

- (2026-12-01 PM 決定) server が閉じる前に書き終えたバイトは、server が生きている間に送った正当な入力として G4 に届けてよい (TCP の順序どおり、FIN の手前のデータ)。捨てるのは、holder が切断を検知した時点でまだ G4 に送っていない分だけ。holder は server からの読みを止めず (EOF をすぐ見る)、G4 が受け取らない間に 64 KiB を超えた server の入力は捨てて量を記録する (シングルユーザーで 64 KiB の先打ちはしない)。sol の holder のレビュー 5 回目の指摘 (FIN の手前のデータが G4 に届く) は、この扱いで閉じる。
