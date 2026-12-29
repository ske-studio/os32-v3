# LAN_BULK 段 8: PC-98 の /host の切替・メタ情報・旧経路の整理・実機の測定 (確定 2026-12-22)

> 状態: **現行 (2026-12-22)** — 段 8 の確定設計。実装の順は §8。8a のホストに続き 8b の常駐と一覧を実装。像と実機の受入は §8。
> 名前の注 (2026-12-23): 本文の lan.mod は当時の部品。今は e82557.mod と lgy98.mod に分かれ、sfs_lan.c は無い ([NIC_MODULES_DESIGN](NIC_MODULES_DESIGN.md))。
> 一括転送は [LAN_STREAM_DESIGN](LAN_STREAM_DESIGN.md) に段階的に置き換える。
> 出所: LAN_BULK 段 8 の設計、レビュー採否と本線 PM の決定。前段は [LAN_BULK_DESIGN](LAN_BULK_DESIGN.md)。

## 0 結論
- **案 B を採用「PC-98 も PowerMac と同じ SFS CALL の道に乗せる」**。メタ情報 (stat・list・mkdir など) は今の SFS の枠を link の `SFS CALL` で運び、read・write だけが一括転送 (段 7 の J)。FS_META (op 19・20) はつながず、ホスト側の実装も消す。
- 理由: 目標は「メモリへ読む 8.75 MB/s」と「道具 1 本」で、どちらも B で足りる。FS_META には netcd (BOPEN・BREAD・BCLOSE) と HELLO・BYE の kind が無く (host_fs_meta.py)、全部つないでも SFS CALL は消せない (道が 2 本になる)。
- 規模 (概算): 製品とホストで **足す 約 120 行・消す 約 650 行** (移すだけの約 290 行は別)。案 A (FS_META を全部) は足す 約 250 行で、消せる量は B より少ない。
- **host_agent 1 本で旧い像 (生の SFS) と新しい像の両方に応えられる** (§3、ホスト約 +30 行)。更新の道は切れない。

## 1 8a の前 (/host の要求の通り道)
|機種・入口|運び手 (ゲスト)|ホストの道具|root|書込み許可|
|---|---|---|---|---|
|PC-98 NP21/W (HostDrv)|HostDrv の I/O|NP21/W 本体|NP21/W の設定|同左。**段 8 で触らない**|
|PC-98 シリアル `sfs run` (`--serve-host`)|UART の SFS 枠 (sfs_session_fg.c、g_use_lan=0)|rshell_serial.py + serialfs_host.py (Server・HostFS)|`--serve-host DIR`|`--allow-write RELPATH` (繰り返し)。**触らない**|
|PC-98 LAN `sfs run` (system.cfg の SFS_LAN=1、Ra266 の HDD 起動の普段)|**生の SFS**: EtherType 0x88B5 の直後が `05 'S' 'F'`、HELLO は broadcast、以後は相手の MAC 宛。受信は NET_RX_SFS の 4 枠 (sfs_fg_begin)|**lanfs_host.py** (AF_PACKET、LanServer → Server → HostFS)|`--root`|`--allow-write PATH` (繰り返し)、相手は `--peer` か最初の HELLO|
|PC-98 常駐 /host (netcd.cfg の SFS_LAN=1、FD のネット CD 起動)|同じ生の SFS (net_start、serialfs_persistent.c)|lanfs_host.py (`--image ALIAS=PATH`)|同上|同上|
|PowerMac 常駐 /host (link-sh、起動時から)|SFS の枠を link の `SFS CALL <長さ>` で転送 (SFS CALL、期限 1 秒)|**host_agent.py** (`_service_sfs` → SfsLink → LanServer (メモリ内) → Server → HostFS)|`--file-root` か設定の `root`|設定の `allow-write` が真なら全部、CLI だけなら読むだけ|

|要求|PC-98 LAN (今)|PowerMac (段 7 の後)|
|---|---|---|
|stat・list・mkdir・rmdir・unlink・rename・unlink_target・same_file|生の SFS 0x10・0x11・0x14〜0x19|同じ枠を SFS CALL|
|read・write|生の SFS 0x12・0x13 (1 KiB ずつ。4 MiB で 4098 往復)|一括転送 OPEN (BulkIO は SfsLink と同じ HostFS)|
|sync|ゲストの中で 0 を返すだけ (serialfs.c)|同じ|
|manifest|`/.os32-manifest/{new,status,data}` の read (ホストが仮想ファイルで答える、HostFS.read)|同じ read が一括転送 (host_bulk_io.py)|
|resource_check・refresh|`sfs run` は世代 0 で通信なし (resource_check)。常駐は sfs_ensure_session (HELLO)|sfs_ensure_session (HELLO を SFS CALL で)|
|netcd (BOPEN・BREAD・BCLOSE 0x30〜0x32)|生の SFS → lanfs_host の ImageStore|SFS CALL → SfsLink の ImageStore (`--iso`)|

