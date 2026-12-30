# USB の MIDI — usbmidi.mod・生の MIDI の出口・midiplay (TASK_USB_CLASSES の段 M1〜M3)

> 状態: **現行 (2026-12-24)** — 設計は確定、実装は未着手。ユーザーの返事待ちは無い。段の状態は票 TASK_USB_CLASSES が持つ。
> 出所: fable が起草し、Opus と sol がレビューした。確定 2026-12-24。

ビルド・試験はしていない (例外: 無修正の midiplay.c の構文検査、§0)。芯は [USB_DESIGN](USB_DESIGN.md)・[USB_PARTS_DESIGN](USB_PARTS_DESIGN.md)。「境目 N」は票 TASK_USB_CLASSES の「設計どうしの境目」の N 番。
手本と資料: `NB:` = NetBSD umidi.c 1.91・umidi_quirks.c 1.22・umidi_quirks.h 1.9・sequencer.c 1.84・midiio.h 1.16 (BSD-2)、`MP:` = midiplay.c 1.34・midiplay.1 1.21。`UM:` = USB-IF「USB Device Class Definition for MIDI Devices」Release 1.0 (1999-11-01) §4・表 4-1・4-2 (p.16-17、usb.org の midi10.pdf)。`SC:` = Roland SC-8820 取扱説明書 (英語版) の MIDI インプリメンテーション p.166・p.170 (網の写しで読んだ)。変換の方式は UM の表 4-1 から自前で書き、FreeBSD uaudio.c は**写さない**。

## 0. 実物の確認と、計画・票との食い違い
| # | 計画・票 | 実物 | 扱い |
|---|---|---|---|
| 1 | umidi.c:1741 が「パケットの組み立て」 | umidi.c に**バイト列を切る所は無い**。上の層 midi(4) がメッセージに切ってから 4 つの口 (NB:558-626) を呼び、`out_jack_output` (NB:1741-1821) は切られた 1 個を 4 B に詰めるだけ | 切る所は UM 表 4-1 から自前で書く (§1)。長さの表は NB:1647-1664 と同じ値 |
| 2 | 「ケーブル 0/1/4 の表」 | 表の行は「interface 2、OUT は端点の記述子の **0 番目** (番地でなく順番、umidi_quirks.h:77-80)、ジャック 5 本。注に cables 0, 1, 4 only」(umidi_quirks.c:234-248) | 行は `{0582, 0007, iface 2, 記述子 0 番目, ケーブル 0・1}`。4 は登録しない |
| 3 | 橋は「ヘッダ 3 つ」 | newlib (~/opt/cross・cross-ppc) に無いのは err.h・sys/ioctl.h・sys/ioccom.h・machine/endian_machdep.h の 4 つと `getprogname` | 橋のヘッダ 4 つ + midiio.h の写し 1 つ |
| 4 | `MIDIUNIT` (MP:737) | アプリの環境は空 (sdk/crt/syscalls.c の `__env`) で `getenv` は常に NULL | 橋が `getenv` を受けて既定の装置を答える (§5) |
| 5 | PowerMac も usbmidi.mod | USB は両機種とも部品。読むのは共通の sys/dev/usb/usb_load.c の `usb_load` (PowerMac は `pm_usb_boot`、PC-98 は `pc98_usb_boot` が呼ぶ) | 計画のとおり。`usb_load` の一覧に 1 行足せば両機種で読む |
| 6 | 行は「今 22 + 予約 4」 | 登録は 28/32 (tools/module_schema.py の `COMPONENTS`)。22 は ehci.mod、26 は usbstor.mod。27 は usbaudio の予約で、登録はまだ無い | usbmidi は **29** (境目 8 で確定)。足して 29/32 |

