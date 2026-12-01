# PowerMac 段 C ― OF の網起動から FD 相当の PPCKERN.ELF へ

> 出所: PowerPC PM の DESIGN.final.md（2026-11-30 確定稿）。
> 状態: **現行 (2026-11-30)** — 段 C の実装と受入の基準。

## 0. 目的地とこの設計の位置（2026-11-30、決定一覧 U49）

ユーザーの言葉（2026-11-30）:
- 「実際は X86 の PC98 と同じようにハードディスクにインストールしてハードディスクから起動するということが最終的な目的地です」
- 「PowerPC で追加される機能としてはオープンファームウェア経由でのインストールが増えるという状況になるべきであります」
- 「現在の状況はテルネットからカーネルがシェルをブートするということを確認するためだけのことをやっています」「経過措置としてのテルネット経由です」

PM の解釈は、G4 の OF 網起動から FD 相当の環境へ入り、仮想 CD から HDD へ導入して HDD から起動すること。段 C はこの入口を受け持つ。

## r1→r2 の変更

- P3-1　旧 NETWORK ケースの入力と open 回数を明記。
- P1-1 / D1　実装前の OF 単体試験と TX メモリの選択条件を追加。
- P2-1 / D2　package の MAC 優先順と初回記録を訂正。
- P2-2　親全体の正規化と RRQ の長さ制限を確定。
- P2-3　状態別 ERROR 受理と別 TID への応答を規定。
- P2-4 / D4　配信条件の採録と終了期限の境界試験を追加。
- P2-5　ELF と PHDR の入力を分離。
- P2-6　スタックと OF 側の必要量を計測。
- P2-7　再送・上限・終了・後始末の独立変異を追加。
- P2-8 / D3　実機ノートを起動後の観測点に指定。

PowerMac3,3 / OF 3.4f1。第 1 RRQ は OF が所有し、第 2 RRQ から LOADER が所有する。
到達点は KBOOT ROOT を持つ最小 OS のシェル。以後は既存の仮想 CD → cdinst → HDD 起動に接続する。
配信する第 2 像は既存 FD 相当像そのもの（今回 1,339,176 B）。OF の load 上限は測定しない。

## 1. 実物と統合の判断

段 C の要求と現物との食い違いは次の 4 件。行番号の起点は当該作業ツリー。

|番号|実物|段 C で必要な差分|
|---|---|---|
|1|sys/platform/powermac/of_loader.c の string_property・select_file は長さ・埋込み NUL を検査し、コロン前を finddevice して network を明示拒否する。|装置の識別までは共用し、網の 4 欄を専用に解析する。|
|2|同 powermac_boot は HDD/CD の表示後に完成したファイルパスを open し、load_image を呼ぶ。|網には独立した入口印・raw NIC の open・フレーム受信が要る。|
|3|sys/platform/powermac/of_loader_elf.c の read_at・load_image はヘッダ・PHDR・各 LOAD のすべてを seek/read する。|単調増加する入力には巻き戻しも LOAD 順の seek もできない。検証・claim は共有し、配置の入力を分ける。|
|4|tests/system/ppc_of_loader.py の verify の network selection は省略形の NETWORK 入力で open が 0 回であることを検査し、CD の QEMU は boot_cd で NIC 無し。|明示 IPv4 の正常入力と raw NIC の障害を別途観測する必要がある。|

- POLICY_DEV §1 の統合判断。既存の boot・sys・userland を TFTP/PXE で検索しても、呼び出せる PC-98 ブート用 TFTP クライアントは見当たらない。
- PC-98 と共有するのは二段構成と HDD に導入する手順。OF の ihandle や PowerPC ELF の配置先を x86 の入口には持ち込まない。
- sys/platform/powermac/hostfs_boot.c の pm_hostfs_boot の SFS は起動済み OS のトランスポートを使用する。段 C はその初期化前に完了する。
- 共通化の単位は同一ローダ内の OF 呼出、ELF 検証・claim・publish・失敗復帰。新しい汎用ネットワーク層は設けない。
- build/ppc-install-boot.mk の HD_LOADER・LOADER.ELF 規則の同一リンク成果を配る。HDD 用 plan のパッチは従来どおり導入時のみ。

