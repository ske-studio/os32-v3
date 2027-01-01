# LAN の一括転送を「開いたままの流れ + 先読み」に作り替える (確定設計)

> 状態: **受入完了・実機確認待ち (2026-12-24)** — 段 0〜4 と LAN の計測の撤去は main (aedd1d7cc)。実機 Ra266 で 4 MiB 395 ms・32 KiB 4.6 ms となり、§10 の R1 に合格 (値は [RA266](../realhw/RA266.md) の「LAN の速さ」)。CD 4 MiB は 0.404 秒 (R2 の 3 回のうち 1 回だけ)。更新の順 (R4 の前半) も実機で通った。目標に届いたので R3・R5 は行わない。段 5 の受信部分 (写しの回数は §3) と段 7 の写しは実装済み。int-0101p の `lanbench read` (2027-01-01) は、Ra266 が平均 11.52 MB/s、PowerMac G4 が 1000 Mbps で 24.1〜25.7 MB/s。実機で残るのは R4 の戻しの順。
> 出所: lan-stream-design/DESIGN.final.md、fable 起草、Opus・sol のレビュー、PM の採否 (2026-12-23 確定)

読んだ木: ~/wt/os32-v3/lan-read (290d4928c、#46 入り)。ビルド・検査・実機は動かしていない。値は「実測」(lan-8d-diag/MEASURED.md) と「見込み」(計算) を分ける。docs/archive は読んでいない。
前提: 前景 1 本・協調切替、流れは同時に 1 本、相手は 1 台、番号は一周しない。版の交渉・旧い受け口・裏の仕事・測定の処理は入れない (U113・U103、POLICY_DEV §10)。
手本: TFTP の窓 (RFC 7440: 窓の分を続けて出し、欠けたら受けた所まで戻す)、NBD・9P の fid (開いたまま位置で読む)、FreeBSD sys/fs/nfsclient/nfs_clbio.c:475-504 (順読みの時だけ先に頼む)、RFC 6298 §5.5 (再送の間隔を倍に)。
## 0. 結論
- 枠は 4 種 (S_OPEN・S_OPENED・S_DATA・S_WANT)。**流れはセッションに 1 本、開いたまま、位置と許可 (grant) で流す。** 流れの番号 (rid) が替わるのは S_OPEN だけ (seek も S_OPEN)。
- 待つ往復: 32 KiB の open+read 9 → 1、4 MiB 390 → 1、CD 1 MiB 3072 → 1 (+ seek の回数)。
- 製品とホストの道具で **足す 約 875 行・消す 約 1,880 行** (試験は別: 足す 約 550・消す 約 900)。段は 0〜6 と候補 1。未決なし。
## 1. 作り替える前の形
設計時の値。今の写しは §3、受信の枠と余裕は [nic.md](../../design/net/nic.md) の「受信の余裕」「受信の振り分け」。

| 物 | 場所 | 中身 |
|---|---|---|
| open の STAT 2 回 | sys/fs/vfs_fd.c vfs_open_probe (vfs_path_kind → sys/fs/vfs.c vfs_path_kind)、同関数 (get_file_size)。どちらも sys/fs/serialfs/serialfs.c sfs_stat_raw | 1 回 = SFS CALL (sys/fs/serialfs/sfs_link_io.c sfs_link_poll)。待つ往復 3、枠 約 11 |
| 32 KiB の読み | sys/fs/serialfs/sfs_bulk.c bulk_call、sys/net/link_bulk.inc xb_ack・link_bulk_one | OPEN→OPENED、DATA 32 枚 + ACK 16 本 (sys/net/bulk_rx.c bulk_rx_data)、CLOSE→CLOSED、RELEASE→RELACK。待つ往復 3 |
| CD の 1 KiB | sys/dev/block/netcd.c netcd_read、sys/fs/serialfs/sfs_block.c sfs_bread | 1 KiB ごとに SFS CALL の BREAD。実測 2.61 ms/KiB。media_check は普段 0 往復 (sys/dev/block/netcd.c netcd_check) |
| 写し | 共通: sys/net/nic_rx.c net_rx_demux_budget・take_slot、sys/net/link_bulk.inc link_bulk_rx の 4 回。82557 は RFD から 1 バイトずつ (sys/dev/net/e82557/e82557.c recv_frame)。GEM は DMA→packet (sys/dev/net/gem/nic_gem.c poll) がその前に 1 回 | 82557 4 回・GEM 5 回。読み手への 1 回は実測 0.9〜1.0 ms/32 KiB、ほかは未確認 |
| 受信の枠 | 82557 RFD 23 (sys/dev/net/e82557/e82557_regs.h E82557_RFD_COUNT)、GEM 輪 124 + packet 23 (sys/dev/net/gem/gem.h GEM_RX_PUBLISHED、sys/dev/net/gem/nic_gem.c GEM_RX_SLOTS)、LGY-98 輪 + rxq 23 (sys/dev/net/ne2000/ne2000.c NE2K_RXQ_SLOTS)、link_queue 23 (sys/net/nic_rx.c LINK_SLOTS、前景の demux だけが詰める) | 前景が LAN を見ない間に確実に受かるのは 82557 で 23 枚 |
| 状態の持ち主 | ゲスト: `xb` (sys/net/link_bulk.inc xb、32 KiB の間だけ) と link の要求の枠。VFS の FD は path・offset・size だけ (sys/fs/vfs_fd.c vfs_open_internal、FS へ close は行かない)。vfs_read は open を通らず read_file へ (sys/fs/vfs.c vfs_read)。ホスト: BulkLedger (tools/host_bulk.py の旧台帳) が rid ごとに fd、無進捗 5 秒で失敗 | |
## 2. 新しい形
S_OPEN の起点 (XS_ORG、4 GiB 超の位置) は後から足した物で、下の表には無い。今の形は [link_wire](../../design/net/link_wire.md) を見る。

### 2-1 枠 (20 B の link ヘッダの後。旧 12〜20 は欠番 = 新旧の組は互いに長さの検査で捨てる)
| op | 向き | hdr.flags | hdr.seq | hdr.ack | 本文 |
|---|---|---|---|---|---|
| 21 S_OPEN | ゲスト→ホスト | 0 | 始める位置 | 読み: 最初の grant / 書き: 0 | kind u8 @0、oflags u8 @1 (bit0 TRUNC)、名前 @2 (1〜255 B) |
| 22 S_OPENED | ホスト→ゲスト | 0 | 0 | 書き: grant | status i32 @0、size_lo @4、size_hi @8、mtime_ns_lo @12、mtime_ns_hi @16 (20 B 固定)。途中の失敗 (STALE・IO・NOSPC) も同じ枠 |
| 23 S_DATA | 読み: ホスト→ゲスト / 書き: ゲスト→ホスト | 書きだけ bit0 PUSH (今の write の最後) | この枠の位置 | 0 | 0〜1024 B |
| 24 S_WANT | 読み: ゲスト→ホスト / 書き: ホスト→ゲスト | bit0 RESTART (ack から出し直せ) | 0 | 次に欲しい位置 | grant u32 @0 (位置の絶対値、排他) |
- hdr.rid = 流れの番号 (≠0、S_OPEN のたびに +1)。kind: 1 = ファイルを読む、2 = 像を読む (名前は別名)、3 = ファイルに書く (無ければ作る。今と同じ)。
- **単位**: size は常にバイト。位置 (seq・ack・grant) はファイルがバイト、像が 512 B のセクタ (DATA 1 枚 = 2 セクタ、像の size は 512 の倍数)。
- **終わり**: end = OPENED の size (像は size>>9)。0 B のファイル・始める位置 ≥ end は S_OPENED だけで終わり (DATA なし)。1024 の倍数でも短い DATA は来ない。1024 未満の DATA が end の手前で来た時だけ (開いた後に縮んだ)、end = seq + 長さ。 読んでいる途中の縮みと、その短い DATA の欠けが重なった時は HOSTDOWN になり、次の操作から戻る (手当てはしない)。
```c
/* sys/net/bulk_wire.h (全部書き直し、約 30 行) */
enum { LINK_OP_S_OPEN = 21, LINK_OP_S_OPENED, LINK_OP_S_DATA, LINK_OP_S_WANT };
enum { XS_FILE_R = 1, XS_IMAGE_R, XS_FILE_W };
enum { XS_TRUNC = 1 /* S_OPEN oflags */, XS_F_RESTART = 1 /* S_WANT */, XS_F_PUSH = 1 /* S_DATA to host */ };
#define XS_DATA_BYTES 1024u
#define XS_PF_FRAMES 16u
#define XS_PF_BYTES (XS_PF_FRAMES * XS_DATA_BYTES)
struct xs_opened { u8 status[4], size_lo[4], size_hi[4], mtime_lo[4], mtime_hi[4]; } __attribute__((packed));
```
### 2-2 ゲストの口と状態 (sys/net/link.h・link_bulk.inc。link の要求の枠は使わない)
```c
struct link_xs_req { u8 kind, oflags, reopen; u16 name_len; const char *name;
                     u32 pos; u8 *buf; u32 size; };   /* reopen=1: 当たっていても必ず S_OPEN */
struct link_xs_info { u32 size_lo, size_hi, mtime_lo, mtime_hi; u8 opened; }; /* opened: この呼び出しで S_OPENED を受けた */
i32 link_xs_begin(const struct link_xs_req *q);          /* 0 / AGAIN (link が UP でない) / INVAL。待たない */
i32 link_xs_poll(u32 *done, struct link_xs_info *info);  /* AGAIN / 0 (done < size は終わり) / 負 */
void link_xs_end(void);                                  /* buf を外す。流れは開いたまま */
void link_xs_drop(void);                                 /* 流れを捨てる (枠は出さない) */
u32 link_xs_session(void);                               /* link_drop_all のたびに +1 */
static struct link_xs {
    u8 state;            /* XS_IDLE / XS_OPENING / XS_RUN */
    u8 kind, oflags, shift, ra;   /* shift: 0 = バイト、9 = セクタ。ra: 先読みの枚数 (4 か 16) */
    u8 tries, hole_sent, reopened; u16 name_len;
    u32 rid, pos_app, pos_rx, grant, end;  /* 読み: 読み手の次 / 順に受けた次。書き: 送る次 / 確認済み */
    u32 size_lo, size_hi, mtime_lo, mtime_hi; i32 status;
    u32 due_us, rto_us;
    u8 *buf; u32 want, done;      /* 付いている読み手・書き手 (buf=0: 居ない) */
    u32 pf_head, pf_len;          /* 読みだけ。pf は [pos_app, pos_rx) のバイト */
    char name[255];
    u8 pf[XS_PF_BYTES];
} xs;
```
- **不変条件 (読み)**: `pos_rx − pos_app == pf_len >> shift`、`grant ≤ pos_app + (XS_PF_BYTES >> shift)`、読み手が付く時は pf を先に buf へ移す (だから読み手が待つ間は pf が空で、DATA は buf へ直に入る)。
- **begin は毎回** tries=0、rto_us=30 ms、hole_sent=0、reopened=0、done=0 にする。**grant と hole_sent は NIC が枠を受けた後に進める** (断られたら次の巡で同じ枠)。
### 2-3 許可と WANT (式 1 つ、出す条件 3 つ)
```c
static u32 xs_window(void)   /* 前景が見ない間に NIC が持てる DATA の枚数。0〜16 */
{   u32 bytes = net_rx_credit_bytes();                       /* 既にある口。今の空き */
    u32 frames = net_rx_fixed_frames() ? bytes / ETH_FRAME_MAX        /* 82557・GEM: 枠の数そのもの */
                                       : (bytes / LINK_PAGE_BYTES > LINK_CREDIT_MARGIN ?
                                          (bytes / LINK_PAGE_BYTES - LINK_CREDIT_MARGIN) / 5 : 0); /* LGY-98: 1 枚 5 ページ */
    return frames < XS_PF_FRAMES ? frames : XS_PF_FRAMES; }
/* U = XS_DATA_BYTES >> shift (1 枚の位置の幅)。left = 付いている読み手の残り (居なければ 0、位置の単位) */
/* limit = min(end, pos_app + min(XS_PF_BYTES >> shift, left + ra * U), pos_rx + xs_window() * U);  grant = max(grant, limit) */
```
- `net_rx_fixed_frames()` は nic.h に足す 1 行の問い (NetNicOps に `u8 fixed_frames` の欄、82557・GEM が 1)。欄を足さずに LGY-98 も最大の枠で割ると、LGY-98 で一度に飛ばせる DATA が 約 9 → 2 枚に減って遅くなるので採らない (PM 決定)。
- **ra**: S_OPEN の直後は像 4・ファイル 16。同じ流れの続きを読んだ begin で 16 にする (iso9660 が目録とファイルを行き来する時の捨てを減らす。nfs_clbio の seqcount と同じ考え)。
- **S_WANT を出す条件** (link の 1 巡に 1 本): (a) limit − grant ≥ 4 枚分、(b) limit == end かつ grant < end、(c) 読み手が待っていて grant == pos_rx かつ limit > grant。
- **先読みの止まり方**: read が帰ると left=0 で limit が止まり、ホストは grant で止まる。飛んでいる・これから出る DATA は最大 16 枚で、全部 pf に収まる。**再開**: 次の read が pf から取り、条件 (a)〜(c) で WANT が出る。
- **溜まる量の上限**: 82557 は RFD 23 のうち先読み 16、余り 7 = 通知の窓 4 + 放送など 3。再送の写しで溢れても、ホストの出し直しで直る。GEM は輪 124 の内。SFS CALL の DATA の credit (sys/net/link.c link_credit_pages) は先読みの分を取り置かない。重なって落ちた分は再送で直す (手当ては足さない)。
### 2-4 状態の表
**読み (ゲスト)**
| # | 状態 | 出来事 | 動き | 次 |
|---|---|---|---|---|
| R1 | どれでも | begin: IDLE / kind・名前が違う / reopen / pos が [pos_app, pos_rx] の外 (seek) | pf を捨て rid+1、S_OPEN (seq=pos、ack=§2-3 の limit) | OPENING |
| R2 | RUN | begin: 同じ流れで pos が [pos_app, pos_rx] の中 | pf を pos まで捨て、残りを buf へ。ra=16 | RUN |
| R3 | OPENING | S_OPENED rid 一致・status 0 | size・mtime・end を控える | RUN |
| R4 | OPENING・RUN | S_OPENED rid 一致・status<0 | STALE で読み手が居て reopened=0 なら、pos_app から R1 (reopened=1、done と buf はそのまま)。ほかは status を poll に返す | OPENING / IDLE |
| R5 | RUN | S_DATA rid 一致・seq==pos_rx | 読み手の残りへ直に、余りと読み手なしは pf へ。pos_rx を進める。tries=0、rto_us=30 ms、hole_sent=0 | RUN |
| R6 | RUN | S_DATA rid 一致・seq>pos_rx | hole_sent=0 の時だけ S_WANT\|RESTART (ack=pos_rx、grant=limit) | RUN |
| R7 | どれでも | rid 違いの枠、seq<pos_rx の DATA、OPENING 中の DATA、RUN 中の status 0 の S_OPENED | 捨てる | 同じ |
| R8 | RUN | §2-3 の条件 (a)〜(c) | S_WANT (ack=pos_rx、grant=limit) | RUN |
| R9 | OPENING・RUN、読み手が待つ時だけ | rto_us の間 R3・R5 が無い | OPENING は同じ S_OPEN (同じ rid)、RUN は S_WANT\|RESTART (今の limit)。tries+1、rto_us を倍。5 回 (計 930 ms) で HOSTDOWN を返し link_resync() | 同じ / IDLE |
| R10 | どれでも | link_drop_all (セッションの交代) / link_xs_drop | 捨てる。待っている読み手の poll は HOSTDOWN | IDLE |
| R11 | RUN | done==want、または pos_app==end で pf が空 | poll が 0 | RUN |
**書き (ゲスト。pos_app = 送る次、pos_rx = ホストが書き終えた所、wend = 今の write の終わり)**
| # | 状態 | 出来事 | 動き | 次 |
|---|---|---|---|---|
| W1 | どれでも | begin: 「RUN・kind 3・同じ名前・TRUNC なし・pos==pos_rx」のどれかが外れる | rid+1、S_OPEN (kind 3、oflags、seq=pos) | OPENING |
| W2 | RUN | begin: 上の 5 つが全部合う | 枠なしで付く | RUN |
| W3 | OPENING | S_OPENED rid 一致・status 0 | grant = hdr.ack | RUN |
| W4 | RUN | pos_app < min(grant, wend) | 1 巡に 1 枚 S_DATA (最後の枠に PUSH)。NIC が受けたら pos_app を進める | RUN |
| W5 | RUN | S_WANT rid 一致 | ack < pos_rx は捨てる。ほかは pos_rx=ack、grant=max。進んだら tries=0・rto_us=30 ms。RESTART なら pos_app=ack | RUN |
| W6 | OPENING・RUN | rto_us の間 W3・W5 の進みが無い | OPENING は同じ S_OPEN、RUN は pos_app=pos_rx (確認済みから送り直す)。tries+1、倍。5 回で HOSTDOWN + link_resync() | 同じ / IDLE |
| W7 | OPENING・RUN | S_OPENED rid 一致・status<0 | STALE で reopened=0 なら pos_rx から TRUNC を落として W1 (reopened=1)。ほかは status を返す | OPENING / IDLE |
| W8 | RUN | pos_rx==wend (0 バイトは W3 の時点) | poll が 0 | RUN |
| W9 | どれでも | rid 違いの枠、link_drop_all、link_xs_drop | R7・R10 と同じ | 同じ / IDLE |
**ホスト (セッションに 1 つ: cur = 今の rid、控え = その S_OPENED と始めの位置、src = 開いている物か無し)**
| # | 出来事 | 動き |
|---|---|---|
| H0 | rid < cur の枠 | 全部捨てる |
| H1 | S_OPEN rid > cur | 前の src を閉じる。stat で種別と size を見て (ディレクトリ ISDIR、普通のファイルでない物 IO、無い NOTFOUND、今の STAT と同じ値)、普通のファイルだけ開く。書きは TRUNC をここで 1 回。目録の `new` はここで 1 回作る。cur=rid、答えと始めの位置を控えて S_OPENED。読み: sent=seq、grant=hdr.ack。書き: wpos=seq |
| H2 | S_OPEN rid == cur | 開き直さず控えの S_OPENED を返す。読みは sent=控えの始め |
| H3 | 読みの S_WANT rid == cur・src あり | grant=max(grant, 本文)。RESTART なら sent=ack |
| H4 | 輪の 1 周 (読み) | len=min(1024, end−sent)。len>0 かつ sent+len ≤ grant の間、最大 8 枚出す。sent は出す試みで進める (落ちは R6・R9 が直す)。pread が短ければ読めた分を 1 枚出して end=そこ |
| H5 | S_WANT・S_DATA rid == cur・src 無し (5 秒で閉じた・失敗で終わった) | 控えの終わりの状態 (STALE か失敗の status) の S_OPENED を返す |
| H6 | 書きの S_DATA rid == cur・seq == wpos | pwrite し終えたら wpos を進める。4 枚ごと・PUSH で S_WANT (ack=wpos、grant=wpos+16 枚分)。失敗は src を閉じ、status を控えて S_OPENED |
| H7 | 書きの S_DATA seq ≠ wpos | seq > wpos: 欠け 1 つに 1 回だけ S_WANT\|RESTART (ack=wpos)。seq < wpos (重なり、PUSH を含む): 今の S_WANT (ack=wpos) |
| H8 | 5 秒 枠を受けも出しもしない | src を閉じる。cur と「STALE」を控える |
| H9 | link のセッションが替わった | cur=0、src を閉じる |
**枠が欠けた・重なった・遅れた時に当たる行** (遅れ = 新しい rid の後に古い rid の枠が着く。同じ線の上で順は入れ替わらない)
| 枠 | 欠けた | 重なった | 遅れた |
|---|---|---|---|
| S_OPEN | R9・W6 → H2 か H1 | H2 (副作用なし) → 答えは R7・W9、出し直しの DATA は R7 | H0 |
| S_OPENED (成功) | DATA は R7、R9・W6 → H2 | R7・W9 | R7・W9 |
| S_OPENED (失敗) | R9・W6 の出し直し → H5 | 2 つ目は IDLE で R7・W9 | R7・W9 |
| S_DATA (読み) | 後ろが着けば R6 → H3、着かなければ R9 → H3 | R7 | R7 |
| S_WANT (読み、RESTART も) | 次の R8 が同じ事を運ぶ。最後の 1 本なら R9 | H3 (max なので同じ。RESTART は出し直し → R7) | H0 |
| S_DATA (書き) | 後ろが着けば H7 → W5、最後なら W6 → H7 | H7 の今の ack → W5 (変化なし) | H0 |
| S_WANT (書き、RESTART も) | 次の S_WANT が累積で運ぶ。最後なら W6 → H7 → W5 | W5 (同じ ack は変化なし。RESTART は送り直し → H7) | W9 |
### 2-5 流れ
| 場面 | 枠 | 待つ往復 |
|---|---|---|
| 32 KiB を開いて読む | S_OPEN → S_OPENED + DATA 16 枚、WANT 4 本の間に DATA 16 枚 | 1 |
| seek | S_OPEN (R1)。古い位置の DATA は rid 違いで捨てる | 1 |
| ファイルが変わった | 流れの間は開いた時の fd の中身。open・vfs_read・seek・5 秒の後は path で開き直す (今と同じ見え方) | 1 |
| ゲストが自分で変えた (unlink・rename・mkdir・rmdir) | 成功・失敗を問わず serialfs のその口の入口で link_xs_drop。sfs の scope の切替・停止 (sfs_persistent_scope_begin_owned・_end_owned・sfs_persistent_stale) でも同じ。書きは捨てず、§2-4 の W1・W2 が「開き直すか続けるか」を決める (0 B の write_stream は何もしない) | 0 |
## 3. 置き場と写し
- **置き場は pf 1 つ (常駐 16 KiB)**。NIC と link_queue は通り道 (通知を後ろで待たせない)。**写し** (読み手が待つ時): 両機種とも 4 → 2 回 (装置 → link の列の末尾 → 読み手。link は列の先頭を借りて読む)。先読み分は +1 回 (次の read の時)。
```c
/* sys/net/nic_rx.c — demux は link_queue の末尾へ直に受ける */
if (ops->rx(link_queue.frames[tail], RX_FRAME_BYTES, &len)) break;
/* nic_rx.h (sys/net の中だけ)。呼んでよいのは link_dispatch_fg (progress_fg の ticking の中) だけ。
 * ticking の間は reset・unbind が遅らされる (sys/net/nic.c net_rx_defer_reset・net_unbind) ので、done まで枠は動かない */
const u8 *net_rx_link_head(u32 *len);   /* 無ければ 0 */
void net_rx_link_done(void);
```
## 4. CD・open・メタ情報
```c
/* sys/fs/serialfs/serialfs.h (sfs_bulk.c)。待ち方は今の bulk_call と同じ (progress_fg + idle_wait_step) */
int sfs_stream_read(u8 kind, const char *name, u16 name_len, u32 pos, void *buf, u32 size,
                    int reopen, struct link_xs_info *info);   /* 読めたバイト / 負 */
/* sys/dev/block/netcd.c */
static int netcd_adopt(Device *dev, const struct link_xs_info *i); /* size・mtime_ns が前と違えば media_gen++ して 1。total_sects を入れる。size が 512 の倍数でない・2 TiB 以上は IO */
int netcd_read(Device *dev, u32 lba, int count, void *buf)
{   /* 引数の検査と lba・count の範囲 (dev->total_sects) は今のまま。未識別なら先に netcd_media_check */
    int n = sfs_stream_read(XS_IMAGE_R, ctx->alias, ctx->alias_len, lba, buf, (u32)count << 9, ctx->recheck, &info);
    if (n < 0) return n;
    if (info.opened) { ctx->recheck = 0; ctx->session = link_xs_session();
                       if (netcd_adopt(dev, &info)) return OS32_ERR_STALE; }   /* 中身を使う前に比べる */
    if ((u32)n != (u32)count << 9) return OS32_ERR_IO;                         /* 全量が取れた時だけ 0 */
    ctx->media.last_use = now; return 0; }
```
- **netcd_media_check**: 往復するのは「未識別・`link_xs_session()` が控えと違う・30 秒使っていない・recheck」の時だけ (reopen=1、size 0 の読み → netcd_adopt)。ほかは控えの media_gen を返す (isofs は 1 回の読みで何度も呼ぶ: sys/fs/isofs/iso9660.c iso_dev_read・iso_read_extent)。/host に流れを取られた後の CD の読みは R1 の S_OPENED で比べる。
- **open の STAT 2 回 → 0 回 (LAN)・1 回 (シリアル)**。持たない FS (ext2・iso9660・fat・ramfs・hostdrv) は 1 行も通らない。
```c
/* sys/fs/vfs.h VfsOps の末尾 */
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
- sfs_read_file (vfs_read・exec の読み) は reopen=1、sfs_read_stream (FD の読み) は 0。書きの open・O_CREAT・O_TRUNC は今の道 (STAT 2 回)。
- 像は開いた fd の中身を読み続ける (pread ごとの照合はしない)。stat・readdir・mkdir ほか・HELLO は SFS CALL のまま。
- 目録の `new` は open で job が出来る (今は最初の read)。`new` を開くのは hsync だけで、開けば必ず読むので見え方は同じ。作る間 (最大 500 ms) の S_OPEN の出し直し (30・60・120・240 ms) は H2 に当たり、job は 1 つ。
## 5. 書き
- 同じ 4 種の向きを逆にして載せる (§2-4 の W・H6・H7)。別に持つと bulk_tx.c 213 行と CLOSE・ACK の枠が残る。write が帰るのは pos_rx が終わりに届いた時 (= ホストが pwrite し終えた時、今と同じ)。0 バイトの write_stream は何もしない (今と同じ)、0 バイトの write_file (TRUNC) は S_OPEN と S_OPENED だけ。
- 書き・読み書き両用・作成の open は get_file_size (STAT) を通り、そこで流れを捨てる。控えた大きさと次の読みの中身を同じ時点に揃えるため。
- 続きの write が当たるのは W2 の 5 つが全部合う時だけ。保存し直し (TRUNC)・位置の違う write・読みの流れの後は必ず S_OPEN で、path から開き直す (rename の後の旧い fd に書かない: rename は §2-5 で流れを捨てる)。
## 6. ホストの道具
```python
# tools/host_bulk.py (441 → 約 190 行)。セッションに 1 つ
class StreamLedger:
    cur: int; reply: bytes; start: int      # H1 の控え。src を閉じた後は reply を STALE か失敗の status に替える
    kind: int; unit: int; src: object       # fd / bytes (目録の仮想ファイル) / 像の fd。None = 無し
    end: int; sent: int; grant: int; wpos: int; hole: bool; last: float   # last: 枠を受けた・出した時刻 (H8)
    def receive(self, op, flags, rid, seq, ack, body): ...   # H0〜H3・H5〜H7
    def poll(self, budget=8): ...                            # H4・H8
    def busy(self): ...                                      # 読みで出せる枠が残っている
```
- **眠りを減らす**: `busy()` の間 serve の select は timeout 0。許可が尽きたら今どおり眠る。pread・pwrite・`new` の作成は輪の中で同期に (別スレッド・Future・pipe を消す。`new` を作る最大 500 ms の間、操作口は待つ)。
- tools/host_image.py は「別名 → 像の fd と (size, mtime_ns)」を返す口だけにし、BOPEN・BREAD・BCLOSE の dispatch とセッションごとの台帳を消す。host_sfs_link.py の像の渡しも消す。
| SFS の op | link の SFS CALL (新しい像) | 生の受け口 (救済 FD、台帳 LAN-BULK-RESCUE-FD) |
|---|---|---|
| HELLO・BYE・STAT・LIST・READ・WRITE・MKDIR・RMDIR・UNLINK・RENAME・UNLINK_TARGET・SAME_FILE (0x10〜0x19 ほか) | 残す (READ・WRITE は新しい像は使わない) | 残す (救済の hsync が使う) |
| BOPEN・BREAD・BCLOSE (0x30〜0x32) | 消す | 消す (救済の手順は `sfs lan on` → `sfs run hsync` で、CD を使わない) |
## 7. 速さの見込み (Ra266、100 Mbps。実測と書いた物のほかは計算。物差しは段 0 の後の transfer_us)
設計時の値。「今」は作り替える前。実機の結果は冒頭と [RA266](../realhw/RA266.md) の「LAN の速さ」。

| 物 | 今 (実測、cd557e7、橋あり、今の物差し) | 後 (見込み) |
|---|---|---|
| 32 KiB (open + read) | 11.3 ms | 3.5〜4.5 ms (待つ往復 1 回 0.6〜0.9 ms + DATA 32 枚 2.9〜3.6 ms) |
| 4 MiB | 813 ms (5.16 MB/s) | 0.38〜0.50 秒 (8.4〜11.0 MB/s)。重ならない最悪 0.6〜0.7 秒 |
| CD 4 MiB | 10.69 秒 | 0.5〜1.0 秒 (seek ごとに 1 往復 + 捨て 最大 4 枚) |
- 32 KiB あたり: 線 2.8 ms (1 枚 1094 B = 87.5 µs) + WANT 8 本の線 約 0.05 ms。ホスト 約 2.0 ms (橋なしのノートだけ 4 MiB 254 ms ÷ 128、実測。open・close の分は分けて測っていないので引かない)。ゲスト 今 約 3 ms (写し 1 ms 実測 + 受け 約 2 ms、引き算で未確認) → 写し 2 回減で 1.5〜2.5 ms (仮定) + WANT 8 本 約 0.24 ms (仮定)。
- 重なれば遅い 1 つで決まり 2.9〜3.3 ms → 4 MiB 0.37〜0.42 秒。ホストは 8 枚ずつ出し WANT は 4 枚ごとなので、許可が切れて select で眠る回が混ざる (1 回 0.3〜0.7 ms、実測の起床)。その分を足して 0.38〜0.50 秒。
- **8.75 MB/s (0.479 秒) は条件付き**: ゲストの 1 枚の費用が写しの削減で減る事と、ホストが許可切れで眠らない事。足し算になる最悪 (2.0 + 3.0 + 0.3 = 5.3 ms) では届かない。
- 届かない時に残る物 (この順、どれも量と時間で前後を比べて決める): (1) 82557 の RFD からの写しを `kmemcpy` に (段 7、実装済み)、(2) ホストが許可切れの後 2 ms 眠らずに待つ (ノートの CPU 1 本を使う。入れる前にユーザーに聞く)、(3) DATA 1 枚 1024 → 1400 B。
## 8. 更新と戻し
| 像 | 道具 | /host の読み書き | CD | 一覧・stat・rshell | 位置づけ |
|---|---|---|---|---|---|
| 旧 | 旧 | 動く | 動く | 動く | 今 |
| 新 | 旧 | 約 1 秒で Host is down (旧い道具は op 21〜24 を捨てる: tools/host_agent.py HostAgent._paylen_ok。5 回 → resync → HELLO は通る) | 同じく動かない | 動く | 更新の途中 |
| 旧 | 新 | 約 1 秒で Host is down (新しい道具は op 12〜20 を捨てる) | 動かない (BOPEN を消すので INVAL) | 動く | 戻しの途中 |
| 新 | 新 | 動く | 動く | 動く | 後 |
- **更新**: (1) ノートで成果物を取る (道具は旧いまま、root を新しい成果物へ) → (2) 旧い像で `sfs run hsync boot` → (3) `reboot`、`ver` → (4) ノートの道具を替える (tools/systemd/update_host_agent.sh) → (5) `sfs run hsync` → `sfs run hsync sys` → `reboot` → `ver`。
- **戻し**: 新しい道具のまま旧い成果物を root にして `sfs run hsync boot` → `reboot` → 道具を旧い版に → 残りの hsync。
- QEMU・NP21/W の受入は同じ候補の像と道具の組で回す。救済 FD (生の SFS) はどちらの道具でも通る (§6 の表)。HostDrv・シリアルの `sfs run` は通り道が別 (シリアルは open の STAT が 2 → 1 回)。PowerMac も同じ順。
- **確かめ (段 8 の受入に足す。pc98emu、HostDrv を外した構成)**: (ア) 新しい像 + main の道具: 起動 → `ls /host` が通る → `cat /host/<名>` が 2 秒以内に Host is down → rshell が応える。(イ) 旧い像 (main) + 新しい道具: 同じ 3 点。(ウ) 新しい像 + 新しい道具で、旧い成果物を root にした `sfs run hsync boot` が通り、再起動して `ver` が旧い Commit。実機は §10 の R4。
## 9. 変更・段・試験
| ファイル | 足す | 消す |
|---|---|---|
| sys/net/bulk_wire.h | 30 | 88 |
| sys/net/link_bulk.inc (読み 約 190・書き 約 60・共通 約 40) | 290 | 218 |
| sys/net/bulk_rx.c・.h、bulk_tx.c・.h | 0 | 425 |
| sys/net/link.c・link_rx.inc・link.h・link_host_api.inc | 35 | 45 |
| sys/net/nic_rx.c・nic_rx.h・nic.h、nic_e82557.c・nic_gem.c (fixed_frames の 1 語) | 30 | 15 |
| sys/fs/serialfs/sfs_bulk.c・serialfs.h・serialfs.c・serialfs_persistent.c | 125 | 80 |
| sys/fs/vfs.h・vfs_fd.c | 10 | 0 |
| sys/dev/block/netcd.c・netcd.h | 55 | 95 |
| sys/fs/serialfs/sfs_block.c・.h、sfs_proto.h の BOPEN〜BCLOSE | 0 | 135 |
| tools/host_bulk.py・host_bulk_io.py | 245 | 544 |
| tools/host_agent.py・host_fs_meta.py・host_image.py・host_sfs_link.py | 55 | 235 |
| userland/diag/lanbench.c | 25 | 10 |
| 計 | 約 900 (うち lanbench を除く製品と道具 約 875) | 約 1,890 |
| 段 (0 は単独で先に main。1〜4 は同じ枝に積み同じ候補) | 中身 | 場合を替える検査 (新しい登録は無し) | 変異 (2 本まで) |
|---|---|---|---|
| 0 物差し (半日) | lanbench の read: `--bytes` の全量を 1 つの置き場に 32 KiB ずつ読み切ってから照合する。transfer_us = open から読み終わりまで。置き場が取れなければ result=LB_ALLOC で止める (分けて読む道は残さない)。入れた後、今の形を Ra266 で 1 回取り直す (§10 R0) | lan_bulk_bench | 照合を読みの輪の中に戻す / 置き場の失敗を成功にする |
| 1 ホスト (1 日) | host_bulk.py・host_bulk_io.py・host_agent.py、FS_META を消す。後に製品の外で 1 回、ノートだけの「許可 16 枚・4 枚ごと」の 4 MiB を hostonly の形で測る | lan_bulk_host_ledger (H0〜H9 と欠け・重なり・遅れの表のホストの列)・lan_bulk_host_io・lan_bulk_agent | H2 で開き直す (TRUNC が 2 回) / grant を超えて出す |
| 2 ゲストの link (1 日) | bulk_wire.h・link_bulk.inc・link.*、bulk_rx/tx を消す、sfs_bulk.c を新しい口へ、link_xs_drop の呼び手 | lan_bulk_wire・lan_bulk_rx (R1〜R11)・lan_bulk_link (W1〜W9 とホストの台帳との突き合わせ)・lan_bulk_vfs・ppc_bulk_vfs | 順でない DATA を受ける / grant を pos_rx から数える (pf が溢れる) |
| 3 open の probe (半日) | vfs.h・vfs_fd.c・serialfs.c | lan_bulk_vfs (open + read で S_OPEN 1 本、ディレクトリは ISDIR、書きの open は今の道、vfs_read は reopen)、sfs_link_scope (scope の切替で流れを捨てる) | 書きの open も open_read を通す / sfs_read_file の reopen を外す |
| 4 CD (1 日) | netcd.c、sfs_block・B* を消す、host_image.py | netcd_read_deadline・ppc_netcd_host・ppc_netcd (media_check が普段 0 往復、/host と交互、CD → HDD の続けての読み) | 像の入れ替わりを見ない / media_check が毎回開き直す |
| 5 写し (半日。形式に無関係、別の候補でもよい) | nic_rx.c・link.c | lan_bulk_queue・lan_nic_fg・lan_fg_limits | done を忘れる |
| 6 文書と実機 (半日) | docs/design/net/link_wire.md・link_host_api.md、tools/host_agent.md、fs/serialfs/serialfs.md、sfs_block.md (消す)、08_build.md、LAN_BULK_DESIGN・STAGE8 の該当節 | — | — |
| 7 (実装済み) | sys/dev/net/e82557/e82557.c recv_frame の 1 バイトずつの写しを kmemcpy に | lan_nic_fg | 長さを 1 短く写す |
| 消す検査 | 今の場合 | 移す先 |
|---|---|---|
| lan_bulk_tx | 書きの再送・窓・失敗の位置・TRUNC | lan_bulk_link (W4〜W7: DATA の欠け・最後の PUSH の欠け・WANT の欠けと重なり・失敗の S_OPENED・STALE の開き直しで TRUNC が落ちる)、lan_bulk_host_ledger (H6・H7・TRUNC 1 回) |
| lan_bulk_probe | PROBE への答え | 無し (PROBE が無い)。「最後の WANT が欠けた」は lan_bulk_rx の R9 |
| lan_bulk_fs_meta | FS_META の stat・list・rename ほか | 無し (つないでいない口)。メタは SFS CALL の今の検査 (lan_raw_sfs_agent・sfs_link_scope) が見ている。目録の `new`・status・data は lan_bulk_agent (S_OPEN の出し直しで job が 1 つ) |
| (全検査に足す場合) | — | 欠けた S_OPENED、古い rid の S_OPEN・WANT、端数の終わり (0 B・1024 の倍数・17 KiB・pos≥end)、5 秒の後の WANT、縮んだファイル |
- **追従の表**: build/sources/common.mk C_COMMON_LINK・build/sources/order.mk C_ORDER_LEGACY・C_ORDER_TAIL・ownership.mk (bulk_rx.c・bulk_tx.c・sfs_block.c と消す fixture)、build/platform/pc98.mk C_PLATFORM・build/platform/powermac.mk C_PLATFORM_USERSHELL、link を組まない構成 (SfsBulkOps が 0 の時 sfs_open_read はシリアルの枝)、tests/registry.toml・registry.config_sources.toml (消す 3 検査と covers)、tests/support/fixtures/lan_bulk_*_host.c・netcd_read_deadline/read.c・loop_mount/session.c・sfs_link_scope.c、tools/ci/replay/move_map.json、週次の ppc_fixture.py の差し込み (sites.py で確かめる)、kdebug の BULK_OBSERVE の点 (bulk_probe.c)、VfsOps を並べて初期化している fixture。KAPI は変えない。
- **常駐の大きさ (見積もり。実装者が段 2・5 の前後で size を測る)**: bss +16.7 KB (pf・名前・状態) − 約 4.8 KB (xb、link_rxbuf、rx_frame) = 約 +12 KB。text は −1〜2 KB の見込み。これは設計時の差。
- **段 5 で減った配列 (コードからの計算、両機種とも)**: 受信の一時域 1,514 B + link の控え 1,520 B + 生の SFS の 4 枠 6,056 B とその長さ 16 B = 9,106 B。像ごとの常駐の差は、ほかの増減が入るのでこの数と同じにはならない。
- **前後**: nic-split・GEM の部品化とは、段 2 の fixed_frames の 1 語 (nic_e82557.c・nic_gem.c) と build/sources の一覧だけがぶつかる (後から入る側が載せ直す)。N11 は段 5 と同じ関数 (demux) を触るなら段 5 を先に。先読みの枚数は NIC だけで足りる数なので N11 の前後で変わらない。
## 10. 実機の測り (Ra266、製品の像。測定の処理は足さない。観測は量と時間だけ)
| 番号 | 内容 | 量と回数 | 止める条件 | 合格の線 |
|---|---|---|---|---|
| R0 | 段 0 の後、今の形で `lanbench read` を 32 KiB・256 KiB・1 MiB・4 MiB と CD 4 MiB | 各 5 回 (CD 1 回)、transfer_us の中央値 | result≠0 | 無し (新しい物差しの基準) |
| R1 | 段 1〜4 の後、同じ 4 つ | 各 5 回の中央値 | result≠0 | 4 MiB ≤ 479 ms。32 KiB ≤ 5.0 ms |
| R2 | CD 4 MiB (`--path /cd0/LANBENCH.DAT --repeat 3`) | 3 回の中央値 | result≠0 | ≤ 1.5 秒 |
| R3 | R1 の 4 MiB の間、ノートで tcpdump (製品の外): RESTART の本数、WANT → 次の DATA の間隔 | 1 回 | — | RESTART 0 本。0 でなければ速さの前に原因を見る |
| R4 | §8 の更新の順を 1 回 (途中で `cat /host/<名>` が Host is down、rshell が応える) と、戻しの順を 1 回 | 各 1 回、計 10 分 | 固まったら止めて画面を記録 | 起動して待てる・戻せる |
| R5 | 段 5 の後に R1 をもう 1 回 | 各 5 回 | result≠0 | 無し (段 2 と段 5 の効きを分ける) |
- R1 が届かない時は R3 で分ける: DATA が 87 µs 付近で揃う = 線、WANT の後 0.3 ms 以上空く = ホストの眠り、DATA は来ているのに WANT が遅い = ゲスト。