確かめた事 (食い違いでない):
- **midiplay.c は無修正で通る**: §5 の形の仮のヘッダで i386-elf-gcc・powerpc-elf-gcc の `-std=gnu11 -Wall -Wextra -fsyntax-only` が両方通った。警告は MP:243 の `%u` と `uint32_t` の 2 件だけ。リンクと実行はしていない。
- **標準の MIDI クラスも同じクラスで扱える**: NB:321-337 が「表に在る」か「class 01 / subclass 03」で同じドライバに合わせ、端点は NB:985-1074 が「bulk の端点の直後の CS_ENDPOINT (0x25) の `bNumEmbMIDIJack`」で取る。足すのは約 30 行。試せる機材は無い。
- bulk OUT は今の道で送れる: ohci_sched.c の `ohci_xfer_alloc`・`anchor`・`ohci_xfer_enter`、ohci_init.c の `ohci_start`。実機で通った実績は無い (M1 が最初)。
- 芯の構成記述子の読みは MIDI の interface を落とさないが、**端点の検査もしない** (usb_cfgparse.c の `usb_cfg_parse` は HID・ハブ・大容量だけ)。interface 4 つ・端点 4 つ・512 B まで (usb_core.h の `USB_DEV_IFACE_MAX`・`USB_IFACE_EP_MAX`・`USB_CFG_MAX`、usb_enum.c の `usb_enum_step`)。
- 抜去の順: usb_detach.c の `usb_free_device_step` で DEV_DETACHED、**次の回**の `usb_free_device_step` でクラスの detach。その間の `usb_xfer_start` は usb_xfer.c が断る。HC の停止は usb_hc_dead.c の `usb_hc_dead` が DEV_DETACHED と `gone` を同じ回に呼ぶ。
- クラスの表は上限 8 (usb_internal.h の `USB_CLASS_MAX`)。hub と、部品の読み込みに成功した XGIP・鍵盤・大容量・マウス・HID パッドで最大 6、残り 2 枠は MIDI と音。終了の回収は sys/kern/exec/exec_finish.inc の `exec_reclaim_resources`。µs の時計は `sys_time_now` (sys/kern/time/ktime.c)。
- 無修正の移植の先例: sbase・zlib・nkf (build/utils.mk の `$(UTIL_OBJ)/lib/sbase/%.o` の `-include`、`$(UTIL_DEST)/gunzip.elf` の `--wrap`)。この組は日本語の表に入っていない (build/apps.mk の `APP_MSG_NAMES`)。
- SC:p.166「GM1 System On で Rx.BANK SELECT は OFF、電源投入と GS リセットで ON」。SC:p.170「GM1 System On・GS リセットとも、次のメッセージまで 50 ms 以上あける」。GS リセットは `F0 41 dev 42 12 40 00 7F 00 41 F7`。

## 1. usbmidi クラスと usbmidi.mod (M1)
**合わせ方と端点** (新設 sys/dev/usb/usbmidi.c、形は xgip_pad.c の `xgip_endpoints`・`xgip_match`・`xgip_rumble`・`xgip_attach`・`xgip_pad_class`)
| 機器 | match | OUT の端点 | ケーブル (= port) と名前 |
|---|---|---|---|
| 表の機器 (今は 1 行) | VID:PID と interface の番号 (usb_dev.ddesc+8・+10) | その interface (alt 0) の記述子の N 番目 | 表の値。SC-8820 は 0「SC-8820 A」・1「SC-8820 B」 |
| 標準 | class 01・subclass 03 (NB:331-332) | 最初の bulk OUT で、直後に CS_ENDPOINT が在る物 (NB:1013-1024) | `bNumEmbMIDIJack` と 4 の小さい方。「USB MIDI 1」〜 |

- 端点の検査 (クラスが見る。外れたら -USB_E_INVAL): alt 0、端点の番号 ≠ 0、bulk・OUT (NB:806-811)、`wMaxPacketSize` は FS で 8・16・32・64、HS で 512 (usb_cfgparse.c の `usb_cfg_parse` と同じ式。LS は断る)。標準は CS_ENDPOINT の `bLength ≥ 4 + bNumEmbMIDIJack` と `bNumEmbMIDIJack ≥ 1`。
- 緩衝は `wMaxPacketSize` と 64 の小さい方 (4 の倍数、NB:679-680)。1 回の転送 = 1 パケット以内。`usb_xfer_setup(d, f, epd, size, &sc->out)` (usb_core.h)。制御転送は使わない。IN は読まない。
- 行は `.log = "[usb] midi %u:%u.%u addr=%u iface=%u rc=%d"` (usb_core.h の `struct usb_class` の書式)。

