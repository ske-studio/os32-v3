# USB の音の再生 (UAC1) — usbaudio.mod (TASK_USB_CLASSES の段 A1〜A4)

> 状態: **現行 (2026-12-24)** — 設計は確定、実装は未着手。既定の音の出口は A (USB が在る間は PCM を USB、FM と ADPCM のチップは本体) とユーザーが 2026-12-24 に決めた (DECISIONS U114)。返事待ちは無い。段の状態は票 TASK_USB_CLASSES が持つ。
> 出所: fable が起草し、Opus と sol がレビューした。確定 2026-12-24。

録音・UAC2・feedback の端点・2 台同時は作らない (§11)。整数だけ。測定・計数は入れない。芯は [USB_DESIGN](USB_DESIGN.md)・[USB_PARTS_DESIGN](USB_PARTS_DESIGN.md)、並ぶ設計は [USB_STORAGE_DESIGN](USB_STORAGE_DESIGN.md) (以下 usb-stor)・[USB_EHCI_DESIGN](USB_EHCI_DESIGN.md)・[USB_MIDI_DESIGN](USB_MIDI_DESIGN.md)。「境目 N」は票 TASK_USB_CLASSES の「設計どうしの境目」の N 番。
手本: `FB:` = FreeBSD f22d6599 の sys/dev/usb、`UA:` = 同じ版の uaudio.c (BSD-2)。規格: USB Audio Class 1.0 (Audio Devices 1.0・Audio Data Formats 1.0、usb.org)、OpenHCI 1.0a。

## 0. 実物の確認と、計画・票との食い違い
| # | 物 | 実物 (file:line) | 計画・票との違い |
|---|---|---|---|
| 1 | 512 B を越える構成記述子 | usb_enum.c の `usb_enum_step` が 512 に切り、usb_cfgparse.c の `usb_cfg_parse` が切れ目を INVAL にする | 「読めない」でなく**機器ごと失敗**。HID 付きの音の機器は今 HID も動かない |
| 2 | 複数の interface | 縛りは `USB_DEV_IFACE_MAX 4` (usb_core.h)。クラスは `d->cfg` を自分で歩く (hid_iface.h) | 芯に束ねる仕組みは要らない。FB の parent_iface (FB:usb_device.c:1336・1410) の役は match で果たす |
| 3 | alt | alt 0 しか登録しない (usb_cfgparse.c の `usb_cfg_parse`)。SET_INTERFACE は `usb_ctrl_async` で出せる | 芯に足すのは記述子の歩きの口 1 本 |
| 4 | isochronous | 番兵 `sentinel[0]` (ohci_init.c の `tree_init`)、`OHCI_CTL_IE` (ohci_init.c の `ohci_start`) は在る。無いのは ITD と型の枝 (ohci_sched.c の `ohci_xfer_alloc`) | 1 xfer = 8 枠 = ITD 1 個で約 140 行 (票は 250) |
| 5 | DMA | 頁 B の後ろ 2,048 B が空き (ohci_priv.h の頁 B の STATIC_ASSERT)。PC-98 の池は 21 / 32 頁が予約 (kernel_boot_memory.inc) | 頁 B の空きは A1 の物 (境目 9) |
| 6 | 完了の検出 | 100 Hz の `usb_service` だけ (usb_service.c)。PC-98 は予算の無い tick を idle へ回す (usb_resident.c の `usb_tick`) | FB の 4 ms × 2 本 (UA:98・157) では切れる |
| 7 | SndBackend | `hw_pos` の後ろの区切りは中核が消す (snd2_seg.c の `snd2_seg_observe`)、先に埋まるのは lead 区切り (`refill`)。溜めは `(lead + 1) × period` (snd2_caps.c の `snd2_validate_open`)。pcm86 が同じ「自分で押し出す」形 (pcm86_hw.c の `push`・`hw_ack`・`service`) | 1 回に読む量は 256 frame 以下。1 回の service で読む量 (2 本 = 16 ms) が `lead × period` を越えない流れは切れない。積んでおく深さ (4 本 = 32 ms) は溜めに縛られない |
| 8 | 既定の出口 | `select_default` は登録の時だけ (snd2_reg.c の `select_default`・`snd2_register`)。`sndl_open` は既定を見ない (pump.c) | USB を挿しても内蔵が先、抜くと既定が無くなる |
| 9 | 開かれる率 | 44100・22050 だけ (snd2_v1.c の `pcm_open`、soft_opna.c の `soft_output`) | QEMU は 48 kHz だけ (未照合) → 率の変換が要る |
| 10 | PowerMac | USB は静的 (modules.mk の `MOD_usb_ON`、input_keymap_backend.c の `pm_usb_boot`) | A4 は静的に入れ、P2 が部品へ移す |
| 11 | 番号・表 | 27 は予約どおり。クラスの表は上限 8 (usb_internal.h の `USB_CLASS_MAX`)。hub と、部品の読み込みに成功した XGIP・鍵盤・大容量・マウス・HID パッドで最大 6、残り 2 枠は MIDI と音 (境目 7・8) | — |
| 12 | `ver` の SND 行 | 52 桁に全部の名前を並べる (両機種の ver_backend.c) | 3 台目で切れる → PM 決定 (§10) |

