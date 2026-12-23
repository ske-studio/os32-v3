# LAN の一括転送を「開いたままの流れ + 先読み」に作り替える — 設計 r1 (2026-12-23、fable)

読んだ木: ~/wt/os32-v3/lan-read (290d4928c、#46 入り)。ビルド・検査・実機は動かしていない。値は「実測」(lan-8d-diag/MEASURED.md) と「見込み」(計算) を分けて書く。docs/archive は読んでいない。
前提: 前景 1 本・協調切替、流れは同時に 1 本、相手は 1 台。版の交渉・旧い受け口・裏の仕事・測定の処理は入れない (U113・U103、POLICY_DEV §10)。
手本: TFTP の窓 (RFC 7440: 窓の分を続けて出し、欠けたら受けた所まで戻す)、NBD・9P の fid (開いたまま位置で読む)、FreeBSD sys/fs/nfsclient/nfs_clbio.c:475-504 (順読みの時だけ先に頼む)、RFC 6298 §5.5 (再送の間隔を倍に)。RFC 2018 の選択確認は採らない (§2-5)。
## 0. 結論
- 線の上の一括転送を 4 種の枠 (OPEN・OPENED・DATA・WANT) に替える。**流れはセッションに 1 本、開いたまま、位置と許可 (grant) で流す。CLOSE・RELEASE・PROBE・bitmap・FS_META は消す。**
- 先読みは「許可を出したまま読み手が帰る」だけで起きる。止まるのは許可が尽きた時、再開は次の read。タイマも裏の仕事も無い。
- 待つ往復: 32 KiB の open+read 9 → 1、4 MiB 390 → 1、CD 1 MiB 3072 → 1 (+ seek の回数)。
- 製品とホストの道具で **足す 約 775 行・消す 約 1,790 行** (試験は別: 足す 約 500・消す 約 900)。段は 6。未決 2。
## 1. 今の形 (実物)
| 物 | 場所 | 中身 |
|---|---|---|
| open の STAT 2 回 | sys/fs/vfs_fd.c:139 (vfs_path_kind → sys/fs/vfs.c:1211 の ops->stat)、:148 (get_file_size)。どちらも sys/fs/serialfs/serialfs.c:136 sfs_stat_raw | 1 回 = SFS CALL (sys/fs/serialfs/sfs_link_io.c:83-135): REQUEST→ACK、WDATA→ACK+RESPONSE、WINDOW→DATA+EOF、RELEASE→RELACK。待つ往復 3、枠 約 11 |
| 32 KiB の読み | sfs_bulk.c:13 (上限 32768)・:15-37 bulk_call、sys/net/link_bulk.inc:115 start・:262 one | OPEN→OPENED、DATA 32 枚 + ACK 16 本 (sys/net/bulk_rx.c:132 の 2 枚ごと)、CLOSE→CLOSED (link_bulk.inc:267-275)、RELEASE→RELACK (sfs_bulk.c:35)。待つ往復 3 |
| CD の 1 KiB | sys/dev/block/netcd.c:133-135、sys/fs/serialfs/sfs_block.c:63-88、sfs_proto.h:131 (2 セクタまで) | 1 KiB ごとに SFS CALL の BREAD (待つ往復 3)。実測 2.61 ms/KiB |
| 写し (1 枚 4 回) | sys/net/nic_rx.c:61 (NIC→rx_frame)・:85 (→link_frames)・:120 (→link_rxbuf、IF=0 の中)、link_bulk.inc:172 (→読み手) | 読み手への 1 回分は実測 0.9〜1.0 ms/32 KiB。残り 3 回の時間は未確認 |
| 受信の枠 | 82557 RFD 23 (e82557_regs.h:53、前景が汲むまで RFD に残る)、GEM 輪 128・公開 124 (gem.h:179-180) + packet 23 (nic_gem.c:15、tick の poll が 8 枚ずつ移す)、LGY-98 輪 + rxq 23 (ne2000.c:53)、共通の link_queue 23 (nic_rx.c:12、前景の demux だけが詰める) | 前景が LAN を見ない間に確実に受かるのは 82557 で 23 枚 |
| 状態の持ち主 | ゲスト: `xb` (link_bulk.inc:88、32 KiB の間だけ) と link の要求の枠 (rid・期限・RELEASE)。read の間は何も持たない。VFS の FD は path・offset・size だけ (vfs_fd.c:296-299、FS へ close は行かない)。ホスト: BulkLedger (tools/host_bulk.py:85) が rid ごとに fd と窓、無進捗 5 秒 (:369) で失敗 | |
| ホストの輪 | tools/host_agent.py:154 (1 周 8 枚)・:1996 (select)、host_bulk_io.py (pread は別スレッド + pipe) | 枠の合間に眠ると 3〜8 倍遅い (RESULT §3、実測) |
## 2. 新しい形
### 2-1 枠 (20 B の link ヘッダの後。番号は新しく取り、旧 12〜20 は欠番 = 新旧の組は互いに黙って捨てる)
| op | 向き | hdr.flags | hdr.seq | hdr.ack | hdr.rid | 本文 |
|---|---|---|---|---|---|---|
| 21 S_OPEN | ゲスト→ホスト | 0 | 始める位置 | 読み: grant / 書き: 0 | 新しい流れの番号 (≠0) | kind u8 @0、oflags u8 @1 (bit0 CREATE、bit1 TRUNC)、名前 @2 (1〜255 B、長さ = hdr.length−2) |
| 22 S_OPENED | ホスト→ゲスト | 0 | 0 | 書き: grant | 同じ | status i32 @0、size_lo u32 @4、size_hi u32 @8、mtime u32 @12 (16 B 固定)。流れの途中の失敗 (台帳に無い = STALE、IO、NOSPC) も同じ枠 |
| 23 S_DATA | 読み: ホスト→ゲスト / 書き: ゲスト→ホスト | 書きだけ bit0 PUSH (今の write の最後) | この枠の位置 | 0 | 同じ | 0〜1024 B。読みで 1024 未満 (0 を含む) = ここで終わり |
| 24 S_WANT | 読み: ゲスト→ホスト / 書き: ホスト→ゲスト | bit0 RESTART (ack の位置から出し直せ) | 0 | 次に欲しい位置 (ここまで順に受けた) | 同じ | grant u32 @0 (ここまで出してよい。位置の絶対値、排他) |
- kind: 1 = ファイルを読む、2 = 像を読む (名前は別名)、3 = ファイルに書く。**位置の単位は kind で決まる: ファイルはバイト、像は 512 B のセクタ** (像は 4 GiB を超える。DATA 1 枚 = 2 セクタ)。
- 長さの検査 (link_rx.inc の link_paylen_ok): OPEN 3〜257、OPENED 16、DATA 0〜1024、WANT 4。
```c
/* sys/net/bulk_wire.h (全部書き直し、約 30 行) */
enum { LINK_OP_S_OPEN = 21, LINK_OP_S_OPENED, LINK_OP_S_DATA, LINK_OP_S_WANT };
enum { XS_FILE_R = 1, XS_IMAGE_R, XS_FILE_W };
#define XS_CREATE 1 /* oflags */
#define XS_TRUNC 2
enum { XS_F_RESTART = 1 /* S_WANT */, XS_F_PUSH = 1 /* S_DATA, guest to host */ };
#define XS_DATA_BYTES 1024u
#define XS_PF_FRAMES 16u /* 先読みの上限。82557 の RFD 23 − 余り 7 */
#define XS_PF_BYTES (XS_PF_FRAMES * XS_DATA_BYTES)
struct xs_open { u8 kind, oflags; } __attribute__((packed));            /* + name */
struct xs_opened { u8 status[4], size_lo[4], size_hi[4], mtime[4]; } __attribute__((packed));
struct xs_want { u8 grant[4]; } __attribute__((packed));
```
### 2-2 ゲストの口と状態 (sys/net/link.h・link_bulk.inc。link の要求の枠 LINK_H_BULK は使わない)
```c
struct link_xs_req { u8 kind, oflags, reopen; u16 name_len; const char *name;
                     u32 pos; u8 *buf; u32 size; };  /* reopen=1: 当たっていても必ず S_OPEN (open の probe) */
struct link_xs_info { u32 size_lo, size_hi, mtime; u8 opened; }; /* opened: この呼び出しで S_OPENED を受けた */
i32 link_xs_begin(const struct link_xs_req *q);          /* 0 / AGAIN (link が UP でない) / INVAL。待たない */
i32 link_xs_poll(u32 *done, struct link_xs_info *info);  /* AGAIN / 0 (done < size は EOF) / 負 */
void link_xs_end(void);                                  /* buf を外す。流れは開いたまま */

static struct link_xs {
    u8 state;            /* XS_IDLE / XS_OPENING / XS_RUN */
    u8 kind, shift;      /* shift: 0 = バイト、9 = セクタ */
    u8 tries, hole_sent, reopened, eof; u16 name_len;
    u32 rid;             /* S_OPEN と seek で +1 */
    u32 pos_app, pos_rx; /* 読み手の次の位置 / 線から順に受けた次の位置 (書き: 送った次 / 確認済み) */
    u32 grant;           /* 最後に送った (書き: 受けた) 許可 */
    u32 end_lo, end_hi, mtime; i32 status;
    u32 due_us, rto_us;
    u8 *buf; u32 want, done;      /* 付いている読み手・書き手 (0 = 居ない) */
    u32 pf_head, pf_len;          /* pf は [pos_app, pos_app + pf_len) のバイト */
    char name[255];
    u8 pf[XS_PF_BYTES];
} xs;
```
| 今の状態 | 出来事 | 動き | 次 |
|---|---|---|---|
| どれでも | begin: kind・名前が違う / reopen / IDLE | pf を捨て rid+1、S_OPEN (seq=pos、ack=grant) | OPENING |
| RUN | begin: 同じ流れで pos が [pos_app, pos_app+pf_len] の中 | pf を前へ読み飛ばすだけ (枠なし) | RUN |
| RUN | begin: 同じ流れで pos が外 (seek) | pf を捨て rid+1、pos_app=pos_rx=pos、S_WANT\|RESTART | RUN |
| OPENING | S_OPENED status=0 | size・mtime を控える。続けて DATA が来る | RUN |
| OPENING・RUN | S_OPENED status<0 | STALE で読み手が居て reopened=0 なら pos_app から 1 回だけ S_OPEN し直す。ほかは status を poll に返す | OPENING / IDLE |
| RUN | S_DATA rid 一致・seq==pos_rx | 読み手が居て pf が空なら buf へ直に、余りと読み手なしは pf の末尾へ。pos_rx を進める。1024 未満なら eof=1。tries=0、hole_sent=0 | RUN |
| RUN | S_DATA seq>pos_rx (欠け) | hole_sent=0 の時だけ S_WANT\|RESTART (同じ rid、ack=pos_rx)、hole_sent=1 | RUN |
| RUN | S_DATA rid 違い・seq<pos_rx | 黙って捨てる | RUN |
| OPENING・RUN (読み手が待っている時だけ) | rto_us の間 順の進みなし | 同じ枠を出し直す (RUN は S_WANT\|RESTART)。tries+1、rto_us を倍。5 回で HOSTDOWN を返し link_resync() | 同じ / IDLE |
| どれでも | link のセッションが替わった (link_drop_all) | 捨てる | IDLE |
### 2-3 許可・先読み・ACK (規則は 2 つ)
```c
static u32 xs_window(void)   /* 前景が見ない間に NIC が持てる DATA の枚数 */
{   u32 pages = net_rx_credit_bytes() / LINK_PAGE_BYTES;          /* 既にある口。今の空き */
    pages = pages > LINK_CREDIT_MARGIN ? pages - LINK_CREDIT_MARGIN : 0;
    u32 frames = pages / 5;                                       /* DATA 1 枚 1058 B = 5 ページ */
    return frames < XS_PF_FRAMES ? frames : XS_PF_FRAMES; }
/* limit = min(pos_app + (XS_PF_BYTES >> shift), pos_rx + ((xs_window() * XS_DATA_BYTES) >> shift), end) */
```
1. **許可**: grant は limit まで。読み手が進めた分しか伸びないので、pf (16 KiB) は順に来た DATA を必ず収められる。
2. **WANT を出す契機**: `limit − grant ≥ 4 枚分` になった時 (link の 1 巡に 1 本、今の link_bulk_one の位置)。欠け・seek・再送は RESTART 付きで即時。
- 流れている間、ホストの手元には常に 12 枚 (約 1 ms 分) 以上の許可が残る。ACK は 32 KiB で 16 本 → 8 本。
- **先読みの止まり方**: read が帰ると WANT が出なくなり、ホストは grant で止まる。その時点で飛んでいる・これから出る DATA は最大 16 枚。**再開**: 次の read が pf から取り、規則 2 で WANT が出る。
- **溜まる量の上限 (前景が LAN を見ない間)**: 82557 = 16 枚 (RFD 23 のうち。残り 7 は通知・HELLO・放送)、GEM = 16 枚 (輪 124 + packet 23 の内)、LGY-98 = xs_window が輪の空きから出す (16 KiB の輪で約 9 枚)。アプリがディスクの待ちなどで前景の一巡を回す間は、DATA は pf へ移り NIC は空く。
- **溢れた時** (放送が 7 枚を超えた等): NIC が新しい枠を捨てる。次の read で後ろの DATA が先に着けば欠けとして 1 往復で、何も着かなければ再送の期限で直る。
### 2-4 再送の時間
| 契機 | 誰が | 時間 |
|---|---|---|
| 順でない DATA を受けた | ゲストが S_WANT\|RESTART | 即時。同じ欠けに 1 回 |
| 読み手・書き手が待っていて進みが無い (S_OPEN も同じ) | ゲストが出し直す | 30 ms から倍 (30・60・120・240・480 = 計 930 ms、今の期限 1 秒と同じ)。5 回で HOSTDOWN + link_resync() |
| 読み手が居ない | — | 何もしない (タイマなし) |
| ホスト | — | 再送のタイマなし。RESTART で sent を ack に戻すだけ。5 秒 触られない流れは fd を閉じる |
### 2-5 流れ (枠の数。「待つ」= 相手の答えを待って止まる往復)
| 場面 | 枠 | 待つ往復 |
|---|---|---|
| 32 KiB を開いて読む | S_OPEN → S_OPENED + DATA 16 枚、WANT 4 本の間に DATA 16 枚 | 1 |
| 順読みの続き (次の read) | pf から取る。WANT 8 本 / 32 KiB | 0 |
| seek | S_WANT\|RESTART (rid+1) → DATA。古い位置の DATA は rid 違いで捨てる | 1 |
| 途中でやめる・FD を閉じる | 何も出さない。最大 16 枚が pf に入って終わり。流れは次の S_OPEN か 5 秒で消える | 0 |
| EOF | OPENED の size で分かる。縮んでいたら短い DATA | 0 |
| ファイルが変わった | 流れが続く間はホストの fd (開いた時の中身)。open は必ず S_OPEN (reopen=1) なので新しい size を見る。5 秒空いた後・別の流れの後は path で開き直す (今と同じ見え方) | 1 |
| ホストが再起動 | 新しい agent は旧 sess を黙って捨てる → 再送 5 回 (0.93 秒) → HOSTDOWN + resync。次の操作から通る (段 8 §2 (2) の `ls /host` と同じ受け入れ) | — |
| ゲストが再起動 | 新しいセッションでホストが流れを捨てる | — |
- **選択確認を採らない理由**: 溢れは NIC が新しい方を捨てるので、欠けた先は全部無い。「受けた所まで戻す」で足り、受け手は順の 1 枚を待つだけになる (bitmap・PROBE・枠ごとの期限が消える)。
### 2-6 今の LAN_BULK から
| 残す | 変える | 消す |
|---|---|---|
| link の 20 B のヘッダ・HELLO・sess/epoch・通知・SFS CALL (メタ)、DATA 1 枚 1024 B、前景が 1 巡に 1 本送る形、µs の時計 (bulk_now)、HOSTDOWN の 1 秒 | 転送の単位 (32 KiB → ファイル 1 本)、窓 (32 の bitmap → 位置と grant)、ACK (2 枚ごと → 4 枚分ごと)、再送 (200 ms 固定 → 30 ms から倍)、CD の道 (SFS CALL → 同じ流れ) | CLOSE・CLOSED・PROBE・BULK_ACK・FS_META・FS_RESULT、OPEN の ver・nmax・rx_slots、DATA の burst・k・n、FINAL_INLINE、LINK_H_BULK と RELEASE、sys/net/bulk_rx.c・bulk_tx.c、sfs_block.c、ホストの Done の墓標・別スレッドの pread |
## 3. 先読みの置き場と写し
- **置き場は pf 1 つ (常駐 16 KiB)**。NIC と link_queue は通り道で、溜める場所にしない (通知の枠を後ろで待たせない)。
- **写しは 1 枚 4 回 → 2 回** (読み手が待っている時)、先読み分は 3 回 (3 回目はアプリが次の read を呼んだ時)。
```c
/* sys/net/nic_rx.c — demux は link_queue の末尾の枠へ直に受ける (rx_frame を消す)。
 * SFS の印の枠だけ sfs_queue へ写す。link が満杯なら今どおり読む前に止まる。 */
if (ops->rx(link_queue.frames[tail], RX_FRAME_BYTES, &len)) break;
/* 前景だけ。先頭の枠を写さずに貸す。net_rx_pop まで有効 (IF=0 の中の 1.5 KB の写しも消える) */
const u8 *net_rx_peek(u16 protocol, u32 *len);   /* 無ければ 0 */
void net_rx_pop(u16 protocol);
/* sys/net/link.c link_dispatch_fg: net_rx_take(link_rxbuf) → peek → link_dispatch(p, len) → pop */
```
- **rshell・通知との取り合い**: rshell は実行中の出力を貯めて終わりに RSH OUT で返す (LAN_OPERATOR §2) ので、命令の間にホストから来るのは DATA と ALIVE だけ。DATA は 16 枚で止まり、RFD の残り 7 枚が通知に空く。SFS CALL・KAPI の DATA の credit (link.c:279) は NIC の空きから出るので、先読みが RFD に居る間は自動で絞られる。変えない。
## 4. CD とメタ情報
- **CD**: netcd は像を kind=2 の流れで読む。SFS の BOPEN・BREAD・BCLOSE とセッション (sid・seq の境目・ALIVE の観測・30 秒の再確認) を netcd から外す。
```c
/* sys/fs/serialfs/serialfs.h (sfs_bulk.c)。待つのは今の bulk_call と同じ形 (progress_fg + idle_wait_step) */
int sfs_stream_read(u8 kind, const char *name, u16 name_len, u32 pos, void *buf, u32 size,
                    int reopen, struct link_xs_info *info);   /* 読めたバイト / 負 */
/* sys/dev/block/netcd.c netcd_read の中身 (約 15 行) */
int n = sfs_stream_read(XS_IMAGE_R, ctx->alias, ctx->alias_len, lba, buf, (u32)count << 9, ctx->recheck, &info);
if (n >= 0 && info.opened && netcd_adopt(dev, &info)) return OS32_ERR_STALE; /* size・mtime が前と違えば media_gen++ */
```
  - 像の入れ替わりは S_OPENED のたびに size・mtime で見る (流れが別のファイルに替わった後・5 秒空いた後・ホストの再起動の後は必ず S_OPENED が来る)。netcd_media_check は reopen=1 で size 0 の読み。
  - seek の直後の先読みは絞る: RESTART・S_OPEN の最初の grant は「今の read の分 + 4 枚」、続きを読んだら 16 枚 (iso9660 が目録とファイルを行き来する時の捨てを減らす。nfs_clbio の seqcount と同じ考え)。open の probe (size 0) だけは 16 枚。
- **open の STAT 2 回 → 0 回 (LAN)・1 回 (シリアル)**。VFS に任意の口を 1 つ足し、持たない FS (ext2・iso9660・fat・ramfs・hostdrv) は 1 行も通らない。
```c
/* sys/fs/vfs.h VfsOps の末尾 (位置指定の初期化子なので、ほかの FS は 0 のまま) */
/* 読むだけの open の probe を 1 回で。0 = 普通のファイルで *size / ISDIR / NOTFOUND / ほかの負 */
int (*open_read)(void *ctx, const char *rel_path, u32 *size);
/* sys/fs/vfs_fd.c vfs_open_probe の先頭 (*created = 0 の後) */
if (ops->open_read && (mode & KAPI_O_ACCMODE) == O_RDONLY && !(mode & (O_CREAT | O_TRUNC)))
    return ops->open_read(fs_ctx, rel_path, out_size);
/* sys/fs/serialfs/serialfs.c */
static int sfs_open_read(void *ctx, const char *path, u32 *size)
{   SfsClient *c = ctx; struct link_xs_info info;
    if (!path[0] || (path[0] == '/' && !path[1])) return OS32_ERR_ISDIR;   /* mount の根 */
    if (!sfs_resident(c) || !sfs_persistent_bulk()) return sfs_get_file_size(ctx, path, size); /* シリアル: STAT 1 回 */
    int rc = sfs_stream_read(XS_FILE_R, path, kstrlen(path), 0, 0, 0, 1, &info);
    if (rc < 0) return sfs_status(rc);
    if (info.size_hi) return OS32_ERR_IO;
    *size = info.size_lo; return 0; }
```
  - ホストは S_OPEN でディレクトリに ISDIR、普通のファイルでない物に IO を返す (os.open はディレクトリも開けるので fstat で見る)。書きの open・O_CREAT・O_TRUNC は今の道 (STAT 2 回) のまま。
  - open の後の最初の read は流れに当たり、DATA は open の答えの直後から pf に入っている。
- **stat・readdir・mkdir ほか・HELLO**: SFS CALL のまま変えない (read を伴わない。hsync 260 本で STAT 11 回)。1 往復にする案は「無くても困らない」ので入れない。
## 5. 書き
- **同じ形に載せる** (枠 4 種の向きを逆にするだけ。別に持つと bulk_tx.c 213 行と CLOSE・ACK の枠が残る)。
- S_OPEN (kind=3、oflags、seq=位置) → S_OPENED (ack=grant)。ゲストは `pos_app < min(grant, 終わり)` の間 1 巡に 1 枚 S_DATA、今の write の最後の枠に PUSH。ホストは seq が次の位置の時だけ pwrite し、4 枚ごと・PUSH・順でない枠に S_WANT (ack = 書けた所、grant = ack + 16 枚分)。ゲストは同じ ack を 2 度受けるか §2-4 の期限で pos_app を ack に戻す。write が帰るのは ack が終わりに届いた時 (= ホストが書き終えた時、今と同じ)。失敗は S_OPENED status<0。
- 同じ path の続きの write は流れに当たる (S_OPEN なし)。0 バイトの TRUNC は S_OPEN と S_OPENED だけ。fd は次の S_OPEN か 5 秒で閉じる。
## 6. ホストの道具
```python
# tools/host_bulk.py (441 → 約 170 行)。セッションに 1 本
class Stream:
    rid: int; kind: int; unit: int      # unit: 1 (ファイル) / 512 (像)
    src: object                          # fd / bytes (目録の仮想ファイル) / 像 (ImageStore)
    size: int; mtime: int
    sent: int; grant: int                # 読み: 次に出す位置 / 許可。書き: sent = 次に書く位置
    last: float                          # 5 秒で src を閉じ、台帳を空にする
class StreamLedger:
    def receive(self, op, flags, rid, seq, ack, body): ...  # S_OPEN: 前の流れを閉じて開く。S_WANT: rid が今のと違い RESTART なら rid を替える (seek)。流れが無ければ S_OPENED(STALE)
    def poll(self, budget=8): ...        # sent < min(grant, 終わり) の間 1 回の pread で最大 8 枚出す。送信が断られたら sent を進めず周を終える
    def busy(self): ...                  # 読みの流れに出せる枠が残っている
```
- **眠りを減らす**: `busy()` の間 serve の select は timeout 0 (今は bulk_timeout)。許可が尽きたら今どおり眠る (律速はゲスト側)。pread は輪の中で同期に (1 周 8 KiB。BulkIO の別スレッド・Future・pipe を消す)。
- 目録の仮想ファイル (`/.os32-manifest/*`) は今どおり bytes の写しを src にする (`new` は位置 0 だけ)。像は `--iso`・install の ImageStore を src にする。
- 生の SFS の受け口 (HostAgent.handle の先頭) と SfsLink は触らない (未決 2)。
## 7. 速さの見込み (Ra266、100 Mbps。実測と書いた物のほかは計算)
| 物 | 今 (実測、cd557e7、橋あり) | 後 (見込み) | 内訳 |
|---|---|---|---|
| 32 KiB (open + read) | 11.3 ms | 3.5〜4.5 ms | 待つ往復 1 回 0.6〜0.9 ms (実測の 1 往復) + DATA 32 枚 2.8〜3.3 ms。STAT 2 回の 約 5 ms と往復 2 回が消える |
| 4 MiB | 813 ms (5.16 MB/s) | 0.37〜0.48 秒 (8.7〜11.3 MB/s)。重なりが効かない最悪 0.59 秒 (7.1 MB/s) | 下 |
| CD 4 MiB | 10.69 秒 | 0.45〜0.8 秒 | 4 MiB と同じ流れ + iso9660 の seek 数回 (各 1 往復 + 捨て 最大 16 枚)。isofs は n セクタを読み手へ直に渡す (iso9660.c:131) |
- 32 KiB あたり: 線 2.8 ms (1 枚 1094 B = 87.5 µs、計算)。ホストが DATA を出す 約 1.6 ms (#46 の後のノートだけ 4 MiB 254 ms から open+close を引いた値)。ゲスト 今 約 3 ms (写し 1 ms 実測 + 受け 約 2 ms、引き算で未確認) → 写し 2 回減で 1.5〜2.5 ms + WANT 8 本 約 0.24 ms (1 本 30 µs の見積もり)。
- 流れている間は 3 つが重なり、遅い 1 つで決まる: max(2.8, 1.6, 1.7〜3.2) = 2.8〜3.3 ms → 4 MiB 128 塊で 0.36〜0.42 秒 + 開始 1 ms。ホストの眠りで許可の 1 ms の余りを使い切る回が混ざる分を足して 0.37〜0.48 秒。
- **8.75 MB/s (0.479 秒) には届く見込みだが、余りは 0〜2 割**。決め手はゲストの 1 枚の費用 (未確認の 約 2 ms) が写しの削減で実際に減るか。重ならず足し算になる最悪 (1.6 + 3.0 = 4.6 ms) では届かない。
- 届かない時に残る物 (この順): (1) ホストの眠り (未決 1)、(2) DATA 1 枚 1024 → 1400 B (枚数 −27%。`XS_DATA_BYTES` 1 つと像の単位の扱い)、(3) kmemcpy の速さ (2 MiB 57〜64 ms 実測 = 約 35 MB/s)。
## 8. 更新と戻し
| 像 | 道具 | /host の読み書き・CD | 一覧・stat・rshell | 位置づけ |
|---|---|---|---|---|
| 旧 | 旧 | 動く | 動く | 今 |
| 新 | 旧 | 約 1 秒で Host is down (旧い道具は op 21〜24 を長さの検査で捨てる。再送 5 回 → resync → HELLO は通る。固まらない) | 動く (SFS CALL・通知は不変) | 更新の途中 |
| 旧 | 新 | /host は約 1 秒で Host is down (新しい道具は op 12〜20 を捨てる)。CD は動く (旧い像の BREAD は SFS CALL) | 動く | 戻しの途中 |
| 新 | 新 | 動く | 動く | 後 |
- **更新**: (1) ノートで成果物を取る (道具は旧いまま、root を新しい成果物へ) → (2) 旧い像で `sfs run hsync boot` → (3) `reboot`、`ver` → (4) ノートの道具を替える (tools/systemd/update_host_agent.sh) → (5) `sfs run hsync` → `sfs run hsync sys` → `reboot` → `ver`。(3) と (4) の間、実機は起動し rshell・`ls /host` に応える。
- **戻し**: 新しい道具のまま旧い成果物を root にして `sfs run hsync boot` → `reboot` → 道具を旧い版に → 残りの hsync。
- 救済 FD (生の SFS) はどちらの道具でも今どおり通る。PowerMac も同じ順 (G4 用の instance)。QEMU・NP21/W の受入は同じ候補の像と道具の組で回す。HostDrv・シリアルの `sfs run` は通り道が別で変わらない (シリアルは open の STAT が 2 → 1 回)。
- 確かめ (実物で): 表の「新・旧」「旧・新」の 2 行を、段 1 のホストの試験 (旧い op を捨てる) と pc98emu の受入 1 回 (新しい像 + main の道具で起動 → `ls /host` → `cat /host/<名>` が 2 秒以内に Host is down → rshell がまだ応える) で見る。
## 9. 変更・段・試験
| ファイル | 足す | 消す | 中身 |
|---|---|---|---|
| sys/net/bulk_wire.h | 30 | 88 | §2-1 |
| sys/net/link_bulk.inc | 260 | 218 | §2-2〜2-4、§5 (読み 約 170・書き 約 50・共通 約 40) |
| sys/net/bulk_rx.c・.h、bulk_tx.c・.h | 0 | 425 | 消す |
| sys/net/link.c・link_rx.inc・link.h・link_host_api.inc | 30 | 45 | op の 4 行、LINK_H_BULK の枝、peek/pop、link_drop_all から xs を捨てる |
| sys/net/nic_rx.c・nic.h | 25 | 15 | §3 |
| sys/fs/serialfs/sfs_bulk.c・serialfs.h・serialfs.c | 110 | 80 | sfs_stream_read、read・write の流れへの付け替え、sfs_open_read |
| sys/fs/vfs.h・vfs_fd.c | 10 | 0 | §4 |
| sys/dev/block/netcd.c・netcd.h | 40 | 95 | §4 |
| sys/fs/serialfs/sfs_block.c・.h、sfs_proto.h の BOPEN〜BCLOSE | 0 | 135 | 消す |
| tools/host_bulk.py・host_bulk_io.py | 225 | 544 | §6 |
| tools/host_agent.py・host_fs_meta.py | 45 | 145 | BULK_PAYLEN、_on_bulk、select の timeout、FS_META |
| 計 (製品 + 道具) | 約 775 | 約 1,790 | |

| 段 (同じ枝に積む。1〜4 は同じ候補で main へ) | 中身 | 場合を替える検査 (新しい登録は無し) | 変異 (2 本まで) |
|---|---|---|---|
| 1 ホスト (1 日) | host_bulk.py・host_bulk_io.py・host_agent.py、FS_META を消す | lan_bulk_host_ledger・lan_bulk_host_io・lan_bulk_agent。消す: lan_bulk_fs_meta | RESTART で sent を戻さない / grant を超えて出す |
| 2 ゲストの link (1 日) | bulk_wire.h・link_bulk.inc・link.*、bulk_rx/tx を消す、sfs_bulk.c を新しい口へ (動きは今と同じ: 32 KiB ごとの塊を外すだけ) | lan_bulk_wire・lan_bulk_rx (順の受け・欠け・rid 違い・pf の満杯)・lan_bulk_link (ホストの台帳と突き合わせ)・lan_bulk_vfs・ppc_bulk_vfs。消す: lan_bulk_tx・lan_bulk_probe | 順でない DATA を受ける / grant を pos_rx から数える (pf が溢れる) |
| 3 open の probe (半日) | vfs.h・vfs_fd.c・serialfs.c | lan_bulk_vfs (open + read で S_OPEN 1 本、ディレクトリは ISDIR、書きの open は今の道)、sfs_link_scope | 書きの open も open_read を通す / 名前の比べを外す |
| 4 CD (半日〜1 日) | netcd.c、sfs_block を消す、ホストの像の src | netcd_read_deadline・ppc_netcd_host・ppc_netcd | 像の入れ替わりを見ない / 像の単位をバイトにする |
| 5 写し (半日。形式に無関係、別の候補でもよい) | nic_rx.c・link.c | lan_bulk_queue・lan_nic_fg・lan_fg_limits | pop を忘れる / SFS の枠を link に残す |
| 6 文書と実機 (半日) | docs/design/net/link_wire.md・link_host_api.md、tools/host_agent.md、fs/serialfs/serialfs.md、sfs_block.md (消す)、08_build.md の更新の順、LAN_BULK_DESIGN・STAGE8 の該当節の差し替え、lan_bulk_bench | — | — |
- **追従の表**: build/sources/common.mk:7・order.mk:21・53・ownership.mk (bulk_rx.c・bulk_tx.c・sfs_block.c と消す fixture の行)、build/platform/pc98.mk:12・powermac.mk:24 (sfs_block.c)、tests/registry.toml・registry.config_sources.toml (消す 3 検査と covers)、tests/support/fixtures/lan_bulk_{rx,tx,link,vfs}_host.c・netcd_read_deadline/read.c・loop_mount/session.c・sfs_link_scope.c (stub)、tools/ci/replay/move_map.json、週次の ppc_fixture.py の差し込み (sites.py で確かめる)、kdebug の BULK_OBSERVE の点 (BP_LINK_COPY が消える、bulk_probe.c)、VfsOps を並べて初期化している試験の fixture。KAPI は変えない。
- **常駐の大きさ (見積もり。実装者が段 2・5 の前後で size を測って PR に書く)**: bss +16.7 KB (pf 16,384・名前 255・状態) −約 4.8 KB (xb 約 1.8 KB、link_rxbuf 1,520、rx_frame 1,514) = **約 +12 KB**。text は −1〜2 KB の見込み。PowerMac の root の像には bss は入らない (text の増減だけ)。
- **前後**: nic-split (S0〜S5) とは部品の中身 (sys/dev/net/*) に触らないので順は問わない。ぶつかるのは build/sources の一覧だけで、後から入る側が載せ直す。GEM の部品化も同じ (nic_gem.c は触らない。枠の数は rx_credit_bytes から読む)。N11 (割り込み) が受信の汲み上げを割り込みへ移すなら link_queue 23 枚も置き場に数えられるが、この設計は NIC だけで足りる数 (16) で決めてあるので、N11 の前でも後でも同じ。段 5 だけは nic_rx.c を触るので、N11 が同じ関数を触るなら段 5 を先に。
## 10. 実機の測り (Ra266、製品の像。測定の処理は足さない)
| 番号 | 内容 | 量と回数 | 時間 | 止める条件 | 合格の線 |
|---|---|---|---|---|---|
| R1 | `lanbench read --path /host/<名> --repeat 5 --bytes <大きさ>` を 32 KiB・256 KiB・1 MiB・4 MiB | 各 5 回、transfer_us の中央値 | 1 分以内 | result≠0 | 4 MiB ≤ 479 ms (8.75 MB/s)。32 KiB ≤ 5.0 ms |
| R2 | `lanbench read --path /cd0/LANBENCH.DAT --repeat 3 --bytes 4194304` (HDD に /etc/netcd.cfg を一時に置く) | 3 回の中央値 | 1 分以内 | result≠0 | ≤ 1.0 秒 |
| R3 | R1 の 4 MiB の間、ノートで tcpdump (製品の外) を取り、S_WANT の RESTART の本数と DATA の間隔を数える | 1 回 | 1 分 | — | RESTART 0 本。0 でなければ速さの前に原因 (溢れ・RNR) を見る |
| R4 | §8 の更新の順を 1 回 (新しい像 + 旧い道具で `cat /host/<名>` が Host is down、rshell が応える) | 1 回 | 5 分 | 固まったら止めて画面を記録 | 起動して待てる |
- R1 が線に届かない時は R3 の DATA の間隔で分ける: 間隔が 87 µs 付近で揃う = 線、まとまって 0.3 ms 以上空く = ホストの眠り (未決 1)、WANT が遅い = ゲスト (§7 の (2)(3))。
- 実機の前に同じ 4 項目を pc98emu (NP21/W、HostDrv を外した構成) と PowerMac の QEMU (7450・7455、icount なし) で通す。
## 11. 未決 (ユーザー判断)
| # | 事 | 推奨 |
|---|---|---|
| 1 | ホストが許可を使い切った後、2 ms だけ眠らずに待つ (PLAN2 の B。転送の間ノートの CPU 1 本を使い切る) | **最初の候補には入れない。** R1 が 0.479 秒に届かず、R3 で DATA が 0.3 ms 以上空いていた時だけ入れる (host_agent.py の select 1 か所、約 5 行) |
| 2 | 「旧い形の受け口は残さない」に、救済 FD 用の生の SFS の受け口 (段 8 §3、台帳 LAN-BULK-RESCUE-FD) を含めるか | **含めない。** 今回消すのは一括転送の旧い枠と CD の SFS CALL だけ。生の受け口は救済 FD を作り直して台帳の行が閉じた時に消す (含めると、更新に失敗した Ra266 を直す道が無くなる) |