```c
struct usbmidi_sc {                       /* usbp_mem_alloc 1 回、約 1.2 KB */
    struct usb_xfer out;                  /* out.dev で装置の状態を見る (usb_core.h の struct usb_xfer) */
    u8 out_setup, sending, dead, ncable;  /* dead = 転送の失敗だけ */
    struct { u8 cn, have, need, sysex, buf[3]; i8 port; } cab[4];   /* port は −1 で始める */
    u16 head, count; u8 ring[256][4];
};
/* どれも IF=0 で呼ばれる (常駐の midi_out_write か usb_service の中) */
static int  usbmidi_write(void *ctx, u32 cable, const u8 *p, u32 n);   /* 受け取ったバイト数 */
static int  usbmidi_sync(void *ctx);                                    /* count + sending (まだ出ていない数) */
static void usbmidi_release(void *ctx, u32 cable);                      /* 捨てて消音 */
```
```text
put(c, b):  バイト列を切る (自前、UM 表 4-1)。出す物は {cn << 4 | CIN, 3 B}、余りは 0 (UM §4)
  b ≥ F8        → {F, b} を出す。ほかの状態は触らない
  b = F7        → sysex なら buf に足して CIN = 4 + have (5・6・7) で出し、have = sysex = 0。外なら捨てる
  ほかの status → 溜めを捨てて buf[0] = b、have = 1、sysex = 0
                  F0: sysex = 1、need = 3 / F1・F3: need = 2 / F2: need = 3 / F6: CIN 5 で出して have = 0 / F4・F5: have = 0
                  8x〜Ex: need = {3,3,3,3,2,2,3}[(b >> 4) − 8]
  データ        → have = 0 で sysex でもなければ捨てる。足して need に届けば出す (CIN = sysex なら 4、F1〜F3 なら need、ほかは buf[0] >> 4)
                  出した後: sysex は have = 0 (続きを待つ)、8x〜Ex は have = 1 (running status)、F1〜F3 は have = 0
write:   装置が DEV_CONFIGURED でなければ OS32_ERR_STALE、dead なら OS32_ERR_IO (sync も同じ 2 行)
         i < n の間: 空きが 48 × ncable を切ったら止まる (消音の席)。put(&cab, p[i]) が出した物を ring へ。kick; return i
kick:    sending か空なら戻る。ring の頭から緩衝に入るだけ移して out.len を置き usb_xfer_start                     // NB:1681-1690
         負なら dead = 1 (sending は 0 のまま。前景の write・sync が IO で抜ける、境目 12)、0 なら sending = 1
done:    sending = 0。error が USB_X_OK でなければ dead = 1 (やり直さない、U71)。OK なら kick                      // NB:1899-1941
release: ring からその cable の物を抜く。have = sysex = 0。ch 0〜15 に CC 123・121・120 (値 0) を積む (48 個)。kick
attach:  sc を確保し port を全部 −1 に → 端点の検査 → xfer_setup (通れば out_setup = 1) → ケーブルごとに midi_out_attach
         1 本も取れなければ -USB_E_NOMEM。失敗は detach へ (xgip_pad.c の xgip_attach と同じ)
gone:    port が 0 以上の物だけ midi_out_detach して −1 に。detach: gone → out_setup の時だけ usb_xfer_unsetup_begin。release (クラス): sc を返す
```
- 速さ: 完了を拾うのは 100 Hz の service (usb_service.c の `usb_service`) なので、64 B の端点で 16 パケット / 10 ms = 1,600 イベント/秒 (DIN の線の約 1,000/秒を上回る)。**最初のパケットは write の中ですぐ出す**。前景から `usb_xfer_start` を呼ぶ時の守りは IF=0 だけ (USB_DESIGN の冒頭: 守るのは割込みと前景の間だけ)。`tick` は NULL。
- 部品: usbmidi.mod、番号 29、`dependencies=(14,)`、tags [programs] (両機種とも。xgip.mod と同じ)。`usbmidi_body.c` は xgip_body.c と同じ 13 行。import は kmemcpy・usb_xfer_setup/start/unsetup_begin・usbp_mem_alloc/free・midi_out_attach/detach。
- usb_cfgparse.c・ohci_*.c・usb_xfer.c・usb_internal.h には触らないので、usb-audio・usb-stor・usb-ehci と並べて入れられる (境目 10)。usb-audio は class 01 の subclass 03 を取らない事。

## 2. カーネルの生の MIDI の出口 (M1 で登録の口、M2 で KAPI)
```c
/* sdk/include/os32/os32_kapi_shared.h — 新設。flags は値 (ビットの組でない) */
#define MIDI_OUT_PORTS   4u
#define MIDI_OUT_OPEN    1u   /* 呼んだ持ち主 (res_owner_get) の物にする */
#define MIDI_OUT_RELEASE 2u   /* 溜めを捨て、消音を積み、持ち主を外す (回収と同じ関数) */
#define MIDI_OUT_SYNC    3u   /* 何も変えない。まだ出ていないパケットの数を返す */
typedef struct { u32 size, kind; char name[32]; } MIDI_OutInfo;        /* kind 2 = USB。SNDL_MidiInfo と同じ形 */

/* sdk/kapi.json — 新設 2 本、末尾追加。版は取り込みの順で PM が振る */
int midi_out_info(u32 port, MIDI_OutInfo *o);                           /* "out": sizeof(MIDI_OutInfo) */
int midi_out_write(u32 port, const void *p, u32 n, u32 flags);          /* "in": p・n、"invalid_length": "n > 512" */

/* sys/include/midi_out.h — 新設 (常駐と部品の境目)。実体は sys/hal/sound/midi_out.c (新設、常駐、両機種) */
struct midi_out_ops {
    int  (*write)(void *ctx, u32 cable, const u8 *p, u32 n);
    int  (*sync)(void *ctx);
    void (*release)(void *ctx, u32 cable);
};
int  midi_out_attach(const char *name, const struct midi_out_ops *ops, void *ctx, u32 cable);  /* port 0〜3、満杯は -1 */
void midi_out_detach(int port);          /* IF=0 (usb_service の中)。持ち主も外す */
void midi_out_reclaim(int owner);        /* exec_finish.inc の exec_reclaim_resources の snd2_reclaim の次に 1 行。持ち主の port ごとに release */
```
| 呼び方 | 戻り (検査は上の行から順) |
|---|---|
| 知らない flags、flags ≠ 0 で n ≠ 0、flags = 0 で n = 0、n > 512、port ≥ 4 | OS32_ERR_INVAL (flags ≠ 0 の時 p は見ない) |
| `info(port, o)` | 0。空きの port は NOSYS、size 違いは INVAL |
| `write(port, 0, 0, OPEN)` | 0。空きは NOSYS、別の持ち主が居れば BUSY、**同じ持ち主の 2 回目は 0** (何も変えない) |
| `write(port, p, n, 0)` | 受け取ったバイト数 0〜n (溜めが一杯なら n 未満)。空き (抜去・HC の停止の後) は NOSYS、持ち主でなければ STALE、抜去の途中は STALE、転送の失敗は IO |
| `write(port, 0, 0, SYNC)` | 残りのパケットの数 (0 = 全部出た)。負は上の行と同じ |
| `write(port, 0, 0, RELEASE)` | 0。持ち主でなければ STALE |