## 1. 線引き — UAC1 だけ
| 条件 | 扱い | 出所 |
|---|---|---|
| class 01・subclass 01・**protocol 00**、AC ヘッダの bcdADC < 0x0200、`d->speed == USB_SPEED_FULL` | 合う | UA:874-917、UA:1927・1951-1957 |
| protocol 20h・30h、bcdADC ≥ 0x0200 | 合わない (今の `unsupported class=` の行)。版は速度でなく記述子で決まる | — |
| subclass 03 (MIDIStreaming) | 触らない (usb-midi)。FB は uaudio が抱える (UA:1884-1899) が写さない | — |
- usb-ehci との境目: EHCI は iso の端点を持つ高速の機器を OHCI へ渡す (usb-ehci §1) ので、EHCI が入った後も全速の UAC1 として鳴る。こちらは速度と protocol を見るだけ。

## 2. 段 A1 — 芯の土台 (宣言は全部ここで入れ、A2 と A3 を並列にする)
```c
/* sys/dev/usb/usb_core.h */
#define USB_DEV_IFACE_MAX 8u                 /* 4 → 8 */
#define USB_CFG_BIG 2048u                    /* 新設。頁 B の 2048〜4095 の 1 個 (探索は HC に 1 本) */
#define USB_ISO_FRAMES 8u                    /* 新設 */
struct usb_xfer { /* 今の欄の後ろ */ u8 nframes; u16 frlen[USB_ISO_FRAMES], start_frame; };  /* iso だけ。len = frlen の和 */
struct usb_iso_clock { u16 next; u8 synced; };                                              /* 新設。端点ごとにクラスが持つ */
static inline u16 usb_iso_start(struct usb_hc *hc, struct usb_iso_clock *c, u8 n)           /* FB:usb_transfer.c:3711-3766 (frame_ms 1) */
{   u16 now = hc->ops->frame(hc), delta = (u16)(c->next - now);
    if (!c->synced || delta < 1 || delta > 0x7fff) { c->next = (u16)(now + 2); c->synced = 1; }
    u16 s = c->next; c->next = (u16)(s + n); return s; }
/* sys/dev/usb/usb_desc.h */
#define USB_CLASS_AUDIO 1u
static inline const u8 *usb_desc_next(const u8 *cfg, u32 len, const u8 *p)   /* 新設。FB:usb_parse.c:73-102。p = 0 で先頭、終わりで 0 */
{   const u8 *q = p ? p + p[0] : cfg; u32 o = (u32)(q - cfg);
    return o + 2 <= len && q[0] >= 2 && q[0] <= len - o ? q : 0; }
```
```text
EX_A4 (usb_enum.c の usb_enum_step):
  phase 0  512 の塊で 9 B を読む (今のまま)。長さ 9 未満・2048 超 → cfg_failed(CFG_DESCRIPTOR) (切らない)。512 以下 → phase 1。越える → 512 の塊を返して phase 2
  phase 2  (新) BIG の塊を取る。取れなければ今の resource_deadline の道 (1 秒で cfg_failed(CFG_BUFFER))。取れたら phase 1。9 B は読み直さない
  phase 1  今のまま (e->cfgbuf が 512 でも BIG でも同じ。返すのも今の終わりの所と cfg_drop)
```
- ohci_dmamem.c・ohci_priv.h: `struct ohci_block cfgbig` を頁 B の 2048 に切る。`ohci_buf_alloc` に「512 < size ≤ 2048」の枝、`ohci_buf_free` の表に 1 行、STATIC_ASSERT を直す。usb_req.c の `usb_ctrl_async` は `len > USB_CFG_BIG` に。usb_cfgparse.c は変えない。
- alt の土台はこれだけ: クラスが `usb_desc_next` で alt ≥ 1 を歩き、SET_INTERFACE は `usb_ctrl_async`。`f->alt` は書き換えない。`usb_desc_next` は usb-midi・usb-stor も使える (先に入った方が足す)。