## 2. bootpath と網の手順

|順|入力・操作|確定させる値|
|---|---|---|
|1|/chosen/bootpath を長さ付き取得。最初のコロンで分け、装置部を finddevice。|device_type=network を得た時点で stdout に OS32 NET loader を出す。|
|2|引数は server,filename,client,gateway の順に 4 欄。空・余剰欄、切り詰め、制御文字を拒否。|server と client は単一宛先の十進 IPv4。gateway には直結指定 0.0.0.0 を許す。|
|3|IPv4 は 4 組、各 1～3 桁を十進で 0～255、符号・空白不可。|エラーには bootpath の該当欄名を付ける。DHCP への切替はしない。|
|4|filename の最後の / または逆斜線までを親とし、末尾名を PPCKERN.ELF にする。|親なしなら PPCKERN.ELF。親全体の逆斜線を / に直す。末尾が空なら拒否。|
|5|device phandle を package-to-path し、引数なしの完全装置パスを open。|開いた ihandle の instance-to-package で得た package の local-mac-address、欠落時だけ mac-address から 6 B 取得し単一局アドレスを確認。|
|6|次ホップを ARP。明示 gateway が非ゼロならそれを経由、ゼロなら server を直接解決。|この 4 欄にはマスクがない。配信側は直結時にゼロを明示し、暗黙の /24 判定を避ける。|
|7|Ethernet 宛先は次ホップ MAC、IP 宛先は常に server。UDP の固定クライアントポート（例 49152）から 69 へ RRQ。|ワイヤは opcode=1、filename NUL、octet NUL。オプションなし、512 B 固定。|
|8|最初の正当な DATA(1) の送信元ポートを server TID として保存。|以後はそのポートにのみ ACK、最後の DATA が短いと終了待ちへ。|
|9|終了待ち後に close、地図表示、キャッシュ同期、カーネル入口。|網も FD 相当の引渡し。入口引数は (NULL,0,ci)。|

- RFC 1350 §4 はランダムな TID を推奨するが、単一起動で転送は 1 回のためクライアント TID は 49152 に固定する。連続再起動での実害は確認されていない。
- RRQ 名は正規化・置換後で最大 255 B（内部欄は NUL 込み 256 B）。送信前に名長 n に対し TFTP は 2+n+1+6 B、UDP はさらに 8 B、IPv4 はさらに 20 B で MTU 1500 以下、Ethernet 14 B と最小長へのパディング込みで TX 容量以下を検査する。境界 255/256 B と混在区切りを試す。
- ARP 要求は Ethernet broadcast、Ethernet/IPv4 の長さ 6/4。応答の opcode、対象 IP・MAC、送信側 IP、フレーム送信元と ARP MAC の一致を検査。
- 取得中に client 宛 ARP 要求を受けたら自 MAC を返す。これを DATA の進展として数えない。
- IP は IPv4、送信時 IHL=5、TTL=64、断片化なし。受信時は IHL と total length を実受信長の内側で検査する。
- 宛先 MAC/IP/UDP ポート・送信元 server IP・プロトコル UDP を照合。MF または非ゼロ断片 offset を落とす。
- IP ヘッダ和、UDP 長と IP ペイロードの整合を確認。非ゼロ UDP 和は擬似ヘッダ込みで検証、送信時も計算する。
- Ethernet のパディングを DATA に含めない。ワイヤ値はバイト単位の BE 読み書きにし、未整列参照を避ける。
- BSD の参照位置は PPC_FD_BOOT_DESIGN.md §3 記載の版による。以下は役割・順序の手本。
- NetBSD sys/arch/macppc/stand/ofwboot/boot.c:305–317 → ofdev.c:82–84,112,435,497（装置解決・open と種別）。
- 同 netif_of.c:166,180–202（NIC のフレーム read/write）。ファイル seek はブロック側だけ。
- OpenBSD sys/arch/macppc/stand/ofdev.c:104–106,326,376 → netif_of.c:177,208。入口への受渡しは同 Locore.c:224–338。
- OF 操作とフレームの境界を手本に、実装は OS32 の単一タスク用に書く。