## 2 段 8 の後の形
|機種・入口|運び手|ホストの道具|root・書込み|
|---|---|---|---|
|PC-98 HostDrv・シリアル|今のまま|今のまま|今のまま|
|PC-98 LAN (SFS_LAN=1)|**常駐 /host**。メタ・HELLO・netcd は SFS CALL、read・write は一括転送|**host_agent 1 本** (実 NIC は host_agent が直に持つ)|設定の `root`・`allow-write`、または `--root`・`--allow-write PATH` (§5)|
|PowerMac|段 7 のまま (変更は名前だけ)|同じ|同じ|

### 共通の運び手と常駐の開始

PowerMac の hostfs_link_io.c を共通の sfs_link_io.c に移す。sfs_link_io は put・get・now・idle・can_wait・put_until・cancel を持つ。sfs_lan_peer_mac は kdebug のため形を保ち、link_hello_ok と link_peer_mac から答える。

- 実コード: FD の `sfs lan on` は `/` の `/etc/system.cfg` に書く。起動時に読む先も同じ (cfg_read)。だから再起動しても残る (書込み禁止の FD なら失敗)。今は再起動なしで `sfs run` が通る (sfs_fg_begin)。
- 決める形: 常駐を始める処理を `int pc98_sfs_start(void)` 1 本にし、起動時と `sfs run` の begin の両方から呼ぶ。中身:
  1. `/host` が付いていれば BUSY。
  2. SFS_LAN=1 の設定元を netcd.cfg → system.cfg の順に選び、**SFS_LAN_PEER も同じファイルから**読む。netcd.cfg に PEER だけある時の相手の固定は今のまま。
  3. 今の net_start の列。`boot_platform_run(BOOT_NIC_LEGACY)` は起動時だけ。
  4. `sfs_persistent_start({.io=&sfs_link_io,.lan_enabled=1,.describe=sfs_link_describe,.bulk=…})` が 0 の時だけ `idle_work_register(sfs_link_poll)`。
- sfs_fg_begin の LAN の枝: `rc = pc98_sfs_start(); if (rc) { 今の lan.mod の行を "sfs: LAN /host unavailable (%d; sfs lan off for serial)" で出す; return rc; } return serialfs_session_begin();`。end は常駐の側へ自動で行く (serialfs_session_end)。

|場面|動き|
|---|---|
|起動時に SFS_LAN=1|常駐|
|FD・HDD で `sfs lan on` の直後の `sfs run`|その場で常駐を始めて動く (FD 復旧の手順は不変)。以後 /host は見えたまま|
|`sfs lan off` の直後の `sfs run`|再起動まで LAN のまま。シリアルに戻すには `reboot` (ユーザー決定どおり)|
|常駐を始められなかった起動|`sfs lan off` で即シリアル|
- cmd_sys.c の `(next session)` は `(next boot)` に。
- MAC は本体の `sfs_mac_parse` で解釈する。lan.mod のない LGY-98 でも設定できる。旧経路の解釈は 8f で外す。
- 運び手: `sfs_link_io.c` は `rx[]/rx_pos/rx_end` を file static にし ctx を見ない。hostfs_io.c (PLN1) と `pm_hostfs_transport`・`pm_hfs_set_clock` は触らない。hostfs_boot.c は `#if KBOOT_LINK` で io を選び、set_clock は `#else` 側だけ。
- hostfs_link_peer.c は PowerMac に残す (bind_peer・allowed_peer。pm_hfs_peer は lan_service.c が使う)。共通へ出すのは describe の 5 行だけ (`peer_valid = link_hello_ok`、`link_peer_mac`、`net_nic_name()`)。

**OSRI**: PC-98 の `platform_osri_mount_busy()` は `serialfs_is_mounted()` (platform_osri.h)。常駐にすると Ra266 で **OSRI の表示が常に BUSY になる** (gfx_osri_view.c)。直し: PC-98 も 0 にする (PowerMac と同じ)。シリアルの session は同じ条件の `serial_gate_active()` が断る。HAL_PLAN.md も直す。