## 3. 段 A2 — OHCI の isochronous OUT
```c
/* ohci_regs.h 新設。OpenHCI 1.0a §4.3.2、FB:ohci.h:145-173 */
struct ohci_itd_hw { le32_t flags, bp0, nextitd, be; u8 offset[8][2]; } __attribute__((aligned(32)));
#define OHCI_ITD_FC(n)   (((n) - 1u) << 24)
#define OHCI_ITD_NOINTR  (7u << 21)
#define OHCI_ITD_OFFS(o) (0xe000u | (o))
/* ohci_priv.h: struct ohci_dma_set の後ろに */ struct ohci_itd_hw *itd; u32 itd_bus;   /* iso の時だけ。first・last・status_td は 0 */
```
| 所 | 中身 | 手本 |
|---|---|---|
| ohci_dmamem.c | `size == 32 && align == 32` の枝を 64 B の枝より前に置き、`out->size = 32` を入れる: 偶数番の 16 B の塊 2 個を対で取る (先頭 1312 は 32 の倍数)。`ohci_buf_free` は `d->size == 32` なら番地の合った塊と**次の塊**を戻す | FB:ohci.h:45 |
| `ohci_xfer_alloc` | `USB_EP_ISO` を許す (full だけ)。組ごとに ED 1 個と `usb_dmamem_alloc(hc, 32, 32)` の ITD 1 個。TD の列は取らない | FB:ohci.c:2391・2443 |
| `ohci_xfer_free` | `set->itd` が在れば `{ itd_bus, itd, 32 }` で返す (今の `ohci_free_record` は 16 B 固定なので使わない) | — |
| `ohci_xfer_enter` | iso の枝 (下)。ITD と ED を `ohci_sync(…, USBP_TO_DEV)`。`anchor` は `&m->sentinel[0]`。CLF/BLF は書かない | FB:ohci.c:1819-1971 |
| `check` (ohci_done.c) | 判定は今と同じ (HeadP と TailP の一致)。iso は TD を歩かず `actual = len`・`error = USB_X_OK`・toggle に触らない。外すのは今の `ohci_xfer_close_done` | FB:ohci.c:1021-1039・717-765 |
```text
iso の enter:  nframes が 1〜8 でない、(buf.bus & 0xfff) + len > 4096 → -USB_E_INVAL
  itd.flags = CC 未着手 | OHCI_ITD_NOINTR | OHCI_ITD_FC(nframes) | start_frame      /* FB:1884-1888 */
  itd.bp0 = buf.bus & ~0xfff;  itd.be = buf.bus + len - 1;  itd.nextitd = 0
  off = buf.bus & 0xfff;  各枠 i: le16_wr(offset[i], OHCI_ITD_OFFS(off)); off += frlen[i]   /* FB:1911-1916 */
  ed.flags = addr | ep << 7 | OHCI_ED_DIR_OUT | OHCI_ED_ISO | mps << 16;  tailp = 0;  headp = itd_bus   /* FB:1951-1965 */
```
- 手本から外す 3 点: (1) 最後の ITD の割り込み (FB:1932-1935) は使わず全部 NOINTR (処理は 100 Hz の service だけ)。(2) 2 頁にまたがる枝 (FB:1903-1909) は写さない。(3) 枠ごとの完了の長さ (FB:740-757) は OUT では使わない。
- 遅れた ITD は HC が完了として返す。付け直しは `usb_iso_start` の 2 枠先。ED 2 組・`curr_set` の入れ替え・unsetup の 2 枠待ちは今のまま。

## 4. 段 A3 (前半) — 記述子と形式・音量の選び方
`int uaudio_desc_pick(const u8 *cfg, u32 len, u8 ac_iface, struct uaudio_fmt *out);` — 0 = 採れた、-USB_E_INVAL = 再生できる形が無い。確保も USB の呼び出しもしない。
| 選ぶ物 | 決まり | 手本 |
|---|---|---|
| 候補 | class 01・subclass 02 の alt ≥ 1 で、AS_GENERAL (wFormatTag 0001h)・FORMAT_TYPE I (bSubframeSize 2・bBitResolution 16、ch 1 か 2)・iso OUT の端点・CS の端点が揃い、下の率が 1 つ採れる物 | UA:1819-2132 |
| 率 (候補ごとに 1 つ) | 一覧から 44100 → 48000 → 48000 以下で最大。連続の幅は 44100 → 48000。**`mps >= ((rate + 999) / 1000) × ch × 2`** を満たさない率は飛ばす (mps の上限は無い) | UA:2082-2099 |
| 候補の順 (上が先) | ch 2 > 1 → 率が 44100 > 48000 > ほか → adaptive・synchronous > asynchronous → alt の番号が小さい | UA:2101-2116・2432-2436 |
| 端点 | `out->epd_off` = 端点記述子の `cfg` の中の位置。`usb_xfer_setup_ext` には `d->cfg + epd_off` を渡す | usb_xfer.c の `usb_xfer_setup` |
| 音量の unit | AS_GENERAL の bTerminalLink の Input Terminal から bSourceID を下流へ 8 歩まで辿り、Volume か Mute を持つ最初の Feature Unit。FB の全体の解析 (UA:4411-5256) は写さない | UA:3739-3830 |
| Volume の相手 | bmaControls の ch 1 と ch 2 の両方に Volume (bit 1) → 左右別 `{1, 2}`。無くて master (ch 0) に在る → `{0}` (値は左右の大きい方)。どれも無い → 写しの輪で `s * g >> 8` (g = v × 256 / 100) | UA:3758-3830 |
| Mute の相手 | master の Mute (bit 0) → `{0}`、無くて ch 1・2 に在る → `{1, 2}`、無ければ使わない | 同上 |
| 範囲 | attach で Volume の最初の相手に GET_MIN・GET_MAX。読めない・max ≤ min は上の写しの輪へ | UA:3375-3390・5258-5329 |

