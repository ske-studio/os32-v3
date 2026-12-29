# USB の大容量 usbstor.mod — USB メモリ・MO・CD/DVD (TASK_USB_CLASSES の段 B1・S1〜S5)

> 状態: **現行 (2026-12-25)** — B1・S1〜S5 実装済み (S2〜S5 は両機種の受入待ち)。返事待ちは無い (上書きしてよい媒体は §12、現物の用意はユーザー)。段の状態は票 TASK_USB_CLASSES が持つ。
> 出所: fable が起草し、Opus と sol がレビューした。確定 2026-12-24。

FAT・exFAT の側は [FAT_MODULE_DESIGN](../fs/FAT_MODULE_DESIGN.md) (以下 fat-mod)、USB の芯は [USB_DESIGN](USB_DESIGN.md)・[USB_PARTS_DESIGN](USB_PARTS_DESIGN.md)、並ぶ設計は [USB_EHCI_DESIGN](USB_EHCI_DESIGN.md)・[USB_AUDIO_DESIGN](USB_AUDIO_DESIGN.md)・[USB_MIDI_DESIGN](USB_MIDI_DESIGN.md)。「境目 N」は票 TASK_USB_CLASSES の「設計どうしの境目」の N 番、「TASK §N」は同じ票の節 (§0 の表の「計画・票」の列は、確定の前の計画の節)。
略号 `FB:` = FreeBSD sys/dev/usb (f22d6599、BSD-2)。「新設」のほかは実コードで確かめた。大きさは見積もり。CBI の `unsupported class=` の行は S1 (食い違い 2、今の像での読み方は §8)。

## 0. 実物の確認と、計画・票との食い違い
| 物 | 場所 | 事 |
|---|---|---|
| bulk・緩衝・toggle | sys/dev/usb/ohci_sched.c、ohci_done.c、ohci_dmamem.c の `ohci_buf_alloc`、usb_core.h の `struct usb_pipe`・`struct usb_xfer`、usb_req.c の `ctrl_done`・`usb_req_kick` | ED と TD は組める。TD は頁ごと (4 KB)、IN の最後の TD だけ R=1、途中の short は Halted で集計。`buf_alloc` は 16・64・512 B だけで、TD の数は setup の時の `x->buf.size`。toggle は xfer の中の `pipe` → **1 端点に xfer は 1 本**。ep0 は start の前に `x->buf` を入れ、済んだら 0 に戻す (差し替えの前例) |
| 取り消しと回収 | usb_xfer.c の `usb_xfer_start`・`usb_xfer_notify`・`usb_xfer_unsetup_begin`・`usb_xfer_unsetup_step`・`usb_xfer_service`、usb_req.c の `usb_ctrl_cancel_owner`、usb_hc_dead.c の `usb_hc_dead`、usb_core.h の `USB_DMA_DELAY_FRAMES` と `gone` の註 | start は `len > buf.size` を断る。取り消し・期限切れの done は `USB_DMA_DELAY_FRAMES` (2) の回収の後に来る (ep0 の要求も done が来る)。unsetup は xfer が空いてからさらに 2 フレーム後に HC の物を返す。HC の故障は done を呼ばず `gone` の口だけ、DMA は再起動まで触らない |
| service・attach・記述子 | usb_service.c の `usb_service`、pc98/usb_resident.c の `run_service`・`run_scan`・`usb_idle`・`usb_tick`、powermac/usb_boot.c の `service_tick`・`pm_usb_poll`、usb_core.h の `struct usb_class`、usb_enum.c の `usb_enum_step`、usb_detach.c の `usb_free_device_step`、usb_cfgparse.c の `usb_cfg_parse` | 100 Hz の tick (PC-98 は予算と `kmalloc_busy` で見送る) と idle。前景から回す口は無く、`usb_busy` が再入を断る。attach は -USB_E_BUSY で呼び直される (その間その HC の探索は進まない)。attach の失敗は detach を呼ばず、unsetup の完了の後に release だけ。抜去は detach → 取り消し → unsetup_done → release。大容量 (08h) は bulk の端点だけ通す (FS は mps 8〜64、HS は 512) |
| Device・mount・FD | sys/hal/block/dev.h、dev.c、ide_contract.h、userland/shell/cmd_mnt.c の `mnt_cmds`、sys/fs/vfs.c の `vfs_register_mount`・`vfs_umount`・`vfs_umount_checked_internal`・`vfs_sync`、vfs_fd.c の `VfsFile`・`fd_release`・`vfs_close` | `blk_read_u32`・`blk_write_u32`・`media_check`・`ioctl`。表は 16、ioctl の番号は 12 まで使用中。`mount PREFIX DEV FS`。umount の道は 2 つ (`vfs_umount` と checked)、sync が落ちると loop の時だけ捨てて通す。FD を閉じる道は `fd_release` に集まり、close に戻り値は無い |
| ISO9660・ext2 | sys/fs/isofs/iso9660.c の `iso_read_device`・`iso_dev_read`、iso9660_media.c の `iso9660_resource_check`・`iso9660_resource_refresh`、sys/dev/ata/atapi_body.c の `cd_media_check`・`cd_iso_read_error`・`cd_device`、sys/dev/block/netcd.c の `cd_device`、sys/fs/ext2/ext2.h、ext2_vfs.c の `ext2_vfs_mount`、ext2_fmt.c の `media`・`ext2_medium_register`・`ext2_loop_medium`・`format_medium`・`platform_install_format_hd`・`mounted_loop`、sys/dev/block/ext2_medium_loop.c の `ext2_medium_loop_ops` | ISO は名前で毎回 dev_find、**読みのたびに media_check を 2 回**。`cache_generation_only` (ATAPI だけ 1) は控えだけ捨てて root を残し、0 (netcd) は FD を失効させて PVD を読み直す。ext2 は 512 B・1 KB ブロックだけ、媒体の表は HD と LOOP、mount 中の format を断るのは LOOP だけ |
| 同期・部品・池 | sys/kern/sys.c の `sys_reboot`、sys/fs/fat/fatfs_vfs.c の `ff_write_file`・`fatfs_vfs_sync`、sys/dev/block/fat_diskio.c の `disk_ioctl`、sys/kern/module/module_schema.h の MODULE_ID_*、sys/dev/ata/atapi_module.c の `atapi_module_load`、sys/kern/mm/dma_pool.h の `DMA_POOL_MAX_BYTES`、powermac/usb_boot.h の `PM_USB_DMA_BYTES` | reboot は hook を回すだけ (戻りは捨てる)。FS の sync は装置へ flush を送らない。FAT の書きは呼び出しごとに開いて閉じて CTRL_SYNC。26 は usbstor の予約。Device を部品に置く前例が atapi。池は PC-98 128 KB (1 件 32 KB まで、64 KB をまたがない)、PowerMac の USB は 64 KB |