- `midi_out_write` は `irq_save` (sys/include/io.h) の中で表を引き、ops を呼ぶ。解析も計数もしない (`sync` の数は ring の今の長さで、数えた記録ではない)。
- 持ち主は port ごとに 1 つ。抜去 (`midi_out_detach`) と RELEASE と `midi_out_reclaim` で外れる。挿し直した機器は「持ち主なし」から始まるので、前の曲の続きは STALE で止まる。装置の種類に依らない口 (シリアルの MIDI を足す時も同じ `midi_out_attach`)。

## 3. libos32snd の装置の列 (M2)
公開の 7 本 (sdk/include/os32/sndl.h) と共有の表 (userland/lib/snd/entries.inc) は**形を変えない**。番号は固定 (PM 決定 1): **0 = Host MIDI、1〜4 = カーネルの port 0〜3**。
| 口 | 装置 0 (今のまま) | 装置 1〜4 (新設 userland/lib/snd/midi_kapi.c、約 85 行) |
|---|---|---|
| `count` (midi.c の `sndl_midi_count`) | PROBE が通れば 1 | port 3→0 の順に `midi_out_info` を見て、在れば port + 2。無ければ左の値 |
| `info` (`sndl_midi_info`) | Host MIDI、kind 1 | `midi_out_info(i − 1)` の名前、kind 2。空きは NOSYS |
| `open` (`sndl_midi_open`) | PROBE → OPEN | `write(OPEN)`。アプリの中の枠は今と同じ 1 つ |
| `long` (`sndl_midi_long`) | 完全なイベントだけ、F 系・A0・D0 は NOSYS | **検査は h と n (1〜512) だけ**。SysEx・A0・D0・リアルタイムを通し、途中で切れた列も渡す (カーネルの `put` が続きを待つ) |
| `short` (`sndl_midi_short`) | A0・D0 は NOSYS (`sndl_midi_short` が先に断る) | A0・D0 も通す。**Dx も Cx と同じ 2 B** (3 バイト目が 0 でなければ INVAL、`sndl_midi_short` の `program` の式に Dx を足す) |
| `reset` (`sndl_midi_reset`) | 消音 48 行 + FluidSynth の reset | 出し切り → 消音 48 個 → GM1 System On `F0 7E 7F 09 01 F7` → 出し切り → 50 ms → GS リセット `F0 41 10 42 12 40 00 7F 00 41 F7` → 出し切り → 50 ms (PM 決定 3、SC:p.170) |
| `close` (`sndl_midi_close`) | CLOSE | 出し切り → `write(RELEASE)`。出し切りが TIMEOUT でも RELEASE は呼ぶ |