## 3. 部品の境目、期限、終了処理

提案する内部 API（宣言の要点）。err は静的な理由文字列、成功は NULL。

```c
const char *net_spec_parse(const char *args, struct net_spec *spec);
const char *tftp_receive(int nic, const struct net_spec *spec,
                         struct elf_stream *stream);
const char *elf_feed(struct elf_stream *s, const unsigned char *p, unsigned n);
const char *elf_finish(struct elf_stream *s);
const char *elf_plan(const Elf32_Ehdr *eh, const Elf32_Phdr *ph, int hdd,
                     struct loader_image *im);
const char *elf_claim(int mmu, struct loader_image *im);
```

- of_loader.c が nic と im を所有し、一つの出口で閉じる。受信部に release や kernel entry の権限を渡さない。
- of_loader_tftp.c は状態、直近 ACK 番号、固定 TID、次ホップ MAC、期限、再送回数を保持する。
- raw_read(nic,buf,cap) は OF read の catch、符号付き actual を分離。0/-2 は空振り、その他の負数・容量超過・catch は失敗。
- raw_write(nic,buf,n) は OF write の actual==n だけを成功とする。短送の残りを別フレームとして送らない。
- OF milliseconds を uint32 として保持し、差の符号で期限を判定（各待ち時間は半周未満）。空振り以外の入力でも毎周時計を読む。
- 受信バッファは単位フレームを収める 1536 B。送信は RRQ と ARP/ACK の最大長を確保し、NIC が必要とする最小フレーム長までゼロで埋める。

|状態|受理して進む条件|期限・その他|
|---|---|---|
|ARP|次ホップの正当な応答で RRQ を送る。|初送後 1000 ms ごとに同じ ARP を再送。|
|FIRST|期待する server から非ゼロポートの正当な DATA(1)、長さ 0～512。|1000 ms ごとに同じ RRQ、TID 未確定のまま。|
|DATA|期待番号を一度だけ feed、成功後に ACK。|1000 ms ごとに直近 ACK。直前番号の再受信は再 ACK のみ。|
|DALLY|固定 TID・最後の番号・同一終了 DATA の再受信だけに再 ACK。|最終 ACK から絶対 5000 ms で成功。再受信でも延長しない。|
|FAIL|正当な相手からの TFTP ERROR またはローカルの致命エラー。|理由・段階・番号を記録し、呼出元に戻る。|

- FIRST/DATA では先に全長・opcode・番号・アドレスを照合し、通過前に TID を固定しない。FIRST の ERROR は server IP・非ゼロ送信元ポート・自宛 UDP の検証後、opcode 5、code 2 B、終端 NUL の文字列が揃えば失敗（表示長を制限）。DATA はさらに固定 TID 一致を要する。DALLY は ERROR で失敗しない。
- TID 固定後、同じ server から自ポートへの正当な別 TID の DATA にはそのポートへ ERROR 5 を返す。この ERROR 5 の送信が失敗しても正規転送を続ける。別 TID の ERROR には応答しない。どちらも期限・相手・状態を変えない。DALLY の再 ACK は正規の終端 DATA に限る。
- 未来番号、古い番号、不正フレームは状態を変えない。DATA(0) を FIRST の重複として扱わない。
- ARP/FIRST/DATA の再送は進展なしで各 5 回。初送を t=0 として t=1…5 秒に再送し t=6 秒で失敗。
- 正当な次番号でのみ DATA の期限・回数を初期化。重複・雑音が連続しても期限を毎回判定する。
- DATA 長が 512 未満なら feed 後に finish、成功してから最終 ACK。直前の 512 B をサイズに基づいて最終扱いしない。
- 番号は内部では 32 bit。65535 番の 512 B は feed 前に拒否し、次番号 0 を要求しない。
- 最初の最終 ACK の送信成功後は、DALLY 中の再 ACK・ARP 応答・別 TID への ERROR の送信が失敗しても受信済みの像を保持し、元の絶対期限まで待つ。
- DALLY 用には最終 DATA の長さ・内容を保存する。最終 ACK 消失時に一度コピーした領域へ再度書かない。

