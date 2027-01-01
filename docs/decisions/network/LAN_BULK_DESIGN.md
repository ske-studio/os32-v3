# LAN_BULK_DESIGN — LAN の一括転送 (link の新しい op、/host の LAN 経路を link へ一本化)

> 状態: **現行 (2026-11-14)** — 確定 (astra 起草 r0〜r2、Opus 5.5 の独立レビュー 2 回、ユーザー参加の往復、残りを PM 決定で反映)。段の状態は票 TASK_LAN_BULK が持つ。PowerMac は段 7、PC-98 は[段 8b](LAN_BULK_STAGE8_DESIGN.md)で常駐 /host の読み書きを一括転送へ切り替えた。
> 名前の注 (2026-12-23): 本文の lan_module.c・lan_body.c・lan_module_* は当時の名前。今は e82557_module.c・e82557_body.c などで、口は [NIC_MODULES_DESIGN](NIC_MODULES_DESIGN.md) §3。
> 一括転送は [LAN_STREAM_DESIGN](LAN_STREAM_DESIGN.md) に置き換えた。本文の写しの回数、GEM の FIFO、生の SFS の 4 枠は設計時の値。今の写しは同 §3、受信の列は [nic.md](../../design/net/nic.md) の「受信の余裕」「受信の振り分け」。
> 出所: 往復の版は `~/os32-tmp/run/lan-bulk/` (ISSUES.r0) と `~/os32-tmp/run/lan-bulk-r1/` (DESIGN.r1・r2・final、REVIEW.r1)。Tier との口は IO_TIER_DESIGN。

- 2026-11-14。設計のみ。実装・配備・実測は行わない。
- 照合基点: origin/main `9e39176a`（/home/hight/os32-v3 の git show）。
- PACK.r1.md、ISSUES.r0.md と指定された現行ファイルの該当箇所を照合。保存先はユーザー指定により lan-bulk-r1 に変更。 r1の関係箇所だけを改訂。REVIEW.r1 / R2_REQの決定を優先。新しい口・opは実装済みを意味しない。
- 読取り限定の設計依頼につき preflight --fix-fonts、ビルド、lint、変異試験は未実行。作業木は変更しない。
## r1→r2 の変更
- F1: x86のSW RX/NICをC=16〜22＋制御1へ拡張する段とRAM増分、GEMの制約・調査根拠を追加。
- F2: OPENをVFS呼出し単位に固定、次のOPEN・META受理で台帳を回収。
- F3/R4: linkディスパッチのFG移行をLAN独立段とし、KAPIとの排他を明記。
- F4: VFS待ちからRX/lan_bulk_stepを直接駆動し、入口のFG1契約に従い、HLTしない。
- F5: grantを転送全体の通し番号にし、burst境界の全ACK待ちを撤去。
- F6: ゲストは到着時に直接保存し、通し番号順に base を進める (補い 5、段 7b)。
- F7: ゲストディスクへの一括コピーを初版の遅延合否対象から除外。
- F8: io_slice/IO_DONE/MORE/WAIT/io_clock_usへ統一、bulk_work.cをLAN所有、io-tier D6は削除する契約。
- F9: 1枚37〜104µsの推定から初期予算440µs/4枚をLAN側で定義。
- F10: Bを送受信2ファイルへ分割、状態・遷移・C実体のhost試験を追加。
- F11: NIC取り込みは既存FG、IRQ0に残るlink dispatch/82557救済を区別。
- F12: 照合基点をorigin/main 9e39176aへ変更。
- F13: 1フレーム以内のreadはOPENEDに本文とclose結果を同梱、CLOSEを省略。
- U1/U2: 共通遅延合否を確定、同じ道具で非転送基準を先に測定。Tier初版は案B（FGのみ）。