- 送りの輪: `write` が n 未満を返したら `sys_yield` して続きを送る。**1 バイトも進まないまま 100 tick** で OS32_ERR_TIMEOUT (Host の期限 midi_host.c の `retry` と同じ値)。出し切り: `write(SYNC)` が正の間 `sys_yield`。**数が減らないまま 100 tick** で TIMEOUT (同じ決まり)。50 ms は `sys_time_now` を見ながら `sys_yield`。
- 失敗の時、装置 1〜4 (装置 0 は今の `finish` のまま。どちらも枠を外して返す): TIMEOUT・IO は先に `write(RELEASE)` を呼ぶ (戻りは見ない。持ち主が残らず、同じアプリがもう 1 度開ける)。STALE・NOSYS は枠を外すだけ (持ち主は既に無い)。
- ライブラリは開いている装置の番号 `cur_dev` を 1 つ持つ。`finish` (`response`)・`unsupported`・`count`/`info` のキャッシュは **0 の時だけ** Host の道、1〜4 は midi_kapi.c へ。
- 初期化の順の根拠: 最後が GS リセットなので SC-8820 は bank select を受ける状態で曲に入る (SC:p.166)。GM だけの音源は GS リセット (Roland の SysEx) を読み飛ばす。reset の所要は 64 B の端点で約 150 ms、8 B で約 400 ms。
- sndl.h の MIDI の注と docs/design/userland/lib/snd/midi.md を「装置 0 は…、装置 1〜4 は…」に直す。`sndl_test midi N` (N = 0〜4): userland/diag/sndl_midi.inc の `midi_test` で、`"0"` の比較を 0〜4 に、`sndl_midi_open(0, &h)` と表示の全部に N を渡す。`MIDI 0 unavailable (Host MIDI)` は N = 0 の時そのまま (検査の期待を変えない)、1〜4 は `MIDI N unavailable`。

## 4. 送りの詰まり・抜去・アプリの終了
| 場面 | 起きる事 | 音 |
|---|---|---|
| 終了 (`exit`・Ctrl+STOP の 130・例外の 139・橋の `exit(1)` で閉じられなかった時) | `midi_out_reclaim(id)` が、その持ち主の port ごとに `ops->release` | 溜めを捨て、消音 48 個が出る。出るまで = 進行中の 1 回 (10 ms 以内) + 48 ÷ (緩衝 ÷ 4) 回 × 10 ms: 64 B で 30 ms、32 B で 60 ms、16 B で 120 ms、8 B で 240 ms |
| 正常な `sndl_midi_close` | 出し切り → RELEASE | 溜めは**全部出てから**消音 (同じ 48 個) |
| 抜去・HC の停止 | `gone` → `midi_out_detach`。次の `write` は NOSYS か STALE (抜去の途中は STALE) → ライブラリが枠を外す → 橋が文を出して終了値 1 | **止められない** (線が無い)。音源の側で鳴り止むのを待つ |
| 送りの詰まり (機器が NAK し続ける) | 溜めが一杯 → `write` が 0 → 100 tick で TIMEOUT → ライブラリが RELEASE → 橋が終了値 1 | 転送は取り消さない (`deadline_ms` = 0)。消音は ring に積まれ、通れば出る。抜けば detach が畳む |
| 転送の失敗 (done の error、start の負) | `dead` → `write`・SYNC が IO → 同じく終了値 1 | 手当てなし (U71) |

- Host MIDI (装置 0) は今のまま (持ち主の終了で host の RELEASE → 消音、MIDI_HOST_DESIGN §6)。消音は CC 123・121・120 を ch 0〜15 へ。Host の 48 行 (同 §6) と同じ並び。SysEx は入れない。

## 5. 曲を鳴らすコマンド midiplay (M3)
**置き場**: 本体 lib/midiplay/midiplay.c (903 行、無修正)・lib/midiplay/sys/midiio.h (780 行、無修正)。橋は userland/cmds/utils/midiplay/ に bridge.h (`-include`)・bridge.c・err.h・sys/ioctl.h・sys/ioccom.h・machine/endian_machdep.h。組み方は build/utils-list.mk の `UTIL_NAMES` に 1 語と build/utils.mk に約 8 行 (両機種、`libos32sndl.a` と msg を足す。先例は build/mucom.mk の `$(MUCOM_DIR)/mucom.elf`・build/apps.mk の `APP_GRP_sndl_test.pc98`・`APP_DEP_sndl_test.pc98`・`APP_IN_sndl_test.powermac`)。
| 本体が呼ぶ物 | 橋 (bridge.h が `open`・`ioctl`・`write`・`getenv` を橋の関数へ向ける) |
|---|---|
| `open("/dev/music")` MP:783 | 名前が合えば偽の fd。ほかの名前は ENOENT。`atexit` に閉じる関数 (枠が外れていれば何もしない) |
| `getenv("MIDIUNIT")` MP:737 | `sndl_midi_info` が通る 1〜4 の**最小の番号、無ければ 0** を文字列で返す (PM 決定 1。`-d` が勝つ) |
| NRMIDIS MP:786 | `sndl_midi_count()` |
| INFO MP:414・:792 | `sndl_midi_info`。使えない番号は名前を「(unavailable)」にして 0 を返す。番号を覚える |
| `write` の CHN_VOICE・CHN_COMMON | 2〜3 B にして溜め (512 B) へ。status は毎回付ける (sequencer.c:1082-1155) |
| 同 SYSEX | 続きでなければ F0 を先に、0xff の手前まで、6 B 未満か末尾 F7 で終わり (sequencer.c:1165-1190) |
| 同 MIDIPUTC (SMF の ESCAPE、MP:669-675 が 1 B ずつ出す) | USB は 1 B をそのまま溜めへ (カーネルの `put` が切る)。Host は下の「Host の選び方」 |
| TMR_TIMEBASE・TIMING の 4 種 | 下の「橋の時計」 |
| SYNC MP:697 | 溜めを送る (出し切りは次の曲の reset と close が持つ) |
| `err`・`errx`・`warnx`・`getprogname` | `midiplay: ` を付けて stderr へ。`err`・`errx` は `exit` (閉じる関数が走る) |