### ELF の逐次配置

1. stream は cursor、先頭 4096 B、各 LOAD のコピー済み量、im、mmu、計画確定フラグを持つ。
2. 先頭を蓄え、ELF ヘッダが揃えば phoff・phnum・phsize を既存制約で検査する。
3. 必要長は phoff + phnum × phsize。4096 を超える値は乗加算前の比較で拒否。
4. PHDR が揃い次第 plan を確定する。短い合法 ELF に 4096 B 到達を強制しない。
5. ELF32 BE、PPC、型、entry、NOTE 数、LOAD 数・属性・窓・整列・非重複は of_loader_elf.c の load_image の判断を共有。
6. バイト列から整列済みローカルへヘッダをコピーして読む。ホスト検査は PPC バイナリを qemu-ppc で実行する。
7. 両 LOAD の claim と全頁 translate 完了までは配置しない。失敗時は im.claimed に実際の確保先を保持。
8. 先頭保持分を絶対 offset 0 から一度再生し、その後は未消費分だけ送る。cursor は入力を数え、再生で二重加算しない。
9. 各チャンクの入力区間と両 LOAD のファイル区間の交差を取り、PHDR 順とファイル順が違っても処理する。

```c
/* begin, end は検査済みの絶対ファイル位置、end は含まない。 */
lo = max(begin, seg->offset);
hi = min(end, seg->offset + seg->filesz);
if (lo < hi) {
    kmemcpy(dst + (lo - seg->offset), bytes + (lo - begin), hi - lo);
    copied[i] += hi - lo;
}
```

10. LOAD 間の穴と後続 section table は配置せず cursor を進める。受信上限は穴・末尾を含む全バイトに適用する。
11. EOF は TFTP の短い DATA のみ。PHDR 未完、各 copied != filesz は失敗。section table が宣言されていれば表の末尾未達も検出する。
12. この末尾検査は網専用。shoff/shnum/shentsize の積和は上限との差で検査し、section のない像も受理する。
13. 全入力検査後に低位 LOAD の BSS をゼロ化し DALLY へ。root は filesz==memsz。
14. CD/HDD は read_at を継続。offset 0 の整列済み eh を正確長で読み、phnum と積和を検査してから phoff で整列済み ph 配列へ正確長で読む。網は保持済み prefix の対応区間から同じ二引数へコピーする。CD/HDD の phoff に prefix 制限を課さない。
15. close → 地図 → of_loader.c の publish → entry。HDD のみ powermac_boot の handoff を作る。
16. 失敗は close → of_loader_elf.c の release_image の逆順 release → stdout → of_loader_entry.S の _start の SP/LR 復元・blr。
17. ローダは quiesce しない。KBOOT の TAKEOVER 後に raw OF を呼ぶ経路を残さない。

## 4. 大きさ

基準は作業ツリーの build/out/ppc-powermac-fd/LOADER.ELF の stat と readelf -lW。
単一 LOAD は offset 0x10000、filesz 0x1e04、memsz 0x3e10（15,888 B、予約スタック込み）。

|項目|増分の設計見積もり|判定|
|---|---:|---|
|配信 ELF 全長 74,908 B|コード・定数 8～14 KiB、シンボル・整列等に 4 KiB|上側で 93,340 B、131,072 B まで 37,732 B。|
|常駐 text/rodata/data|最大 14 KiB|整数のみ。ランタイムやカーネル網スタックをリンクしない。|
|常駐 BSS 増分|最大 9 KiB|先頭 4096、RX 1536、TX 1536、終端保存 512、残り 1536 B を状態・パスに割当。|
|常駐総量|15,888 + 23,552 = 39,440 B|65,536 B 未満の見込み。最終配置の整列も実測する。|

