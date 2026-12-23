# tools/host_agent.py — Host Services のホスト側常駐

> 状態: **現行 (2026-11-18)** — 出所: NET_HOSTSVC_DESIGN・TASK_NET_HOSTSVC (要約して移した)
ソース: `tools/host_agent.py`・`tools/host_linux.py`・`tools/host_services.py`・`tools/host_notify.py`・`tools/lan_bridge.py`

EtherType 0x88B5 のリンクを介してクリップボードや印刷などを扱う。

## ネットワーク越しの Host Services (Linux・82557 の実機)

- 要求の名前の読み替え・LIST・404/501 は [tools/host_services](host_services.md)、知らせと ALIVE とホストの世代は [tools/host_notify](host_notify.md)。HELLO の応答に世代と ALIVE の番号を付ける (旧い長さの OS32 も受ける)。
- 時刻 (`TIME`) と HTTP 取得 (`GET`・`os32.http`) は従来の処理 (`_service_now`・`_service_get`)。HTTP・TLS・DNS はホストだけが行う。`--file-root` の他に許可リストを足さない。`TIME` はホストのローカル時刻の秒の文字列で、UTC のずれ・世代は運ばない。
- クリップボード `--clip` (既定 `auto`): `win32clipboard` があれば win32、`clip.exe`・`powershell.exe` があれば wsl、Linux では `auto` のまま `tools/host_linux.py` の `clip_start` が Wayland (`WAYLAND_DISPLAY` があれば `wl-copy`・`wl-paste`) か X11 (`DISPLAY` があれば `xclip`) を選ぶ。コマンドも表示の server も無ければ 503 (表示の無いノートでは 503 が正しい結果)。UTF-8、PUT は 4KB まで、GET は 64KB で UTF-8 の境目で切る。
- 印刷: `--printer` を付けると Linux では CLOSE で `lp` の stdin に非同期で流す (`print_start`、shell を通さない argv)。raw は `lp -o raw` で、Linux の `--printer` の時だけ (それ以外は 501)。ジョブ番号と STATUS の queued/done/error はエージェントが持つ。CUPS が無ければ 503 (`ServiceUnavailable`)。
- 長い処理 (HTTP・印刷) は、OS32 の STATUS に制御の PROCESSING で答え続ける。OS32 の要求の期限 (相手が 1000ms 進まなければ `HOSTDOWN`) はこれで延びる (`docs/design/net/link_host_api.md`)。答えなければ延びない。
- 実機 (設定の `backend=bridge`) では host_agent が物理 NIC を直に持つ (下の「NIC を直に持つ口」)。service は host_agent だけを起こし、`--iface` と `--mac` (NIC の MAC) を渡す。lan_bridge.py は手で使う道具 (両方向の pcap・promiscuous) で、link と [生の SFS](lanfs_host.md) を双方向に通す。TCP の口 (np21w、手で使う橋) では両端で TCP_NODELAY を使う。
- agent と service の `--root DIR` (agent では --file-root も可)、`--allow-write PATH` (複数可)、`--iso FILE` はそれぞれ設定に優先する。info の root と allow_write は実効の公開先と書込み許可の有無。
- 確かめ: `test_hostsvc_linux.py (旧版 7588119d5f26)` (Linux の CLIP・PRINT、依存の無い時の 503)・`test_hostsvc_services.py`。

## NIC を直に持つ口

`--iface NAME` の時、口は `tools/lan_bridge.py` の `NicPort` (AF_PACKET SOCK_RAW、EtherType 0x88B5 で bind) で、`NicStream` が包む。root か CAP_NET_RAW が要る (unit はサービス全体に CAP_NET_RAW を与えている)。間に別のプロセスも TCP も無い。

| 事 | 決まり |
|---|---|
| 受ける | 1 回の recv が 1 枠。select で起きた 1 周に、溜まっている枠を `NIC_TURN_FRAMES` (32) 枚まで読む。残りは次の周で、周の間に tick と操作口を見る |
| ふるい | EtherType は口の bind。長さ・EtherType・相手の MAC (`peer`) は `HostAgent.handle` (`counts["dropped"]`)。同じ NIC に別の peer の agent が並ぶ時は、どちらの口にも同じ枠が届き、peer で選り分ける |
| 送る | 60 B 未満は 0 で 60 B に詰める。口は待たずに送る。送信の失敗 (線が落ちた・送信バッファが一杯) は 1 行出して、次の枠へ進む (再送は link の決まり) |
| 口の異常 | recv の失敗 (IF が down・消えた) は切断として扱う: セッション・一括転送・操作口の実行中の枠を畳み、口を閉じ、1 秒おきに開き直す。開けない間も操作口は応える。ケーブルの抜き挿しは口の異常にならず、セッションはそのまま |
| MAC | `--mac` が NIC の MAC と違えば起動時に WARNING (OS32 からの返信が NIC に落とされて片道になる) |

## LAN bulk の受信と送信

[線上形式](../net/link_wire.md) の OPEN・BULK_DATA・BULK_ACK・CLOSE・PROBE・FS_META は長さ、sess・epoch・相手 MAC を照合してから BulkLedger に渡す。初回の OPEN/META で SFS CALL と同じ HostFS を取得し、書込み許可と仮想目録を共有する。根の指定がない場合やディレクトリ fd が使えない場合は OPENED・FS_RESULT に OS32_ERR_NOSYS を返す。LIST の広告はゲスト対応まで保留する。

要求番号の飛びは許す。飛行中の別要求には返信せず、次の要求を受理するまで直前の終端を再提示する。RELEASE は要求番号で bulk の終了を開始し、通常の台帳で HOLE を埋めて RELACK を一度だけ返す。転送 ID は通常の台帳に渡さない。