```text
橋の時計 (µs、64 bit の整数)。初期値 (sequencer.c:357-360): tb = 100、bpm = 60、div = ref_div = 0、ref_us = open の時の今
予定(d)  = ref_us + (d − ref_div) × 60,000,000 / (bpm × tb)
TIMEBASE: 曲の頭 (MP:505・:518、鳴らす曲ごとに 1 回)。開いていなければ開く (番号は直前の INFO) → sndl_midi_reset
          → tb = 1〜10000 に丸めた値、ref_div = div、ref_us = 今                                          // sequencer.c:809-820
START:    div = ref_div = 0、ref_us = 今 (最初の曲の最初の TEMPO の次に 1 回だけ来る、MP:251-253)        // :1250-1254
TEMPO:    ref_us = 予定(div) (古い bpm で)、ref_div = div、bpm = 8〜360 に丸めた値                        // :1267-1278
WAIT_REL: div += n。溜めを 1 回の sndl_midi_long で送ってから、今 < 予定(div) の間 sys_yield              // :1196-1206・:1243-1246
```
- NB との違いは TEMPO だけ (NB は実時刻を取り直す)。予定の時刻で継ぐので送りの遅れが溜まらない。刻みが進んでいなければ `予定(div) = ref_us` なので、**曲の頭の TEMPO・START の基準は「開いて初期化した後の今」**になる。`tempo_set` は static (MP:167) で 2 曲目に START は来ないが、TIMEBASE が基準を置き直す。テンポの無い 2 曲目が前の曲の最後のテンポで鳴るのは本体の動き (NB と同じ)。
- 溜め (512 B): イベントを足す前に、入り切らなければ先に送る。順は変わらない。長い SysEx は 6 B ずつ来て、続きはカーネルの cable の状態が持つ。
- 失敗: `sndl_midi_*` が負を返したら、橋が文を 1 回出して `exit(1)` (本体は `write` の戻りを見ない、MP:186)。閉じる関数 (`atexit`) の中で負になった時は、文を 1 回出し、`fflush(NULL)` の後に `_exit(1)` で終わる (`exit` を重ねて呼ばない)。
- **Host MIDI でも同じに鳴る**: 時計と溜めは橋が持つので装置に依らない。和音は 1 回の `sndl_midi_long` になる (Host は 1 往復)。曲ごとの `sndl_midi_reset` は Host では FluidSynth の reset。
- Host の選び方 (kind が Host の時。Host は列ごと断る、midi.c の `sndl_midi_long`): CHN の A0・D0 と SYSEX は溜めに入れない。MIDIPUTC は橋が 1 メッセージに組み立て (status で長さを決める、約 12 行)、8x・9x・Bx・Cx・Ex だけ入れ、F 系と途中で切れた物は捨てる。Host で届かないのは曲の SysEx と圧力だけ。
- **名前・打ち方**: `midiplay [-lmqsvx] [-d devno] [-p pgm] [-t tempo] file ...` (MP:158-159 のまま、英語)。`-f` は /dev/music だけ。止めるのは Ctrl+STOP (130)。終了値は 0・1。`midiplay -x` は内蔵の 13 音 (MP:117-123)。
- **日本語** (PM 決定 2): 本体の文は英語のまま。橋の文 4 件は `os32_msg` (scope `app:midiplay`、assets/i18n の en.po・ja.po): `MIDI %d unavailable` (開く時の NOSYS)・`MIDI %d is in use` (BUSY)・`MIDI %d: device disconnected` (途中の NOSYS・STALE)・`MIDI %d: error %d` (ほか)。man は日本語で docs/manpages/midiplay.1 (gzip.1 の形、NB の midiplay.1 を元に、OS32 の違い = 装置の番号と既定・曲の頭の初期化・`-f`・止め方・標準入力 を書く)。配布は userland/deploy.yaml の `*.1` に乗る。
- 許諾: NetBSD の 2 本の著作権表示を LICENSES/utils.txt へ。クラス (NB の手順の写し) は LICENSES/pc98-drivers.txt・powermac-bsd.txt へ。FB の表示は入れない。