- 完成ビルドのスタック使用量表と逆アセンブルから、入口・OF 呼出ラッパを含む最深呼出鎖の累積フレーム量を記録し 8192 B 以内を確認する。OF 側の追加確保は静的 TX なら 0 B、DMA なら 1536 B × 1 を別記し、解放前後の地図を照合する。
- 大配列は単一タスクの静的領域に置く。スタックにフレームや 4 KiB prefix を重ねない。
- PPCKERN の固定 claim は第 2 段の領域。LOADER にファイル全長分の一時 claim は要らない。
- 合格値は完成 ELF の stat ≤131072、ロード済み末尾 − 基点 <65536。sys/arch/ppc/boot.ld の SECTIONS の ASSERT も通す。

## 5. 試験と合格条件

ホストは tests/system/ppc_of_loader.py の build・cd_images の BE 合成 ELF と短縮手法、verify の偽 OF/C クライアントを使う。
偽 read は時刻付きフレーム列、write は送信記録、milliseconds は仮想時計。seek 呼出、close 数、claim 地図、entry 回数を記録する。
偽サーバは送信記録を復号し、RRQ 名・mode・ポート・ACK 番号が正しいときだけ次の DATA を返す。

|注入または変異|観測すべき結果|
|---|---|
|正常系、直結と gateway、親あり・なし|ARP 宛先だけが経路で変わる。同じ server と親で第 2 RRQ、網 seek は 0 回。|
|ARP 応答欠落、DATA(1) 欠落|初回喪失なら 1 秒後に ARP または RRQ を再送して成功。全欠落なら 6 秒で停止。|
|途中 DATA 欠落|直近 ACK を再送、期待番号から再開。|
|途中 ACK 欠落、DATA 重複|同じ番号の ACK が 2 回、各 LOAD バイトの書込み回数は 1 回。値一致だけで合格にしない。|
|最終 ACK 欠落|同じ短い DATA に再 ACK、finish と entry は各 1 回、5 秒の期限は固定。|
|途中 EOF|root 最終バイト直前の短 DATA で short LOAD。close と全 release 後に戻り entry は 0 回。|
|長さが正確に 512 の終端候補|次の空 DATA 到着前は entry 禁止。空 DATA 消失なら再送後に失敗。|
|別 TID、別 client 宛、断片、長さ偽装|偽データに ACK・コピーせず、正規 TID の次 DATA を受理。|
|未来番号・直前番号を絶えず投入|進展なしで 5 回再送し次の期限で停止。全体の wall-clock timeout も設ける。|
|最終 DATA を 5 秒超反復|待ちを延長する変異を検出。遅くとも最終 ACK + 5 秒の poll で close。|
|上限−1、上限、上限＋1|33,553,918 / 33,553,919 B は成功。33,553,920 B は 65535 番の満杯 DATA で失敗。|
|ヘッダ跨ぎ・逆順 PHDR・先頭内 LOAD・穴・末尾表|先頭再生と交差コピー、BSS ゼロ、低位・高位内容を独立の期待バイト列で照合。|
|第 2 claim または途中 translate 失敗|開始時の handle 数・地図に復帰。誤番地 claim も実際の戻り番地を release。|