**食い違い (9)**
| # | 計画・票 | 実物 | 扱い |
|---|---|---|---|
| 1 | TASK §4「`mount ud0 /u fat`」 | 引数は `PREFIX DEV FS` (cmd_mnt.c の `mnt_cmds`) | `mount /u ud0 fat` |
| 2 | TASK §0「MO を挿すと `unsupported class=` の行が出る」 | 割込みの端点を持つ大容量 (CBI) は usb_cfgparse.c が interface ごと捨て、usb_enum.c が黙って飛ばす。行が出るのは BOT だけ | S1 で 08h の割込みの端点は捨てずに残す (2 行)。行が出るようになる |
| 3・4 | USB_DESIGN §4-10「GET_MAX_LUN」「block 長 ≠ 512 は断る」 | LUN 0 だけなら送る必要が無い (BOT の規格では任意)。TASK §5 は 2048 B も対象 | GET_MAX_LUN は送らない (複数 LUN は作らない、§13)。S4 で 512 と 2048 |
| 5 | FB は 2 端点に xfer 8 本 (FB:storage/umass.c:454-462) | toggle が xfer ごと (上の表) | IN・OUT 各 1 本に、段ごとに緩衝を差し替える (§1) |
| 6 | USB_PARTS_DESIGN §3「26 = クラス + 常駐の Device の口」 | Device は部品に置ける (atapi)。常駐に要るのは `usb_wait` と vfs.c・dev.c の数行 | §9 |
| 7 | 依頼「終了の時の書き戻し」 | `sys_reboot` は vfs_sync を呼ばない。装置へ flush を送る道は導入の道だけ | §5: flush の口と、`sys_reboot` の頭の vfs_sync (境目 5、HDD も同じ道) |
| 8 | USB_DESIGN §4-10「使い手が 0 になってから dev_unregister」 | umount は sync が落ちた時 dev_find が NULL だと通らない (vfs.c の `vfs_umount_checked_internal`)。使い手の数を装置が知る口も無い | vfs.c から mount の前後と umount を装置へ知らせる (§4) |
| 9 | 計画「`media_check` で世代を返す」 | ISO9660 が読みのたびに 2 回呼ぶ | media_check は装置に問い合わせない。確かめ直しは旗が立った時だけ (§4) |

## 1. 全体の形
```text
前景: mount・read・write → FS (fat-mod / ISO9660 / ext2) → Device の口 (usb_blkdev.c、部品)
        → scsi_run (命令 1 つを同期で) → bbb_start → usb_wait (前景が usb_service を回す) → 結果
tick・前景の service: xfer の完了 → bbb の done (段を 1 つ進めて次の xfer を start。写しはしない)
探索: attach = 端点 2 つの xfer と INQUIRY 1 回だけ → Device を登録。媒体の確かめ (TUR・容量) は前景の最初の使い手が行う
```
- 緩衝は 3 つ: (a) 機器ごとの 64 B ×2 (HC の池、`usb_dmamem_alloc`): [A] CBW 31 B と CSW 13 B、[B] 小さい data (INQUIRY 36・sense 18・容量 8・MODE SENSE 8)。(b) 部品に 1 つの **16 KB** (`usbp_dma_alloc(16384, 4096)`、READ・WRITE の data だけ)。
- 16 KB を 1 つで足りる理由: READ・WRITE は前景だけが出し、前景は 1 本。attach の INQUIRY は service の中から出るので [B] を使い、16 KB に触らない。最初の attach で取り、**最後の機器の release で返す** (その時、どの xfer も unsetup が済んでいる)。取れなければその attach は失敗 (`[usb] storage: DMA unavailable`)。
- **抜去と 16 KB**: 抜去は前景の待ちを直には抜けさせない。取り消された xfer・ep0 の要求の done が HC の回収 (2 フレーム) の後に来て、そこで phase が IDLE になる (§3)。だから前景が戻った時、HC はもう 16 KB に触らず、次の命令・別の機器がすぐ使える。待ちが done を経ずに抜けるのは HC の故障だけで、その時 16 KB が飛んでいる途中だったら 16 KB は再起動まで使わない (usb_core.h の `gone` の註の決まり。以後の READ・WRITE は OS32_ERR_IO)。
- 16 KB にした理由: TD 4 個 (頁ごと) で済み、池の 1/8。命令 1 回は CBW 1 + data 約 14 + CSW 1 フレームで、32 KB にしても 6% しか縮まない。CPU の番地を装置に渡さない (USB_DESIGN §5-1)。写しは前景で 1 回 (16 KB) で、done の中では写さない (tick の予算)。

## 2. B1 — 土台 (16 KB の bulk、前景の待ち、CLEAR_HALT)
```c
/* sys/dev/usb/usb_core.h (新設) */
#define USB_BULK_MAX 16384u
/* struct usb_xfer の末尾に 2 欄 */   u32 max_len; u8 ext_buf;
/* 緩衝を呼ぶ側が持つ xfer。max_len (≤ USB_BULK_MAX) は TD の数だけを決める。x->buf と x->len は start のたびに呼ぶ側が入れる (頁整列か 1 頁に収まる事)。
 * unsetup は x->buf を返さない。usb_xfer_start は ext の時 len > max_len を -USB_E_INVAL で断る。戻り: 0 / -USB_E_NOMEM / -USB_E_HC / -USB_E_INVAL */
int usb_xfer_setup_ext(struct usb_dev *, struct usb_iface *owner, const u8 *epd, u32 max_len, struct usb_xfer *x);
/* x は XS_IDLE の事。CLEAR_FEATURE(ENDPOINT_HALT) を ep0 に積み、x->pipe.toggle = 0 にする (FB:usb_transfer.c:3322・:3363) */
static inline int usb_clear_halt(struct usb_xfer *x, void (*done)(struct usb_ctrl_req *), void *ctx)
{   struct usb_setup s = { .type = USB_RECIP_ENDPOINT, .request = USB_REQ_CLEAR_FEATURE };
    s.index[0] = x->pipe.ep; x->pipe.toggle = 0;
    return usb_ctrl_async(x->dev, x->owner, &s, 0, 0, done, ctx); }
/* 前景だけ (tick・done・attach の中から呼ばない)。done が真を返すまで usbp_service_now を回す。実体は常駐 usb_parts.c */
void usb_wait(int (*done)(void *), void *ctx);
/* sys/include/usb_platform.h (新設、機種の口) */
void usbp_service_now(void);  /* PC-98: irq_save → run_service(tick_target) → irq_restore → log_drain_one。PowerMac: irq_save → service() → irq_restore */
```
| 触る所 | 直し |
|---|---|
| usb_xfer.c | `usb_xfer_setup` の体を共有し、ext は緩衝を取らずに `max_len`・`ext_buf = 1` を入れる。`usb_xfer_start` の長さの検査の隣で `len > max_len` を断る。緩衝を返す所 (`usb_xfer_unsetup_step`) は `ext_buf` なら返さない |
| ohci_sched.c | xfer_alloc は TD の数を `x->max_len` から (今の呼び手は setup が `max_len = size` を入れるので同じ値)。enter は実際の `len` で組み、要る TD が確保した数を越えれば -USB_E_INVAL (境目 6) |
| usb_driver_contract.h、usb_core_body.c、usb_parts.c | 渡し役 `xfer_setup_ext` を末尾に 1 本。`usb_wait` は常駐の関数 (渡し役でない) |
- `usb_wait` に期限は無い。終わりを作るのは xfer の期限 (`deadline_ms`)・抜去の取り消しの done・HC の故障 (gone)・**投入の失敗** (§3) の 4 つで、どれも done の条件を真にする。時間を待つ時は時刻の条件 (`usb_due`、usb_internal.h) を渡す。
- 待つ間は止まらずに回す (HLT しない)。理由: IRQ の無い構成 (`has_irq = 0`) と PowerMac は tick の 10 ms まで進まず、命令 1 回が 30 ms になる。IDE の PIO と同じ形。前提: Device の読み書きは割り込み許可の前景から来る (FDC・IDE と同じ)。`usbp_ms` が進まないと期限が効かない。
- 並列の設計との境目: 入れる順は fat-mod の X1a と B1 → S1・S2 → S3。usb-ehci の E0 は B1 の後、usb-audio の A1 と E0 は直列 (境目 10)。足すのは末尾の欄と新しい関数だけ。usb-ehci は `xfer_alloc` で `buf.size` でなく `max_len` を使い、bulk は qTD 1 個 (境目 6)。usb-midi が先に CLEAR_HALT を要るなら、同じ inline を先に置く。