### ホスト不在と再起動

**(1) 止まらないか = 止まらない。**
- 起動: 常駐の開始は HELLO を送らない。
- `ls /` は親の FS だけを読み、/host に通信しない。
- ファイル管理: 開くと `/` を 1 回一覧し (lib.rs)、木は展開した枝だけ読む (model.rs)。
- `ls /host` は stat が HOSTDOWN なら列挙を試さず約 1 秒で返す。
- ファイル管理は -18 を両機種とも "host is down" と表示する。
- `ls /*` は /host も stat するので 1 秒待つ。受け入れる。
- vfs_ls は直下の mount 点を親の一覧に一度ずつ足す。属性は DIR・0・日付なし。子には問い合わせない。

**(2) 再起動なしで戻るか。**
- ホストが後から来た: link の SYN が 1 秒ごとに出るので、次の 1 回で通る。
- 落ちて戻った: 新しい agent は旧 sess を黙って捨て (HostAgent.handle)、link は UP のまま。**「1 回やり直す」だけでは通らない**。計算 (RTO 20 tick):
  - 1 秒で cancel → link_free_handle が `rel_tries = 0` に戻し、再同期は約 2.2 秒後になる。
  - 2 回目の要求も旧 sess に出て、STALE の後は出し直さない (HFS_WRITE)。
- 直しは 3 点:
```c
/* link_host_api.inc link_free_handle: 未受理の要求は使った回数を引き継ぐ → 約 1.2 秒で再同期 */
e->rel_tries = (!e->req_acked || e->wlen) ? e->retries : 0;
/* sfs_link_io.c HFS_WRITE: AGAIN の次。本文を送る前なら同じ期限の中で開き直す */
if (rc == OS32_ERR_STALE && !written) { (void)platform_host_close(handle, 0); handle = -1; phase = HFS_OPEN; return; }
/* sfs_persistent_scope_begin_owned: 必ず HELLO。冪等なので 1 回だけやり直す */
reconnect = 1; rc = sfs_ensure_session(now + 100); if (rc == OS32_ERR_HOSTDOWN) rc = sfs_ensure_session(now + 100);
```
  これで起こし直した直後の `sfs run` は 1 回目で通る。居ない時は 2 秒で 1 行。
- `sfs run` の外 (`ls /host`) は最初の 1 回だけ `Host is down`、次から通る。実行済みか分からない要求は送り直さない。受け入れて sfs.1 に書く。
- **通常の操作**: 戻った後、パスの操作が一度だけ余分に STALE で落ちる (vfs_resource_stale_mount。`cp /host/a` や GUI。open は retry 済み)。直し 2 行: `vfs_resource_stale_mount` で `resource_valid = 0` も立てる、`sfs_persistent_stale()` で `vfs_fd_stale_mount(&resident.client)` を呼ぶ。古い FD は今どおり STALE。

**(3) HostDrv と両方 = HostDrv。** root の直後に付き、常駐は BUSY で断られる。`sfs run` も今と同じ BUSY。


## 3 ホストの移行

実 NIC では host_agent が口を EtherType 0x88B5 で bind して直に持ち、SFS も link も同じ口で受ける。手で使う lan_bridge の Bridge.accept も双方向とも EtherType 0x88B5 の SFS を通す。HostAgent.handle は payload の先頭が MARK (05 53 46) なら root がある時だけ SfsLink.raw に渡す。raw.mac に自分の MAC を入れ、応答を _send で返す。root がない場合、ValueError、OSError は無応答。ほかのフレームは従来の link の道を通す。

host_sfs_link の LanServer は既存の相手・再提示・sid 規則を保つ。HELLO は broadcast か自分宛、以後は自分宛で peer が一致する時だけ応える。設定の peer は両経路に効く。SFS_T_DUMP は無視し、peek -l は rshell_peek 自身の NicPort で受ける。
SfsLink は HostFS と install の像の指定を共有し、CALL と生の側にそれぞれ Server、LanServer、ImageStore を持つ。再接続で台帳を消さず、ホスト世代変更時は作り直す。close_files は両方の像の session を閉じる。1 台は同時に両経路を使わないので目録の札の規則は増やさない。

旧像の broadcast HELLO → STAT・LIST・READ → 不許可の WRITE (ROFS)、同じ seq の再提示、別 MAC と DUMP の無応答、目録の new → status → data を確認する。allow-write=false、iso 欄なしで読めること。同じ agent に対しゲストを再起動して link HELLO → SFS CALL で同じ root を読む。同じ NIC に別の peer と root の agent がいても、どちらの HELLO とその後の要求にも別の agent は応答せず台帳も動かさない。CLI 優先も照合する。