## 6. 触るファイルと行数・大きさ (見積もり)
| 段 | 新設 | 直す |
|---|---|---|
| M1 | sys/dev/usb/usbmidi.c 約 200・usbmidi_body.c 13、sys/hal/sound/midi_out.c 約 90 (KAPI の 2 本は M2 まで呼び手なし)、sys/include/midi_out.h 約 20、tools/prototypes/usbmidi_imports.def | usb_core.h (extern 1 行)、sys/include/usb_driver_contract.h (+1)、sys/dev/usb/usb_load.c (一覧と import、行 +10)、sys/conf/modules.mk (+6)、tools/module_schema.py (行 +9)、build/core.yaml、sys/include/config.h、build/sources/ownership.mk、tools/ci/replay、LICENSES 2 本 |
| M2 | userland/lib/snd/midi_kapi.c 約 85 | sdk/kapi.json (+2) と生成物、os32_kapi_shared.h (+9)、exec_finish.inc (+1)、midi.c (±35)・midi_int.h、build/os32snd.mk、sndl.h の注、sndl_midi.inc (±10)、midi.md |
| M3 | lib/midiplay/ 2 本 (写し)、橋 6 本 (bridge.c 約 220、ほか計 約 35)、docs/manpages/midiplay.1 約 40 | build/utils-list.mk・utils.mk、userland/deploy.yaml (+3)、PowerMac の荷物の一覧、po 2 本、LICENSES/utils.txt |

| 物 | 大きさ |
|---|---|
| usbmidi.mod | text 約 2 KB、ファイル 約 6.5 KB (xgip.mod 6.6 KB・usbkbd.mod 6.2 KB が実測)、RAM 1 ページ + 機器ごとに 1.2 KB |
| 常駐 (両機種) | 約 +1.2 KB (midi_out.c 0.6、KAPI の包み 0.2、usb_load.c の行と import 0.4)。PC-98 の見積もりで、PowerMac の大きさは未計算 |
| libos32snd.shlib | 20.1 KB → 約 +0.9 KB |
| midiplay.bin | 約 40〜50 KB (cmp.bin 32.8 KB・seq.bin 52.8 KB の間) |
| 起動 FD | 部品もコマンドも載らない ([programs])。kernel の +1.2 KB の圧縮後だけ (空き 140 KB) |

## 7. 検査
| 段 | 検査 | 見る事 (失敗は名前で出す) | 変異 (2 本まで) |
|---|---|---|---|
| M1 | 新 `usbmidi_host` (L1、host32。usbmidi.c + midi_out.c + 転送の代役、hid_pad_host の形。記述子は自作の 2 つ) | 表の機器は interface 2 だけに合う、標準クラスに合う、端点を断る 4 場面 (bulk でない・番号 0・大きさ・CS_ENDPOINT)、note・running status・Cx/Dx の 2 B・SysEx (3n・3n+1・3n+2、F0 F7)・F1/F2/F3/F6・リアルタイムの割り込み、64 B ごとの切れ目と順、**4 本のケーブルが一杯でも release の 48 個が入る**、**2 本目の登録が失敗した時に返すのは登録できた port だけ**、sync が 0 まで減る、DEV_DETACHED の間の write が STALE、done の中の start が負で write が IO、持ち主の終了で release、抜去の返却の順 | 2 B の SysEx の終わりの CIN 6 → 7 = "SysEx end packet"。release の消音を抜く = "mute on release" |
| M2 | 既存 `midi_api` に装置 1 の場面を足す (KAPI の代役) | 装置 0 は今と同じ、n 未満の続き、100 tick の TIMEOUT と**その後の RELEASE・開き直し**、STALE で枠が外れる、SysEx が通る、Dx の 2 B、**close が SYNC の 0 を待ってから RELEASE**、reset の順と 50 ms | 続きを送らない = "partial write resumed"。STALE で枠を残す = "handle after unplug" |
| M3 | 新 `midiplay_bridge` (L1、host32。無修正の midiplay.c + bridge.c + sndl と時計の代役) | `-x` のバイト列と待ちの長さ、テンポの変わり目、**分解能の違う 2 曲** (2 曲目の待ちが新しい分解能で、初期化の後から数える)、曲ごとに reset、SysEx の F0 と 6 B の継ぎ、**512 B を超える同時刻のイベントの順**、Host で SysEx を入れない・ESCAPE の 1 B ずつが 1 メッセージになる、和音が 1 回の long、負の戻りで文 1 回と終了値 1、`-d` なしの相手 (USB 在り・無し)、使えない番号の `-l` | F0 を付けない = "SysEx start byte"。60,000,000 を 6,000,000 = "wait time" |

触る既存の検査: M1 = block_module_pairs・gfx2_sync_package・deploy_generation・src_owner・build_sources・include_layers・link_layers・collection_contract・c_dialect・x86_pcat_common_compile・third_party_licenses、tests/registry.config_sources.toml の作り直し。M2 = kapi_abi・kapi_sync・kapi_range・midi_abi・midi_host・ppc_sndl_image・ppc_sndl_host。M3 = utils・i18n_gen・third_party_licenses・ppc_sndl_product。