## 3. S1 — BOT と SCSI
```c
/* sys/dev/usb/umass_bbb.c (新設、部品) — FB:storage/umass.c:1247-1646 の手順 */
enum { BBB_OK, BBB_FAILED /* CSW の status 1 */, BBB_ERROR /* 回復まで済んだ失敗 */, BBB_GONE /* 抜去・HC の故障 */ };
struct bbb_cmd { u8 cdb[12], cdb_len, dir /* 0・USB_DIR_IN・1 = OUT */; struct usb_dma data; u32 len, timeout_ms; };
struct bbb { struct usb_dev *dev; struct usb_iface *iface; struct usb_xfer in, out; struct usb_dma small[2];
             struct bbb_cmd cmd; u32 tag, actual; volatile u8 phase, result, gone /* HC の故障 */; u8 closing /* 抜去 */, csw_retried, atapi; };
int  bbb_open(struct bbb *, struct usb_dev *, struct usb_iface *); /* bulk の IN と OUT を探す → xfer_setup_ext ×2 → 64 B ×2。失敗は取れた分を残して負 (巻き戻しは bbb_close と bbb_release) */
int  bbb_start(struct bbb *, const struct bbb_cmd *);              /* 最初に closing || gone を見て、立っていれば xfer に触らず -USB_E_HC。phase == IDLE の時だけ。前景は usbp_irq_save の中で呼ぶ。-USB_E_BUSY / -USB_E_HC */
int  bbb_idle(void *bbb);                                          /* usb_wait の条件: phase == IDLE || gone (抜去では抜けない。取り消しの done を待つ) */
void bbb_close(struct bbb *);    /* detach と attach の失敗: closing = 1 (以後の done は次の段を出さず BBB_GONE・IDLE)、usb_ctrl_cancel_owner、`x.open` の xfer だけ usb_xfer_unsetup_begin (前例 usb_hub.c の hub_detach・hub_attach) */
void bbb_release(struct bbb *);  /* release: 取れている 64 B を返す。HC の故障の後は呼ばれない */
/* sys/dev/usb/scsi_cmd.c (新設、部品) */
enum { SCSI_OK = 0, SCSI_E_IO = -1, SCSI_E_GONE = -2, SCSI_E_CHANGED = -3 /* 6/28h */, SCSI_E_NOMEDIA = -4 /* 2/3Ah */,
       SCSI_E_BECOMING = -5 /* 2/04h/01h */, SCSI_E_PROTECT = -6 /* 7 */, SCSI_E_ILLEGAL = -7 /* 5 */ };
/* 前景。bbb_start (負は SCSI_E_IO、-USB_E_HC は SCSI_E_GONE) → usb_wait → BBB_FAILED なら REQUEST SENSE を同じ道で 1 回 (FB:umass.c:2632-2735)
 * → 上の値に分ける。sense key 6 で 28h でない物 (29h = リセットなど) は、同じ命令を 1 回だけ出し直す (2 回目も 28h 以外の 6 なら SCSI_E_IO) */
int scsi_run(struct bbb *, const u8 *cdb, u8 n, u8 dir, struct usb_dma *buf, u32 len, u32 timeout_ms, u32 *actual);
```
| phase | 出す物 | OK | STALL | 期限・IO | 取り消し | 手本 |
|---|---|---|---|---|---|---|
| CBW | OUT 31 B (署名 43425355h、tag は毎回 +1、長さ、向き、LUN 0、CDB) | DATA (長さ 0 なら CSW) | RESET1 | RESET1 | GONE | FB:umass.c:1335-1419 |
| DATA | IN は short_ok。OUT は長さどおり | CSW | DATA_CS | RESET1 | GONE | :1421-1522 |
| DATA_CS | `usb_clear_halt` (その端点) | CSW | — | RESET1 | GONE | :1311-1333 |
| CSW | IN 13 B | 検査 | 1 回目だけ CSW_CS → CSW | RESET1 | GONE | :1531-1646 |
| RESET1〜3 | class の要求 FFh → clear_halt(IN) → clear_halt(OUT) | 結果 = BBB_ERROR | ← | ← | GONE | :1247-1309 |
| どの段でも | done の中の `usb_xfer_start`・`usb_clear_halt`・`usb_ctrl_async` が負 (確保の失敗、usb_req.c の `usb_ctrl_async`) | — | — | **その場で結果 = BBB_ERROR、phase = IDLE** (回復の続きも出さない) | — | 境目 12 |
- CSW の検査: 実長 13、署名 53425355h、tag が同じ、status ≤ 2。外れと status 2 は RESET1。status 1 は BBB_FAILED (回復しない)。residue は見ない: `actual` は data の段の実長で、READ・WRITE は「頼んだ長さより短ければ失敗」(§4)。
- 期限: CBW 5 秒 (FB:umass.c:228)、data と CSW は `timeout_ms` (READ・WRITE 30 秒、SYNCHRONIZE CACHE 60 秒、ほか 5 秒。MO の実機で見直す)。subclass 02h・05h の時だけ `cdb_len = 12` (0 で埋める、FB:umass.c:2853-2857)、06h は命令の長さのまま。
- 完了が分からない WRITE は送り直さない (USB_DESIGN §4-10)。sense key 6 の出し直しは別: 命令は実行の前に断られている (SCSI の規格、手元で未照合)。HC の故障は `gone = 1` を立てるだけ: done は来ないので `bbb_idle` が gone で抜け、メモリは返さない (同 §4-2-2)。
- 命令 (CDB の長さ / data / 使う所 / 手本 FB:usb_msctest.c の行): INQUIRY 12h (6 / IN 36 / attach / :90-95)、TEST UNIT READY 00h (6 / 無し / 確かめ / :94)、REQUEST SENSE 03h (6 / IN 18 / scsi_run の中 / :118)、READ CAPACITY(10) 25h (10 / IN 8 / 確かめ / :120・:1117)、READ(10) 28h (10 / IN ≤16 KB / 読み / :1055)、WRITE(10) 2Ah (10 / OUT ≤16 KB / 書き S3 / :1086)、SYNCHRONIZE CACHE(10) 35h (10 / 無し / flush S3 / :116)、MODE SENSE(10) 5Ah (10 / IN 8 = 頭だけ、3 バイト目の bit 7 が書き込み禁止 / 確かめ S3 / 6 バイト版を使わないのは FB:umass.c:2390)。