- 仮想時計で最終 ACK +4999 ms の同一 DATA に再 ACK、+5000/+5001 ms では入力処理前に close。別 TID DATA は opcode 5/code 5 と宛先を照合し、正規転送の時計・コピー数が不変であることを確認。FIRST/DATA の正当・不正 ERROR と DALLY の ERROR も注入する。
- 直近 ACK のタイマー再送だけを止める、65535 番満杯を受理する、DALLY を延長する、網失敗出口の close を外す、同 release を外す変異をそれぞれ独立に落とす。ELF 抽出で移動した既存変異の置換先を更新し、各変異が適用され対応する検査で落ちることを確認。
- 新規登録検査は通常と --mutate。再送を省く、512 B で終了、重複 feed、TID 検査を外す、回数制限を外す各変異を個別に落とす。
- ppc_of_loader は既存 CD の正常入口・短読後の OF prompt、HDD の plan/handoff、claim・translate 失敗を再実行。変更した登録検査は変異も実行。
- QEMU OpenBIOS は CD/HDD の回帰担当。ホストの偽 NIC と実機の raw 再 open を別の合格記録にする。

### G4 に投入する手順

**実装前の OF 単体試験（像不要）**。実機ノートで NIC のパケット採録を開始。tools/of_console から下表の左欄だけを順に一行ずつ送る。hex で、IP の例 c0 a8 01 32 は G4、c0 a8 01 01 は同一リンクのノートの実 IP の各オクテットに置換する。定義行の期待応答は ok。開いた handle は既存 telnet とは別に所有する。

|送る Forth 行|期待応答|
|---|---|
|`hex dev /chosen .properties`|bootpath の現在値を保存、ok|
|`dev enet .properties`|両 MAC 属性の値または欠落、ok|
|`device-end`|ok|
|`variable nh  create rx 600 allot  create tx 600 allot  variable outbuf`|ok|
|`: reopen " enet" open-dev dup nh ! . ;`|ok|
|`reopen`|非ゼロ ihandle、ok。以後はこの handle を使用|
|`: rd rx 600 " read" nh @ $call-method ;`|ok|
|`get-msecs rd get-msecs rot - . .`|経過 ms と actual。0 または -2 が即時（目安 100 ms 未満）。正長なら再測定。ブロックなら中止|
|`create mac 6 allot  : prop nh @ ihandle>phandle get-package-property ;`|ok|
|`: getmac " local-mac-address" prop if " mac-address" prop if abort then then 6 <> if abort then mac 6 move ;`|ok|
|`getmac mac 6 dump`|採用した 6 B、ok|
|`create gip c0 c, a8 c, 01 c, 32 c,  create lip c0 c, a8 c, 01 c, 01 c,`|ok|
|`: arp tx 3c erase tx 6 ff fill mac tx 6 + 6 move 08 tx c + c! 06 tx d + c! 01 tx f + c! 08 tx 10 + c! 06 tx 12 + c! 04 tx 13 + c! 01 tx 15 + c! mac tx 16 + 6 move gip tx 1c + 4 move lip tx 26 + 4 move ;`|ok|
|`arp tx outbuf !`|静的 TX、ok|
|`: sendarp tx outbuf @ 3c move outbuf @ 3c " write" nh @ $call-method . ;`|ok|
|`: reply? rx mac 6 comp 0= rx c + tx c + 9 comp 0= and rx 15 + c@ 2 = and rx 6 + rx 16 + 6 comp 0= and rx 1c + lip 4 comp 0= and rx 20 + mac 6 comp 0= and rx 26 + gip 4 comp 0= and ;`|ok|
|`: poll get-msecs begin rd dup 2a >= if drop reply? if drop true exit then else dup 0< swap -2 <> and if drop false exit then then get-msecs over - 7d0 >= until drop false ;`|ok|
|`sendarp poll .`|write は 3c、2 秒以内に真。ノートでも要求と対応する応答を採録|
|`nh @ close-dev`|ok。telnet で次行を送れること|
|`.s`|試験開始時と同じスタック深さ、ok|

LOADER_DMA_TX の初期値は静的 TX。G4 の事前確認 (2026-12-01) の Forth の ARP の送受は、静的・dma-alloc とも返事が見えず (poll=0)、受信の数え (rcount) も 0 だった。ただし OF の telnet の接続中で、その間に流れるフレームが無かった可能性があり、決め手にならない。方式は、段 C の完成像の G4 での初回の起動の記録 (ノートの TFTP の記録に第 2 段の PPCKERN.ELF の RRQ と最終 ACK が出るか) で確定する。出なければ LOADER_DMA_TX を 1 にした像で 1 回だけ試す。