## 8. 段分けと受入
| 段 | 中身 | 前提 | 大きさ |
|---|---|---|---|
| M1 | §1 と §2 の登録の口 | なし (境目 10「M1 は独立」) | 1 日 |
| M2 | §2 の KAPI・回収、§3 | M1。[ABI] の clean ビルド | 1 日 |
| M3 | §5 | **なし** (公開の `sndl_midi_*` だけを使うので装置 0 で組んで試せる。M1・M2 と並列) | 1 日 |

| 受入 (利用者の入口、両機種で同じ手順) | PC-98 | PowerMac |
|---|---|---|
| M1: SC-8820 を挿して `[usb] midi … iface=2 rc=0` (クラスの行) と、起動の `[usbmidi] module rc=0` (部品の読みの行)。両機種の実機 | 実機 Ra266。NP21/W は `[usb] no OHCI candidate` だけ | 実機。QEMU mac99 は「起動して `[usbmidi] module rc=0` が出て、今の USB の鍵盤・マウスが動く」だけ |
| M2: `sndl_test midi 1` で鳴る、`exit`・`stop`・`fault` で音が止まり `$?` が 0・130・139、鳴っている間に抜くと `MIDI 1 FAIL` の行で戻る。`sndl_test midi 0` は今のまま | 実機 (耳はユーザー)。装置 0 は pc98emu | 実機。装置 0 は QEMU (ppc_sndl_host) |
| M3: `midiplay -l`、`midiplay -x`、`midiplay 曲.mid` (USB が在れば USB、無ければ Host)、`-d 0`、2 曲を並べる、途中で Ctrl+STOP → 音が止まり 130、鳴っている間に抜くと文が出て 1、`man midiplay` | 装置 0 は pc98emu で FluidSynth の応答 (noteon 13 回) と Pulse のストリーム。装置 1 は実機 | 同じ (装置 0 は QEMU mac99、装置 1 は実機) |

実機の前に像を替えずにできる確かめ: SC-8820 を挿して `unsupported class=` の 3 行 (usb_enum.c の `usb_enum_step`) を控える → interface 2 の class と、列挙が通る事 (構成記述子が 512 B 以内) が分かる。並列の組は {M1 → M2} ∥ {M3}。KAPI の末尾追加は取り込みの順で PM が番号を振る。

## 9. 未決
ユーザーの判断が要る物は**無い**。実機で聞いて確かめる物は §10 の先頭の 2 行。

## 10. 作らない物・未確認
**作らない**: MIDI の入力 (IN の端点)、SC-8820 のケーブル 4、時刻付きの送り (`at_us`)、送りの取り消しとやり直し、STALL の解除、機器の名前を記述子の文字列から取る事、全部を CIN F の 1 B で送る形 (UM 表 4-1 の注 2。64 B の端点で 1,600 バイト/秒にしかならない)、メタの文字コードの変換 (`-m` の歌詞は SMF のバイトのまま出る)、`MIDIUNIT` をシェルの環境から渡す道、曲の中の SysEx の間隔を橋が空ける事 (曲の時刻のまま送る)、シリアルの MIDI、ソフト音源。
**未確認**:
- 実機で聞く 1: 正常な close の消音 (CC 120) で曲の最後の余韻が切れて聞こえるか。気になるなら正常な close だけ CC 120 を外す (装置 0 の並びも同時に揃える)。
- 実機で聞く 2: 初期化 (GM1 System On → GS リセット) の後に、GS の曲の音色の切り替え (bank select) が効いているか。SC:p.166 の読みどおりなら効く。SC は網の写し (英語版) を要約の道具越しに読んだので、手元の説明書の同じ項で 1 度照らす。
- SC-8820 の実物: interface 0〜2 の class、構成記述子の長さ (512 B を超えると列挙が落ちる、usb_enum.c の `usb_enum_step`)、OUT が記述子の 0 番目で bulk か・その `wMaxPacketSize`、ケーブル 0・1 がパート A・B か。
- IN を読まないと固まる機器が在るという話 (FreeBSD の注)。SC-8820 で起きたら IN を読み捨てる約 20 行を足す。
- 標準の MIDI クラスの機器、PowerMac の実機での SC-8820、OHCI の bulk の実機での動き。
- midiplay のリンクと実行 (構文検査だけ)。`%td` (MP:577、`-vvv` の表示) が newlib nano で出るか。標準入力から読む形 (引数なし) が OS32 のシェルで使えるか。
- 部品・常駐・コマンドの実寸、PowerMac の荷物の項目数 (128 ごとの自動分けに乗る見込み)。