## 4. S2 — usbstor.mod と `udN`
```c
/* sys/dev/usb/usb_blkdev.c (新設、部品) */
#define USBSTOR_UNITS 4u            /* 機器の数。ud は 2 つまで (fat-mod の FF_VOLUMES と同じ)、ほかは cd */
struct stor_unit { struct bbb bbb; Device dev; u8 attached, registered, gone, kind /* UD・CD */, ro, stale, need_probe, dirty, no_sync;
                   u8 mounts; u32 gen; char name[4]; char id[25]; };  /* 空き = !attached && !registered (mount 中に抜いた unit を挿し直しが上書きしない) */
extern const struct usb_class usb_stor_class;   /* .log = "[usb] storage %u:%u.%u addr=%u iface=%u rc=%d" */
int usbstor_module_init(const struct usb_class **out);   /* sys/dev/usb/usbstor_body.c。形は usbkbd_body.c と同じ */
/* sys/hal/block/dev.h (新設): DevBusType に DEV_BUS_USB。ioctl に DEV_BLOCK_MOUNTED = 13・DEV_BLOCK_UNMOUNTED = 14 (11・12 は ide_contract.h) */
/* sys/fs/vfs.h (新設、fat-mod と共有): #define VFS_DEV_USB 7。名前の行 {"ud", VFS_NAME_DIGIT_EXACT, VFS_DEV_USB, 0, 2} を両機種の表に */
```
| 口 | 中身 | 戻り |
|---|---|---|
| match | class 08h・protocol 50h・subclass 06h / 02h / 05h | — |
| attach | 1 回目: 空いた unit (無ければ `f->sc` は 0 のまま負)、`f->sc = unit`、`bbb_open`、16 KB (無ければ取る)、INQUIRY を start → -USB_E_BUSY。済んだら種類 00h・07h → `ud` の最初の空きで `dev_register`、05h → S4。行 `[usb] ud0: <vendor> <product> type=07 speed=full` (速さは `d->speed`) | 0 / 負。**`f->sc` を入れた後の失敗 (bbb_open・DMA・INQUIRY・登録) は全部 `bbb_close` → 負**。芯は unsetup の完了を待って release を呼ぶ (usb_enum.c の `usb_enum_step`) |
| detach | `gone = 1`、`bbb_close`。`mounts == 0` なら `dev_unregister`。行 `[usb] ud0 removed` (mount 中は `... while mounted`) | — |
| release | `f->sc` が 0 なら何もしない。`bbb_release`、`attached = 0`、機器が 0 なら 16 KB を返す | — |
| `media_check(dev, &gen)` | gone → OS32_ERR_IO。stale → OS32_ERR_STALE。`need_probe` の時だけ媒体の確かめ。ほかは装置に触らず `gen` を返す。`gen` は機器ごとに増えるだけで、抜き挿しと媒体の入れ替えで必ず変わる | 0 / 負 |
| `blk_read_u32` | gone → stale → need_probe なら確かめ → 範囲 → 16 KB ごと (512 B は 32 セクタ、2048 B は 8) に READ(10) して写す。16 KB ごとに、写す前に `u->gone` を見る。data が短ければ失敗 | 0 / OS32_ERR_IO / OS32_ERR_STALE |
| ioctl | MOUNTED: `mounts++`。UNMOUNTED: `mounts--`、0 になったら `stale = 0`・`dirty = 0`・**`need_probe = 1`**、gone なら `dev_unregister`。BACKING_STALE: gone か stale なら 2。FLUSH: §5 | — |
- **媒体の確かめ** (前景、`need_probe` は attach・`mounts` が 0 になった時・§5 の「媒体を失った」で立つ): TUR → SCSI_E_CHANGED は 3 回まで出し直す / 3Ah は `ud0: no medium` で失敗 (待たない) / 04h/01h は 100 ms おきに 10 秒まで待つ (`usb_wait` に時刻の条件。越えたら `ud0: not ready`) → READ CAPACITY(10) → `sect_size`・`total_sects`・`gen++`・`dirty = 0` → `need_probe = 0`。
  - 確かめの失敗の行 (`no medium`・`not ready`・`unsupported sector size N`・`medium changed, umount first`) は前景から console_printf で直に出す。service の遅延の記録を通らないので、USBDIAG に依らず `mount` の失敗の上に出る。両機種で同じ文。 10 秒待つ理由: MO・CD は入れてから回り切るまで数秒かかり、待たないと入れた直後の mount が必ず落ちる (上限は ATAPI の sys/dev/ata/atapi.h と同じ)。最終 LBA = FFFFFFFFh (2 TB 超) と、S2 では 512 B 以外を 1 行出して断る。