| 要求 (全部 ep0) | bmRequestType・bRequest | wValue | wIndex | 長さとデータ |
|---|---|---|---|---|
| GET_MIN / GET_MAX | A1h・82h / 83h | 02h << 8 \| ch | fu << 8 \| ac_iface | 2 B、符号付き 16 bit (UA:5483) |
| 音量 | 21h・01h (SET_CUR) | 02h << 8 \| ch | 同上 | 2 B = `min + (max - min) * v / 100` (UA:5496-5517) |
| Mute | 21h・01h | 01h << 8 \| ch | 同上 | 1 B = 左右とも 0 の時 1、ほかは 0 (音量を変えるたびに両方を送るので、戻す時に解ける) |
| 率 | 22h・01h | 0100h | 端点の番地 | 3 B。CS の端点の bmAttributes bit 0 が立つ時だけ。誤りは無視 (UA:1548-1549・5422-5440) |
| alt | 01h・0Bh (SET_INTERFACE) | alt | as_iface | 0 (UA:1456・1478) |

## 5. 段 A3 (後半)・A4 — usbaudio のクラスと SndBackend
```c
/* sys/dev/usb/uaudio.h (新設、部品の中だけ) */
#define UAUDIO_XFERS 4u
#define UAUDIO_SLICE 2048u                   /* 面 8 KB を 4 つに。送るのは最大 8 × 192 B。頁をまたがない */
#define UAUDIO_RING  4096u                   /* frame */
struct uaudio_fmt { u16 epd_off, mps; u8 as_iface, alt, ep, ch, freq_ctl, ac_iface, fu, vol_ch[2], nvol, mute_ch[2], nmute; u32 rate; i16 vmin, vmax; };
struct uaudio {                              /* 部品の static 1 個 */
    struct usb_dev *d; struct usb_iface *f; int dev;        /* d = 0 は空き。dev = snd2 の番号、-1 = 未登録 */
    struct uaudio_fmt fmt; struct usb_dma area, cbuf; u8 *ring;   /* area は init、ring は最初の attach で取り、どちらも返さない */
    struct usb_xfer x[UAUDIO_XFERS]; struct usb_iso_clock clock;
    u32 rd, phase, step16, pkt_acc; i16 prev[2];            /* rd = 輪から写し終えた位置 (0〜4095) */
    u8 stage, gone, dead, opened, want_run, running, inflight, quota, ctrl_busy, alt_now, rate_set, vol_dirty, vl, vr; u32 quota_ms;
};
int usbaudio_module_init(const struct usb_class **out);     /* usb_driver_contract.h に 1 行。usbp_dma_alloc(8192, 4096) が取れなければ負 → 部品は読まれない */
static void uaudio_unreg(struct uaudio *u) { if (u->dev >= 0 && !snd2_unregister((u32)u->dev)) u->dev = -1; }
static void uaudio_leave(struct uaudio *u) { if (!u->gone) { u->gone = 1; u->want_run = 0; } uaudio_unreg(u); }   /* 開いている流れは中核が畳む */
```
**持ち主と match・attach・抜去** — 状態を変えるのは `f->sc == &unit` の interface (AC) だけ。
| 口 | 中身 |
|---|---|
| match | §1 の AC。または subclass 02 (AS) で `unit.d == d && unit.f->sc == &unit` (同じ機器の AC が持ち主)。FB の `usbd_set_parent_iface` (UA:1911-1917) の役 |
| attach (AS) | 何もせず 0。`f->sc` は 0 のまま |
| attach (AC、-USB_E_BUSY で続き) | 初回 (`f->sc != &unit`): 最初に `dead` なら -USB_E_NOMEM。次に `unit.d` が在れば、`gone` なら -USB_E_BUSY (前の機器の release 待ち)、でなければ **-USB_E_NOMEM (1 台目に触らない)**。`unit.dev >= 0` (gone の残り) は `snd2_unregister`、負なら BUSY。→ `f->sc = &unit` → `unit.d = d; unit.f = f;`、area・ring・dead・dev 以外の欄を全部 0 に戻す (gone・opened・want_run・running・inflight・ctrl_busy・alt_now・rate_set・clock) → `uaudio_desc_pick` → cbuf (64 B) → GET_MIN → GET_MAX → `usb_xfer_setup_ext(d, f, d->cfg + epd_off, 1536, &x[i])` を 4 本、`x[i].buf` = 面の切れ端 → ring が無ければ `usbp_mem_alloc(16384)` → `snd2_register` → 行 2 本 |
| 途中の失敗 (負の戻り・確保の失敗) | `usb_ctrl_async`・`usb_xfer_setup_ext`・`usbp_mem_alloc`・`snd2_register` のどれが負でも、その値で attach を終える: 済んだ xfer を `usb_xfer_unsetup_begin`、`usb_ctrl_cancel_owner`。cbuf は release。芯が unsetup を待って release を呼ぶ (usb_enum.c の `usb_enum_step`) |
| detach・gone・release | `f->sc != &unit` なら何もしない (AS にも呼ばれる、usb_detach.c の `usb_free_device_step`)。detach = `uaudio_leave` + xfer 4 本の unsetup + 制御の取り消し。gone = `uaudio_leave`、HC が DEAD なら `dead = 1`。release = もう 1 回 `snd2_unregister` (下) → cbuf を返す → `f->sc = 0; unit.d = 0` |
- `snd2_unregister` が BUSY なのは前景が open・close の数命令の中に居る時だけ (snd2_reg.c の `snd2_unregister`)。release は 2 枠以上後の service なので、そこで通る。残っても次の attach の頭で外す。輪と面は返さないので、中核が輪を握ったままでも壊れない。gone の unit の口は旗に触るだけ。
- 行: `[usb] usbaudio %u:%u.%u addr=%u iface=%u rc=%d` と、成功の時 `[usb] usbaudio addr=%u rate=%u ch=%u alt=%u ep=%02x vol=%u` (引数 6 つまで)。