旧像へ戻す時はその成果物を root にして sfs run hsync boot。起動しない場合は救済 FD を使う。Ra266 の救済 FD と FD 像を 8b 以降で作り直し、HDD の /boot/vmkernel.old も新版になったら、生の受け口と案内を消す。時期は [持越し台帳](../../tasks/DEFERRED_TESTS.md) で管理する。

## 4 失敗の文言

両機種とも sfs run の入口で session not started と rc を出す。BUSY は /host in use or session active、IO は no host answered。HOSTDOWN と TIMEOUT は約 2 秒で次の 1 行を出す。

`sfs: session not started (-18: no answer from host_agent; start tools/host_agent_service.py on the host)`

古い agent は HELLO が通っても最初の一括 read で約 1 秒後に HOSTDOWN。確認用 OPEN は入れずホストを先に更新する。scope 外では Host is down、hsync は Error: DEPLOY reason=hostdown。

## 5 道具の統合

bridge 構成の host_agent_service は host_agent だけを起動し、`--iface` と `--mac` (NIC の MAC) を渡す。host_agent は NIC を直に持つ (docs/design/tools/host_agent.md「NIC を直に持つ口」)。TCP の口 (np21w、手で使う lan_bridge) では open_agent と wait_for_stream が TCP_NODELAY を設定する。ACK と RESPONSE を続けて送る時に Nagle と遅延 ACK で最大 40 ms 待つ可能性があるため (未実測)。