- attach で容量を読まない理由: 同じ手順を「続きから呼び直す形」と「前景の同期の形」の 2 つ持たないため。`lsblk` は最初の mount まで `ud0: block 0 sects` (ATAPI の空のトレイと同じ、atapi_body.c の `atapi_module_init`)。自動 mount はしない: 起動の時から挿してあっても登録だけで、利用者は `lsblk` で名前を見て `mount /u ud0 fat`。
- **FS の側の順 (境目 2)**: dev_find → `dev_media_check` (負なら mount は失敗、世代を取る) → FS の mount (大きさ・セクタ長を見るのはこの後) → 取った世代を覚える。fat-mod・ext2 (`present`)・ISO9660 (refresh) とも同じ。読み書きの口も `need_probe` なら先に確かめるので、順を誤っても古い容量では読まない。
- 登録と抜去は tick の中の usb_service からも起きる。dev.c の `dev_register`・`dev_unregister`・`dev_find`・`dev_get`・`dev_get_names`・`dev_api_get_info`・`dev_register_cd` (sys/hal/block/dev.c) の体を割り込み禁止で囲む (約 14 行)。囲まないと、前景の輪の途中で表が詰められて 1 件を見落とす。番号で順に引く列挙 (`lsblk`) が抜去をまたいで 1 行抜けるのは手当てしない。
- service から出る行 (`[usb] storage …`・`[usb] ud0: …`・`removed`) は起動の記録に出る。PC-98 の画面に出るのは USBDIAG=1 の時だけ (sys/platform/pc98/usb_load.c、今の決まりのまま)。利用者は `lsblk` で見る。
- vfs.c の直し (約 25 行): (1) `vfs_register_mount` が **FS の mount を呼ぶ前** に、その名前の Device へ `DEV_BLOCK_MOUNTED`。その後の失敗の戻りでは `DEV_BLOCK_UNMOUNTED`。mount の中の読みの途中で抜かれても Device は残り、登録は外れない。(2) umount は `vfs_umount` と checked (`vfs_umount_checked_internal`) の両方で、表を空けた後に `DEV_BLOCK_UNMOUNTED` (`vfs_install_discard` は HD だけなので要らない)。vfs.c からは必ず `dev_block_ioctl` を通す。持たない装置は負を返すだけ (既存の装置が知らない番号を断る事は確認済み)。(3) checked は FS の sync の後に §5 の flush を呼び、**sync か flush が負**の時に今の loop の判定の所へ: 1 = 今の文、2 = `umount: %s: device removed or medium changed, discarded unwritten changes`。(4) §5 の `vfs_ctx_flush`。

**mount したまま抜いた時に見える物** (両機種で同じ)
| 時 | 見える物 |
|---|---|
| 抜いた直後 | 起動の記録に `[usb] ud0 removed while mounted`。`lsblk` には `ud0` が残る |
| `ls /u`・`cat`・書き | エラー (装置は OS32_ERR_IO)。FS が控えている分は読める事がある。挿し直しても戻らない (境目 3) |
| `umount /u` | 開いたままのファイルが在れば `busy` (今と同じ、vfs.c の `vfs_umount_checked_internal`)。無ければ通り、**書いて flush が済んでいない分が在った時だけ** `… discarded unwritten changes` の 1 行。`lsblk` から `ud0` が消える |
| 挿し直す | umount の前: 新しい機器は `ud1` (`ud` が 2 つとも埋まっていれば attach を断り `[usb] storage: no free ud`)。umount の後: `ud0` |

### USB 上の像を loop で付けた時
- FAT の resource_check と書きの復旧は、媒体の確認より先に DEV_BLOCK_BACKING_STALE を調べる。正なら FAT の控えと FD を失効させる。未対応の装置の負値は失効としない。
- loop_ioctl は像の FD から vfs_fd_backing_stale で外側の resource_check を呼ぶ。像が重なる時も先に付けた外側へ順に戻る。一時的な IO エラーと導入中の BUSY は失効としない。外側が ext2 の場合は S5 で vfs_fd_backing_stale から USB・loop の DEV_BLOCK_BACKING_STALE を直接調べる。
- 抜去後、内側を最初に触っても STALE になる。内側を外し、loop を解放してから外側を外す。sync が失敗した場合だけ上の表の破棄の行を出す。S2 の読み取り専用 FAT は sync が成功するので表示しない。

## 5. S3 — 書き、同期、取り外せる媒体、書き込み禁止
| 事 | 形 |
|---|---|
| 書き | `blk_write_u32`: gone → stale → 確かめ → `ro` なら DEV_BLOCK_WRITE_PROTECTED (dev.h) → 範囲 → 16 KB ごとに (`u->gone` を見てから) 写して WRITE(10)。`dirty = 1`。失敗は OS32_ERR_IO で、送り直さない。部品は読みも書きも控えない (読みは FS の窓と控え、書きはすぐ WRITE(10))。残るのは機器の中の書きの控えだけ |
| flush | `DEV_BLOCK_FLUSH`: `dirty` で無ければ 0。gone・stale なら装置に触らず負 (OS32_ERR_IO・OS32_ERR_STALE)。SYNCHRONIZE CACHE(10) が通れば `dirty = 0`。SCSI_E_ILLEGAL なら `no_sync = 1`・`dirty = 0` で以後は送らず 0 (FB:umass.c:2358-2362 と同じ扱い)。SCSI_E_CHANGED・SCSI_E_NOMEDIA は下の「媒体を失った」。ほかの失敗は `dirty` を残して負 |
| flush の口 | `int vfs_ctx_flush(void *fs_ctx)` (新設、vfs.c): その mount が VFS_DEV_USB でなければ 0、USB なら名前の Device へ `DEV_BLOCK_FLUSH` を送ってその値。閉じる時と FD を使わない変更は戻りを捨て、`vfs_sync` と umount は見る。FS に依らない (FAT の CTRL_SYNC は何もしない、境目 4)。fat-mod・ext2 の側の直しは無い |
| flush を呼ぶ所 | (1) **書いた FD を閉じる時に 1 回**: `VfsFile` に `wrote` を足す (vfs_fd.c)。`vfs_open` は `wrote = created \|\| ((mode & O_TRUNC) && (mode & (O_WRONLY \| O_RDWR)))` で始め、`vfs_write_fd` と `vfs_resize_fd` は FS を呼ぶ前に立て、`fd_release` が `wrote && !stale` の時に、`fs_ctx` を消す前に呼ぶ — close・lease の close・終了の時の一括の close が全部ここを通る。(2) FD を使わない変更の口で、FS を呼んだ後 (成否を問わない): `vfs_write`・`vfs_rm`・`vfs_rename`・`vfs_mkdir`・`vfs_rmdir`・`vfs_set_mtime` (vfs.c)。(3) `vfs_sync` と umount で FS の sync の後 (sync の口が無い FS でも)。(4) `sys_reboot` (sys/kern/sys.c) の頭で `vfs_sync` を 1 回 (sys/kern から呼べる事は確認済み)、負なら `reboot: sync failed` を出して続け、その後に今の hook (HDD も同じ道、境目 5)。部品の hook は置かない: mount の無い機器に dirty は残らない。(5) `format ud0` の終わり (§7) |
| 約束と手順 | **コマンドが戻れば抜いてよい**。write のたびには送らない (dirty で無ければ命令も出ない)。閉じる時の失敗は `dirty` に残り、次の `sync`・`umount` が返す。鍵を掛けない (PREVENT ALLOW を送らない)、排出の命令は作らない。入れ替えは `umount` → 本体のボタン → `mount` |
| 書き込み禁止 | 確かめの最後に MODE SENSE(10) → `ro`。失敗は `ro = 0`。WRITE が SCSI_E_PROTECT なら `ro = 1` にして DEV_BLOCK_WRITE_PROTECTED。FAT はこの値を RES_WRPRT にする (fat_diskio.c の `disk_write` と同じ形を fat-mod が持つ) |
| 入れ替え (`ud`) =「媒体を失った」 | 読み・書き・flush が SCSI_E_CHANGED・SCSI_E_NOMEDIA: `gen++`、`need_probe = 1`、**`mounts > 0` なら `stale = 1`** (0 なら `dirty = 0`)、OS32_ERR_STALE を返す。stale の間は装置に触らずに全部 OS32_ERR_STALE。umount (`mounts` が 0) で stale と dirty が消え、次の mount が新しい媒体を 1 回目で確かめる。6/29h (リセット) は §3 の出し直しで済み、stale にしない。stale を置く理由: 古い媒体の FAT・superblock・書き残しを新しい媒体へ書かせない (FS の作りに頼らず装置の口で止める) |