**SndBackend** (snd2_int.h の `struct SndBackend`)。前景から呼ばれる口は旗を立てるだけで、芯を呼ぶのは service の中 (class の `tick` と xfer の `done`) だけ。
| 口 | 中身 | 戻り |
|---|---|---|
| caps | 44100・22050・48000 の 16 bit 2 ch S16LE、period 256〜2048、ring_frames 4096、volume_steps 100、latency_min_us 32000 | 0 |
| hw_open | gone・`d == 0` なら OS32_ERR_IO。`step16 = (流れの率 << 16) / 機器の率`、`opened = 1`、**`vl = vr = 100; vol_dirty = 1`** (pcm86_hw.c の `hw_open` と同じ)、`*ring = u->ring` | 0 |
| hw_start | `want_run = 1`、`rd = phase = pkt_acc = 0`、`prev = {0, 0}` | 0 |
| hw_pos | `*frame = u->rd`。gone なら -1 | 0 |
| hw_stop(closing) | `want_run = 0` (補充をやめる。積んだ分は鳴り終える) | closing なら 0、再同期は `inflight ? 1 : 0` |
| hw_release / hw_ack / hw_volume | `opened = 0` (待たない) / 要因なし / `vl`・`vr` を覚え `vol_dirty = 1` | 0 |
```text
止める条件 (tick・done・pump の頭): gone、または d->state == DEV_DETACHED (芯は detach より先に立てる、usb_detach.c の usb_free_device_step) → 何もせず戻る
tick (10 ms):  ctrl_busy でなければ 1 つ選んで usb_ctrl_async。**0 が返った時だけ ctrl_busy = 1** (負は callback が来ない usb_req.c の usb_ctrl_async → 何も変えず次の tick)。完了で ctrl_busy = 0
    want = opened ? fmt.alt : 0;  alt_now != want かつ inflight == 0 → SET_INTERFACE。0 が返った時に alt_now = 0xff (どちらでもない)、rate_set = 0。完了で alt_now = want
    alt_now かつ freq_ctl かつ !rate_set → 率、完了で rate_set = 1 (誤りも 1)。vol_dirty → 組の頭で vol_dirty = 0 にして vl・vr を控え、その控えで音量と Mute を相手ごとに 1 つずつ送る。
    途中で立った vol_dirty は、組の後にもう 1 組送る
  ready = (alt_now == fmt.alt) かつ (rate_set || !freq_ctl)。ready かつ want_run の時:
    running == 0 (始め):  clock.synced = 0;  running = 1
    inflight < 4 かつ quota の間、空いている xfer を pump して quota-- (始めは 2 本、次の tick で 4 本まで。start が負だった分もここで入る)
  tick の終わりに now_ms - quota_ms >= 8 なら quota = 2; quota_ms = now_ms   /* usb_wait が service を続けて回しても、10 ms に 2 本 (16 ms) まで */
done(x):  inflight--;  止める条件;  ready かつ want_run かつ inflight < 4 かつ quota なら pump(x)、quota--、want_run でなければ running = inflight != 0;  snd2_advance(dev | SND2_ADVANCE_PI)
pump(x):  枠 i の frame 数 = rate / 1000、`pkt_acc += rate % 1000` が 1000 以上なら 1000 を引いて +1 (UA:2559-2584)。8 枠ぶんを下の式で切れ端へ
          nframes = 8、frlen[]、len、start_frame = usb_iso_start(hc, &clock, 8);  usb_xfer_start が **0 の時だけ inflight++** (負は HC が止まった・抜けた時 usb_xfer.c の usb_xfer_start。続きは止める条件)
1 frame を作る (率が違う時。同じ時は輪から写すだけで rd を進める):
    b = 輪の rd の frame (le16_rd);  各 ch: out = prev[c] + (((i32)(b[c] - prev[c]) * (i32)(phase >> 1)) >> 15)        /* 積は 2^31 未満 */
    1 ch の機器は (out[0] + out[1]) >> 1。unit の無い機器は (out * g) >> 8。le16_wr で書く
    phase += step16;  phase >= 0x10000 の間: phase -= 0x10000、prev = b、rd = (rd + 1) & 4095、b = 輪の rd、読んだ数++
    読んだ数が 256 に達したら snd2_advance(dev | SND2_ADVANCE_PI) を呼んで 0 に戻す (中核が後ろを消し、先を埋める。margin で断られないよう PI で呼ぶ、pcm_hw.c の advance と同じ)
```
- 始めの直後に tick が 1 回抜けると、短い無音が入り得る (libos32snd の文書に 1 行)。
- `lead × period` が 16 ms 未満の流れ (例: 44.1 kHz の 256・lead 1 = 5.8 ms、512・lead 1 = 11.6 ms) は**途切れ得る** (1 回の補充が最大 16 ms で、溜めは区切り単位でしか空かないため)。libos32snd の文書に「USB の出口では `lead × period` を 16 ms 以上に」を書く。v1 と soft OPNA (256 × 7、22.05 kHz = 81 ms) は当たらない。
- **再 open** (前の曲の xfer が残っている時): 待たない・BUSY も返さない。xfer の中身は start の時に決まっていて、done は「空いた」の合図なので、新しい流れの補充はそのまま前の曲の残りの後ろの枠へ続く (`clock` は続き、`running` も 1 のまま)。alt 0 へ戻す途中だった時は、tick が alt → 率 → 補充の順にやり直す (2〜3 tick)。ABORT の後すぐ開くと、前の曲の残り (最大 32 ms) が鳴り得る。
- **位置と終わり**: `played` は「機器へ積んだ位置」で、音は最大 32 ms (4 本 × 8 ms) 遅れる (中核が `hw_pos` の後ろを消すので、鳴り終えた位置は返せない)。DRAIN の close はその分早く戻るが、積んだ分は切らずに鳴り終え、その後に tick が alt 0 へ戻す。ABORT も同じ道で、止まるまで最大 32 ms 鳴る。
- 再同期: `hw_stop(0)` が 1 の間、中核は次の `snd2_advance` で見直す (snd2_stream.c)。最後の done が `inflight` を 0 にしてから呼ぶ。立ち上がりの 2〜3 tick は輪の一周 (85 ms 以上) より短い。