通常要求への返事と NOTIFY を先に送り、tick の最後で bulk を 1 周に `BULK_TURN_FRAMES` (8) 枚まで送る。窓の残りは次の周で、周の間に受信 (ゲストの ACK) と操作口を見る。読みの本文は 1 回の pread で burst 1 つ (`READ_FRAMES` = 32 枚、32 KiB) を読み、枚に切って持つ。worker を起こすのは OPEN・32 KiB ごとの pread・close の時だけで、1 枚ごとには起こさない (1 枚ごとに起こすと、省電力の復帰の待ちが枚数ぶん積もる)。worker の完了はパイプで select に知らせる。世代の切替では旧台帳の送信を止め、残った I/O と close を poll して排出する。切断時は旧台帳を retire して転送の fd を閉じるまで排出する。stream の再接続をまたいで worker、HostFS、SFS の sid・seq の再提示用キャッシュ、目録の job と仮想 CD の handle を保持する。終了時に排出してから worker・パイプ・HostFS・仮想 CD を閉じる。

## リンクのセッションと rid 台帳

フレームの形と OS32 側の状態機械は `docs/design/net/link_wire.md`。Agent 側の決まり (`HostAgent`):

- **セッションの採番** (`SessCounter`): 新セッションごとに +1 (0 は使わない)。`--state-dir` があれば `sess.txt` に原子的に書いて
  Agent の再起動をまたいでも再使用しない。`SESS_MAX` (65535) に達したら新セッションの SYN に応えず、枯渇をログに出して止まる
  (運用者が全 OS32 を止めて `sess.txt` を消して再開する)。
- **SYN** (`_on_syn`): 現行セッションは変えず、候補を 1 件だけ持つ (新しい SYN で差し替える)。`req_sess` が確立済みの現行 sess なら
  同じ sess (セッション内の再同期)、未確認の候補と同じ MAC・同じ `req_sess` の SYN なら候補の sess を使い回す (SYN の再送で sess を減らさない)、
  それ以外は新しく採番する。確認済みの候補は使い回さない (OS32 の再起動に旧い sess を渡さない)。
- **CONFIRM** (`_on_confirm`): MAC・OS32 の nonce・Agent の nonce・sess・epoch が候補と全部一致した時だけ候補へ切り替えて ESTABLISHED を返す。
  一致しない CONFIRM は無視、重複には ESTABLISHED を返し直す。`agent` は起動ごとの乱数の世代 (u16)。
- **切り替え** (`_switch_to`): 実行中の子プロセスは捨てる。sess が変われば台帳を空にする。同じ sess の epoch 更新なら
  ACTIVE を捨て、HOLE を RELEASED にし、RELEASED は保つ。
- **rid 台帳**: rid ごとに ACTIVE (受付済み〜結果保持) / RELEASED (墓標) / HOLE (見たがその rid の REQUEST・RELEASE をまだ受けていない)。
  `high_water` は通常の台帳で扱うフレームの rid で上げ、間の rid を HOLE にする (一度に作るのは `HOLE_FILL_MAX` = 64 まで)。
  1. `rid > high_water` の REQUEST = 新規。ACTIVE が `ACTIVE_MAX` (2) 件あれば制御 NO_SLOT を返し、その rid は HOLE で残す。
  2. ACTIVE の rid の REQUEST・WDATA・STATUS = 重複。再実行せず ACK・結果を返し直す。HOLE の rid の REQUEST = 新規として受ける。
  3. RELEASED、または台帳に無く `rid ≤ high_water` の REQUEST・STATUS = 制御 TOMBSTONE (再実行しない)。HOLE への STATUS も TOMBSTONE。
  4. RELEASE は台帳に無い rid・HOLE にも RELEASED を作り (REQUEST より先着した場合も)、flags bit0 の ACK を返す。実行中の子は捨てる。
  5. RELEASED は `rid ≤ high_water − TOMB_WINDOW` (8) で落としてよい。ACTIVE と HOLE は落とさない。
- **STATUS** (`_on_status`): ACTIVE で結果があれば業務 RESPONSE を再提示、処理中なら制御 PROCESSING、それ以外は TOMBSTONE。
- **WDATA**: ACTIVE の rid の WDATA は常に累積 ACK する。次の seq の時だけ本文に足す (宣言長まで)。宣言長に達したら要求を処理する。
  宣言長の上限は `DECL_MAX_BYTES` (65536)。
- **DATA の配送**: WINDOW を受けた rid だけ流し、credit (ページ数) を超えない。ACK が進まない WINDOW が続けば未 ACK の所から出し直す (Go-Back-N)。

## 画像変換の子プロセス

`_serve` は [画像変換](host_services.md#画像変換) を名前の汎用処理より先に受ける。`/file/` は GET と同じ実パスの検査を通す。URL は `--offline` なら子を起こす前に 502 を返す。
`tools/host_conv_image.py` が取得・変換し、標準出力に status の行と本文を書く。親は GET と同じ 25 秒の期限と `_finish_get` を使う。
子だけが Pillow (HPND/MIT-CMU) と numpy (BSD-3) を読み込み、`img2osri` の縮小と MEDIANCUT による色選びを使い、Floyd–Steinberg 法で画素を割り当てる。両パッケージはホスト用で配布物には入らない。

## 落とし穴

- **常駐不在**: エージェントがいないと Host Services の open は `HOSTDOWN` (SDK の用途別の関数では `HOST_ELINK`) になる。
  `tools/host_agent.py` の `--listen` は既定で 127.0.0.1:8026。接続先とエミュレータの `/api/net` の実状態を照合する。