静的 TX で送信だけが成立しない場合は再 open・空振り確認の後、同じ定義で次の行を送る。read の停止や再 open 失敗は DMA の根拠にせず実装着手を保留する。

|送る Forth 行|期待応答|
|---|---|
|`600 " dma-alloc" nh @ $call-method dup outbuf ! .`|非ゼロのアドレス。失敗時は送信を中止|
|`sendarp poll .`|3c と真、ノートの ARP 往復|
|`outbuf @ 600 " dma-free" nh @ $call-method`|ok|
|`nh @ close-dev`|ok、次の入力を受け付ける|

実測で通った方式を一つ選ぶ。以下は実装時の分岐（疑似 C）。DMA の所有者は NIC を開いた呼出元。確保後は成功・失敗とも close 前に解放する。

```c
/* 静的 TX が通った場合 */
static unsigned char tx[1536];
build_frame(tx);
return raw_write(nic, tx, padded_length);

/* DMA のみ通った場合。open ごとに一度確保 */
dma = dma_alloc(nic, 1536);
if (!dma) goto cleanup;
build_frame(dma);
err = raw_write(nic, dma, padded_length);
/* 共通出口 */
if (dma) dma_free(nic, dma, 1536);
close(nic);
```

**完成像の初回受入**。実機ノートの担当者が次を時系列で保存する。

1. サーバの実装名・版・起動設定、DATA 再送間隔と回数を記録する。設定不明なら最終 ACK を落とす配信試験の採録で実測する。DALLY は間隔 × 回数を上限の目安とし、初版は 5 秒。5 秒以後の終端再送は救えない旨を実測値と併記する。
2. 同一ディレクトリに LOADER.ELF と FD 相当 PPCKERN.ELF を置き、サイズとハッシュを記録。OF 版・機種・起動前の /memory 地図を保存。実 IP で一回限りの `load enet:<server>,<親>/LOADER.ELF,<client>,0.0.0.0` (経由時は gateway) を送り、`ok` と `Loading ELF` を確かめてから `go` を送る。`boot enet:` は使わない — この G4 (PowerMac3,3) の OF は、`boot` の時だけ ELF の処理で書き換えた受信バッファの adler32 を取り直して照合し「ADLER32 mis-match」で拒む (12-01 の確認: 同じファイルを `load` で読むと adler32 はファイルと一致し `Loading ELF ok`、その後の load-base の先頭は書き換わっている)。起動後の telnet は切断を前提とする。
3. 初回はローダが実際に取得した /chosen/bootpath と NIC package の両 MAC 属性（欠落も明記）を診断表示し、必要時はユーザーが本体画面で採録。ノート側で第 1 RRQ と最終 ACK、第 2 段 ARP の送信元 MAC、第 2 RRQ の親・PPCKERN.ELF と最終 ACK をサーバログ・パケット採録で照合する。
4. ノート側の Host Agent の HELLO → READY、rshell の ver と ls を FD 受入と同様に確認する。地図・KBOOT ROOT・services MINIMAL の画面表示は物理確認の補助とし、得られた地図で両 LOAD の頁末尾と窓、16～32 MiB の HPT 用 128 KiB 整列空きを照合する。
5. 失敗時は最後に届いたパケットと Host Agent の段階を記録。エラー後 30 秒を目安にユーザーが本体の ok を確認し、復帰不能ならユーザーが電源で戻す。

## 6. ファイルと工程