## 6. 既定の出口と、挿した・抜いた時 (両機種で同じ。未決 1 の推奨の形で書いてある)
決まり: **USB の音が在る間はそれが既定。無ければ今の決まり (内蔵)。鳴っている流れは動かさない。**
| 場面 | 鳴っている曲 | 次に開く流れ |
|---|---|---|
| 内蔵で鳴っている時に挿す | そのまま内蔵で最後まで | USB |
| USB で鳴っている時に抜く (アプリ、libos32snd) | 止まる。次の書き・位置の問いが OS32_ERR_STALE (snd2_stream.c の `lookup`)。libos32snd は扱い済み (pump.c の `close_stream`・`sndl_close`) | 内蔵 |
| 同 (mucom の soft OPNA) | `soft_opna_room` が負を返す (soft_opna_run.c)。そこで終わるかは未確認 → 受入 2 で見る | 内蔵 |
| 起動の時から挿さっている | — | USB (列挙の後) |
| FM の実チップ (86・118 の OPN) と **ADPCM の補い** | **内蔵のまま** (`fm_adpcm_output` は pcm86 と cs4231 だけを選ぶ、fm_adpcm.c)。USB へ行くのは PCM (アプリ、v1、soft OPNA) | — |
```c
/* snd2_reg.c の select_default: 輪の中に */ if (!kstrcmp(d->info.driver, "usbaudio")) usb = d;   /* 輪の後に */ if (usb) best = usb;
/* snd2_unregister の `d->be = 0; d->ctx = 0;` の後に select_default(); */
/* snd2_stream.c の snd2_open_mode: validate から `s->closing = 1` までを irq_save で囲む (間に抜去が入ると d->be が 0 になる) */
/* userland/lib/snd/pump.c sndl_open: 1 巡目は SND2_DEV_DEFAULT の装置だけ、開けなければ今の枠の順 (既定は飛ばす) */
```

## 7. 触るファイルと行数・大きさ (全部見積もり)
| 段 | ファイル | 行 |
|---|---|---|
| A1 | usb_core.h・usb_desc.h・usb_enum.c・usb_req.c・ohci_dmamem.c・ohci_priv.h | +60 |
| A2 | ohci_regs.h・ohci_priv.h・ohci_dmamem.c・ohci_sched.c・ohci_done.c | +140 |
| A3 | sys/dev/usb/uaudio.h・uaudio_desc.c (170)・uaudio.c (380)・usbaudio_body.c (15) — 全部新設 | +590 |
| A4 | sys/conf/modules.mk・tools/module_schema.py (行 27、`dependencies=(14,)`)・tools/prototypes/usbaudio_imports.def・usb_driver_contract.h・sys/platform/pc98/usb_load.c・kernel_boot_memory.inc (池の式に 2 頁)・sys/platform/powermac/input_keymap_backend.c・snd2_reg.c・**snd2_stream.c**・userland/lib/snd/pump.c・build/core.yaml・config.h・ownership.mk・tools/ci/replay・第三者の許諾の一覧 | +140 |
- PowerMac (P2 まで): `pm_usb_boot` の `pm_usb_platform_init` の後・`pm_usb_scan` の前に `if (!usbaudio_module_init(&cls)) usb_class_register(cls);`。init を通さないと面が取られない。
- 大きさ: usbaudio.mod は text 約 6.5 KB・ファイル 約 10.5 KB・3 頁。usb.mod 約 +0.2 KB、ohci.mod 約 +0.8 KB、常駐 約 +0.3 KB。挿した後は輪 16 KB が残る。16 B の塊は 24 個 / 174。起動 FD は 0。DMA の池は音 +2 頁。USB の設計を全部入れた時の数は次の表 (4 KB の頁)。