## 6. S4 — 2048 B の媒体と CD/DVD
- `ud` (MO 640 MB・1.3 GB): 確かめが 512 と 2048 を受ける。読み書きは 8 セクタごと。FAT の側は fat-mod (`FF_MAX_SS = 2048`)。ほかの長さは断る。
- CD/DVD (INQUIRY の種類 05h): 同じ unit の `kind = CD`。`dev_register_cd(&u->dev, -1)` (sys/hal/block/dev.c) で空いている `cdN` — ATAPI が `cd0` なら `cd1`。名前の行は `cd0`〜`cd3` なので (sys/platform/pc98/boot_names.c の `pc98_device_names`、powermac/root_boot.c の `pm_root_boot`)、`dev_register_cd` が付けた名前が `cd4` 以上なら `dev_unregister` して attach を断る (`[usb] storage: no free cd`)。欄は `.blk_read_u32`・`.media_check`・`.ioctl` (`ud` と同じ関数) で、書きの口なし。**`.cache_generation_only`・`.capacity_unverified` は 0** (netcd と同じ形、sys/dev/block/netcd.c の `cd_device`): `gen` は媒体が替わった時だけ進み (ATAPI の世代は準備の失敗でも進むので 1)、容量は確かめが読んでいる。確かめは 2048 だけを受ける。
- CD の入れ替え: 読みが SCSI_E_CHANGED・SCSI_E_NOMEDIA → `gen++`、`need_probe = 1`、OS32_ERR_STALE。stale は置かない (読むだけ)。ISO9660 は世代の違いで開いている FD を失効させ、root と大きさを捨て、次の操作で PVD を読み直す (sys/fs/isofs/iso9660_media.c の `iso9660_resource_refresh`)。umount せずに新しい媒体が読める。 利用者の入口は今の CD と同じ: `mount /cd1 cd1 iso9660`。ISO9660 は常駐で、直しは無い。DVD も READ(10) で同じ (映像の速さは EHCI の後、TASK §8)。
- シェルの `ls` は項目を受け取る前の STALE に限り、同じコマンドの中で次の列挙を 1 回行う。空トレイなどで列挙できなければ理由を出して終了値 1。書ける媒体の stale は解除しない。

## 7. S5 — ext2 (512 B だけ)
```c
/* sys/dev/block/ext2_medium_usb.c (新設、常駐。Device の口だけを使い、部品を呼ばない) */
extern const struct ext2_medium_ops ext2_medium_usb_ops;
/* claims: drv が VFS_MOUNT_DEV_ENCODE(VFS_DEV_USB, 0..1)。present: dev_find("udN") が在り media_check が 0 で sect_size == 512。
 * find_part: 全体 (start 0、len = total_sects)。512 以外は EXT2_ERR_INVAL。dev: dev_find。after_write: 0。min_lba: 0 */
#define EXT2_MEDIUM_USB 2   /* sys/include/ext2_medium_contract.h。登録は両機種の boot (pc98/boot.c と powermac/loop_boot.c の LOOP の登録の隣) */
```
- ext2_fmt.c の媒体の表を 3 に。`ext2_loop_medium` を「claims を持つ媒体 (LOOP・USB) を順に聞く」に。両機種で共通の `platform_ext2_resolve` (sys/dev/block/ext2_medium_ide.c) はこれを先に呼んでいるので、機種の側は登録の 1 行だけ。
- ext2_vfs.c の媒体の種類の検査に VFS_DEV_USB。`vfs_dev_mount_count` (vfs.c) に USB の範囲。入口は `mount /u ud0 ext2`。2048 B の媒体は mount が失敗する。
- **範囲 (PM 決定)**: 区画なしの全体だけ + `format ud0`。MBR の区画は読まない。`format` は userland/shell/cmd_sys.c の `cmd_format` に `ud0`・`ud1` を足し (`OS32_DRV_USB(n)` = 0x0700 + n を sdk/include/os32/os32_kapi_shared.h の OS32_DRV_* の隣に新設し、ext2_vfs.c と同じ STATIC_ASSERT で mount の番号と揃える。KAPI の関数は足さない)、使い方の文 (cmd_sys.c) と案内の文を両方の言語で直す。大きさを省いた時は媒体の全体 (今の既定 2880 は `ud` に使わない — 実装の段で format の道を確かめる)。format の終わりに、USB の媒体の時だけ `DEV_BLOCK_FLUSH` を 1 回 (負は format の失敗)。
- 全体または指定した長さを媒体長と既存の上限で切り、512 MiB 超なら 4 KiB、ほかは 1 KiB ブロックで作る。USB も HD と同じく書込権限がなければ確認前に断る。
- **mount 中の format は断る**: ext2_fmt.c の `mounted_loop` を「claims を持つ媒体 (LOOP・USB) が mount 中」に広げ、今の BUSY の文 (cmd_sys.c) で返す。

- S5 実装では `vfs_sync_fd` も FS の同期成功後に USB を flush する。USB は FAT と ext2 の重複 mount も断る。
- `format` は使用中なら確認前に断り、`yes` の前後で長さ 0 の読みを行う。長さ 0 の読みで検出できるのは機器の抜き差しだけで、新規接続直後のセクタ長の確定による STALE は確認前だけ許す。機器を挿したまま媒体を交換した場合は最初の WRITE が媒体交換 (sense 28h) で失敗し、再送せずに中止する。カーネルでも使用中を調べ、媒体確認から flush まで MOUNTED / UNMOUNTED で番号を保持する。`ext2_format_at` の USB 指定は断る。