|順・工数目安|変更先|完了条件|
|---|---|---|
|実装着手前|実機ノート・G4|§5 の OF 単体試験で TX 方式を確定。|
|午前前半 1 h|sys/platform/powermac/of_loader.c、ローダ内部ヘッダ|網の選択、装置と引数の分離、表示、単一の close 所有者を確定。|
|午前後半 1.5 h|同 of_loader_elf.c|plan/claim を抽出、feed/finish を追加。CD/HDD の短読と逆順 release を維持。|
|午後前半 2 h|新 of_loader_tftp.c、build/ppc-install-boot.mk、build/sources/ownership.mk|raw NIC、ARP、期限付き TFTP をローダだけにリンク。machine 所有・compile set と実サイズを確認。|
|午後後半 2 h|tests/support/fixtures/of_loader/、tests/system/ppc_of_loader.py、tests/registry.toml、網検査|偽 OF を実装し、通常・変異・サイズ境界・CD/HDD 回帰を記録。|
|実機枠 1 h|配信物と tools/of_console のセッション記録|src_owner・build_sources と FD 相当像のビルド後、上記 G4 手順で入口と KBOOT 到達を照合。|

## 7. ユーザー判断を要する未決事項

0 件。自前 TFTP と実機投入は決定済み。raw NIC 再 open の可否、実リンクサイズ、実機の受信・地図は工程内で測定する合否項目。

反論 0 件。

## 確定 (2026-11-30、sol 第 2 回の条件を PM が反映。§3・§5 の該当の行はこの節が優先)

- P2-3 (§3 の DALLY の表): 再 ACK は同じ終端の DATA に限る。DALLY 中に別 TID から来た DATA には ERROR 5 を返し、状態と期限は変えない。
- P1 (§5 185–186 行、行の分け方): `dev` は行末までを装置の指定として読むので、同じ行に続けて語を書かない。送る行は `hex`、`dev /chosen`、`.properties`、`dev enet`、`pwd`、`.properties`、`device-end` の各 1 行。`pwd` に出た完全パスを reopen の装置の指定に使い、`device_type` が `network` の時だけ続ける。
- P1 (§5 199 行、NIC への送信): `write` は、`network` と確かめた完全パスから開いたハンドルへの ARP の送信に限る。OF の telnet の道具 (tools/of_console) は `$call-method` で `write` を呼ぶ行を区分 block-write として断る設計 (of_console.md「PM が埋めた欠け」) なので、この事前確認の送信の行には allow = ["block-write"] と approval_ref = "U49 段 C 事前確認 NIC の ARP 送信 (ブロック装置ではない)" を付けて送る。道具が別の理由で断った時は止め、PM が扱いを決める。
- P2 (§5 192・202–213 行、異常時): 送信の表示が `3c` の時だけ、別の行で `poll .` を送る。真は `-1`、偽は `0`。プロンプトが戻る失敗では、確保した DMA を解放してから close する。プロンプトが戻らない時はノート側の期限で失敗とし、採った記録を保存して、本体で復帰を確かめる (戻らなければ電源、ユーザー)。
- P2 (§5 181–196 行、IP): `gip` は G4、`lip` は同じリンクのノートの実の IPv4 で、両方とも 16 進の 4 オクテットで指定する。試験の始めに `.s` を保存し、close の後の `.s` と比べる。
- P2 (D1 の判定の範囲): 事前確認で決める送信のバッファの選び方は暫定とする。第 1 段を網から読んだ直後の NIC の状態と、最大長の RRQ を送る時のバッファの条件は、完成した像で同じ NIC の再 open と第 2 の RRQ を確かめてから確定する。

## G4 の事前確認で決めたこと (2026-12-01、ユーザーの承認のもとで実機ノートが採録)

- 起動の手順は `load enet:…` → `go` の 2 行 (§5 の G4 の手順)。理由は §5 の ADLER32 の件。
- ローダは TFTP の途中で OF の stdout に書かない。stdout は OF の telnet で、書くと OF の telnet の処理が動き、同じ NIC の TFTP のフレームを取り合うおそれがあるため。書くのは転送の前 (MAC の表示) と、転送の後・失敗の時だけ (sys/platform/powermac/of_loader_tftp.c の tftp_receive の受信の繰り返しには stdout への書き込みが無い)。
- TX の方式は §5 のとおり、完成像の初回の起動の記録で確定する。