host_agent_service.py --config FILE と host_agent.py に --root DIR、--allow-write PATH (繰り返し)、--iso FILE を用意する。agent は --file-root も受ける。各 CLI 値が設定に優先し、許可パスの指定は設定の全許可を置き換える。info は実効 root と書込み許可の有無を返す。像は install だけで --image は設けない。lanfs_host.py は写せる代替命令と [設定例](../../08_build.md#lan-配信の起動) を 1 行で示し終了 2。シリアルの --serve-host と --sfs-lan は維持する。rshell_serial は開始行を `nic=\S+` で照合する。

## 6 実機 (Ra266) の更新の手順の前と後 (本線 PM がユーザーに見せる表)
|順|今|段 8 の後|
|---|---|---|
|0 用意|ノートで `git pull`、`tools/ci_fetch.sh --sha <SHA> --wait`|同じ。**ノートの道具の更新 (git pull) を必ず先に**|
|1 ホストの道具|service が lanfs_host も起動|tools/systemd/update_host_agent.sh <instance> <commit> で更新し、設定 JSON の root を成果物の hostdrv に替えて systemctl restart。手動なら停止後に python3 tools/host_agent_service.py --config <設定> --root <成果物>/hostdrv|
|2 boot を写す|`python3 tools/rshell_serial.py --port /dev/ttyUSB0 --fast 115200 --fep-off --sfs-lan --timeout 600 cmd "sfs run hsync -n boot"` → 同じ行で `hsync boot`|同じ命令。段 8 を入れる回だけ、実機はまだ旧い像だが、同じ host_agent がそのまま応える|
|3 再起動|`reboot` → `ver` で Commit を照合|同じ|
|4 全体を写す|`sfs run hsync` → `sfs run hsync sys` → `reboot` → `ver`。/host が見えるのは `sfs run` の中だけ|同じ命令。ここから読み書きが一括転送になる (速くなる)。`sfs lan on` の実機では /host が起動時からいつでも見え、LAN の rshell からも `sfs run` が打てる|
|不在時|LAN HELLO に応答なし|§4。移行時の最初の再起動後はまだ旧 shell なので -18 だけ|
|sfs lan on / off|次の sfs run から|on は直後の sfs run から、常駐後の off は再起動から|
|書込みを許す|`--allow-write stage2.bin --allow-write stage2.id`|同じ引数を host_agent_service に付ける|

シリアルは --fast 115200 と --fep-off を使い、最後に SERVICES_READY、部品の PAIR と rc、mem の leftover と監査結果 (KDEBUG=1 では audit_fail が 0、KDEBUG=0 では `unmeasured` で可)、db_test を確かめる。

## 7 測定 (Ra266、「メモリへ読む」)
- 内容: ホストの 4 MiB のファイルを /host からメモリへ読む。像は利用者が使う**製品像**で、合否もこれで決める。測定像 (`TICK_PROBE_BUILD=1`) は、届かない時の内訳を見る時だけ使う。
- 用意: 中身が 00〜FF の繰り返しでちょうど 4 MiB の `lanbench.dat` を、公開する木に置く。
- 打つ命令 (基準と同じくシリアルの rshell から): `lanbench read --repeat 5 --bytes 4194304`。/host は常駐なので `sfs run` は要らない。lanbench が中身を照合し、違えば result が 0 でなくなる。
- 1 回の単位: 4 MiB の読み 1 回。基準は約 8.1 秒 (518,868 B/s、CRC と照合の時間を含む)、目標は `transfer_us` で 0.479 秒以下。`transfer_us` は `elapsed_us` から CRC と照合の時間 `check_us` を引いた値 (ユーザー決定 2026-12-23「OK」、CRC は Ra266 で 4 MiB につき約 0.22 秒)。
- 回数と止める条件: 5 回の中央値 (基準と同じ回数)。result が 0 でない回があれば不合格として止める。
- 時間: 転送は目標どおりなら 5 回で数秒。準備を含む全体は未確認。
- 決める事: `transfer_us` で計算した中央値が 8,750,000 B/s 以上なら 8f へ。未満なら下の順で原因を見る。
- 先に確かめる: Ra266 側の口が 100 Mbps 全二重か。

|条件|基準 (M0 前、518,868 B/s)|M0 後|
|---|---|---|
|像|製品 b6f1c6e、KDEBUG=0|製品像 (KDEBUG=0)|
|運び手|生の SFS、1 KiB の要求 4098 往復|一括転送 (32 KiB ごとの OPEN、枠は min(32, FIFO の空き))|
|ホスト|lanfs_host が AF_PACKET を直接|host_agent が AF_PACKET を直接 (2026-12-23 の 8d-A の値は host_agent ← TCP → lan_bridge ← AF_PACKET の形で取った)|
|打ち方・時計|シリアルの rshell、lanbench の elapsed_us (CRC と照合を含む)|同じ打ち方、transfer_us (含まない)|
届かない時に見る順 (縮め §2 の順の前に 0 を足す): (0) 再送・timeouts・drop、OPENED の枠数、Ra266 側の速度と全二重かどうか。0 でなければ速さの前に直す → (1) メモリまでのコピーの回数とバイト数 (測定像の bulk_probe) → (2) ホストの Python が DATA を作って出す間隔 (ノートの pcap の時刻と host_agent の select の待ち。host_agent は 1 周 8 枚・pread は 32 枚に 1 回) → (3) 1 巡で取れる枚数と 1 巡の長さ (装置・demux・link)。

常駐では requests/resent が出ないので、再送はホストで数える。

### 往復の見積り

- 生の SFS は 1 往復。SFS CALL は 3 往復 (REQUEST→ACK / WDATA→ACK+RESPONSE / WINDOW→DATA×最大 3+EOF)。
- Ra266 の実測は生で 1 往復 平均 1.9 ms。SFS CALL は中継も通り 4〜6 ms の見込み (推測)。ノートの側だけで 1 KiB の CALL は中央 2.1 ms (実測 2026-12-23)。WINDOW は読み手が流れを取った時にその場で出す (link_wire §5)。一巡に任せると、82557 のような割り込み型の NIC では次の tick まで出ず、1 KiB の読みが 10.0 ms になる (実測、4 MiB で 41.0 秒)。
- **一覧・hsync は受け入れる**: 目録つきの hsync は 260 ファイルで STAT 11・LIST 0・READ 45 (NP21/W のシリアルで実測)。READ は一括転送になり、残りは 0.1 秒以下。
- **FD のネット CD は 2〜3 倍遅い見込み** (1 KiB ずつ、約 520 → 170〜250 KB/s、推測)。PC-98 だけの変化 (PowerMac は前から SFS CALL)。Ra266 の HDD に /etc/netcd.cfg を一時的に置き、/cd0 の 4 MiB のファイルを lanbench で読む時間 (`elapsed_us`、CRC を含む) を、8b の前後で 1 回ずつ比べる。1.4〜1.6 倍なら各 1 回足す。
- 悪ければの最小の直しは「WDATA を REQUEST の ACK を待たずに出す」(3 → 2 往復)。8b の後の測定で 1.5 倍を超えたら、次の候補で入れる。

## 8 段と受入

**8a を先に main とノートへ、は正しい** (段 D・7 も待たない)。入れた後、ゲストを変えずに旧い像から `sfs run hsync -n boot` を 1 回通してから 8b へ。

|段|中身|
|---|---|
|8a|生の受け口、`--root/--allow-write/--iso`、`--quiet`・NODELAY、service から lanfs を外す、`nic=\S+`|
|8b (段 7 の後)|§1・§2 の全部。呼び手だけを外し、sfs_lan.c・lan.mod の枠・NET_RX_SFS は残す|
|8d|Ra266 の測定|
|8f (測定の後)|sfs_lan.c・lan.mod の枠・sfs_stale_peer・FS_META を消す、残りの文書|

8a の検査 lan_raw_sfs_agent は §3 を ListSink で照合する。変異は生の入口を return に戻す、Server の共用、peer 照合の除去、bridge の SFS 遮断、--allow-write の無視。NIC を直に持つ口は、1 回の recv が 1 枠のソケットに差し替えて照合する (1 周の読みの上限、60 B への詰め、送信の失敗の後も応える事、口が閉じた時の切断)。変異は送信の失敗で止まる形と、1 周の上限なし。

8b は sfs_link_scope で未確立時の期限、再起動直後の最初の scope 成功 (変異は rel_tries の初期化、HFS_OPEN へ戻さない)、復帰後の stat 成功と旧 FD の STALE を見る。system.cfg の PEER と常駐中の OSRI も確認。sfs_deadline_cancel、lan_nic_fg、pc98_loop_mount、ppc_hfs_cancel、b04_boot_lifetime、ppc_usb_lan を回帰確認し、運び手の移動に伴う fixture と sources、登録構成を更新する。像の検査は変異なし。
8f では acquire/release と NIC を残し、LanModuleApi の lan_init・lan_peer・lan_reset・io を消す。OPS_VERSION は 6、SLOTS は 14。FS_META の op 19・20 とホスト実装、対応する試験と文書を整理する。NET_RX_SFS の 4 枠と 82557 の DMA 配置の変更は別件。

受入:
|機種|誰が|見る物|
|---|---|---|
|PC-98 NP21/W (HostDrv)|本線 → pc98emu|今の受入がそのまま通る (/host は HostDrv、`hsync -n boot`・`ver`)。SFS_LAN=0 で常駐を始めない|
|PC-98 NP21/W (LAN の /host)|本線 → pc98emu|HostDrv を外した構成で `sfs lan on` → 再起動 → `ls /host`、4 MiB の読み書きの一致、host_agent を止めて §4 の 1 行、起こし直して読める|
|PC-98 Ra266|本線 → 実機ノート|§6 の移行の回 (旧い像で boot → 新しい像で全体) を host_agent 1 つで、§4 の 1 行、§7 の測定|
|PowerMac QEMU (7450・7455、icount なし)|PowerPC の PM|段 7 の受入をそのまま (読み書きの一致、止めて HOSTDOWN、netcd)、`sfs run` の文言が PC-98 と同じ、ppc_link_session・ppc_netcd_host・ppc_usb_lan|

## 9 受入の条件と残る判断

- 8a は旧い像からの `hsync -n boot` を 1 回通す前に main に入れてよい。8b の候補は、Ra266 で 8a のホストが動いた後に出す。
- FD のネット CD: 8b を main に入れた後に Ra266 で測り、1.5 倍を超えたら次の候補で往復を 2 にする (WDATA を REQUEST の ACK を待たずに出す)。
- docs/08_build.md と os32-realhw-update の手順の直しは 8b の PR に入れる 。起動の 1 行だけは 8a の PR (本線 PM 決定)。lanfs_host の案内は、そのまま写せる命令と、設定の無い機械で見る文書を示す。
- 救済 FD: 段 8 の後の main からも、旧い救済 FD で起動して HDD を直す道が残る事を、台帳の行に確かめ方つきで書く (8a で行を立てる)。
- 実機ノートの実際: systemd の os32-host-agent@enp1s0 (設定 JSON、allow-write=false、iso なし)。同じ NIC に G4 用の別の組が並ぶ (peer で選り分け、8a の試験に入れる)。Ra266 は SFS_LAN=1・SFS_LAN_PEER=ノートの MAC (12c3443)。ノートの NIC は 1000 Mb/s 全二重、Ra266 側の口の速度は未確認 (8d の前に確かめる)。最後の救済 FD は 33533f4、netcd.cfg は設定なし。
- Ra266 の HDD に /host の実ディレクトリがなくても一覧に出す。ファイル管理と補完でも確かめる。