## 8. MO — 種類 07h と subclass、実物を挿すまで分からない所
種類 07h (光磁気) と 00h の違いは INQUIRY の 1 バイトだけで、使う命令は同じ (SCSI の規格は手元で未照合)。subclass の違いは CDB の長さだけ。
| 分からない事 | 分かる時 | 出た値ごとの道 |
|---|---|---|
| interface の subclass・protocol | 今の像で Ra266 に挿す (USBDIAG=1)。`unsupported class=08 subclass= protocol=50` が出れば BOT。**何も出ず、機器が番地を取っている (usbstat) なら CBI の疑い** (食い違い 2)。S1 の後の像は CBI も `unsupported class=08 subclass= protocol=00` (か 01) を出す | 06h/50h → そのまま。02h・05h/50h → CDB を 12 B に (設計済み、1 行)。protocol 00h・01h (CBI) → **この設計の外**。約 200 行の別の段 (FB:umass.c:1727-2140) としてユーザーに報告 |
| INQUIRY の種類 07h か 00h | S2 の attach の行の `type=` | どちらも `ud`。分岐なし |
| セクタ長 | 確かめの READ CAPACITY | 512 → S3 で読み書き。2048 → S4 |
| 回り切るまでの時間、TUR が 2/04h/02h (始める命令が要る) を返すか | S3 の実機 | 10 秒で足りなければ上限だけ直す。04h/02h を返す時だけ START STOP UNIT (FB:usb_msctest.c:97) を 1 回足す (約 6 行)。今は作らない |
| MODE SENSE(10)・SYNCHRONIZE CACHE が通るか、かかる時間 | S3 の実機 | MODE SENSE が通らなくても WRITE の sense で止まる (§5)。SYNCHRONIZE CACHE が通らなければ `no_sync`。60 秒の期限を見直す |
| 媒体の形式 (区画なし・MBR・98 形式) | fat-mod の mount | 98 形式は対象外 (TASK §5) |

## 9. 触るファイルと行数・大きさ
| 段 | 新設 | 触る既存 |
|---|---|---|
| B1 | — | usb_core.h (+18)、usb_xfer.c (+18)、ohci_sched.c (+6)、usb_driver_contract.h・usb_core_body.c・usb_parts.c (+14)、usb_platform.h (+1)、pc98/usb_resident.c (+9)、powermac/usb_boot.c (+7)、tools/prototypes/usb_imports.def |
| S1 | umass_bbb.c 約 250、scsi_cmd.c 約 160、host の試験の台 | usb_cfgparse.c (08h の割込みの端点は interface を捨てずに読み飛ばす、2 行。match が protocol で断り usb_enum.c の `unsupported class=` の行が出る)。THIRD_PARTY.md・LICENSES/pc98-drivers.txt・powermac-bsd.txt |
| S2 | usb_blkdev.c 約 230、usbstor_body.c 13、tools/prototypes/usbstor_imports.def | dev.h・dev.c (+18)、vfs.c (+20)、vfs.h と名前の表 2 つ (fat-mod と共有)、tools/module_schema.py の行 26 (`dependencies=(14,)`、上限は行 14 と同じ)、sys/conf/modules.mk、build/core.yaml (tags [programs])、sys/include/config.h (`SYS_USBSTOR_MOD "/boot/usbstor.mod"`)、両機種の usb_load.c の表、build/sources/ownership.mk、PowerMac の起動像、fatx_vfs.c、vfs_fd.c、loop_dev.c |
| S3・S4 | — | S3: usb_blkdev.c (+100)、scsi_cmd.c (+30)、vfs.c (+20)、vfs_fd.c (+6)、sys/kern/sys.c (+3)。S4: usb_blkdev.c (+50) |
| S5 | ext2_medium_usb.c 約 60 | ext2_medium_contract.h、ext2_fmt.c、ext2_vfs.c、vfs.c、両機種の boot (各 1 行)、cmd_sys.c (+10) と文の表、os32_kapi_shared.h (1 行) |
- 部品 usbstor.mod (仮の番号 26 = 予約どおり。使っている行は 23、上限 32 で足りる): text 約 6 KB・ファイル 約 10 KB・RAM 3 ページ (unit 4 つの bss 約 1.6 KB を含む)。DMA は 16 KB (機器が在る間) + HC の池の 64 B ×2 (機器ごと)。 常駐の増え: B1 約 0.1 KB、S2・S3 約 0.6 KB、S5 約 0.4 KB。usb.mod +約 0.2 KB、ohci.mod +約 0.1 KB。起動 FD: 部品は載せない (USB の部品と同じ)。kernel の増えは上の合計。
- KAPI は足さない。クラスの表は上限 8 (usb_internal.h の `USB_CLASS_MAX`)。hub と、部品の読み込みに成功した XGIP・鍵盤・大容量・マウス・HID パッドで最大 6、残り 2 枠は MIDI と音 (境目 7)。機器ごとの 64 B ×2 は今の `buf_alloc` の 64 B の塊 (ohci_dmamem.c の `ohci_buf_alloc`) から取り、頁 B の空き 2,048 B (usb-audio、境目 9) には触らない。
- **BSD-2 の表示**: umass_bbb.c と scsi_cmd.c は FreeBSD の umass.c・usb_msctest.c の手順を写すので、頭に元の著作権表示と BSD-2 の文を置き、THIRD_PARTY.md に行、両機種の LICENSES に原文を足す (検査 third_party_licenses)。今の ohci_*.c・usb_*.c は頭に出所だけで THIRD_PARTY.md に行が無い — 同じ形に揃えるかは PM。