## 1. 決定と r0 の閉じ方
|決まったこと|r0|
|---|---|
|本文領域1024B固定、末尾はlenで有効長を示す|Q4 本文長を閉じる|
|輻輳制御なしで実装し問題を測る、受け手creditは必須|Q5 方針を閉じる|
|同一セグメント内のみ、外へはホストサービス経由|Q5 適用範囲を閉じる|
|/host の全LAN操作をHost Services、link 0x88B5の新opへ統合|Q1 を閉じる|
|ゲストは旧 LAN SFS に戻さず HostDrv を維持。移行中はホストが旧像にも応える|[段 8 §3](LAN_BULK_STAGE8_DESIGN.md#3-ホストの移行)|
|serial SFSは現形式のまま、リンク未確立時の逃げ道、一括転送外|Q7 serialを閉じる|
|OPENでパスを一度送り、以後ID。フレームACKとclose完了応答を分離|Q10 操作単位を閉じる|
|書込み完了はホストOS受理＋close、fsync不要|Q10 完了意味を閉じる|
|offsetはu32、バーストACKに書込み失敗を載せる。TRUNC・作成・closeは一度|Q6/Q10 を閉じる|
|creditはホストpwrite／ゲスト保存先への書込み完了で返す|Q5/Q10 返却時点を閉じる|
|速度と入力・表示遅延を受入、100Mbpsで8.75MB/s。共通合否はp95≤50ms・max≤100ms、非転送との差も記録|Q9 数値も閉じる|
|Tier初版は案B（FG協調点のみ、IRQ出口なし）。一括転送はTier2、µs予算でフレーム境界復帰|Q8/Q9 境界を閉じる|
- Q2/Q3、Q4のN、Q8の換算は以下の推奨で具体化。測定後の調整は実装判断とする。
- セキュリティ、9801互換、固定CPU配分率は扱わない。整数演算のみ。

## 2. 線上形式と操作の寿命
- Ethernetの型だけBE、既存link 20Bと以下の整数はLE。byte accessorで直列化する。
- sess/epoch/peer検証を共有。新opは既存DATA/WDATAのGBN・8KiBリング・256B creditと別窓。
- 提案op: 12 OPEN、13 OPENED、14 BULK_DATA、15 BULK_ACK、16 CLOSE、17 CLOSED、18 PROBE、19 FS_META、20 FS_RESULT。
- 新opのflags/seq/ackは0。ridはOPEN/OPENED・FS_META/FS_RESULTで要求ID、他はホスト採番の非0転送ID。
- OPEN.ver=1。LISTのos32.fsの広告は作らない (段 8 の決定)。未対応は明示エラー、旧LAN SFSへ戻さない。
- 以下は線上配置を示す記述用構造体。byte配列なのでpaddingなし。実装ではパケットを構造体castしない。
```c
struct BulkOpen { u8 ver, direction, flags, nmax; /* 16B＋path、@0: dir 0=host→guest,1=guest→host */
    u8 offset_le[4], size_le[4];    /* @4,@8: 開始位置・要求長 */
    u8 path_len_le[2], rx_slots_le[2]; /* @12,@14: path 1..255B(NULなし)、枠1..32 */
}; /* pathが続く。flags bit0=CREATE, bit1=TRUNC。rid=要求ID */
struct BulkOpened { u8 status_le[4], id_le[4], size_le[4]; /* 20B＋本文、@0,@4,@8: status/ID/実長 */
    u8 nmax, mode, rx_slots_le[2];  /* @12,@13,@14: mode bit0=FINAL_INLINE */
    u8 data_len_le[2], reserved[2]; /* @16,@18: 0..1024、予約0。本文が続く */
};
struct BulkData { u8 burst_le[4], offset_le[4], len_le[2], k, n; /* 1036B、@0,@4,@8,@10,@11 */
    u8 bytes[1024]; /* @12: len=1..1024、末尾余白0、k=0..n-1 */
};
struct BulkAck { u8 base_frame_le[4], received_le[4], written_le[4]; /* 24B、@0,@4,@8 */
    u8 grant_le[4], status_le[4], failed_offset_le[4];  /* @12,@16,@20 */
}; /* base未満は累積written、bitmapはbase相対、grantは排他的右端、status負で失敗 */
struct BulkClose { u8 abort_le[4]; }; /* 4B: 0=正常、1=中断 */
struct BulkClosed { u8 status_le[4], written_bytes_le[4]; }; /* 8B: @0,@4 */
struct BulkProbe { u8 base_frame_le[4]; }; /* 転送ID付き、4BでACK再提示 */
```
- burstは0始まり。stride=nmax×1024、offset=OPEN.offset+burst×stride+k×1024。
- n=min(nmax,残りフレーム数)、lenは最後だけ短い。加算前にsize≤UINT32_MAX-offsetを検査。
- 最大ファイル長0xffffffff B、u32を周回させない。VFSのint戻り値を超える単一呼出しは分割する。
- READは開始時長で範囲を固定、途中短縮・読出し失敗はエラー。スナップショット保証はしない。
- OPENはVFS read_stream/write_stream等の呼出し1回が単位（ファイルopen寿命ではない）。同時1転送、完了後に次を許可。cpは1回read完了→writeで2本常駐を要さない。
- OPENの鍵=(sess,epoch,要求ID)、本文も照合。重複は同じOPENEDを返しTRUNC/CREATEを再実行しない。
- 同一世代で転送IDを再利用しない。失敗OPENも記録、転送 ID の一周は起きないので手当てしない。
- receivedはRAM受理、writtenはpwrite_all成功／ゲスト保存完了。receivedだけで送り手の再送本文を解放しない。
- ホストは1KB単位でpwrite_all、短いwriteは残りを継続。途中失敗は即ACKに載せ、次burstへ進まない。
- ゲストは /host read の呼出し側 buffer へ直接保存する。穴の後ろは received だけに記録し、連続分の base 前進で credit を返す。
- 全written後にCLOSE。ホストはclose結果をCLOSEDに載せ、closeエラーを成功にせず再closeもしない。
- 中断は未完ファイルを残す。部分バイト数は CLOSED の記録に限り、VFS には負を返す。自動再OPEN/TRUNC・自動serial切替はしない。
- 要求ridは通常要求と共用し、飛びを許す。次のOPEN/METAの受理で前の終端を捨て、古い要求の再実行は世代内の最大受理番号で防ぐ。300KBを1KBずつ読む300呼出しもBUSYにしない。
- READ実長≤1024BはFINAL_INLINE OPENEDに本文とclose後statusを載せ、CLOSE不要。失敗なら本文なし、0Bも対応。再送OPENへ同じ本文/結果を返すため最大1KBを回収まで保持。WRITEは通常手順。
- 再起動・世代変更はSTALE。永続的exactly-onceは保証せず、完了不明を返す。旧IDで新規操作を起こさない。
- [段 8 の確定設計](LAN_BULK_STAGE8_DESIGN.md) で変更。メタ情報は SFS CALL のまま、sync はゲスト内で完了する。FS_META/FS_RESULT (19・20) はゲストに結線せず、段 8f でホスト実装も撤去する。
- HostDrv利用側機能・常駐/host・hsyncを新transportへ接続。serial SFSとネットCDを退行させず、旧LAN SFS利用者を列挙してから旧経路を撤去する。
## 3. 選択再送・credit・優先順位
|項目|推奨|
|---|---|
|方式|最大32枠のスライド窓＋bitmap選択再送。burstは番号付けだけでACK待ち境界にしない|
|N/C|N=1..32、標準8。C=1..32は独立、Ra266は16/22比較。N=8でも複数burstを飛行させる|
|RAM|送信/受信ともC×(1024+約16)B、C=3/16/22で各3.05/16.25/22.34KiB。1転送の逆方向用領域は共用可|
|追加RAM|base/grant/bitmap等≤128B、台帳2×約64B＋短read再提示1024B。NIC/SW queueは別|
|再送|NIC受理から200msで未receivedだけ、5回無進捗で停止。TX未受理は1秒、新着雑音で延長しない|
|保存待ち|received済みは200msごとPROBE、5秒written無進捗で失敗。ゼロcreditも同じ|
|ACK|保存2枚ごと／grant使切り／穴／失敗／PROBE／転送末尾で即時、他は最大1ms|
- 通し番号f=burst×nmax+k。total=ceil(size/1024)、baseは先頭未written、grant=min(total,base+C)。初期grant=min(total,C)、送信はf<grantのみ。N境界でも止まらない。
- ACKはbase未満を累積保存済み、baseから32bitを選択状態として表す。旧baseのACKは絶対番号へ戻してマージ、bitmap/累積状態を後退させない。grantは最大値で統合し加算しない。
- base≤grant≤total、written⊆received、ACK対象は送信済みであることを検査。転送ID/世代違いは拒否。消費前に枠を解放せず、再送で権利を二重消費しない。
- 受信重複は再保存せず現ACKを再提示。ゲストもホストも穴がある間grantを先送りしないためC枠以内。最後のACK消失はPROBE/重複DATA、CLOSED消失は同じCLOSEで回復。全written後にCLOSE、次の要求の受理まで完了応答を保持する。
- 予約と公平性は 2026-12-20 取り下げ。現行の契約は「縮め」§2「転送の寿命と境目」を参照。
```c
struct bulk_tx { u32 total, base, next, grant, recv_bits, done_bits, due_us; u8 state, retries; /* 各枚の期限と回数、組み立て用1枚 */ };
struct bulk_rx { u32 total, base, grant, recv_bits, done_bits, due_us; u8 state; /* 本文の保持なし */ };
/* bitmapは各base相対、期限はio_clock_us、相対期限<2^31µs。送信元はcloseまで保持。 */
```
|状態→事象|遷移・所有者|
|---|---|
|OPEN_WAIT→OPENED|TX/RX初期化、INLINEならDONE。重複OPENはホスト台帳で結果再提示|
|ACTIVE→DATA/ACK|RXは検証/直接保存、TXはbase/grant更新・未送信補充、双方ACTIVE|
|ACTIVE→RTO/保存失敗|欠落だけ再送、上限/IO失敗はFAILED。全writtenでCLOSE_WAIT|
|CLOSE_WAIT→CLOSED|DONE、要求ridでRELEASE。期限なら同CLOSE再送、世代変更はSTALE|


## 4. CPU と線上の予算（推定、実測値ではない）
- 8,750,000B/s=8545 DATA/s。266,000,000/8,750,000=30.4 clk/BがCPU全量の上限。
- DATA線上長=14+20+12+1024+4+8+12=1094B、本文効率93.6%。ACKは最小84B、2枚に1ACKなら合算約96.4Mbps。
- 1枚に1ACKでは合算約100.5Mbps、半二重の目標を超える。全二重では方向別帯域も記録する。
- LANの追加CRC32は省く。Ethernet FCSをNICが検査する前提で媒体破損を検出する。RAM/ソフト破損まで保証するものではない。serial CRCは維持。
|処理|仮予算clk/B|検証するもの|
|---|---:|---|
|NIC/DMA buffer→SW frame→bulk slot→保存先buffer|3コピー×1..3=3..9|実経路のコピー数、cache冷温、借用buffer寿命|
|PIO/DMA管理|DMA 1..3、PIOは別実測|NE2KのI/O待ちをmemcpyから推測しない|
|ヘッダ検査・bitmap・ACK生成|1500..3000clk/frame≒1.5..2.9|異常経路も測る|
|IRQ入口・回収|1000..4000clk/IRQ≒1..4|1IRQ/frame仮定、RX/TX別IRQなら増加|
|保存先FS処理・協調切替|3..8|同期ディスク待ちとCPU busyを区別|
|DMA合計|約9.5..26.9|残り3.5..20.9clk/Bを入力・表示等へ、保証値ではない|
- TXは読出しbuffer→再送slot→送信frame→NICの2..3コピーを計上。両方向を別測定。
- 1DATA/IRQなら約8545 IRQ/s、ACK/2もRX IRQなら約12817/s、別のTX完了IRQがあればさらに増える。
- 100Hzだけの駆動でC=3なら最大約307kB/s。短周期化後はコピー・PIO・ディスク・Python送受信が律速候補。
- C=3で目標達成に必要な補充周期≤351µs、C=8でも≤936µs。旧2.2ms周期が残れば8枚で約3.72MB/s。
- 合計9.5..26.9clk/B×1024/266≒37..104µs/枚（概算を丸め約40..110µs）。初期budget=440µs、max_units=4。io-tierはこの値を引用し独自値を置かない。
- 旧往復2.2msの目安なら必要C=ceil(8.75MB/s×2.2ms/1024)=19、余裕を含め16〜22を比較。GEMの4枠経路/C=3のままではこの条件で目標未達、PPCはC内の実測値を記録。
- CPU不足で未達なら内訳を報告する。入力・表示遅延を犠牲にして速度だけを合格にしない。
## 5. 前景駆動・排他

Tier との口は 2026-12-20 取り下げ。現行の契約は「縮め」§2「転送の寿命と境目」を参照。

- PC-98 と PowerMac は既存の NET_RX provider と直接の poll で progress_fg を共用する。IRQ は装置の処理と前景要求を担当し、link は前景だけが進める。KAPI は短い割り込み禁止区間で handle を確認・更新する。
- 装置 → demux → FIFO 受信 → 期限 → 再送タイマ → 通知 → 送信を一度ずつ実行する。時間切れでも回収済みの先頭を引き取り、link の各段を進める。予算と再要求は「縮め」§2・§3 に従う。
- 所有中は待たない。進行可能な link の残件があれば所有解除後に次の巡へ進み、拒否された送信しか残っていなければ装置の要求か次の tick を待てる。
- 通常/host readのメモリ引渡しを予算化する。ゲストディスクへの一括コピーは同期保存が超過し得るため初版の入力・表示遅延合否から除外し、時間を別記する。ホストpwrite待ちは通知loopを止めないworker/完了キュー方式とする。
- RTOは割込禁止中も経過するio_clock_usで判定、clock失敗は継続せずエラー。時計換算にlibgcc依存64bit除算を導入しない。

## 6. W2 へ渡す容量契約

2026-12-20 取り下げ。現行の契約は「縮め」§2「転送の寿命と境目」を参照。

## 7. 先に測るものと実機計画
|新規道具|測定|
|---|---|
|userland/commands/lanbench.c|memcpy/CRC32、1KiB/4MiB、整列/非整列、cache冷温、空ループ差引き|
|net/bulk_probe.c|RX入口→dispatch→保存完了、コピー別cycle、IRQ数、CPU busy、最長非yield|
|tools/lan_bulk_bench.py|4MiB両方向、N=1/2/4/8/16/32、欠落注入、通知往復、CSV回収|
- Ra266でまず現行経路の受信1枚費用と保存先単体速度を測る。その後bulkの各条件を5回、中央値と最悪値を残す。
- CPU使用率=busy cycle/経過cycle。idle/IRQ/foregroundを排他的集計し、I/O待ちと二重計上しない。
- 遅延試験の1回のVFS read/writeは≤32KiB（合計4MiB）、各呼出しの間にアプリを進めて表示する。fg_service_input_display_onceはキーの入力queue格納だけで表示しない。同じlan_bulk_bench/lanbenchで非転送時の入力→応答/表示を先に測定。次に4MiB転送中にrshell入力・gshell更新を20回/s発生、p95≤50ms・max≤100msを唯一の共通合否とし非転送との差も併記。io-tierの増分p99≤2ms/max≤5msは参考記録へ下げる。
- payload速度、closeまでの総時間、cache条件、NIC、SHA、budget、N/C、drop/再送数を記録。異なる時計の片道差を計算しない。
- Ra266の8.75MB/sなら4MiB本文約0.479秒。NP21/W 10Mbpsの70%は0.875MB/s・約4.79秒、DATAのみ媒体下限約3.59秒。
- NP21/Wはエミュレーション費用を分け、速度だけでRa266を否定しない。正確性・遅延・容量試験の先行環境とする。
- 実装後にNP21/W停止→配備→再起動。Ra266の物理操作は担当へ依頼。本ラリーで実行しない。

## 8. ファイル割当と段（各ファイル1段・1実装者）
|段|ファイル（新/変更、概算行）|機能・依存／並列|
|---|---|---|
|A|net/bulk_wire.h 新180|形式・定数・内部口、最初に固定|
|B1|net/bulk_tx.c 新280|送り手・再送timer、A後|
|B2|net/bulk_rx.c 新280|受け手・順次保存・ACK、A後B1と並列可|
|C|tools/host_bulk.py 新350|ホスト台帳・fd worker接続、A後B1/B2と並列可|
|Cw|tools/host_bulk_io.py 新160|pwrite/close workerと完了キュー、Cの口確定後|
|D|sys/net/link_rx.inc 変更60|新op長さ/世代検証・dispatch、B後|
|E0a・E0b|sys/net/link.h、sys/net/link.c、sys/net/link_rx.inc|前景で FIFO 受信から送信までを固定順で実行|
|E0k|取り下げ|KAPI は既存の短い cli 区間を維持|
|E0c|sys/net/nic.c|NET_RX と直接 poll の共通入口。nic_dispatch と lan_nic_fg で検査|
|E|sys/net/link.c 変更100|失効・送信優先・bulk接続、共有予約と WINDOW・OPENED/ACK の送出、D/E0c後。NIC の容量の口は使わない（改め: 縮め §2 の OPEN で固定する C）|
|F|tools/host_agent.py 変更100|bulk dispatch・送出、C後Eと並列可|
|G|sys/net/nic.h 変更70|W2容量予約・予算口とNetNicOps.fg_service、Bに先行可|
|G1|sys/dev/net/ne2000/nic_lgy98.c 変更60|GEM の共有 FG は H3 へ。NE2Kのfg_serviceをne2k_bhへ接続、G後（adapter所在を実装時照合）（改め: G1 の実装で設計者が決めたこと を見る）|
|H/H1|sys/net/nic_rx.c、sys/net/nic.h 変更180|既存FG取り込み維持、link23枠・SFS4枠、G後（改め: E0b の欠けの補い・E0c のレビューで決めたこと を見る）|
|H2a|sys/dev/net/e82557/e82557_regs.h 変更30|RFD23・DMAサイズ、G後|
|H2b|sys/dev/net/e82557/e82557_desc.c 変更100|ring初期化/周回/回収、H2a後|
|H2c|sys/dev/net/e82557/e82557.c 変更60|DMA領域確保・境界検証、H2b後|
|H3|sys/dev/net/gem/nic_gem.c 変更120|GEM の fg_service 結線と4枠経路のadmission拡大、G/W2後（改め: G1 の実装で設計者が決めたこと を見る）|
|H3 試験|gem-adapter-host: `gem_adapter_host.c (旧版 fdfc9d80457b)` の `_start()`|公開 credit から満杯・解放・wrap を検証し、23 枠の受入を別に置く。tick 側 RX 所有を維持|
|I|net/bulk_work.c 新180|io_slice_begin/idle_work・bulk自身の再入guard、B1/B2/H/E0cとio-tier A1・A3・T1・T2後、LAN専有|
|J|fs/hostsvc/hostsvc.c 新380|VFS OPEN・fg_service/RXを回す共通FG1待ち、I/G1とio-tier A1・A3・T1・T2およびAC-CTX受入後|
|K|tools/host_fs_meta.py 新250|stat/list等、A後並列可|
|L|sys/fs/serialfs/serialfs.c 変更80|serialを残す経路整理、J後|
|M|tools/lanfs_host.py 変更60|旧LAN起動撤去・移行エラー、F/K後|
|N|net/bulk_probe.c 新150|測定hook、B/H/I後|
|O|userland/commands/lanbench.c 新180|ゲスト測定、N後|
|P|tools/lan_bulk_bench.py 新220|ホスト測定、C後並列可|
|Q0|tests/support/fixtures/lan_bulk_host.c 新350|実bulk_tx/rx.cを偽NIC/時計/保存先で駆動、A後B1/B2と並列可|
|Q|tests/net/lan_bulk.py 新300|Q0をhost compilerで組み実行・Python peerと共通vector・変異、Q0/C後|
|R|tests/net/lan_bulk_capacity.py 新250|容量・予算・変異、G後Hと並列可|
|S|userland/tests/lan_bulk_test.c 新220|実guestのVFS・通知・再起動、J後|
- 表のBはB1/B2両完了を指す。同一ファイルは直列、B1/B2/Cは共通ベクトルで突合。QのCHECK inputsにC実体・ヘッダ・harnessを列挙、source文字列検査で代用しない。
- mount/HostDrv/hsync/netcd/起動CLI/ビルド登録の呼出し元は統合前にrgで棚卸しし、実ファイル1個につき補助段1つ（20..100行）を追加。今回の読取指定範囲外なので所在を確定扱いにしない。
- /hostと旧LAN SFSの全利用者移行までMを完了にしない。NIC adapter変更はW2担当が同様に分割。Tier本体は発注しない。

## 9. 受入→試験→変異
|受入|host/ゲスト試験|変異（runtime RED）|
|---|---|---|
|LE/長さ/末尾/上限|共通byte vectorをx86/PPC、0/1/1023/1024/1025B、4MiB、u32境界|LE反転、len検査除去、offset周回|
|OPEN/CLOSE/回収|300回1KB read、cpのread→write、CLOSED/INLINE欠落と遅延旧OPEN|high照合除去、飛行中の要求の上書き、再TRUNC|
|選択再送|N=8/C=22で境界を跨ぐ、穴/最終ACK欠落、旧base ACK|burst待ち復活、grant加算、bitmap基準誤り|
|保存後credit|順不同受信でもguestの書込みoffsetは昇順、部分write/ENOSPC/close失敗|穴を越して保存、receivedで返却、status無視|
|制御枠・単一RX|4枠満杯と通知併走、NE2K境界、他窓同時予約|制御予約除去、二重広告、予算reset|
|前景の所有と予算|装置直後に時間切れでも先頭の引取りと link 各段が進む|先頭例外・期限・再送を省く|
|前景の再開|既着 ACK が進捗を更新する。無進捗なら期限切れと再確立|失効を飛ばす|
|待ち内進行・通知|NE2KのPIO/TX/reinit進捗、≤32KiBごとのアプリ表示、転送ID付きPROBE|fg_service欠落、待ち内描画、PROBE長さ検査除去|
|/host機能・経路|全VFS操作、常駐＋hsync、HostDrv、serial、CD退行|LAN fallback復活、経路選択誤り|
|内容と性能|4MiB両方向照合・hash、同一道具の非転送基準→転送p95/max、短read1往復|INLINE close前成功、再提示本文欠落、max記録欠落|
- 共通遅延合否は通常/host転送と入力・表示の併走。ゲストディスクへの一括コピーは初版の遅延合否対象外（内容/順序/credit試験は対象）。性能は実機、変異は偽時計/NIC/保存先のC実体でruntime RED、anchorは一意。
- 実装段は変更試験だけ--mutate、対応ビルドとlint。全mutation/check-changedは実行せずCIの担当とする。

## 10. 未決と実物との照合
- ユーザー判断の未決 **0件**。p95≤50ms・max≤100ms、非転送時との差も併記を採用済み。GEMのメーカー上限資料照合は実装ゲートでありユーザー判断ではない。 N/予算調整、W2確定、棚卸し、実測は担当工程の作業とする。
- 実物との食い違い **2件**（設計による変更予定は数えない）。
  1. r0「ARCH_COMPAT_CONTRACTが作業木になく未確認」→今回のorigin/mainには存在。§5はW2の予約で、確定容量保証ではない。
  2. PACK「今はpwriteしてclose」→serialfs_host.pyはsecure側がpwrite_all、他方はseek/write＋withのclose。両方fsyncなし、完了意味は一致。
- 基点9e39176aではlink.c:543、nic.c/310がlink駆動、net_rx_idle:257は既存FG取り込み。E0で旧不変条件と新op受付を更新。TASK_NET_HOSTSVC §0の旧共存方針より今回の決定を優先する。
- 反論: 0件。F1〜F13、R4とユーザー/PM決定を採用。

## 確定 (2026-11-14、Opus 第 2 回、PM 決定を反映)
- N1: io_sliceの内部は複製せずio-tier A1のio_slice_beginを使用、I/JはA1・A3・T1・T2に依存。
- N2: GでNetNicOps.fg_serviceを追加、VFS待ちでNE2K下半分とRX取り込みを直接進める。
- N3: 前景停止中の tick は装置の処理と前景要求を行う。復帰時に受信、期限の順で評価する。
- Tier側N3: lan_bulk_step自身がbusyを持ち、入れ子は無変更でIO_MORE、全終了経路で解除。
- N4: 待ち内はキーの入力queue格納だけ、表示せず、遅延試験のread/writeは1回≤32KiB。
- Tier側N4: JはAC-CTX適合入口から共通FG1待ちを使い、終端/負値まで有限のroundを反復する。
- N5: PROBEは転送ID付きの4Bだけを受け付ける。

## 追記 (2026-12-19) — main 1a1f7ee97 との照合と M0 の前の確定

> 出所: 照合 24 件 (astra) → sol のレビュー 19 件 → astra の r2 → Opus の条件付き確定を PM が反映 (U82 の 1 巡)。以下の追記が本文と食い違う所は追記を正とする。


### r1→r2 の変更

- 予算　共有 slice は1単位目から take 成功を要する。
- 割込　FG の link 実行中は IF/EE を有効にする。
- 登録　常駐 descriptor の全項目と登録失敗の戻りを固定。
- 枯渇　最後に実行した段の次から再開。
- GEM　poll 内の TX/RX 回収にも同じ slice を渡す。
- 予約　旧 DATA と bulk の広告から保存までの枠移動を定義。
- 診断　FIFO 件数を5 bit に広げ、ホストの読出しを同期。
- CD　L で PC-98 の netcd を専用 CALL に結線。
- META　追加 kind は [段 8](LAN_BULK_STAGE8_DESIGN.md) で廃止。
- 起動　共通 CLI の入力、保存先、回数、測定区間を指定。
- 観測　kdebug_call に開始・終了・読出しを割当。
- 配置　集計を sys/kern/kdebug に移す。
- 表示　連番をアプリの応答・present 完了まで渡す。
- 欠測　件数を残し、該当試行を判定不能とする。
- 冷温　両機種で同じ予熱・追い出し手順を使う。
- 割当　計測・受信・回収の所有ファイルと段順を追記。
- 依存　I と G1 の完了、実行文脈と時計を J の関門とする。
- 契約　G/W2 で共通契約を更新。

### §7 を最初に実装する（段 M0）

bulk 未実装の像とホストで M0 を完了できる。計測構成の観測点、guest の操作、host の収集を先に固定し、同じ道具で後続段を比較する。

|入口案・置き場|操作|出力・試験|
|---|---|---|
|両機種の userland/diag/lanbench.c、lanbench micro|1KiB/2MiB の memcpy・CRC32。整列と1Bずれ、予熱直後と測定前に作業領域を追い出した条件を分け、同じ反復数の空ループを差し引く|経過、バイト数、反復、空ループ費用、照合値。偽時計と既知 CRC、コピー後の全バイトを検査|
|lanbench sink / baseline / read / write|保存先単体、非転送、現行 /host の順。read/write は1呼出し最大32KiBで計4MiB、呼出し間に制御をアプリへ返す|呼出結果、実バイト、先頭から close 完了まで (`elapsed_us`) とそのうち CRC と照合の時間 (`check_us`)、内容 hash。短い read、部分書込、末尾不一致を検出|
|sys/kern/kdebug/bulk_probe.c（測定構成のみ）、kdebug の開始・終了・読出し|旧 RX 入口、dispatch、引渡し、各コピー、yield の境界に採番。開始時にカウンタを初期化し、測定中はメモリに集計、終了後に回収|1枚の費用、コピー別 cycle、RX/TX IRQ 数、最長非 yield、idle/IRQ/FG の排他時間。割込みを挟む偽時系列で総和と busy 比を検査。時計能力不足は欠測を明示|
|tools/lan_bulk_bench.py --mode baseline/legacy/bulk --csv FILE（案）|まず baseline で rshell 入力と gshell 更新を20回/秒。legacy と bulk の各方向でも同じ刺激を与える。送出と応答／表示確認を同じ時計で対にし、入力 queue 到達時刻と区別|試行ごとに機種・NIC・SHA・方向・保存先・cache・budget・N/C・実バイト・経過µs・payload B/s・CPU busy・drop/再送・p95/max を CSV。未着応答や表示未確認を成功標本にしない|
|tests/system/lan_bulk_bench.py、tests/support/fixtures/lan_bulk_bench/、tests/registry.toml|既知の遅延列、欠測、close 遅延、欠落注入0/1、偽時計と guest 出力で集計を固定|中央値・nearest-rank p95・最大・非転送との差、ms/µs 換算を検査。max 欠落、close 前終了、転送なしを0ms扱いする変異を RED にする|

- 共通書式 `lanbench micro|sink|baseline|read|write [--path P] [--dest D] [--repeat N] [--bytes B] [--seconds S]`。既定 P=/host/lanbench.dat、D=lanbench.out（書込可能な guest ディスクの作業ディレクトリ）、N=5、B=4194304、S=10。micro は固定2サイズ。baseline は S 秒無転送、sink は生成パターンを D に保存、read は P を読み検算、write は同パターンを P に保存。ディスク保存比較は read に明示した --dest へ順次保存。例 `lanbench read --path /host/read.bin --dest read.out --repeat 5`。host が read 用既知内容を事前配置し write は専用試験ファイルを使用。
- 1反復につき準備後・最初の操作直前に開始、最後の close（保存比較は D も含む）直後に停止。micro は各サイズ・配置で直前に同じ領域を1回走査した温条件、後半2MiB（memcpy の dst）を64B刻みで全走査した冷条件をこの順で測る。配列確保失敗は試行エラー。
- 測定像だけが既存 kdebug_call に LANBENCH_START / LANBENCH_STOP / LANBENCH_READ を登録。開始は集計をゼロにして稼働、停止は凍結、両者の戻りは0または負の OS32 エラー。READ は凍結後に版1の列（u64、native、順に elapsed_us, frames, dispatch_cycles, handoff_cycles, copy_cycles[経路ごと], rx_irq, tx_irq, max_no_yield_us, idle_us, irq_us, fg_us）を返す。copy の順は NIC→共通、共通→link、link→保存。lanbench が名前付き十進値を出力。IRQ は中断された区間を一時停止し、復帰時に再開。
- host は rshell と gshell を別試行で各20Hz駆動。host_rshell の通知要求IDを刺激連番にし、rshell_lan のコマンド入力で echo した連番を rsh_lan_flush の出力で照合。gshell は gserial_link の通知で連番を受け、作業中の gshell 画面に連番を描画、wm の該当領域の flush_present 成功後に同じ ID の完了を gserial_link で返す。各対象で同一の転送操作を分割してアプリのイベント処理に戻す。host の未応答・未表示件数を記録し、1件でも欠測した試行は判定不能。
- ホストが通知ごとの連番と送信時刻を保存し、同じ連番の応答・表示完了報告を回収。guest cycle と host 時刻の差は取らない。表示完了はアプリが該当更新を反映した地点で報告する。
- legacy では N/C を適用外と記す。bulk 結線後は N=1/2/4/8/16/32、実 C と欠落条件ごとに各方向5回。中央値・最悪値・個々の試行を保存。Ra266 は 8,750,000 B/s と CPU 内訳、共通遅延は p95≤50ms かつ max≤100ms。ゲストディスク一括保存は時間・順序・内容を別集計。NP21/W と実機の測定は PM が手配する。

### §2・§5　既存の所有とつなぐ口

- LIST は現行4列を保つ。os32.fs の広告は作らず、現行 os32.file と os32.iso9660 の行は個別に扱う。両端で同じ一覧を試験する。ファイル操作は [段 8](LAN_BULK_STAGE8_DESIGN.md) の bulk と SFS CALL へ移し、不対応なら明示エラー。netcd のブロック操作は os32.iso9660 の既存 SFS CALL が引き受けられることを両機種で確認してから raw を外す。
- [段 8 の決定](LAN_BULK_STAGE8_DESIGN.md) により META v1 の kind 拡張を取りやめる。unlink_target と same_file は SFS CALL、resource_check/refresh は常駐 owner の世代照合を使う。ホストの worker が open/pwrite_all/close、イベントループが台帳と完了通知を所有する。

- 以下は新設口の案。bulk_transfer は VFS 呼出し1回分の通番・再送/保存 slot・busy・結果を所有。link が peer/sess/epoch と既存 handle、NIC が poll/demux と待機中の再開位置を所有する。

```c
int lan_bulk_step(void *transfer, struct io_slice *slice);
int progress_fg(struct io_slice *provider_slice);
int link_dispatch_fg(u32 rx_limit);
struct bulk_transfer; /* 同時に一つ。tx/rx の slot 領域を共用 */
int host_wait_round(struct bulk_transfer *t); /* 新周回でだけ begin(440,4) */
/* NetNicOps の追加メンバ案 */
int (*fg_service)(struct io_slice *slice);
```

- I の io_desc 初期値は id=IO_SVC_LAN_BULK、default_tier=2、default_budget_us=440、budget_min_us=1、budget_max_us=500、max_unit_us=110、reserved={0,0,0}、step=lan_bulk_step、state=&常駐 bulk_transfer。io_register の負値は初期化元へ返し bulk を開始しない。成功後に要求ごと io_request。再入なら slice 未変更で IO_MORE。dispatcher の slice は limit(440,4)、時計失敗は失敗結果、全復帰で所有を返す。
- J は開始前に FG1、IRQ/例外深さ、共有所有・再入を確認。周回で NIC 下半分→共通 RX→link→bulk、入力はキューまで。装置・フレーム単位で take し、各段で begin し直さない。下半分が全単位を使ったら次周回へ進行位置を渡し、常時 RX でも保存・通知を枯渇させない。IO_WAIT は NIC と期限を再確認し、HLT・idle_wait_step・アプリ描画を呼ばない。入力 repeat は既存 input_step、通常キーは既存入力源が所有する。
- G1 は ne2k_bh の running/nic.busy と既存予算付き処理を共有。adapter は slice を下半分に渡し、先取り take と内部 take を同じ作業に重ねない。RX 走査と link の dequeue も共通予算を使う。

|部品の境目|E0/H/G1/I/J の実行規則|
|---|---|
|FG 所有|ticking の所有中は再入せず、前景へ要求を戻す。処理中の新着を保ち、保留 poll・reset を片付けてから unbind する。|
|周回|装置・demux・link を一度ずつ。link は受信、期限、再送、通知、送信の順で進める。|
|共有予算|provider の装置は残り最大 1 単位。直接の呼出しは demux の予算を取り直す。先頭 1 枚の例外を保つ。|
|poll の入口|共有 FG は NetNicOps.fg_service(slice) へ。GEM は状態・watchdog・TX 最大 8 完了を 1 take、RX descriptor ごとに 1 take。82557 の RFD 確認と RU 再開にも take を要する。（改め: H3 の設計 を見る）|

### §6　PC-98 の受信容量

2026-12-20 取り下げ。現行の契約は「縮め」§2「転送の寿命と境目」を参照。

### §1・§6　PowerMac の統合判断（POLICY_DEV §1 の3点）

1. 同じ機能は common link、Host Services、VFS にある。PowerMac の SFS CALL と GEM FIFO は既設。両機種が同じ op、同じ /host、同じ計測 CLI を使う。
2. wire・状態機械・待ち・予約と UX は共通。PIO/DMA と FIFO 容量は NetNicOps の adapter、µs 時計は既存 provider。GEM は RX128/124公開と FIFO 4×1514B を区別する。まず C≤3、H3 で FIFO 23・共通 queue 23 を確認して C22 を測る。descriptor の変更は不要。
3. AC-NET-1〜3 の現行 page 窓・旧 RTO を維持し、新 op の予約と µs RTO を追記。AC-CTX-4/5 と AC-TIME-4 を入口・時計の関門にする。PC-98/PowerMac 共通 vector、満杯/解放、待ち内通知、世代変更、VFS と CD を確認。GEM は一回の総 descriptor 走査上限と DMA 同期も確認する。能力差は実 C・実測値として報告する。

### §8 差替え段表（同じファイルを触る段は直列）

|段・依存|割当ファイル|完了点|
|---|---|---|
|M0（旧 N/O/P の先行部分）|sys/kern/kdebug/bulk_probe.c、userland/diag/lanbench.c、tools/lan_bulk_bench.py、上記測定試験|bulk なしで baseline/legacy を採取。後続はイベントと bulk モードを同じファイルに直列追加|
|A → B1/B2|sys/net/bulk_wire.h → sys/net/bulk_tx.c、sys/net/bulk_rx.c|共通 byte vector、別々の TX/RX 実体|
|A → C/Cw/K|tools/host_bulk.py、tools/host_bulk_io.py、tools/host_fs_meta.py|台帳、fd worker と完了 queue、META の再提示|
|G → G1|sys/net/nic.h、sys/dev/net/ne2000/nic_lgy98.c、sys/dev/net/ne2000/ne2000.c|容量・slice 口、実 BH。82557 の共有 poll は G1、GEM は H3 に改める（改め: G1 の実装で設計者が決めたこと を見る）|
|E0a・H1 → E0b → E0c|sys/net/link.h、sys/net/link.c、sys/net/nic.c|前景の所有と固定順。nic_dispatch の実体と b04_boot_lifetime の起動試験を更新（改め: E0b の欠けの補い・E0c のレビューで決めたこと を見る）|
|G → H1/H2/H2n/H3|sys/net/nic_rx.c、sys/dev/net/e82557/{e82557_regs.h,e82557_desc.c,e82557.c,nic_e82557.c}、上記 NE2K、sys/dev/net/gem/nic_gem.c|各段の実容量、GEM は tests/support/fixtures/nic_dispatch/dispatch.c に満杯・wrap 追加（改め: E0b の欠けの補い・E0c のレビューで決めたこと を見る）|
|G1/H2/H3 → E|sys/net/link.c|2026-12-20 取り下げ。縮め §2 の OPEN で固定する C を使う|
|B・E0 → D/E|sys/net/link_rx.inc、sys/net/link.c|新 op 検証、失効、制御優先と bulk の最低機会|
|C/K → F|tools/host_agent.py、tools/host_services.py|受信 dispatch、worker 完了、通知優先|
|B/H/E → I、I と G1 → J|sys/net/bulk_work.c、sys/fs/hostsvc/hostsvc.c|AC-CTX-4/5 の FG1・IRQ/例外深さ・IF/EE 復元、AC-TIME-4 の両機種 µs 時計を確認して J に進む。既存 Tier と FG1 直接待ち、VFS 1呼出し1転送|
|J → L・起動結線|sys/fs/serialfs/{serialfs.c,serialfs_persistent.c,sfs_session_fg.c}、sys/platform/pc98/kernel_boot_memory.inc、sys/platform/powermac/{hostfs_boot.c,hostfs_link_io.c}|sys/dev/block/netcd.c の open・読取・再接続を PC-98 の os32.iso9660 専用 SFS CALL client に結線。常駐 mount の世代、両機種の CD、UART、sys/dev/hostdrv/hostdrvfs.c と userland/system/hsync.c の公開動作を確認|
|F/K/L → M|tools/lanfs_host.py、tools/host_agent_service.py、tools/host_sfs_link.py|旧起動を整理。tools/host_agent.py の旧 MARK import も解消し、CD 専用 CALL と serial を試験|
|A → Q0、B/C → Q、G/H → R、J → S|tests/support/fixtures/lan_bulk_host.c、tests/system/{lan_bulk.py,lan_bulk_capacity.py}、userland/diag/lan_bulk_test.c|§9 の実 C と Python peer の vector、偽時計/保存先の失敗、guest で通知・再起動|
|各段の登録|build/sources/ownership.mk、対応 source set、build/programs.mk、build/ppc-user.mk、tests/registry.toml|両構成への結線、実体入力と変異を登録。nic_dispatch、e82557_irq、ppc_netcd、work_time_diag の関係入力を更新|

同一ファイルの追記順と上表の追加所有先を次に示す。

|段順|実ファイルと分担|
|---|---|
|M0 → E0/G1 → H → I/J|sys/net/nic.c（計測・FG 所有・共有 poll・予約・周回）、sys/net/rx_work.c（計測・先頭 take）、sys/net/link_rx.inc（計測・H1 admission・D dispatch）。同一ファイルでは H1 後に D|
|M0 → E0 → D/E|sys/net/link.c（dispatch/コピー観測点と所有）、sys/net/nic_rx.c は M0 のコピー観測 → H1 の queue。sys/kern/idle_work.c と sys/kern/io_work.c は M0 の idle/yield 計測 → I の登録試験|
|M0|sys/include/kdebug_measure.h、sys/kern/kdebug/kdebug_module.c、sys/kern/module/kdebug_call.c が測定構成の入口。tools/host_rshell.py、userland/shell/rshell_lan.c、userland/gshell/src/gserial_link.rs、userland/gshell/src/wm.rs に連番経路。IRQ 入口・出口は既存 tick probe と区間端を共有|
|G/W2 → G1 → H|docs/decisions/ARCH_COMPAT_CONTRACT.md は G/W2。sys/net/nic.h は G→G1。sys/dev/net/gem/nic_gem.c と sys/dev/net/gem/ の共有 FG は H3 に改める、tools/ppc/link_sh_run.py は H3。sys/dev/net/e82557/{nic_e82557.c,e82557.c,e82557_desc.c} は G1→H2。ne2000.c は G1→H2n|
|L → M|L で netcd の両機種 BREAD を CALL 経由で試験してから M で raw 起動を外す。tools/host_agent.py は F→L の CD 試験→M|

未決のユーザー判断は0件。実機の速度と遅延、DMA 容量と IF/EE 復元の実証は実装段の受入事項。

反論なし。

### 確定 (2026-12-19、Opus の第 1 回は条件付きで確定、PM が反映)

- N1 予算: 全経路で demux の先頭 1 単位に既存の例外を使う。（改め: H3 の設計 を見る）
- N2　2026-12-20 取り下げ。「縮め」§3・§5 を参照。
- N4 表示は測定像の rshell と gshell から共通の測定処理を 32 KiB ずつ進める。[測定像の運用](../../design/kdebug/kdebug_module.md#lan-の転送中の応答を測る)を参照。
- N5 観測: kdebug_call の op は LANBENCH_START / LANBENCH_STOP / LANBENCH_READ を kdebug の op の表の末尾に足す (番号は表の次の空き、header は kdebug の op の定義と同じ所)。READ は 13×u64 = 104B の本体と、別欄の版 (u32)。渡された大きさが 104 と違えば OS32_ERR_INVAL。
- 細かい点: nic_gem.c の bit 配置の注釈も H3 の変更先に入れる。
- PM 決定 (段の大きさ): M0 は 1 段に収まらないので 3 つに分け、順に出す。M0a = lanbench の CLI (micro・sink・baseline・read・write) と tools/lan_bulk_bench.py の集計・CSV と試験 (kdebug と刺激なし、時間は lanbench の経過だけ)。M0b = kdebug の LANBENCH_START/STOP/READ と観測点 (bulk_probe)。M0c = rshell・gshell の刺激と表示完了の連番の経路 (N4) と遅延の集計。
- M0a の直しで決めたこと (PM): PowerMac 7450 の単一確保上限は実測 5,787,616 B。両機種で前後 2MiB の領域を反復間で再利用する。冷条件の走査は P-II・G4 の L2 を追い出すが、7455 の 2MiB L3 の完全な追い出しは保証しない。
- M0b で決めたこと (PM): READ の版は戻り値。成功は版番号 1 (u32)、失敗は負の OS32 エラー。buf には 104B の本体だけを書く。
- M0b で決めたこと (PM): cycle の列は機種の細かい計数器の刻み (TSC / Time Base)、測定像では tick_hz を lanbench が出す。
- 通常像での [転送測定](../../design/net/README.md#lan-の転送測定) は常駐 /host では LAN、非常駐では --port でシリアルから起動する。PowerMac の C-GUI 受入の root には lanbench を入れない (staging 1004/1024 KiB)。
- 段 A で決めたこと (PM): op の番号は既存の link の表の次の 12〜20 (OPEN・OPENED・BULK_DATA・BULK_ACK・CLOSE・CLOSED・PROBE・FS_META・FS_RESULT)、線上の定義は sys/net/bulk_wire.h、既知の byte 列は tests/support/fixtures/lan_bulk_vectors.txt (ホストの peer も同じ表を読む)。META の成功レコードは既存の SerialFS に合わせ、stat は kind・size・mtime、list は 1 件ごとに kind・size・name_len・name とする。
- 段 B1・B2・C で決めたこと (設計者 astra、PM が確定): 送り手 (sys/net/bulk_tx.h) と受け手 (sys/net/bulk_rx.h) は、転送の状態と C 個の slot を呼び元が持ち、外との口は関数ポインタ (送信は受理/未受理を返す、読み出し元・保存先) と u32 µs の時計の引数。1 回の step で 1 フレームまで。session・要求 ID・世代の検査は link (段 D)、転送 ID と転送の状態の検査は送り手・受け手。ACK の grant は min(total, base+C) と等しい物だけ受け付ける (C は OPENED の rx_slots)。受け手は保存で進む grant と ACK で知らせた grant を分け、DATA の受理は知らせた方で判定。送り手は自分の失敗 (OS32_ERR_IO・OS32_ERR_TIMEOUT) と相手の失敗 ACK のどちらでも CLOSE(abort=1) を出して CLOSED で終え、最初の失敗の status を残す (ホストの台帳が active を閉じるため)。ホストの台帳 (tools/host_bulk.py の BulkLedger) は確立した (sess, epoch, peer) ごとに 1 個、Cw の I/O は io.submit の Future、DONE の後は終端の結果だけを残す。
- 段 B1・B2・C の取り込みで次の段へ送る項目: (C) CLOSE の後の ACK・DATA の無視と DONE の後の解放に専用の変異を足す。(M0a から) 最初の空ループの暖機、write の CRC を期待値と比べる。(M0b から) BUSY の移動の試験。
- link_dispatch_fg は進行可能な残件に IO_MORE、処理済みに IO_DONE、空または送信完了待ちだけなら IO_WAIT を返す。

#### E0b の欠けの補い (2026-12-19、PM 決定、設計者 astra)（2026-12-20 取り下げ、縮めの節を見よ）

#### E0k の取り下げ (2026-12-19、PM 決定、設計者 astra)

KAPI の排他は sys/net/link_host_api.inc の短い cli 区間に残す。
U71 の前景 1 本・協調切替の下で、KAPI と FG 周回が入れ子になる入口はない。

#### E0c で設計者が決めたこと（2026-12-20 取り下げ、縮めの節を見よ）

#### E0c のレビューで決めたこと (2026-12-19、PM 決定、設計者 astra)（2026-12-20 取り下げ、縮めの節を見よ）

#### G1 の実装で設計者が決めたこと (2026-12-19、設計者 astra)

- NE2K の共有入口と登録 BH は running と nic.busy を共有し、共有周回は下半分の内側で 1 単位を取る。単独 BH の batch と先行 demux は従来どおり。
- 82557 の FG は 既着 RFD の確認・停止 RU の再開確認と、保留 TX の完了確認を交互に行う。共通 RX は確認済みの RFD を渡す。復旧の段進めは tick が所有する。
- idle の poll 型 NIC は共有 FG でも静止中は 1 ms に 1 回、受信直後は毎周装置を進める。demux と HELLO の期限・送信は毎周機会を持つ。 最初の製品の利用者は H3 の GEM (G1 では poll と fg_service を両方持つ製品の NIC は無く、模型 shared_poll_adapter で確かめる)。
- GEM の共有 FG は H3 に移し、G1 は旧 poll を使う。PM の link-sh 照合では b16f226a8 は 3 回失敗し、GEM の 3 ファイルだけを f2851126e に戻すと通過した（基点も 3 回通過）。H3 の受入では ppc_link_session の early・late をそれぞれ複数回通す。
- 装置 → demux → link の FIFO 受信 → 期限 → 再送タイマ → 通知 → 送信の順で一度ずつ実行する。共有 FG 中の IRQ は次回を要求する。
- 82557 の credit は従来どおり全 RFD を調べて求める。

#### H3 への送り項目（GEM の共有 FG）

- 静止中の同一 ms で装置の再走査が HELLO 再送の予算を使い切らず、再接続後の応答を回収できることを確認する。
- 旧 poll は状態・RX watchdog と TX 回収に同じ時刻を使う。RESETTING では reset を一段進め、途中で reset に入った場合も TX を回収しない。bind 外の reset/PHY は機種サービスが進める。
- TX 完了は最大 8 件。完了ごとに pending と tx_started を更新し、残件が 5 秒経過すれば reset する。送信時には回収せず ring 長−1 で AGAIN になるため、1 件回収に縮めた場合の満杯への影響も照合する。
- TX の後で FIFO の空き（最大 4 枠）まで、異常分を含め最大 8 descriptor を走査する。共有 FG での descriptor ごとの take、予算切れからの再開、IRQ poll への引渡しを照合する。
- 装置なし・poll 失敗・READY 喪失では全 packet と途中の走査状態を破棄し、RX 打切りでは既受信分を保持する。週次失敗時の ring 使用量と時間切れの位置は未観測。
- sol の読み取りの調べ (2026-12-19、仮説・未観測): 最も確からしいのは共有 FG で GEM の装置処理・demux・link が同じ 120µs・8 単位を分け合い、装置処理で時間を使い切ると受信済みフレームが packet キューに滞り、HELLO・ACK・WINDOW が遅れること。sys/net/rx_work.c の最初の demux 1 件の保証が時間切れで外れたこと、ticking 中の IRQ poll の繰越の廃止と 2 jiffy の RX 救済の判定も候補。H3 の設計の前に QEMU で io_slice の時間・単位切れの回数、demux と link の実行数、packet_count・rx_head・RX_COMPLETION・RX_KICK・last_idle_jiffy・last_fg_jiffy・link_hello_ok を時系列で取り、HELLO・ACK の pcap と照合して原因を決める。他の候補は fg_rx_left の IRQ poll による中断、RX_KICK の 4 descriptor 単位の補充の遅れ、TX watchdog による reset。

#### D・E への送り項目（G1 の実機 Ra266 の観測、2026-12-20、PM）

- 82557 は IRQ で受信を取り込まない（poll なし、E0c から同じ）。開いた要求を残したまま前景が計算に入ると、要求は無進捗 1 秒で STALE になる（sys/net/link_host_api.inc の link_deadline_step）。IRQ0 の救済が RELEASE を送るが RELACK を取り込めず、送り直しの上限で link_resync に入る（sys/net/link.c の link_timer_step）。計算の間は同じ sess・epoch+1 の broadcast HELLO SYN を約 1 秒おきに出し続ける。計算の後は CONFIRM で同じ sess に戻り、落ちるのは開いていた要求 1 回分だけ。G1 の c 項目（rid=121、41 往復）で観測し、E0c の c 項目は開いた要求が無く起きなかった。D・E の失効と制御の優先の設計で、IRQ で受信できない NIC の救済中に再同期を起こすかを決める。

#### H2 の欠けの補い (2026-12-20、設計者 astra、sol・Opus レビュー済み)

##### r2→r3 の変更

- P2 寿命：e82557_irq を拡張し、実 probe・停止・解放と実 DMA wrapper・pool を同じ試験で通す。
- P3 [C4]：領域容量と R4 の要求を共通のページ数から導き、allocator の上限を静的検査する。
- P3 根拠：RU_BASE の設定値と link・RU_START に渡す PA の関係を明記する。

##### 案 B の配置と容量

23 RFD の末尾 4 件を独立した DMA 領域に置く。各要求の align=16、limit と 64 KiB 境界条件は現行どおり。第 0 領域は CB/TCB と RFD 0..18 で 31,104 B（8 ページ）、第 1 領域は RFD 19..22 で 6,208 B（2 ページ）。実 C は縮め §2 のとおり OPEN で決めて固定する。

以下は e82557_regs.h と e82557_desc.c の断片。領域上限は選んだページ配分、END は allocator に渡す要求長である。既存の CB/TCB 非重複と RFD_HEADER＋RFD_SIZE＝STRIDE の検査も維持する。

~~~c
#define E82557_RFD_COUNT       23u
#define E82557_RFD1_COUNT      4u
#define E82557_RFD0_COUNT      (E82557_RFD_COUNT - E82557_RFD1_COUNT)
#define E82557_RFD1_OFF        0u
/* ページ数の定義は R4 と共有する sys/include/e82557_dma_layout.h に置く。 */
#define E82557_DMA0_PAGES      8u
#define E82557_DMA1_PAGES      2u
#define E82557_DMA0_CAP        (E82557_DMA0_PAGES * MEM_PAGE_SIZE)
#define E82557_DMA1_CAP        (E82557_DMA1_PAGES * MEM_PAGE_SIZE)
/* e82557.c で dma_pool.h の要求上限と突き合わせる。 */
STATIC_ASSERT(E82557_DMA0_CAP <= DMA_POOL_MAX_BYTES, dma0_pool_limit);
STATIC_ASSERT(E82557_DMA1_CAP <= DMA_POOL_MAX_BYTES, dma1_pool_limit);
#define E82557_DMA0_END (E82557_RFD_OFF + E82557_RFD0_COUNT * E82557_RFD_STRIDE)
#define E82557_DMA1_END (E82557_RFD1_OFF + E82557_RFD1_COUNT * E82557_RFD_STRIDE)

STATIC_ASSERT(E82557_RFD1_COUNT > 0 && E82557_RFD1_COUNT < E82557_RFD_COUNT, split_valid);
STATIC_ASSERT(E82557_DMA0_END <= E82557_DMA0_CAP, dma0_fits);
STATIC_ASSERT(E82557_DMA1_END <= E82557_DMA1_CAP, dma1_fits);
STATIC_ASSERT((E82557_CB_OFF | E82557_TCB_OFF | E82557_RFD_OFF |
               E82557_RFD_STRIDE | E82557_DMA0_END) % E82557_DMA_ALIGN == 0, dma0_aligned);
STATIC_ASSERT((E82557_RFD1_OFF | E82557_RFD_STRIDE |
               E82557_DMA1_END) % E82557_DMA_ALIGN == 0, dma1_aligned);
~~~

両要求成功時に ring.va/pa[0] を第 0 handle の VA/PA＋RFD_OFF、ring.va/pa[1] を第 1 handle の VA/PA＋RFD1_OFF とする。次の計算を VA と PA で共有する。

~~~c
u32 part = i >= E82557_RFD0_COUNT;
u32 off = (part ? i - E82557_RFD0_COUNT : i) * E82557_RFD_STRIDE;
/* RFD の VA = ring->va[part] + off（バイト単位）、PA = ring->pa[part] + off */
~~~

各 RFD の link は次の論理添字（末尾なら 0）の PA、受信フレームは当該 RFD の直後。e82557_probe_reset_base.inc の probe_reset_base が RU_BASE に 0 を設定するため、RU base 相対の link と RU_START の SCB_POINTER は絶対 PA になる。開始・再開には現在の dev の PA を渡す。

##### 変更表

基点で rg により e82557_rfd、e82557_rx_*、rx_ring、rx_pa、RFD 配置定数、RU_START を照合した。製品ファイルは sys/dev/net/e82557/、fixture は tests/support/fixtures/ 配下。

|ファイル|対象と変更|
|---|---|
|e82557_regs.h、e82557_desc.h/.c|配置型を宣言し、rfd、rx_init（link 設定と reown）、rx_reown、rx_scan_one、rx_scan、rfd_recycle（回収枠・旧末尾）の全操作に同じ配置を渡す。|
|e82557.c|rx_ring・rx_scan・rx_pa、ru_restart と e82557_fg_service の scan_one、ru_restart と probe_ru の RU_START、e82557_tick と e82557_probe の reown、recv_frame の受信・回収を追従。probe・巻戻し・解放・隔離は両 handle を扱う。|
|e82557_probe_loopback.inc|初期化を新 API にし、完了待ち・OK・長さ・アクセス記録・データ比較の直接参照をすべて RFD 0 の VA にする。CB/TCB は第 0 領域。|
|e82557_irq/model.c|complete_frame・exercise のフレーム投入・全件完了、exercise の初期化、模擬 SCB ポインタを分割配置に合わせる。寿命ケースでは有効な PCI I/O 窓を与え、reset 後 CU/RU idle、ACK と CU_BASE/RU_BASE の command clear、EEPROM 幅検出・有効な単一宛先 MAC 3 語・compat 読みを返し、実 e82557_probe の DMA 段に到達させる。|
|e82557_irq/model.c、sfs_stale_peer/facade.c、tests/system/e82557_irq.py|既存 facade.o（実 lan_module.c）を再利用。driver 側の alloc/free を lan_module_dma_alloc/free に結び、wrapper 側の dma_alloc/free と driver の mark_leaked は実 dma_pool_math.c の dma_pool_state_alloc_buf/free/mark_leaked に接続。模擬 module_ref_acquire/release は種別ごとに同じ module_record を更新し、既存 IRQ 検査を維持する。|
|sfs_stale_peer/exchange.c|exercise の初期化で両 VA/PA を設定し、inject の模擬 peer 応答を dev が指す実領域に投入。既存 exchange の期待値も通す。|
|tests/system/e82557_irq.py、tests/system/sfs_stale_peer.py、tests/registry.toml|両 fixture を既存入口でビルド・実行し、既存変異の置換元を新しい呼出しに追従させる。下記の境界・寿命変異を登録する。|
|nic_e82557.c、lan_body.c、lan_module.c|既存 rx_free/ready の経路で実空き数を伝える。DMA の参照は lan_module_dma_alloc/free が所有し、driver で二重計上しない。|
|R4 dma_pool.inc|DMAP_NIC_BYTES を共有ヘッダの両 PAGES × MEM_PAGE_SIZE に置き換え、各 pre で非重複と返却後の空き 16 ページを検査する。|

##### 確保・停止と受入条件

IRQ 登録・BM 有効化前に DMA0_END、DMA1_END の順に要求する。第 2 要求が失敗したら第 0 handle を返し、alloc 理由で decline。両方確保済みの巻戻しと通常 release は既存の停止確認・解除手順の後に両方を返す。
lan_module.c の lan_module_dma_alloc/free では要求前に参照を取り、要求失敗または free 成功で 1 本戻す。実 wrapper を通して MODULE_REF_DMA の本数と各 handle の状態を別々に検査する。

|e82557_irq 寿命ケース（初期 pool 16 ページ）|実 wrapper の参照数・実 pool の受入条件|
|---|---|
|上記 SCB/EEPROM 応答で probe。wrapper より下で第 2 alloc のみ失敗させる|失敗分を wrapper が戻し、第 0 handle の free 後は参照 0、空きは開始時と一致。注入解除後の再 probe で両要求が成功する。|
|probe の IRQ 登録失敗＋reset idle で巻戻す。通常解放は同じ実 wrapper で両 handle を確保した RUNNING 状態から実 lan_module_quiet→IRQ/tick 解除→実 lan_module_release を通す（PHY・loopback の模擬を省く）|異なる両 handle を各 1 回返し、参照 0。再 probe で両 VA/PA を再設定する。|
|IRQ 登録失敗後の reset のみ busy にして probe 巻戻しを隔離。稼働中の停止経路と quiet でも同じ停止失敗を与える|既存の mark_leaked の各経路（e82557.c の failed_dma・e82557_probe・lan_module_quiet）で両 handle を各 1 回マークし、再利用させず参照 2 を保持する。|

##### 試験と変異

- 模擬 VA・PA を各々非隣接に置く。fixture は二つの backing から独立に期待アドレスを計算し、後半の実メモリへ識別できるフレームを投入する。製品経路で payload を受信し、同じ枠の完了・長さが回収時に消えることを検査。VA だけ／PA だけを先頭からの通算に戻す変異を別々に落とす。
- 18→19 と 22→0 で旧末尾の link がそれぞれ第 1／第 0 領域の先頭 PA を指すことを読む。各境界で満杯時は旧 EL 解除→新 EL 設定、非満杯時は新 EL 設定→旧 EL 解除を実書込で記録し、最後の EL が新末尾だけにあることを検査。移動先を旧領域に固定する変異と順序逆転を落とす。
- 両境界で dev が 19／0 の状態から RNR 再開させる。RU_START を模擬 SCB が受けた瞬間の SCB_POINTER が第 1／第 0 の RFD 先頭 PA と一致することを確認。開始先を他方にする変異を各境界で落とす。
- 第 2 要求失敗を注入する。巻戻し漏れ、通常解放で第 1 free を落とす変異、隔離で片側の mark_leaked だけを落とす両向きの変異を上表の条件で検出する。
- 23 件使用→1 件回収→RNR 再開→周回を通し、制御枠控除後の C16・C22 を確認する。空池では LAN 10＋PCM 4＋USB 1＋1、R4 の pre=2 では空き 2＋8 に大→小の順で収まる。空き 5＋5 は decline。
- 訂正 (2026-12-30)　上の同居計算は OHCI 1 台だけを数えた。USB はコントローラ 1 台が 3 ページで、LAN 10＋PCM 4＋GeForce 1 の 15 ページに足すと、OHCI 2 台と EHCI 1 台で 24 ページ、OHCI 3 台と EHCI 1 台で 27 ページ (計算値)。[DMA の池の設計](../mm/DMA_POOL_DESIGN.md) の 32 ページに収まる。

##### ハードウェア根拠と確認範囲

Intel 8255x Open Source Software Developer Manual は指定の docs/hw ディレクトリが存在せず、/home/hight/os32-tmp/ref 下でも発見できなかった。資料未照合。FreeBSD if_fxp.c:2631–2646、2684–2685 の個別受信バッファ、旧末尾への物理 link 設定と EL 解除に従う。PM は実機 Ra266 で simplified RFD の直後への受信、両境界の EL 移動後の継続、後半および先頭からの RU_START、PCM・USB 同居時の実 C を確かめる。
本稿は読取り設計。r2 での preflight は vmkernel.lz4・kernel.map 欠落。作業木読取り指定のためビルド・試験は未実施。実装後は対象登録検査・変更検査の --mutate、PC-98 make all、層検査を行い、PM は NP21/W の起動回帰を確認する。前景 1 本・協調切替を前提とし、並行 probe・悪意入力・装置故障の新規回復は扱わない。

##### 比較の結論

B で C22 と空き 2＋8 の両立を確定する。A は連続 10 ページと共通上限変更を要し、採用時のみ dma_pool_math.c の 33 KB 拒否コメントも更新対象となる。
C は単一領域に 20 件まで入り、DATA 上限は 19（19 件なら 18）で C22 に届かない。

反論なし。

##### H2 の実装で設計者が決めたこと

- 寿命ケースは facade.o の dma_alloc/free を objcopy で pool_dma_alloc/free に改名して実 pool に結び、IRQ 専用ケースと参照の検査を分ける。
- E82557_DMA0_PAGES と E82557_DMA1_PAGES は sys/include/e82557_dma_layout.h に置き、R4 とドライバが共有する。

#### H2n の実装で設計者が決めたこと (2026-12-20、設計者 astra)

- TX 6 ページと BNRY の 1 ページを引くと、空の ring は 16/32 KiB で 57/121 ページ。RXQ は 23 枠。

#### H3 の設計 (2026-12-20、設計者 astra、sol・Opus レビュー済み)

設計時の形。今の GEM は専用の列 (packet) を持たず、credit も空き枠に連動しない。今の形は [gem.md](../../design/drivers/net/gem.md) の「受信」。

**r1→r2 の変更**

- 原因判断に実験 D の成績と直接観測の限界を併記し、最終像での判定を明記。
- NE2K・82557 の回収済み 1 枚の引取りと装置側 take を受入・変異に追加。
- G1 の observe_poll の呼出条件を共有入口の各出口に明記。
- 既着分と途中残数を持つ GEM の装置なし・READY 喪失・解放を独立に判定。

基点 9371f0255。GEM を共有 FG に結線し、装置が回収済みの先頭フレームを demux が引き取る機会を戻す。

|PM の観測（CI 像、link-sh）|結果|
|---|---|
|G1 の GEM（b16f226a8）|7450 は通過。7455 early・late は計 12/12 失敗。new agent READY、OUT 00000008、初回 cui READY の待ちで停止。|
|7455 early 最終標本|G1 の units/time/demux は 12697/3375/25906、device は [0,25102,0]（すべて IO_MORE）。E0c は 41/991/12155。累積回数であり、個々の停止時刻ではない。|
|切り分け|A（RX 無進捗で WAIT）は 3/3 失敗、B（共有入口から旧 poll 1 回）は 2/2 失敗、C（ticking 中の poll_due 復元）は 2/2 失敗。|
|実験 D|GEM は G1 のまま、共有 demux の strict を 0 にすると 3/3 通過。|

有力な原因 (実験 D で 3/3 通過、停止時の直接観測は無い) は、共有 slice の期限が最初の demux より先に来ると引取りが 0 件になり、GEM の FG 受信が止まり得ること。修正の妥当性は最終像の受入で判定する。旧 IRQ poll と条件付き救済は残っているが、FG の受信全般を代行しない。装置の返り値や IRQ 繰越の変更だけでは復旧しなかった。

**改め（確定本文 2 箇所）**

1. §5「共有予算」行。共有 FG でも demux の最初の 1 単位に既存の例外を使う。実験 D と同じく take の失敗理由を増やさず、単位上限に達した場合も含める。slice が無い時、局所上限が 0、link queue 満杯の時は進めない。IRQ0 の時間枠判定も維持する。保証するのは受取を試す機会で、到着や配送の成功ではない。
2. §5「poll の入口」行。GEM の状態・watchdog・TX は旧 gem_poll の有界処理（最大 8 完了）を 1 take で行い、RX は descriptor ごとに 1 take。送信時に回収しない ring の満杯時間を延ばさず、D で通った回収粒度を保つ。

- 装置 BH・RFD 確認・RU 再開は take を要する。NE2K の回収済み RXQ、82557 の確認済み RFD には demux の先頭例外を適用する。link は slice を消費しない。

**GEM の共有入口（擬似 C、b16f226a8 の処理順）**

```c
g = acquired ? pm_lan_running_gem(0) : NULL;
if (!g) goto lost;
if (!fg_rx_left) {
    if (!io_slice_take(slice)) return IO_MORE;   // observe_poll を呼ばずに戻る
    now = g->io.tb(g->io.ctx);
    if (gem_poll(g, now, 8) < 0 || !pm_lan_running_gem(0)) goto lost;
    fg_rx_left = GEM_RX_SCAN_BUDGET;             // 8 descriptor
}
while (fg_rx_left && packet_count < GEM_RX_SLOTS) {
    if (!io_slice_take(slice)) return IO_MORE;   // 残数・head・既着分を保存し、observe_poll を呼ばずに戻る
    tail = (packet_head + packet_count) % GEM_RX_SLOTS;
    head = g->rx_head;
    budget = 1;
    rc = gem_rx_some(g, packet[tail], GEM_FRAME_BYTES, &packet_len[tail], &budget);
    fg_rx_left--;
    if (rc == GEM_OK) packet_count++;
    else if (rc != GEM_AGAIN || g->rx_head == head) break;
}
fg_rx_left = 0;
return IO_MORE;                                 // G1・実験 D の契約
lost:
packet_head = packet_count = fg_rx_left = 0;
return IO_MORE;
```

- IO_MORE は poll 型 NIC の次の確認機会を求める。RX 無進捗を IO_WAIT に変える A は採らない。静止中は既存の poll_now が同一 ms 内の後続周回で装置を飛ばし、demux・HELLO の期限判定と送信に予算を渡す。受信直後は毎周装置を進める。
- gem_poll は同じ now で状態・RX watchdog・TX を見る。RESETTING で呼ばれれば reset_step を一段だけ行い、途中で reset に入っても TX 回収へ進まない。adapter は READY の装置だけを借り、bind 外の reset/PHY を機種サービスに残す。TX 完了ごとに pending を減らし tx_started を更新、残件が 5 秒経過すれば reset。送信時の pending == ring 長−1 は AGAIN。
- IRQ poll は 1 回あたり最大 8 枚をコピーする (G1 は 4)。IRQ poll は入口で fg_rx_left を 0 にし、現在の rx_head から旧予算で回収する。FG 中の IRQ は次周を要求し、旧 2 jiffy 救済の所有を維持。acquire/release で FIFO と途中残数を初期化。RX 打切りでは FIFO を保持し、装置なし・poll 失敗・READY 喪失時だけ全破棄（解放時も破棄）。
- G1 からの容量変更は FIFO 4→23（packet と長さの増分 28,842 B）。公開 credit は空き枠×1514 B。DMA RX128・公開124 は維持。診断は既存の observe_poll を残し、§5 指定の serial/count/head/done/kick の shift 0/16/21/28/35、幅 16/5/7/7/7 に読み書きを揃える。

**受入（実装後に実施）**

|入口|判定と変異|
|---|---|
|nic_dispatch の dispatch.c、実 GEM adapter|番号付きフレームで空の credit=23×1514、23 枚で 0、24 枚目は装置に残る。1 枚読むと 1514、再充填で 0、残りを順に読み 2..24 と空の credit を確認。変異は 4 枠へ戻す、tail の周回先を 1 枠ずらす。§8 の gem-adapter-host（旧 _start）の観点をこの模型で継承し、23 枠の容量判定と順序・解放の判定を独立にする。|
|同模型、実 dispatch と rx_work_take|模型 demux も rx の前に take。時計期限だけを切らし、単位に余裕がある slice と既着 2 枚で、同一周の再入を含め配送は 1 枚、装置走査は 0。単位切れでも同じ。厳格な先頭 take に戻す変異で 0 枚、used 判定を外す変異で 2 枚を検出。旧 observation 34 と逆向きの変異を登録し、旧 budget 用変異の置換文字列も更新。|
|lgy_irq/device.c（31–34）＋ nic_dispatch/dispatch.c の demux|NE2K の RXQ に番号付き 2 枚と装置側 backlog を用意。単位に余裕を残して時計期限を超えた同一周で、先頭だけを引き取り 2 枚目は RXQ に残る。BH の take 拒否で rx_next は進まない。変異は demux の先頭 take を厳格化、BH の take を迂回し、それぞれ配送数・rx_next で検出。|
|e82557_irq/model.c（39–43）＋同 dispatch|確認済み RFD 2 枚、後続の未確認完了 RFD、RU 再開待ちを用い、期限超過時に同一周で先頭だけを引き取る。後続 RFD の確認位置と RU 再開コマンド数は進まない（再開待ちは独立ケース可）。変異は先頭 take の厳格化、RFD 確認・RU 再開の take の個別迂回。配送数・確認位置・コマンド数で検出。|
|nic_dispatch、実 GEM adapter の全破棄|各ケースで番号付きフレームを FIFO に残し、RX 途中で take を拒否して残数を作る。①装置なしで FG、②READY を失って FG、③release の各出口直後に packet_head・packet_count・fg_rx_left が全て 0（head は事前に読出しで非 0 にする）。復帰・再取得後に旧フレームが出ず、次 FG は状態・TX から開始。FIFO または残数のクリアを外す変異を各出口で検出。|
|同模型、所有と予算|RX 走査途中で予算切れ→次 FG 再開、および間に IRQ poll→新しい head から FG を確認。bad descriptor も 1 単位。TX は満杯で AGAIN→最大 8 回収→回収した件数だけ再送可能を実 GEM TX の試験で照合。静止同一 ms の装置呼出数が増えず HELLO 再送・再接続後の応答が進むこと。|
|PM の ppc_link_session --gate weekly|計測なし・23 枠の製品構成で、最終の同じ link-sh 像で 7450/7455 × early/late 各 3 回（計 12 回）をすべて通す。初回 cui READY、new agent READY、OUT 00000008 まで既存判定を完走し各ログを保存し、IRQ の所要を 1 行記録する。欠落・再試行による置換は不合格。|

**実装差分の見積もり（変更行の概数）**

|ファイル|行数・対象|
|---|---|
|sys/net/{nic.c,rx_work.c,rx_work.h}|計 15、共有 demux の初期化統合・strict 削除|
|sys/dev/net/gem/nic_gem.c、tools/ppc/link_sh_run.py|約 65＋4、共有入口・容量・診断の符号化と復号|
|tests/support/fixtures/nic_dispatch/dispatch.c、tests/registry.toml|約 110＋15、模型時計・FIFO・IRQ・再開の観測と変異。lan_nic_fg の local でも同じ模型と変異を実行し、週次 nic_dispatch は PM が照合|
|tests/support/fixtures/{lgy_irq/device,e82557_irq/model}.c、対応する模型の変異登録|両装置の期限超過時の引取り・take 判定を追加|
|docs/decisions/network/LAN_BULK_DESIGN.md|約 75、本節と上記 2 行の参照|

未決 0 件。U71 の前提で同時の FG 呼出、到達しない番号の一周、故障専用の再試行は扱わない。今回は設計のみ。実験 D の成績は PM の観測で、23 枠に拡大した最終像の受入は未実施。

##### H3 の実装で設計者が決めたこと

- provider の demux は装置と slice を共有し、先頭 1 枚だけは時間切れでも引き取る。同じ巡で装置と demux をやり直さない。
- 全破棄の出口直後の判定には模型の翻訳単位に GEM adapter を取り込み、製品側に観測用の口を足さない。
- ppc_link_session の 12 回は PM が検査を 3 回回して取る。検査の形・週次の所要・CI の証跡の扱い (tests/infra/ci.py) は変えない (PM 決定、CI を重くしない)。

#### E-cap の設計 (2026-12-20、設計者 astra、sol・Opus レビュー済み)

2026-12-20 取り下げ。現行の契約は「縮め」§2「転送の寿命と境目」を参照。

#### Cw の実装で設計者が決めたこと (2026-12-20、設計者 astra)

- リンク所有者が secure な HostFS を渡し、台帳を排出した後に worker を終了して HostFS を閉じる。単一 worker が投入順に fd を扱う (tools/host_bulk_io.py の BulkIO.shutdown)。
- READ は flags の書込みビットを使わず、開始時の fd の長さから offset を引いて要求長までに限る。EOF 以降は長さ 0、以後の短い pread は IO とする (tools/host_bulk_io.py の BulkIO._open・BulkIO._run)。pread は 1 回で burst 1 つ (32 枚) の範囲を読む (tools/host_bulk.py の READ_FRAMES)。
- WRITE は HostFS の許可範囲で CREATE と TRUNC を独立に適用する。部分書込みの途中で失敗したブロックは未完了とし、SerialFS の OS32 エラーを Future の値で返す (tools/host_bulk_io.py の BulkIO._run)。 CLOSED の written_bytes は下限で、途中で失敗したブロックの書けた分は数えない。
- 仮想目録の READ は event loop の OPEN で全内容を bytes に固定し、pread はその範囲を返す。OPEN・pread・close は同じスレッドで完了済み Future を返す。

## 縮め (2026-12-20、ユーザー決定)

§1・§3・§4 の写しの回数・受信の列・GEM の FIFO は設計時の値。今の形は冒頭の注の先。

### 1　実物と削除時の引継ぎ

実物との食い違いは次の4件。未結線の段と、今回変更する方針は別に記す。

|番号|記述と照合結果|設計への反映|
|---|---|---|
|1|依頼の sys/net/rshell_lan.c の実体は userland/shell/rshell_lan.c (操作受付・READY・終了)|シェルとそのリンク規則を対で変更|
|2|旧設計の「前景が途絶えると tick は demux だけ」に対し、nic.c:net_jiffy は link.c の link_irq_rescue_tick の旧 op 救済も起動|二つとも外す|
|3|LAN_OPERATOR §前景進行の rx_finish 内 link_tick に対し、nic.c の rx_finish は poll・reset の後始末、link 処理は rx_service から呼ぶ|固定順の link は guard 解放前の前景から呼ぶ|
|4|設計のコピー3回に対して再点検の見積りは 82557 が5回、GEM が6回。後者も推測で実測値なし|コピー回数を合否に使わず、測定像で保存完了まで採る|

- 新 op が queue に残り得るのは J が VFS 呼出しを所有する転送中。その間は前景待ちが link を進める。旧救済の条件（link.c の link_irq_rescue_due、所有者なし、最後の前景進行から10 jiffy 以上）が成立しないため、旧 op を探して追い越す必要がない。
- nic_e82557.c の NIC ops と nic_lgy98.c の NIC ops の poll は NULL。nic.c の net_jiffy の IRQ0 からの demux は bound->poll が条件で、両 NIC の受信を取り込めなかった。装置自身の IRQ 処理は維持する。
- 受信本文の見積りは 82557 が RFD → rx_frame → link_frames → link_rxbuf → B2 slot → 保存先（5回）、GEM が RX DMA → GEM FIFO → rx_frame → link_frames → link_rxbuf → B2 slot → 保存先（6回）。nic_rx.c の net_rx_demux_budget・take_slot、nic_gem.c の GEM FIFO、bulk_rx.c の DATA 受信。結線後のコピー観測と突き合わせる。
- build/sources/ownership.mk の bulk 所属 の bulk_tx.c / bulk_rx.c は実体試験用。両機種の製品 source set へ入れるのは D。
- sys/net/link_rx.inc:link_paylen_ok・link_dispatch に op 12–20 の製品受信先がない。host_agent.py に host_bulk の参照もない。
- sys/net/nic_rx.c の RxQueue は link 23 枠と SFS 4 枠の独立した環状 FIFO。net_link_free_slots は link の空きだけを返す。
- build/programs.mk の診断 ELF 規則 は診断 ELF の依存、gshell のリンク規則は製品 gshell に session.o を結合する規則。前者は残す。
- userland/gshell/src/gserial.rs の lanstim が FFI・step・cancel・命令、wm.rs:present_lanbench が表示完了の口。
- userland/shell/lanbench_session.c の session が進行・開始・結果・状態・取消。測定像がこの状態を所有する。

|現在の副作用（入口）|削除後に誰がいつ引き取るか|
|---|---|
|nic.c:net_rx_schedule が pending と io_request を立てる|装置 IRQ の ack・要求を残す。前景開始時だけ pending を消し、処理中の新着要求を残す|
|net_jiffy が link_due を立て、裏 demux のため pending を消す|jiffy は通常の装置 tick と前景要求だけ。裏の pending 消去を削る|
|net_tick の poll_due と rx_finish の持越し|非共有 poll が所有中なら1回に畳む。終了時に poll→schedule、reset_due を回収、最後に保留 unbind|
|link_dispatch_fg の last_fg_jiffy 更新、IRQ 救済の busy 判定|救済時刻と救済専用所有印を削る。既存の NIC 所有中は再入せず要求を戻す|
|link_tick_round が RX→host deadlines→timer→TX→notify を進める|全て前景で進める。時間は jiffy の経過を読み直し、失効した要求を成功にしない|
|IRQ 内旧 DATA/通知・再送 ACK|前景の旧 op ハンドラが同じ seq/ack・重複抑止を実行。IRQ から wire ACK は送らない|
|nic_rx.c:take_slot の順序詰め、net_rx_take の空時 poll・容量不足|環状 FIFO で先頭だけ取り出す。空時の既存 poll、AGAIN、NOSPC 時の長さと先頭保持を保存|
|net_rx_reset が保留または順序を再初期化|所有中の reset は既存 reset_due、終了時に対象 FIFO の head/count をゼロ|
|rx_service の最初の順の交替、二巡目、link_more|一巡の全段を固定順で実行。どこかに残件なら IO_MORE／再要求。新着がなくても期限を調べる|
|link_fg_find の期限・通知の探査と TX 失敗時の持越し|毎巡に期限・通知・TX の機会を設け、NIC 未受理で送信済みにしない|
|LAN 待ちの idle と host deadline|FG1 の既存待ちで IRQ を許し、所有解除後のみ休止。進行可能なら次の巡へ直行|
|lanbench_cancel が fd と測定状態を解放|測定像の終了・mode 変更で同じ cancel。製品には開く入口も状態も置かない|

### 2　転送の寿命と境目

- D は op の向き・長さ・世代・peer・rid を検証し、現転送へ配る。HELLO の世代変更、終了、切断で保存先と再送枠を解放する。
- OPENED/INLINE と失敗結果、重複 DATA、ACK、CLOSED、META/RESULT の既存 wire を用いる。旧 DATA の credit は別の単位のまま。
|方向|OPEN.rx_slots（ゲストの提示上限）|成功 OPENED.rx_slots（ホストの決定）|確定時点|
|---|---|---|---|
|READ|OPEN 前に progress_fg(NULL) で既着 FIFO を排出し、少なくとも1枠を確認してから送信する。空き待ちでも handle の終了を検査する。送信直前の min(32, link FIFO 空き, 確保した受信 slot 数)|min(提示値, ホストの対応枠数)|ホストは初回 OPEN 受付で選び、ゲスト B2 は成功 OPENED の 1..提示値を検証してその値を C に採用|
|WRITE|送信側の対応上限（最大32）|初回 OPEN 受付時の min(提示値, ホストが確保できた受信枠数)|ホストはその値を OPENED に保存し、ゲスト B1 は成功 OPENED の範囲を検証して同じ C で開始|

- 再送 OPEN へは台帳の同じ応答を返す。ゼロ空きなら AGAIN、確保失敗なら既存の資源不足エラー。成功した C は終端まで固定。旧窓の MARGIN=12 を保持。
```c
advertised_grant = grant = min(total_frames, C);  /* 成功 OPENED */
grant = min(total_frames, base_written + C);      /* 連続保存後 */
if (ack_send_succeeded) advertised_grant = grant; /* 未送なら pending を保持 */
if (frame >= advertised_grant) return false;
```
- bulk_rx.c の OPEN・受信・保存 の B2 を引き継ぐ。DATA の ID・長さ・offset・整列・組番号・本文長を検証し、既着分は再保存せず ACK。未広告の範囲は保存済み grant 内でも受理しない。

- OPEN 後に NIC/SW が満杯なら既存の停止・drop を許す。保存していない番号の received は立てない。受理済み本文は written まで保持。
- 送り手は bitmap の穴だけを既存 RTO で再送。最終 ACK 喪失には転送 ID 付き PROBE。C の再計算・別途の窓広告・制御8枚の計数はしない。
- D の TX は既存の制御・通知を先に試し、次に bulk を1枚試す。期限・回数・失敗通知は B1/B2 の状態を利用する。
- J は read_stream/write_stream 一呼出しの中で要求を最大32768バイトずつに分ける。0バイトは既存 VFS 意味を維持。
- 以下は呼ぶ順を示す擬似コード。bulk_work の登録、専用 busy、4段の巡回、440µs/4単位の調整は置かない。

```c
n = min(request_bytes, 32768u);
/* 以下は設計擬似コード。start_request は link_host_open の slot 選択・初期化を共用し、
 * owner/gen/epoch/rid と既存 deadline を一度だけ取得。初送は旧 REQUEST でなく OPEN。 */
h = start_request(direction, offset, n);
if (h < 0) return h;
/* 枠の確定で無進捗時計を開始。再送では更新しない。
 * 以下の受信処理は epoch/rid と状態を照合してから行う。 */
on_first_success_OPENED: link_host_progress(h);     /* INLINE もここで確定 */
on_each_new_accepted_DATA: link_host_progress(h);   /* B2 の新規受理。重複は除く */
on_ACK_advancing_WRITE: link_host_progress(h);      /* 同一 ACK の再受信は除く */
on_send_CLOSE: /* 再送を含め時計を更新せず CLOSED を待つ */;
on_first_valid_CLOSED: link_host_progress(h); finish(request);
/* CLOSED 待ちまで期限走査の対象に保つ。旧 RESP 全受信／DONE に早く移さない。 */
while (!terminal(request)) {
    (void)progress_fg(NULL); /* J は各巡でローカル slice を取得 */
    if (handle_failed(h, owner)) { fail(request, handle_error(h, owner)); break; }
    /* service_link_fg は受信、期限、通知、送出と現転送の保存を進める */
    if (!terminal(request) && !net_link_backlog()) existing_fg1_wait();
}
err = handle_error_if_any(h, owner); /* 同世代の期限切れは HOSTDOWN */
link_host_close(h, owner);           /* 成否とも返却。rel_pending は RELACK/resync まで予約 */
return err ? err : completed_bytes_or_error(request);
```

ne2000.c の batch と ne2000_data.inc の batch は batch 内 demux 専用入口に接続する。IRQ・ticking・unbind_due・!bound を旧 rx_service と同じ順序で拒み、受理時だけ ticking を立てて既存 batch_budget で demux し rx_finish で返す。link は外の前景巡へ残す。nic_rx.c の net_rx_take の net_nic_poll_once は progress_fg(NULL) を呼び、SFS の空読み後も 82557 の RFD を走査する。

既存 NET_RX provider は progress_fg(provider_slice) を呼ぶ。以下は両入口で共用する一巡。lock は IRQ 状態を保存・復元する既存の短い区間を表す。
```c
if (!irq_enabled() || irq_depth()) { net_rx_schedule(); return IO_MORE; }
lock();
if (ticking || batch_depth) { net_rx_schedule(); unlock(); return IO_MORE; }
if (unbind_due || !bound) { unlock(); if (unbind_due) net_unbind(); return IO_DONE; }
ticking = 1; unlock();             /* net_tx → idle_work_run の内側は上の再入出口へ */
s = provider_slice ? provider_slice : &local;
rc = provider_slice ? io_slice_limit(s, NET_RX_WORK_LIMIT_US, NET_RX_SCAN_MAX)
                    : io_slice_begin(s, NET_RX_WORK_LIMIT_US, NET_RX_SCAN_MAX);
if (rc < 0) more = link_backlog = true;           /* pending/due を消費せず共通出口へ */
else {
    lock(); pending = link_due = 0; unlock();
    more = fixed_round(s, provider_slice == NULL);         /* §3。IRQ を許した前景で実行 */
}
lock(); more |= pending || link_due; if (more) io_request(IO_SVC_NET_RX);
rx_finish(); more |= pending || link_due; unlock(); /* 遅延 poll/reset と ticking の解放 */
if (unbind_due) net_unbind();
if (!bound) return IO_DONE;
return bound->poll || more ? IO_MORE : IO_WAIT;
```

- link FG は通常の既存 NET_RX provider と J の直接待ちで共用。後者は装置・link のロックを持って待たない。IRQ 内から保存先を呼ばない。
- VFS の呼出し元がバッファを所有し、READ の written は順番どおりそこへ渡した時に立てる。WRITE は worker の保存結果まで待つ。
- CLOSE エラー・部分書込み・世代変更はVFS へ負を返す。結果不明の WRITE を再 OPEN しない。
- F は host_agent で受信 dispatch→host_bulk、worker 完了→ACK/終端応答を結線。未対応は明示エラー。LIST での広告は作らない (段 8 の決定)。
- C/Cw/K は短 READ を含む直前の終端を次の要求の受理まで保持する。

### 3　四つの削除単位

|単位|消すもの|残す境界と利用者への影響|
|---|---|---|
|裏の救済|nic.c:net_jiffy の裏 demux、link.c の link_irq_rescue_due・link_irq_rescue_tick の due/tick、時刻更新、救済専用プローブと宣言|82557 の IRQ ack/RU 再開、LGY の IRQ ack/OVW、GEM の poll/要求は各装置に残す。切断・世代更新を次の前景が処理|
|選択取り出し|旧 op の判定と追い越し、両キューの順序表を削除|両機種とも link 23 枠、SFS 4 枠の FIFO から先頭だけを取る。82557 の分割 DMA 配置を保持|
|予算の巡回|nic.c の rx_service の link_first/rx_first/一巡内 retry、link.c:FG_RX 以下の探索位置 fg_next と巡回|装置→demux→link を一度ずつ。装置固有の有限 scan と一時中断の再要求は維持|
|測定口|製品 rshell/gshell の begin/echo/result/present、step/cancel/FFI、session.o の常時リンク|同じ測定用シェル構成に命令と後始末を閉じる。通常の serial/LAN 入力・通知・表示・mode 変更はそのまま|

- 固定順の各段にはその段の既存有限処理を一回許す。先頭段が共有 slice を使い切るたびに後段を飛ばす実装は不可。新しい段別割当表も不要。
```c
/* fixed_round(s): 一巡に各段を一度。残件は次巡へ渡す。 */
if (poll_now && bound->fg_service) device = direct ? bound->fg_service(s) : fg_service_with_one_unit_cap(s);
else if (poll_now && bound->poll) poll_once_under_guard();
/* direct は装置と別に同じ既存有限 scan/time の demux slice を開始する。 */
rx_work_from_slice(&b, demux_slice); /* provider は s。used=0、max_units=~0u */
count = demux_fifo(&b);                    /* take 失敗でも used==0 の先頭引取りを1回許す */
for (i = 0; i < (direct ? max(1, count) : 1); ++i) if (!link_rx_one()) break;
deadline_one(); timer_one(); notify_one(); tx_one();
return device_more || demux_backlog || link_backlog;
```
- 装置は既存の idle poll 条件を使い、provider 経由だけ slice の残単位を最大1に制限して呼び、復帰時に元の上限を戻す。demux の2枚目以降には take 成功が必要。link RX 以外の各入口は slice の残りに依存せず、該当する仕事を高々1件進める。残件判定は新着と未処理の仕事を含む。NIC が拒否した送信だけなら link は IO_WAIT、別の仕事が残れば IO_MORE。H3 の 7455 で装置処理直後に期限切れでも回収済み先頭を渡せる。
- 一巡の推測（実測前）。連続受信・空き枠あり・時間切れなしなら scan=8 で GEM は最大8枚、82557 は RX の巡で最大8枚、TX 完了と交互なら平均4枚。部分走査・空振りならさらに減る。8.75×10⁶ B/s に許される平均巡長は「実データ B/枚 × 枚/巡 ÷ 8.75」µs。1024 B の最大 bulk DATA で 82557 は468–936 µs、GEM は936 µs。比較用に最大 link payload 1400 B 全部を本文と仮定すれば同じ4–8枚で640–1280 µs、8枚で1280 µs。後者は現 wire の bulk 本文量には使えない。M0 後に未達なら、①メモリまでのコピー回数・バイト数、②host Python の生成・送出間隔、③実際の枚数と一巡の長さ（装置・demux・link）をこの順に測る。
- link_fg_enter/leave の link_busy と last_fg_jiffy、救済用の last_idle_jiffy 更新を削る。共通入口は ticking が所有する。link_tx_kick の running は独立に TX buffer を守るので送信完了まで保持する。
- 測定像の選択は build/select.mk の測定構成 と同じ x86 の TICK_PROBE_BUILD=1 または ppc の INPUT_MEASURE_DIAG_BUILD=1 かつ FEATURE_KDEBUG=1。build/programs.mk と build/ppc-user.mk の rshell 用 shell/*.c から session を外し、測定構成だけ戻す。gshell.elf の依存・リンクにも同じ条件を使用。C の命令表・Rust の FFI、step/cancel/present を同条件でコンパイルし、build/programs.mk の GSHELL_FEATURES に測定時だけ Cargo.toml に宣言する lanstim feature を加え、Rust 側は cfg(feature = "lanstim") で切り替える。通常／測定で rshell と session の .o、リンク生成物の出力先を分け、像は選択中の生成物に依存させる。通常→測定→通常の両切替で命令とリンク参照を検査する。
- link 内は FIFO 受信→期限と再送→通知・制御→通常送出を一巡。bulk 送出失敗で次巡の RX や通知を止めない。
- 23枠を共有する間に制御が落ちても通知・要求の既存再送を使用。通知と旧窓の番号／ack を bulk bitmap に混ぜない。
- 82557 は19+4の RFD 配置、LGY は既存 RXQ/ring と PIO の続行、GEM は FIFO 満杯時の保持と次の FG 再開を残す。
- GEM は有効な装置での slice 中断なら既着 FIFO と残走査数を保持する。満杯時は既着 FIFO を保持し demux 後に走査再開。通常 poll への切替では途中走査を終了。装置なし・READY 喪失・poll 失敗・release は FIFO と途中走査をともに全破棄。
- transport は前景再開時に link_host_api.inc の link_deadline_step の無進捗期限を評価。全受信済みのローカル読出しを除き、失効した handle を STALE にして同世代では HOSTDOWN を返す。RELEASE が要求再送を引き継ぎ、元の予算で RELACK を待つ。RELACK なら解放し、再送・probe の上限なら link.c の link_timer_step 以下から link_resync へ進み、旧状態を落として HELLO で再確立する。世代変更後の旧 FD は STALE。
- 操作受付側は既存の2秒間隔で READY を再提示し、新規操作を受ける。結果不明の WRITE は再実行しない。
- AC-NET-1 に旧 page credit と新 OPEN の枠単位・再送を併記。前景停止と復帰は LAN_OPERATOR に手順を置いて AC から参照。

### 4　順序と規模

各行は半日〜1日を目安にした実装単位。行数は製品・ホストの削除/追加の概算で、試験・文書は別。先に削ってから D の受信先を一つにする。

|順|段・差分見込み（削除/追加）|取り込み条件|
|---|---|---|
|M0 前|段1前、Ra266 の現行 /host → メモリを1回採取|本線 PM から実機ノートへ依頼。入力・時計・像 SHA を記録|
|1a|IRQ 救済 65/10|旧 op を前景だけで処理、既存 tick の装置要求を確認。ppc_link_session weekly の 7450/7455 × early/late 各3回、計12回を PM が取り込み前に確認|
|1b|測定像 55/35|1a と製品ソースが分離。測定像で実際に begin→present/echo→result|
|2|FIFO 50/18|1a 後、選択呼出しゼロ、両 queue の wrap と reset|
|3|固定順 135/45|1a,2 後、待ち内の装置・link 両方が進む。ppc_link_session weekly の 7450/7455 × early/late 各3回、全12回が既存起動判定を通過|
|4a|E の容量契約整理 80/20|段別容量専用の helper・driver callback と試験を除去、旧 credit と DMA は保持|
|4b|F の host 結線 5/90|host だけなら2–4a と並行可能。ホストの道具を先に更新|
|D (5+6)|RX と失効、TX と OPEN 固定窓|3,4a,4b 後。受信、送信の順に分け、両方向を同じ模型で確認|
|7|PowerMac の J と VFS (実装済み、像の受入待ち)|常駐 /host の読書き。EOF または全量、失敗は負|
|7b|ゲストの中間の枠を廃止|READ は届いた位置へ直接保存、WRITE は再送時も呼び手のバッファから組み立てる|
|8|[PC-98 の /host と両機種の回帰](LAN_BULK_STAGE8_DESIGN.md)|8a ホスト → 8b 常駐と SFS CALL → 8d 測定 → 8f 旧経路と FS_META の撤去|
|M0 後|全実装後、同一条件で Ra266 のメモリ読出しを1回採取|本線 PM が実機ノートへ依頼して前値と比較。os32powerpc は直接操作しない|

- registry.toml・ownership.mk と設計本文は共有。並行段は自分の登録差分を同梱し、PM が行単位で順に取り込む。
- I は実装も登録も0行。E12、C16/C22 比較、予約帳簿、公平性カウンタ、救済中再同期に後続段を割り当てない。

### 5　検査と受入

- 登録の入力と変異の固定一覧を下表に示す。対象登録に covers キーはなく、何を守るかをここに記す。行番号は基点の registry.toml。
- lan_link_rescue の fixture から前景期限・旧 DATA・通知再送のケースを通常の前景試験へ移し、救済登録とその固有変異を外す。
- lan_link_contract は救済時刻・引数の型固定を外し、存続する FG/tick 宣言だけを検査する。
- lan_bulk_queue は sfs_count と FIFO の満杯・空き・wrap・NOSPC/reset を残す。選択位置・空き順序表の変異は消す。
- lan_bulk_capacity の既存5変異と段別容量 fixture は削除。固定 C の検査は既存 RX／結線試験に加え、単独の全機種容量行列を作らない。
- nic_dispatch と lan_nic_fg は 旧 retry・救済時刻の目印を削る。shared_first_strict と strict_legacy_take の旧 fixture は固定順で先頭 demux を飛ばす変異に置換。残件再要求・装置 poll 条件は新入口で検査する。
- 旧容量専用の offline_slots/fifo_empty/legacy_slots、empty_rxq/empty_pages/merged_pages、reserve_twice/stale_rfd と local 対応は容量 API と同時に除去。旧 byte credit の境界を残す。
- e82557_irq/lgy_irq は DMA 後半、IRQ ack、再開要求、OVW、PIO の有限進行を維持。lan_nic_fg の同じ装置 fixture にも同じ期待値を反映。
- lan_bulk_bench は製品の測定命令を前提とする起動先だけ測定像に変更。lan_bulk_probe は測定像の時計とコピー観測に限定。
- B1/B2/wire/host_ledger/host_io/fs_meta の vector、欠落・重複、保存順序、INLINE と close 失敗、300回短 read を維持。
- E の反証は OPEN 後に queue の空きを変えても C 一定、grant は base とともに進むこと。満杯で1枚落として転送終了・バイト一致まで確認。
- J の境界は 32767/32768/32769、EOF、途中失敗。32769 は 1 回の呼出しで最後の 1 バイトまで。通常像では lanstim のリンク参照なし。
- host 模型では偽時計で同世代 HOSTDOWN、RELACK と再送上限の両分岐、resync→HELLO 後の旧 FD の STALE、操作側の再 READY→新規 read 成功を確認。長い無 syscall 計算中の生存保証と10 jiffy 境界試験は廃止。
- 実像は LGY/NE2K を NP21/W（本線→pc98emu）、82557 を Ra266（本線→実機ノート）、GEM を QEMU で確認する。各機で READ の OPENED を返した直後、DATA 前に host_agent を停止。J の呼出しが既存の無進捗期限で HOSTDOWN を返すことを記録する。別走行では未完了 handle を保持して syscall なしで1秒超計算し、復帰で要求が続く場合と HOSTDOWN または STALE の後に再 READY する場合の双方を受け入れる。固まらず、新規 read の内容が一致することを確認する。HOSTDOWN の走行では計算前に host_agent を停止する。PC-98 は faulttest.c の do_loop（faulttest loop 2）の較正と spin を使用し、較正後に handle を開き、同一 owner のまま計算する測定入口に結線。PPC は faulttest が pc98 専用なので、この有限 spin と前後の時計採取だけを測定像に入れる。実測の前後差が1秒超の走行を採用する。
- R の C16/C22 比較を削除。実機受入は Ra266/82557・100Mbps の通常 /host → メモリ、4MiB を ≤32KiB ずつ読み、本文を照合。
- 同じ測定像・時計で最初の read から最終 read 復帰までから CRC と照合の時間を引き (`transfer_us`)、4194304 B ÷ 経過秒の5試行中央値 ≥8,750,000 B/s。各値・最悪値・実 C・drop/再送・SHA も保存。
- ディスク書込みや memcpy 単体の値は別記。NP21/W・GEM は内容・復帰を確認。非転送時と通常転送中の入力/表示も従前の p95≤50ms、最大≤100ms で測る。
- 実機性能を通常 CI へ追加しない。変更した検査だけ --mutate、各機種 all と層4検査。weekly は PM の既存枠。今回は設計のみでビルド・実測なし。

#### 基点の登録別目印

|検査・登録行|sources の主要入力（全件は当該行）|消す|残す|置き換える|
|---|---|---|---|---|
|lgy_irq|sys/net/link.h、sys/net/nic.h、sys/net/rx_work.c、sys/kern/kstring_c.c、tools/ops/kernel_includes.py|empty_rxq、empty_pages、merged_pages|lgy_irq_strict_demux、ne2k_expired_backlog、restore_eight_rx_slots、count_boundary_page、ignore_ovw_during_drain、restore_nic_tick、poll_curr_on_leave、early_ovw_ack、busy_tx_poll、poll_after_refusal|—|
|e82557_irq|sys/net/nic.h、sys/include/e82557_dma_layout.h、sys/dev/pci/pci_decode.c、sys/kern/kstring_c.c、tools/prototypes/lan_imports.def|reserve_twice、stale_rfd|e82557_irq_strict_demux、ru_without_take、rfd_without_take、linear_va、linear_pa、link_stays_in_part、reverse_full_el、reverse_nonfull_el、wrong_restart_19、wrong_restart_0、second_alloc_loses_first、release_omits_second、quarantine_omits_first、quarantine_omits_second、rollback_omits_second、unbounded_fg_scan、full_ring_loses_request、restart_eats_rnr、restart_loses_request、drop_loses_request、two_ack_passes、tick_proxy_ack、skip_empty_restart、no_irq_schedule|—|
|nic_dispatch|sys/dev/net/gem/gem_tx.c、sys/include/e82557_dma_layout.h、sys/kern/machcfg.c、sys/kern/io_work.h、sys/dev/net/ne2000/ne2000.h|offline_slots、fifo_empty、legacy_slots、forget_used_at_retry、restore_irq_rx_rescue|four_gem_slots、wrong_fg_tail、wrong_irq_tail、lost_fifo_retained、lost_scan_retained、released_scan_retained、released_fifo_retained、irq_keeps_scan、small_tx_batch、gem_reuses_lgy_slot、lost_rx_state|repeat_idle_scan（共通出口の bound->poll を落とす）、shared_first_strict|
|lan_bulk_bench|userland/diag/lanbench.c、userland/diag/lanbench_core.h、lib/crc32_core.inc、userland/shell/lanbench_session.h、tests/support/fixtures/lan_bulk_bench|—|serial_line、absent_clock、unsent_period、early_stop、rank、missing、crc_seed|stim_missing|
|lan_bulk_probe|sys/kern/kdebug/bulk_probe.c、sys/include/kdebug_measure.h、sdk/include/os32/os32_kapi_shared.h、tests/support/fixtures/lan_bulk_bench/probe.inc|—|nested_irq_time、read_size|—|
|lan_bulk_wire|sys/net/bulk_wire.h、sys/include/endian_le.h、tests/support/fixtures/lan_bulk_host.c、tests/support/fixtures/lan_bulk_vectors.txt、tests/support/fixtures/input_policy/entry.S|—|bitmap_reverse、short_prefix、short_body、base_u16、grant_u16|—|
|lan_bulk_rx|sys/net/bulk_rx.c、sys/net/bulk_rx.h、sys/net/bulk_wire.h、tests/support/fixtures/lan_bulk_vectors.txt、tests/system/lan_bulk_wire.py|—|advance_bitmap、late_pair、late_timer|—|
|lan_bulk_host_ledger|tools/host_bulk.py、tests/support/fixtures/lan_bulk_vectors.txt|—|close_error、short_write、retry_received、failure_written、probe_missing、opened_rejected|—|
|lan_bulk_tx|sys/net/bulk_tx.c、sys/net/bulk_tx.h、sys/net/bulk_wire.h、tests/support/fixtures/lan_bulk_tx_host.c、tests/support/fixtures/lan_bulk_vectors.txt|—|burst_stop、grant_add、ack_origin、early_timeout、normal_abort、lost_failure、short_grant、peer_failure_no_close、closed_overwrites_status|—|
|lan_bulk_fs_meta|tools/host_fs_meta.py、tools/host_bulk.py、tools/serialfs_host.py、tools/host_tree_manifest.py、tests/support/fixtures/lan_bulk_vectors.txt|—|page_limit、meta_replay、generation|—|
|lan_link_contract|sys/net/link.h、sys/kern/io_work.h、tests/support/fixtures/lan_link_contract.c|short_clock、rescue_arg、rescue_tick_arg|tick_arg|slice_type（共通 progress_fg の provider slice 引数型を変える）|
|lan_bulk_capacity|sys/net/nic.h、tests/support/fixtures/lan_bulk_capacity_host.c|ignore_rxq、page_round、control_slot、reservation、window_cap|—|—|
|lan_bulk_queue|sys/net/nic_rx.c、sys/net/nic.h、tests/support/fixtures/sfs_stale_peer/io.h、tools/ops/kernel_includes.py、tests/support/fixtures/lan_bulk_queue_host.c|lose_order、accept_sfs_match、lose_free_slot、skip_reset_order|sfs_count|—|
|lan_link_rescue|sys/net/nic.h、sys/net/link.c、sys/net/link.h、tools/ops/kernel_includes.py、tests/support/fixtures/lan_link_rescue_host.c|lose_fg_position、skip_rescue_dispatch、rescue_sets_clock、skip_progress_clock、stamp_empty_budget、skip_fg_clock、late_rescue、ignore_owner、skip_data、second_control、skip_fg_retry_timer|—|lan_nic_fg の共通巡で timer_one を飛ばし、期限到来時の再送欠落を検出|
|lan_nic_fg|sys/net/link.h、sys/dev/net/gem/gem_tx.c、sys/include/e82557_dma_layout.h、sys/kern/io_work.h、sys/dev/net/ne2000/ne2000.h|local_offline_slots、local_fifo_empty、local_legacy_slots、local_empty_rxq、local_empty_pages、local_merged_pages、local_forget_used_at_retry、poll_before_retry、stamp_failed_take、ignore_rescue_due|local_ne2k_expired_backlog、local_four_gem_slots、local_wrong_fg_tail、local_wrong_irq_tail、local_lost_fifo_retained、local_lost_scan_retained、local_released_scan_retained、local_released_fifo_retained、local_irq_keeps_scan、local_small_tx_batch、ne2k_repeats_shared_unit、unwired_lgy_fg|local_shared_first_strict、poll_each_offline_pass、shared_fg_loses_request、lose_new_due、strict_legacy_take、lose_fg_more|
|lan_bulk_host_io|tools/host_bulk_io.py、tools/host_bulk.py、tools/serialfs_host.py、tools/host_tree_manifest.py|—|cw_no_virtual、cw_no_trunc、cw_no_need_write、cw_short_write、cw_partial_error、cw_skip_close、cw_read_range、cw_new_offset、cw_short_read|—|
|tests/sound/midi_link.py|fixtures/midi/link.c の step|選択取り出しの stub|MIDI 通知順と再送|link_tick 駆動を新しい前景巡と FIFO stub に変更し同じ通知を検査|

### 6　正本の差し替え

|文書|編集位置と残す記述|
|---|---|
|LAN_BULK_DESIGN.md|§2 の wire と C/Cw/K、§3 の bitmap と保存後 grant を残す。§3 の予約・公平性と §5/6 の Tier・段別計算を本案 §2 に置換|
|同 §7–9・追記|実測入口、依存表、受入表を本案 §4/5 に統合。古い E0b/c 救済・E-cap の実装修正手順を削り、旧見出しには「2026-12-20 取り下げ」と新節参照だけを残す。H2 の DMA 根拠は保存|
|LAN_OPERATOR_DESIGN.md の前景進行・READY 節|救済・排他・待ちの旧契約を削り、通常 tick の装置 poll と前景要求、前景所有の固定順、所有解除後の待ちに差替え。無 syscall 計算中の失効・前景復帰と操作側の2秒再 READY を両機種共通とし、結果不明 write の扱いを明記|
|ARCH_COMPAT_CONTRACT.md の AC-NET-1|AC-NET-1 の旧 page credit/MARGIN と frame admission を保持し、bulk の段別予約式を OPEN 固定 C に差し替える。両機種の前景停止・復帰を同じ契約にする|
|ARCH_COMPAT_CONTRACT.md の AC-NET-2・3|AC-NET-2 は link の受信・再送を前景巡に移す。AC-NET-3 は USER 復帰時の DEC による link_tick を削り、通常 tick は装置要求、link は前景再開時に進行とする。|
|LAN_OPERATOR_DESIGN.md の AC-NET-2・USER 復帰|両箇所の tick による link 進行・裏の救済を、通常 tick の装置要求と前景での期限評価・再送に更新。|
|link_wire|op 12–20 の方向、OPEN/OPENED の受信枠が寿命中固定であること、grant の絶対右端、転送 ID 付き PROBE の長さを同じ表へ。lanstim は測定像の運用文書へ|

### 7　未決

ユーザー判断は0件。PM には M0 前の採取後に削除段から取り込むことを推奨する。コピー回数の確認と Ra266 受入は測定像と製品経路の結線後に行う。

### 確定 (2026-12-20、Opus の r3 の再確認、PM が反映。往復はここで終わり)

- Opus r3-1 (P1、§2 の J): 転送の link_h は取得の時に req_acked=1・req_due=w_due=wlen=0 とし、新しい状態 LINK_H_BULK を置く。link_timer_step の要求・本文の再送と probe、link_tx_normal は LINK_H_BULK を飛ばす。OPEN と READ の CLOSE の再送は D、WRITE の CLOSE・PROBE は B1 が持つ。link_deadline_step の無進捗の期限と RELEASE の経路だけは共用する。(理由: そのままでは link_timer_step (link.c の req_due) が旧 REQUEST を req_copy ごと送り、STATUS の probe が上限で link_resync して全セッションが落ちる。)
- Opus r3-2 (P2、§2 の F): link_deadline_step が期限切れで送る RELEASE を bulk と通常の両台帳に渡す。未知の要求にも通常の台帳から RELACK を 1 回返す。
- 指摘 2〜9 は r3 で直ったことを Opus が確認した。

### 段 1a の実装で見つかった欠けの補い (2026-12-20、PM 起草、sol 第 1 回を反映)

前景の停止中も jiffy は進む。復帰した巡は FIFO 受信から始める。先頭にある正しい REQUEST ACK が進捗を更新すれば、100 jiffy を過ぎていても要求は続く。期限の段までに進捗がなければ失効し得る。試験は有効な ACK と、古い世代・別 rid・重複の ACK を分ける。

1. 進捗の条件
   - 古い世代・別の peer・別の rid の ACK と、req_acked・wseq の条件を満たさない重複の ACK は、進捗にならない (link.c・link_host_api.inc の今の ACK の受理の条件、sol が確認)。
   - 段 1a はこの条件を変えない。重複の業務の RESPONSE が progress を進める今の振る舞い (link_rx.inc) も変えない。届いた物は host が動いている証拠なので、縮めの範囲で直す物ではない。
2. host が止まった・切った時の経路。
   - host は自分から HELLO を出さない (tools/host_agent.py)。
   - 経路は「guest の無進捗の期限切れ → STALE・同世代は HOSTDOWN → RELEASE の再送 → 上限で link_resync → guest の HELLO → 旧 FD は STALE」(確定設計 §3 の transport の行のとおり)。
3. 受入 (§5) の読み替え。
   - 「前景の再開で同世代 HOSTDOWN」の試験は、前景が止まっている間に host から何も届かない場合で取る。
   - あわせて、届いているのが「古い世代の ACK だけ」「別の rid の ACK だけ」「同じ要求の重複の ACK だけ」の 3 つの場合も、HOSTDOWN になることを host の模型で 1 行ずつ確かめる。どれも host の再起動・遅れ・再送で実際に起きる。

確定 (2026-12-20、Opus のレビュー、PM が反映):
- Opus P2-1 (受入に足す): 実像の受入の 2 本目 (未完了の handle を持ったまま、1 秒を超えて計算する) では host が動いているので、計算の間に ACK・RESPONSE・DATA が FIFO に溜まる。このため、同じ順の揺れが実像でも起きる。この走行は「続く」と「HOSTDOWN (または STALE) の後に再 READY」のどちらも合格とし、固まらないことと新しい read の内容で判定する。HOSTDOWN を確かめたい走行は、計算の前に host_agent を止めて取る。
- 再送上限に達して再同期した場合、旧ハンドルは STALE になる。
- 補いはこれで確定する (sol 1 回・Opus 1 回)。実装の取り込みで LAN_BULK_DESIGN.md の縮めの節の末尾に「段 1a の実装で見つかった欠けの補い」として写す。

### 段 1a の取り込みで見つかった欠けの補い 2: link の残件がある間は眠らない (2026-12-21)

確定の経緯: 段 1a の実装の後、CI の像の中で PowerMac の link-sh の構成が 7455 でだけ落ちた (ppc_link_session の READY 欠落、ppc_usb_lan の RELEASE の遅れ。基点 b6f1c6e1c と 7450 は通る)。ユーザー指示 (2026-12-20「fable だけで調査解決」) で Fable が計測して原因を固めた。ユーザー決定 (2026-12-21「手本の実装にその手当があるならそれは採用で。」) により、手本にある形 (b) を採った。レビューの道はユーザーが「Fable だけ」を選んだ (sol・Opus の往復なし、PM が写す)。

1. 原因 (計測で確認)。
   - 7455 は NAP から戻った直後の一巡で、NET_RX の slice (120us) が始めから時間切れになる (io_dispatch の入口から net_rx_idle まで 7450 は 4〜37us、7455 は 150us〜2.5ms)。
   - link_dispatch_fg (sys/net/link.c) は全部の仕事に take が要るので、何も進めずに IO_MORE を返す。
   - idle_wait_step (sys/kern/idle_work.c) は残件を見ずに NAP するので、次の一巡もまた復帰の直後になり、HELLO の再送と RELEASE の送信が進まない。段 1a の前は IRQ0 の救済がこれを隠していた。NIC の送信拒否ではない。
2. 規則 (2026-12-21 に PR #17 の本線のレビューを受けて書き直し): 前景の待ちは、**すぐ進められる** link の残件がある間は休まずにもう一巡する。残件が無いか、残りが**送信完了待ち**だけなら今までどおり休む。
   - すぐ進められる残件は link_dispatch_fg が IO_MORE を返した場合。slice の開始・制限に失敗して進めなかった巡も残件として扱う。
   - 送信完了待ち: 一巡の中で NIC が送信を断り (GEM の ring 満杯、82557 の TX_ISSUED、NE2K の TXQ 満杯)、残りがその送信だけの時。link_dispatch_fg は IO_WAIT を返す (link.h の契約「入口から処理できる作業がなければ IO_WAIT」のとおり)。再び試すのは装置の要求か次の tick の前景 (net_jiffy が link_due と io_request を立てる)。空回りしない。
   - 当てる待ち: idle_wait_step (sys/kern/idle_work.c) と、ring3 の待ちの `_halt` の 3 か所 (sys/kern/exec/exec_schedule.inc)。どちらも `!net_rx_recent(5ms) && !net_link_backlog()` の時だけ休む (機種の間で揃える、POLICY_DEV §10、本線 PM 決定)。
   - §2 の J の待ち (`result != IO_MORE` の時だけ待つ) と同じ規則を共通の待ちに当てたもの。
   - net_link_backlog は bind 中だけ直前の巡の link_backlog を返す。IRQ0 は link を進めない。
3. 手本 (残件がある間は眠らない):
   - OpenBSD sys/kern/kern_sched.c `sched_idle` 142-209 (190-206)、版 b907757ada4d。macppc/locore.S `cpu_idle_enter`・`cpu_idle_cycle` 139-194。
   - NetBSD sys/kern/kern_idle.c `idle_loop` 82-91、版 36eddebcc36c。
   - FreeBSD powerpc/cpu.c `cpu_idle` 725-753、版 6eae951cd51b。
   - 送信完了待ちは空回りせずに待つ: FreeBSD sys/dev/gem/if_gem.c `gem_start_locked` 1314-1369 (1322 で OACTIVE なら戻る、1340 で ring が埋まれば IFF_DRV_OACTIVE を立てる)、`gem_tint` 1372-1483 (1469-1472 で枠が空いたら OACTIVE を下ろして送信を再開)。OpenBSD sys/dev/ic/gem.c `gem_start` 1710- (1737 ifq_set_oactive)、`gem_tint` 1646-1681 (1679-1680 ifq_restart)。
   - 手本にある別の手当て (a)「受信の枠が取れなくても送信・期限を進める」(FreeBSD if_fxp.c `fxp_intr_body` 1838-1915、gem_intr の NetBSD 2159-2194・OpenBSD 1123-1149・FreeBSD 1686-1735) は、段 3 の規則を前に出す形になるので採らない。(b) だけで 3 検査が通った。
4. 試験と変異 (検査 lan_nic_fg): tests/support/fixtures/lan_idle_backlog.c (実物の idle_work.c で、残件あり → 眠らない・無し → 眠る・直近受信 → 眠らない)、nic_dispatch の観測 63〜65 (IO_MORE・時間切れの後は 1、IO_DONE の後は 0)。変異 sleep_with_backlog・backlog_hidden。送信完了待ちの区別は lan_link_fg_host.c の「TX を一度断る模型」(断られた後は IO_WAIT、受信が残れば IO_MORE)、変異 tx_wait_spins。
5. 同じ取り込みの別の直し: PowerMac の起動の 2 秒の待ちと診断像の輪に idle_work_run を足す (前景を一度も呼ばない輪があり b04_boot_lifetime が期限切れ)。b04 の計器は媒体待ちの 2 周目で観測が消える誤りを直す。
6. 残し: NAP の復帰直後に時計が進む仕組みは QEMU の内側 (GPL のため読まない) で、実機 7455 は未確認。

### 段 1a の取り込みで見つかった欠けの補い 3: close の中で送る (2026-12-21)

確定の経緯: 補い 2 の後、触った検査 47 件を並べた回で ppc_usb_lan が 7455 で 1 回落ちた (RELEASE が 228 tick、幅 80〜200)。Fable が負荷を掛けて再現し、原因を固めた。レビューの道は補い 2 と同じ (Fable だけ、PM が写す)。PM 決定: 既存の注記「close は送信せず」を改める (構造の変更ではない)。

1. 原因: 内訳は WDATA → 期限・close 100 tick、close → RELEASE の送信 128 tick。close の後、前景は RAM の root の読み出し (sys/kern/dev/install_management.c の transfer と memcpy) に入り、協調点に戻らない (同じ区間が 7450 で 0.19 秒、7455 で 1.26 秒)。RELEASE は次の link_host_open の TX の試しで初めて出ていた。段 1a の前は IRQ0 の救済が出していた。
2. 規則: link_host_close (sys/net/link_host_api.inc) は、open・write と同じく link_tx_kick() を呼び、ACK → RELEASE をその場で試す。NIC が断った時は今までどおり専用のスロットに残り、次の前景の巡回で送る。前景だけで、段の順は変えず、IRQ には戻さない。
3. 手本: FreeBSD sys/netinet/tcp_usrreq.c `tcp_disconnect()` 2586-2614 (2609-2612 で tcp_usrclosed の後に close の呼び手の中で tcp_output_nodrop)、版 6eae951cd51b。
4. 試験と変異: lan_link_fg_host.c に「close の直後、前景の一巡なしで RELEASE が出る」、変異 close_without_tx (検査 lan_nic_fg)。TX を一度断る模型で、ACK → RELEASE の順・断られた後の持越し・RELACK までの枠の再利用禁止を確かめる (変異 close_ack_lost・refused_release_dropped・release_slot_reused)。
5. 残る性質: 協調点に戻らない長い前景の間、link のほかの仕事 (期限・再送・受信) は進まない。ユーザー決定「長い計算の間に切れて戻るのを正とする」の範囲。link_host_owner_exit には kick を足さない (今回の経路ではない)。

### 欠けの補い 4: 要求番号と終端の片付け (2026-12-23)

- 通常要求・OPEN・FS_META は link_next_rid を共用する。途中の READY や同じ sess の epoch 更新で bulk の要求番号が飛んでもよい。
- (sess, epoch, peer) ごとの台帳は飛行中の 1 件、終了後はその終端だけを保持する。同じ要求は本文を照合して再提示する。台帳にない rid が最大受理番号 high 以下なら STALE。別の要求が飛行中なら BUSY とし、記録も送信もしない。ゲストは 200 ms で再送し、無進捗 1 秒で HOSTDOWN とする。
- その他の OPEN/META は受理して high を rid に進め、前の終端を破棄する。RELEASE が失われても同じ。古い CREATE・TRUNC・META を再実行しない。
- RELEASE は要求 rid で bulk.release、続いて通常の _on_release に渡す。飛行中の一致なら closing を立てて poll し、終端・未知なら何もしない。high は動かさず、close を待たずに通常側で RELACK を 1 回返す。
- OPENED・FS_RESULT・RELEASE・RELACK は要求 rid、BULK_DATA・BULK_ACK・CLOSE・CLOSED・PROBE は転送 ID で照合する。転送 ID は link_by_rid・note_rid に渡さず、bulk 受信で last_rx_tick を更新しない。

### 欠けの補い 5 (段 D・7 の境目)

DETAIL.final.md の段 D (§1〜3・5〜7) と段 7 (§4・7) の決定をここに収録する。§2、縮め §2〜5、r3-1・r3-2、補い 2〜4 と合わせて読む。段 D の実装に段 7 で PowerMac の呼び手を接続した。模型は lan_bulk_vfs、像の受入は週次の ppc_bulk_vfs (7450・7455、未実施)。

- sys/net/link_bulk.inc を link.c が取り込む。前景の同時 1 件で、両方向の転送状態を union で共用する。OPEN の N は 32、READ の枠は FIFO の空きと 32 の小さい方、WRITE は 32。OPENED で決めた枠は固定。空きなしは AGAIN。
- 段 7b では §2・§3 のゲストの順次保存を次のように改める。中間の 32 枠は持たない。READ は検証済みの未受領の各枚を offset に対応する最終位置に有効長だけ写し、成功したら received を立てる。穴が埋まれば連続分を一度に base に取り込み grant を更新する。written は 0。失敗時はその枚の位置を報告し、呼び手のバッファの中身は不定。WRITE は各枚の期限と再送回数、組み立てた 1 枚とその番号を持ち、送信対象が変わるたびに呼び手のバッファから組み直す。
- link_bulk_start は path_len が 1〜255 の外、または offset + size が u32 に収まらなければ枠を選ぶ前に INVAL とし、rid を使わない。link_slot_pick と link_slot_commit は通常要求と共用。owner 0、LINK_H_BULK、req_acked=1、req_due=w_due=wlen=0。枠確定から 100 tick 無進捗で同世代なら HOSTDOWN、再同期は STALE。失効後は link_bulk_live が偽になり、次の開始で状態を初期化する。成否とも link_host_close で要求 rid の RELEASE を送り、RELACK まで枠を保留する。
- link_dispatch_fg は転送中だけ割込み禁止で io_clock_us を一巡に一度読み、下位 32 bit を使う。失敗時は前値。受信中は送信せず、新規 DATA をその場で保存する。期限・再送・通知・制御または通常送信の後に link_bulk_one で送信 1 枚まで (READ の RUN は ACK だけ)。前段の送信拒否時は飛ばす。D2 では bulk 送信成功または別の残件があれば IO_MORE、拒否だけなら IO_WAIT、受信だけで残件がなければ IO_DONE、期限待ちだけでは回し続けない。拒否の記録は一巡ごとに戻す。
- OPEN は次の巡で出し、同じ rid と本文で 200 ms ごとに再送。OPENED は初回だけ処理する。転送 ID を link_by_rid に渡さず、last_rx_tick を更新しない。進捗は初回 OPENED、新規 DATA (base または recv_bits の変化)、WRITE の ACK (base・recv_bits・done_bits の変化)、初回 CLOSED。重複と CLOSE 送信は期限を延ばさない。
- READ の INLINE はその場で完了。通常は最終 ACK を NIC が受けるまで RUN に残る。次の巡で CLOSE(0) を送り 200 ms ごとに再送し CLOSED を待つ。待つ間も DATA・PROBE への ACK を優先し、その次の巡で CLOSE を出す。負の ACK はその場で終了。WRITE は bulk_tx_step が DATA・再送・PROBE・CLOSE を担当し、OPENED の失敗値を保持する。FAILED で status が 0 なら IO。link_bulk_poll は成功時だけ done を書く。
- 段 7 は PowerMac の常駐 /host に限り、開始前に FIFO を排出し、AGAIN・HOSTDOWN・FULL を 100 tick まで待つ。進行中は net_link_backlog が無い時だけ待つ。J が 32768 B ごとに分け、READ の短い成功は EOF。WRITE は毎回 CREATE、TRUNC は指定時の先頭だけ。途中失敗・close 失敗は負。NOSYS でも旧経路へ戻さない。PC-98 は段 8。LIST の広告は利用者がなく取り下げる。PR と実機依頼に「ホストの道具を先に更新」と書く。
- lan_bulk_link は実物の link と BulkLedger を模型の時計と NIC で結び、0・1・1024・1025・32768 B の READ、0 B を含む同じ長さの WRITE、欠落・重複・最終 ACK 拒否からの回復、期限・再同期・番号衝突、部分書込みと失敗を照合する。