| 機種 | 今 | 音 | 大容量 | EHCI | 合計 |
|---|---|---|---|---|---|
| PC-98 の予約の上限 (OHCI 3 台) | 21 | 2 | 4 | 2 | 29 / 32 |
| Ra266 の実際 (OHCI 2 台) | 19 | 2 | 4 | 2 | 27 / 32 |
| PowerMac QuickSilver (USB 専用の 16 頁) | 6 (HC の枠 3 台) | 2 | 4 | 4 (EHCI 2 + OHCI の枠が 3 → 4 の 2) | 16 / 16 |
| PowerMac mac99 (OHCI 1 台) | 2 | 2 | 4 | 2 | 10 / 16 |

QuickSilver が残り 0 になるのは、HC が 5 台 (OHCI 4 + EHCI 1) 立ち、USB の大容量の機器をつないでいる間だけ。大容量の 4 頁は挿した時に取り、最後の 1 台を抜くと返す。ちょうど収まるので失敗はしないが、次に頁を足す物は入らない。QuickSilver の内蔵 OHCI の数は未確認。

- import: `usb_xfer_setup_ext`・`usb_xfer_start`・`usb_xfer_unsetup_begin`・`usb_ctrl_async`・`usb_ctrl_cancel_owner` (渡し役)、`usbp_mem_alloc`・`usbp_dma_alloc`・`usbp_log`、`snd2_register`・`snd2_unregister`・`snd2_advance`。

## 8. 検査
| 検査 | 見る事 (失敗の名前) |
|---|---|
| xgip_host・input_work_hid・hid_pad_host・usb_stat・block_module_pairs (既存、A1) | 欄と IFACE 8 で今の期待が変わらない。足す例: 700 B の構成が全部読める (`long_config: whole`)、BIG が塞がっている間は待って読む (`long_config: big wait`)、5 番目の interface が付く (`iface_limit: fifth`) |
| ohci_iso_host (新、A2) | ITD の SF・FC・bp0・be・offset、ED の ISO と OUT、番兵 0 の後ろ、完了で外れる、頁またぎを断る、**setup と unsetup を 10 回くり返して塊の空きが元に戻る** (`iso_itd: fields`・`iso_ed: periodic list`・`iso_free: blocks returned`) |
| uaudio_desc_host (新、A3) | 例 6 つ: 48 kHz だけの 2 ch、44100 と 48000、96 kHz まで並ぶ mps 384 の DAC (44100 を採る)、UAC2・24 bit だけ・録音だけ (断る)。unit の辿りと相手 (`pick: rate order`・`pick: mps fits rate`・`pick: uac2 refused`・`pick: feature unit`) |
| uaudio_pump_host (新、A3、中核は実物) | 枠の並び、xfer をまたぐ標本の連続、率の変換の長さ、**輪の折り返し** (2 秒流す)、**音量を呼ばずに開いて音が出る**、**44.1 kHz の 1024・lead 1 (23 ms) は切れない・256・lead 1 (5.8 ms) は切れる** (アプリの代役は 10 ms ごとに満杯まで書く、tick は抜けない)、**2 台目を断り 1 台目が鳴り続ける**、**制御・start の確保の失敗の後に続く**、**閉じた直後の再 open がつながる**、**制御の待ちの間の抜去**、**抜いて挿し直して鳴る**、抜去で STALE (`pump: packet pattern`・`pump: ring wrap`・`pump: default volume`・`pump: short cap`・`pump: second device`・`pump: alloc fail`・`pump: reopen`・`pump: replug`・`pump: unplug stale`) |
| pcm_default (既存を広げる、A4) | USB を登録すると既定が移る、外すと戻る (`PCM default: USB after plug`・`PCM default: back after unplug`) |
| deploy_generation・gfx2_sync_package・third_party_licenses・pcm_boot_order・ppc_usb_lan・b04_boot_lifetime・ppc_dma_pool (既存) | 部品の行 27・配布・許諾・PowerMac の 1 行で落ちない |
| ppc_usb_audio (新、A4、QEMU mac99) | §9 の受入 1〜3 を wav で照合 |
- 変異 (段 2 本まで): A1 = BIG へ替える条件を外す / IFACE を 4 に戻す。A2 = `start_frame` を入れない / 2 塊目を戻さない。A3 = `>= 1000` を `> 1000` に / `& 4095` を外す。A4 = `if (usb) best = usb;` を消す / unregister の `select_default()` を消す。