## 10. 検査
| 段 | 新しい検査 (失敗は名前で出す) | 変異 (2 本まで) |
|---|---|---|
| B1 | host `usb_bulk_host` (ohci_sched・ohci_done・usb_xfer を偽のフレームの実行役で): `bulk_in_16k`・`bulk_out_16k`・`bulk_short_mid_td`・`stall_clear_halt_toggle`・`ext_buf_kept`・`ext_len_over_max` (start が断る)・`wait_ends_on_gone` | ext でも unsetup が緩衝を返す → `ext_buf_kept` / clear_halt が toggle を 0 にしない → `stall_clear_halt_toggle` |
| S1 | host `usbstor_bbb_host` (xfer の口の偽の機器): `cbw_layout`・`tag_increments`・`data_in_short_actual`・`data_stall_then_csw`・`csw_stall_retry_once`・`csw_bad_signature_reset`・`csw_tag_mismatch_reset`・`phase_error_reset`・`timeout_reset`・`cancel_no_reset`・`start_fail_ends` (各段で投入を失敗させ、どれも IDLE で終わる)・`start_after_close_refused`・`sense_changed`・`sense_reset_retried_once`・`sense_protect`・`atapi_cdb_12`・`cbi_iface_logged` | CSW の tag を比べない → `csw_tag_mismatch_reset` / data の STALL の後に clear_halt を送らない → `data_stall_then_csw` |
| S2 | host `usbstor_blk_host`: `attach_registers_ud0`・`probe_ua_retry`・`probe_no_medium`・`read_chunks_16k`・`read_out_of_range`・`detach_unmounted_unregisters`・`detach_mounted_keeps`・`detach_during_mount_keeps`・`umount_unregisters_gone`・`second_gets_ud1`・`replug_does_not_reuse_registered`・`attach_fail_closes_and_releases`・`detach_wait_ends_at_cancel_done`・`inner_first_stale`。guest `ppc_usb_stor` (QEMU mac99 + usb-storage、FAT32 の像を `ls`・`cat` で照合) | mount 中でも抜去で dev_unregister → `detach_mounted_keeps` / 16 KB で切らない → `read_chunks_16k` / 像の FD の印だけを見る → `inner_first_stale` |
| S3 | 同じ host に `write_chunks`・`write_no_resend`・`ro_from_mode_sense`・`ro_from_sense`・`flush_skips_clean`・`flush_illegal_no_sync`・`swap_latches_stale`・`umount_clears_stale`・`umount_swap_mount_first_try`・`swap_drops_dirty`・`flush_fails_when_gone_dirty`・`close_flushes_once`・`write_does_not_flush`・`reboot_syncs_first`。guest は書いた像をホストで照合 | stale を立てない → `swap_latches_stale` / dirty を見ずに毎回送る → `flush_skips_clean` |
| S4 | 同じ host に `sector_2048_chunks`・`cd_registers_cdN`・`cd_no_free_name`・`cd_swap_rereads_pvd`。guest `ppc_usb_cd` (ISO の像) | 2048 B でも 32 セクタで切る → `sector_2048_chunks` / CD を `ud` に登録 → `cd_registers_cdN` |
| S5 | `ext2_medium_select_host` に `usb_claims`・`usb_rejects_2048`・`format_mounted_ud_busy`。guest `ppc_usb_ext2` | USB の claims を見ない → `usb_claims` / mount 中の判定を LOOP だけに戻す → `format_mounted_ud_busy` |
- 触る既存: third_party_licenses (S1)、input_work_hid・xgip_host・hid_pad_host・usb_stat (`struct usb_xfer` の形)、block_module_pairs・gfx2_sync_package・deploy_generation (部品の数)、pc98_loop_mount (+regress)・atapi_mount (+regress) (vfs.c の umount と dev.c)、ext2_format_shell (S5)、ppc_dma_pool・b04_boot_lifetime。新しいソースの段は src_owner・build_sources・include_layers・link_layers・collection_contract・c_dialect・x86_pcat_common_compile。

## 11. 段分けと受入
| 段 | 中身 | 前提 | 大きさ | 並列 |
|---|---|---|---|---|
| B1 | §2 | 無し。usb-ehci の E0 はこの後 (境目 10) | 1 日 | fat-mod X1a・usb-midi M1 と並列 |
| S1 | §3 と食い違い 2 | B1 | 1 日 | X1a と並列 |
| S2 | §4 (読み、512 B、`ud` だけ) | S1、fat-mod の X1a (FAT で mount するため。名前の行は先に入る方が足す)。PowerMac は部品化 P2 の後 | 1 日 | — |
| S3 | §5 (vfs の flush の口と `sys_reboot` を含む) | S2。書いてよい媒体は §12 | 1 日〜1 日半 | usb-ehci と並列 |
| S4・S5 | §6 / §7 | S3 | 半日〜1 日 / 半日 | 互いに並列 |
- S2 では USB 上の像の内側から先に触る場合も §4 に従って失効させる。
**受入 (両機種で同じ手順。PC-98 は Ra266 — NP21/W は OHCI が無く「USB の部品の行が出ない」事だけ見る。PowerMac は QEMU mac99 と実機)**
1. S2: 挿す → `[usb] storage … rc=0` と `[usb] ud0: …` → `lsblk` に `ud0` → `mount /u ud0 fat` → `ls /u`・`cat` を PC で書いた中身と照合 → `umount /u` → 抜く → `lsblk` から消える。
2. S2: mount したまま抜く → §4 の表のとおり。
3. S3: `cp` で書く → コマンドが戻ったら (sync も umount もせずに) 抜いて PC で照合。別に `sync` → `umount` の道も。`umount` → 入れ替え → `mount` が 1 回目で通る。512 B の MO の現物は無いので実機では見ない (ユーザー 2026-12-24)。入れ替えて `ls` がエラー → `umount` → `mount` で新しい媒体。書き込み禁止のつまみで `cp` が失敗し媒体が変わらない。小さいファイル 100 本の `cp` と `rm` を USB メモリと MO で 1 回ずつ行い、かかった時間を見る。遅ければ `vfs_set_mtime` の後の flush を外す (失うのは時刻だけ)。
4. S4: MO 640 MB を `mount /u ud0 fat` で読み書き。USB の CD を `mount /cd1 cd1 iso9660` → `ls /cd1`。
5. 毎回: 鍵盤・マウスが転送の間も効く。書いてすぐ `reboot` しても書いた分が残る。S5 は `format ud0` → `mount /u ud0 ext2` → 読み書き → mount 中の `format ud0` が busy → `umount`。

## 12. 上書きしてよい媒体 (ユーザー 2026-12-24)
- 「３．用意は出来ると思います。ただ、MOは640MBしかありません。」— S3 は空の USB メモリ 1 本、S4 は MO 640 MB (2,048 B) 1 枚、S5 の `format ud0` は同じ USB メモリ。現物を受け取ってから、その物だけに書く ([D2])。
- 決まった物 (PM): flush は書いた FD を閉じる時に 1 回 (§5)。ext2 は区画なしの全体と `format ud0`、mount 中の format は断る (§7)。

## 13. 作らない物・未確認
- 作らない: 自動 mount、CBI と UFI (USB の FD)、複数 LUN (カードリーダは最初の口だけ)、UAS、READ CAPACITY(16) と 2 TB 超、機器ごとの癖の表 (FB の quirk)、排出と鍵の命令、部品の中の読みの控え・先読み、98 形式の区画、2048 B の ext2、USB の CD からの起動と cdinst (`cd0` に結ばれた道はそのまま)、HC の故障の後の戻し、起動の後の部品の読み込み、fat の自動の復帰 (境目 3)、CSW の residue の検査、MBR の区画の ext2、exFAT の受入 (fat-mod の host の試験)。
- 未確認: 池の残り (PC-98 で 16 KB が取れるか。実機の起動の後の空き頁を S2 の受入の前に見る)。層の検査が dev.c の割り込み禁止と、常駐 usb_parts.c の `usb_wait` を通すか。部品の実寸。QEMU の usb-storage で取り外せる媒体・2048 B・CD が出せるか (出せなければその項目は host と実機)。GET_MAX_LUN を送らないと動かない機器が在るか。FreeBSD の CAM (scsi_da) の側は手元の写しに無い (種類 07h の扱いと 60 秒の既定は未照合)。SCSI・BOT の規格の原文は手元に無い。SCSI の sense key 6 の命令を出し直してよい事 (規格の原文)。OHCI の bulk が実機で通るか (usb-midi の M1 が先に見る)。PowerMac で USB の CD と netcd が `cd0` を取り合う順。