## 9. 段分けと受入
| 段 | 中身 | 前提 | 大きさ |
|---|---|---|---|
| A1 | §2 | usb-ehci の E0 と直列 (境目 10)。usb-midi M1 は独立 | 半日 |
| A2 | §3 | A1。usb-stor の B1 と同じ ohci_sched.c なので直列 (順は問わない) | 1 日 |
| A3 | §4・§5 のソースと host の検査 | A1 と、B1 の `usb_xfer_setup_ext`。A2 と並列 | 1.5 日 |
| A4 | 部品 27・既定の選び・中核の 2 か所・sndl_open・PowerMac・文書・QEMU の検査 | A2・A3 | 1 日 |
**受入 (利用者の入口、両機種で同じ手順)** — QEMU mac99 は `-device usb-audio` を wav の出口へ、挿抜は device_add・device_del。PC-98 は実機 Ra266 (ノートに依頼、物理操作は個別承認)。
木の中に v1 の `pcm_*` を呼ぶ利用者アプリは無い。固定曲の作り方と参照 PCM は [SND-SOFT-GAP の受入台本](../../../tools/sound/snd-gap/pc98emu-acceptance.md) を参照。

1. 起動の後に挿す → `[usb] usbaudio … rc=0` と形式の行。`mucom play /tmp/finite.muc` (soft OPNA) が USB から鳴る (QEMU: 固定曲の参照 PCM に対して長さ ±2 %、零交差 ±1 %)。終わってすぐもう 1 回鳴らしてもつながる。
2. `mucom play` (soft OPNA) の再生中に抜く → シェルへ戻れる。続けて鳴らすと内蔵。
3. 内蔵で再生中に挿す → 最後まで内蔵。終わってから鳴らすと USB。
4. `mucom` (soft OPNA の機械・PowerMac) が USB から鳴る。音量を呼ばないアプリでも音が出る。
5. 実機だけ: 手持ちの DAC・スピーカで 1〜4 を耳で。HID 付きの機器 (ヘッドセット) で行が崩れない。

## 10. 未決と、PM が決めた事
| # | 物 | 中身 |
|---|---|---|
| 未決 1 (ユーザー) | 内蔵と USB が両方在る時の既定 | **A (推奨)**: USB が在る間は USB、抜けば内蔵、鳴っている曲は動かさない (§6) / B: いつも内蔵で、USB は設定で選ぶ (設定の項目が要る) / C: 挿した時に曲を USB へ移す (形式が違うと移せない) |
| 決定 (PM) | `ver` の SND 行 | 既定を先頭にし、入らない分は `+1`。A4 で pcm_default の期待と一緒に直す |
| 決定 (PM) | 外部緩衝の口 | usb-stor の B1 の `usb_xfer_setup_ext`・`ext_buf`・`max_len` と渡し役を使う。**A3 が B1 より先に入る時は、B1 のうちこの口だけを先に出す** (中身は B1 の §2 のまま)。 |

## 11. 作らない物・未確認
- **作らない**: 録音、UAC2・UAC3、asynchronous の feedback の端点 (時計がずれる DAC は数分に 1 回の飛びがあり得る。R1 で見直す)、24 bit・3 ch 以上、USB の音 2 台同時 (2 台目は rc=-1 の行)、2,048 B を越える構成記述子 (今と同じく失敗)、鳴っている流れの付け替え、出口を選ぶ設定・コマンド、音の機器の HID のボタン、HS の iso・TT、FB の mixer の全体の解析、`lead × period` が 16 ms 未満の流れを切らさない事。
- **未確認**: QEMU の usb-audio の記述子と、CI・pc98emu の QEMU の wav の出口。`sndl_test` が両機種の配布物に在るか。mucom が `soft_opna_room` の負で終わるか。木の外の sndl の呼び手の period・lead。部品とカーネルの実寸。Ra266 の OHCI で iso が通るか。手持ちの機器の型番 (UAC1 か、率、同期の型)。IFACE 8 で試験の台の固定の数が動くか。Feature Unit の辿り (UA:3739-3830) は Opus も照合していない。

## ユーザーへの問い (未決 1)
USB のスピーカーや DAC をつないだ時の音の出口を決めてください。おすすめは「つないでいる間は、これから鳴らす音 (PCM) を USB から出し、抜いたら本体に戻す」です。
鳴っている途中の曲は移しません。本体で鳴っている曲は最後まで本体で鳴り、USB で鳴っている時に抜くとその曲は止まります。
FM 音源のチップの音と ADPCM は、USB をつないでも本体から出たままです。つまり音の出口が本体と USB の 2 つに分かれます。
これでよいか、「いつも本体から出し、USB は自分で選ぶ」形がよいかを選んでください。
