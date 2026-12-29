# USB の HID を広げる — 一般のパッド・ホイール・boot を名乗らない鍵盤とマウス

> 状態: **現行 (2026-12-23)** — 確定設計 (fable 起草 → Opus と sol の並列レビュー → 採否 → r2 → Opus の点検)。ユーザー 2026-12-23「OK。」。段の状態は票 TASK_USB が持つ。

前提: 前景 1 本・協調切替 (U71)、整数だけ、両機種で同じ (U107・U111)、測定を部品に入れない (U103)、部品は装置とクラスごと (U104・U110)、組み方は sys/conf/modules.mk の表 (U112)。KAPI は変えない。芯は [USB_DESIGN](USB_DESIGN.md)、部品の分けは [USB_PARTS_DESIGN](USB_PARTS_DESIGN.md)、対応表は [PADMAP_P0_DESIGN](../sound/PADMAP_P0_DESIGN.md)。

## 2. 選び方 (H1)
- boot (class 3・subclass 1・protocol 1/2) は先読みをせず、match・attach の列・線の上の並びは今と同じ。それ以外の class 3 だけ、芯が match の前に記述子を読んで app を 1 つに決める。非 boot の attach は SET_PROTOCOL を出さない (HID 1.11 §7.2.6。FreeBSD ums.c は出して誤りを無視 — 外れる理由: boot を名乗らない装置は SET_PROTOCOL を持たなくてよく、出さなくても report のまま)。
**2-1. `struct usb_iface` (usb_core.h)** — `protocol` の次の詰め物に `u8 app;` (16 B のまま)。書くのは芯だけ。0 = 未読か boot、2・4・5・6 = 採った用途の下位 1 B (`0x10000u | app` で元に戻る)、`HID_APP_NONE` = どれも通らない。`usb_cfg_parse` と `cfg_drop` が ifs を 0 にするので戻す所は要らない。
**2-2. EX_A6 の先読み** — usb_enum.c の `if (!f->cls) {` の先頭に `if (!hid_app_probe(w, d, f)) return 0;`
```c
static int hid_app_probe(struct usb_walk *w, struct usb_dev *d, struct usb_iface *f)   /* 0 = 待ち、1 = 済み */
{
    static const u8 order[] = { 6, 2, 5, 4 };                 /* 鍵盤 → マウス → Gamepad → Joystick */
    struct usb_explore *e = &w->hc->explore; u16 len = 0;
    if (f->class_code != USB_CLASS_HID || hid_is_boot(f) || f->app) return 1;
    if (!hid_endpoint(d, f, 0, &len) || !len || len > USB_CFG_MAX) { f->app = HID_APP_NONE; return 1; }
    if (!e->cfgbuf) {                                         /* 取れなければ待たない。cfg_failed は呼ばない */
        e->cfgbuf = usbp_mem_alloc(sizeof(*e->cfgbuf));
        if (e->cfgbuf && usb_dmamem_alloc(w->hc, USB_CFG_MAX, USB_CFG_MAX, e->cfgbuf) < 0) { usbp_mem_free(e->cfgbuf); e->cfgbuf = 0; }
        if (!e->cfgbuf) { f->app = HID_APP_NONE; return 1; }
    }
    if (!usb_walk_request(w, d, USB_DIR_IN | USB_RECIP_INTERFACE, USB_REQ_GET_DESCRIPTOR, 0x2200, f->num, len, e->cfgbuf)) return 0;
    f->app = HID_APP_NONE;
    struct hid_report *r = !w->error && w->actual == len ? usbp_mem_alloc(sizeof(*r)) : 0;   /* 約 3.6 KB、すぐ返す */
    for (u32 i = 0; r && i < sizeof(order); i++)
        if (hid_parse(r, e->cfgbuf->va, len, 0x10000u | order[i])) { f->app = order[i]; break; }
    if (r) usbp_mem_free(r);
    usb_dmamem_free(w->hc, e->cfgbuf); usbp_mem_free(e->cfgbuf); e->cfgbuf = 0;
    return 1;
}
```
- NONE は今の `unsupported class` の行に出る。待ちの間に EX_ERR へ行けば usb_explore.c が緩衝を返す。要求が出せない時は `usb_walk_request` の今の決まり (NOMEM は USB_REQUEST_TIMEOUT_MS まで待つ、ほかはすぐ誤り) で NONE。
**2-3. `sys/dev/usb/hid_iface.h` (新)** — 芯とクラスが同じ 1 本を使う。`hid_endpoint` は hid_boot.h をそのまま移し、変えるのは選ぶ条件の 1 行だけ。
```c
#define HID_APP_NONE 0xffu
static inline int hid_is_boot(const struct usb_iface *f) { return f->subclass == USB_HID_SUBCLASS_BOOT && (f->protocol == USB_HID_PROTOCOL_KBD || f->protocol == USB_HID_PROTOCOL_MOUSE); }
static inline const u8 *hid_endpoint(struct usb_dev *d, struct usb_iface *f, u8 proto, u16 *length);  /* proto = 0 は subclass・protocol を問わない */
    selected = p[0] >= 9 && p[2] == f->num && p[3] == f->alt && p[5] == USB_CLASS_HID && (!proto || (p[6] == USB_HID_SUBCLASS_BOOT && p[7] == proto));
static inline int hid_match(struct usb_dev *d, struct usb_iface *f, u8 proto, u8 app)
{ return (proto && hid_endpoint(d, f, proto, 0)) || (f->app == app && hid_endpoint(d, f, 0, 0)); }
```
- match: 鍵盤 `hid_match(d, f, USB_HID_PROTOCOL_KBD, 6)`、マウス `hid_match(d, f, USB_HID_PROTOCOL_MOUSE, 2)`、パッド `hid_match(d, f, 0, 5) || hid_match(d, f, 0, 4)`。app は 1 つなので HID の中の登録の順は効かない。
**2-4. hid_boot.h** — boot かどうかは `!b->iface->app` で見る (boot は先読みをしないので 0)。
```c
struct hid_boot { /* x・report・desc・ep・length・dev・iface は今のまま */ u8 stage, stopped, app; }; /* kind → app (6・2・5・4)。クラスが attach の初回に入れる */
static void hid_input_release(struct hid_boot *b);   /* 宣言だけ。各 .c が定義する。呼ぶのは hid_gone だけ */
/* hid_gone */          if (b && !b->stopped) { b->stopped = 1; hid_input_release(b); }
/* hid_control_done */  ok = !r->error && r->actual == b->length && hid_parse(&b->report, b->desc.va, b->length, 0x10000u | b->app);
                        if (!ok && b->app == 6 && !b->iface->app) b->stage = SET_BOOT; /* boot の鍵盤。組み込みの記述子で続ける (USB_DESIGN §4-8) */
                        else b->stage = !ok ? FAILED : !b->iface->app ? SET_PROTOCOL : b->app == 6 ? SET_IDLE : OPEN_IN;
/* SET_PROTOCOL の後 */ b->stage = b->app == 6 ? SET_IDLE : OPEN_IN; /* 完了の誤りでも続ける */
/* hid_progress */      b->ep = hid_endpoint(b->dev, b->iface, b->iface->app ? 0 : proto, &b->length);
/* hid_kbd.c */         static void hid_input_release(struct hid_boot *b) { usbp_input_release(USBP_INPUT_KBD, b->iface->src); }   /* hid_mouse.c は USBP_INPUT_MOUSE */
```
- 変異: `hid_leak_source` は hid_kbd.c の `usbp_input_release(USBP_INPUT_KBD, b->iface->src);` → `(void)b;` へ移す (台は boot の鍵盤)。`hid_mps`・`hid_boot_protocol` の行の文は変えない。新しい 2 本: boot でも先読みする (`hid_is_boot(f) ||` を外す → 制御の回数が変わる) / 非 boot でも SET_PROTOCOL を出す (`!b->iface->app ?` を `1 ?` に)。
- 台: input_work_hid に subclass 0 の鍵盤だけ・マウスだけ・独自の app だけ (unsupported の行)・鍵盤とマウスの両方 (鍵盤だけ)。xgip_host は usb_enum.c を組むので hid_report.c を足す。common.mk の `hid_*.c` を hid_kbd.c・hid_kbd_map.c・hid_mouse.c・hid_report.c の明示の列にする。
**2-5. emit の flags (hid_report.h の注、hid_report.c)** — bit 0〜8 = Input 項目の値 (HID_VARIABLE 2・HID_RELATIVE 4・Null 64)、bit 16〜24 = `usage[]` の添字 (`f->first + index`、0〜511)、ほかは 0。鍵盤は flags を見ず、マウスは HID_RELATIVE だけを見るので今と同じ。count が用途の数より多い Variable は余りが最後の用途と同じ添字になる (1 つの入力として扱う)。
- `if (!emit(out, r->usage[f->first + index], value, (f->flags & 0x1ffu) | (u32)(f->first + index) << 16)) return -1;`
## 3. ホイールと 4・5 番目のボタン (H2)
```c
/* sys/include/usb_platform.h */  void usbp_input_wheel(u8 src, i16 delta);   /* 両機種の常駐は usb_input_wheel を呼ぶだけ。行は出さない */
/* sys/hal/input/usb_input.c */   void usb_input_wheel(u8 handle, i16 delta)
{
    struct usb_source *s = lookup(USBP_INPUT_MOUSE, handle);
    if (!s) return;                                             /* 知らない handle は何もしない */
    InputEvent e = { .src = s->src, .generation = s->generation, .time_ms = in2_time_ms(), .type = INPUT_EVENT_WHEEL, .x = delta };
    input_capture(&e);
}
/* sdk/include/os32/os32_in2.h */ #define IN2_MOUSE_BTN4 0x08   /* 次の行に IN2_MOUSE_BTN5 0x10 */
```
- hid_mouse.c の motion: 相対の Variable の 0x10038 → `m->wheel` (i16 に飽和)、ボタンは 0x90001〜0x90005 → bit 0〜4。mouse_done は今の `usbp_input_mouse` の後に、wheel が 0 でない時だけ `usbp_input_wheel`。向きは HID の値のまま (正 = 奥へ)、1 = 1 目盛り。Resolution Multiplier・横・6 番目以降は扱わない。
- usb_input.c を `& 0x1f`。古い口は 3 つのまま: mouse_ext.c を `pointer_buttons_locked() & 7`。5 つが見えるのは in2 (IN2_EV_BUTTON・IN2_MouseState.buttons) だけ。in2_test に `WHEEL delta=%d`・`BUTTON down=%02X changed=%02X`。usbmouse_imports.def に `usbp_input_wheel`。変異 2 本: Wheel の相対の条件を外す / 古い口の `& 7` を外す。台は hid_enum.c に足す。
- 今回は in2 の入口まで。GUI のスクロールは次の段 (別の設計)。候補: KAPI を 1 本足して WM が読む (v110)、または `in2_mouse_state` を WM にも許す (KAPI を足さない)。その先は gshell がポインタの下の窓へ積み、libos32gui がアプリへ渡し、filer・edit_gui・端末が ROLL UP/DOWN と同じ行送りにつなぐ。
## 4. hid_pad.c と hidpad.mod (H4・H5、番号 28)
**4-1. 置き場**
```c
struct hid_pad {
    struct hid_boot boot;                      /* 先頭。f->sc が指す。返すのは hid_release だけ */
    int slot; u16 generation; u8 dev;          /* slot -1 = 未取得、dev 0 = 未登録 */
    u8 nbtn, naxis, nhat, axis_seen;
    u8 what[512];                              /* usage[] の添字 → 0 = 捨てる、0x20+N = ボタン N、0x40+16×H = hat H、0x60+N = 軸 N */
    i32 amin[8]; u32 aspan[8]; u8 ashift[8];   /* 軸 N の min、寄せた後の span (1〜65535)、寄せた桁 */
    i32 hmin[2]; u8 hfour[2];                  /* hat H の min、4 方向なら 1 */
    u32 btn[HID_IDS]; u8 hat[HID_IDS][2]; i16 axis[8];   /* ボタンと hat は ID 別の最新 (合成は OR)、軸は最後の値 */
    Pad2Map map;                               /* 表の行か既定。attach の後は変えない */
};
```
**4-2. attach・返却**
```c
static void hid_input_release(struct hid_boot *b)             /* hid_gone から 1 回。取得の逆の順 */
{
    struct hid_pad *p = (struct hid_pad *)b;
    if (p->slot >= 0) in2_pad_detach(p->slot);
    if (p->dev) input_src_release(p->dev, p->generation);
    p->slot = -1; p->dev = 0;
}
static int pad_attach(struct usb_dev *d, struct usb_iface *f)
{
    struct hid_pad *p = f->sc;
    if (!p) {
        if (!(p = usbp_mem_alloc(sizeof(*p)))) return -USB_E_NOMEM;
        kmemset(p, 0, sizeof(*p)); p->slot = -1; f->sc = p; p->boot.dev = d; p->boot.iface = f; p->boot.app = f->app;
    }
    int rc = !p->boot.stopped && p->boot.stage == OPEN_IN && p->slot < 0 ? pad_open(p) : 0;   /* 負は -USB_E_INVAL か -USB_E_NOMEM。BUSY は返さない */
    if (rc < 0) { hid_stop(&p->boot); return rc; }
    return hid_progress(&p->boot, 0, pad_done);
}
const struct usb_class hid_pad_class = { .log = "[usb] hidpad %u:%u.%u addr=%u iface=%u rc=%d", .match = pad_match, .attach = pad_attach, .detach = hid_detach, .gone = hid_gone, .tick = 0, .release = hid_release };
```
- `pad_open` の順: 番号づけ (4-3) → 割り当て (`pad2_map_lookup(le16(ddesc+8), le16(ddesc+10), le16(ddesc+12), &p->map)` が 1 なら map_src=1、0 なら 4-4 で map_src=2。ボタンも軸も hat も 0 個なら -USB_E_INVAL) → `input_src_register(INPUT_KIND_PAD, INPUT_ORIGIN_USB, &p->generation)` (0 以下は -USB_E_NOMEM、正だけ `p->dev` に入れる) → `p->slot = in2_pad_attach(p->dev, &caps, 0, p)` (負は OS32_ERR_INVAL なら -USB_E_INVAL、ほかは -USB_E_NOMEM。xgip_pad.c と同じ)。
- caps: `.size = sizeof(caps)`・`.name = "HID pad"`・vid・pid・`.map_src` (1 / 2)・`.caps` は割り当てが 0 でない出力だけ最大値 (buttons の bit、lt・rt 255、スティック 32767)。ほかは 0。振動なし。
- `pad_done`: `hid_in_ok` が 0 なら戻る。一時 `struct { struct hid_pad *p; u32 btn; i16 axis[8]; u8 hat[2], seen; }` を 0 にして `hid_read`。戻りが 0 以上の時だけ btn[id]・hat[id] を置き換え、seen の軸を axis[] に写し axis_seen に足す → 全 ID を OR した Pad2Raw (nbtn・naxis・nhat は番号づけの数) → `pad2_map_apply` が 0 なら `in2_pad_report_native(p->slot, &g)`。最後に `usb_xfer_start`。
- emit: `w = what[(flags >> 16) & 511]`。軸: `v = (u32)(value - amin[n]) >> ashift[n]`、`axis[n] = (i16)(v * 65535u / aspan[n] - 32768)`。hat: `d = value - hmin[h]`、4 方向は `1 << d`、8 方向は {1,3,2,6,4,12,8,9}[d]。ボタン: value が 0 でなければ bit。いつも 1 を返す。
**4-3. 番号づけ (P4)** — 記述子の順 (`report.field[]` の順、欄の中は要素の順)。ほかと、数を越えた分は `what` を 0 のまま。この列を P0 §3 に書き、表の行もこの番号で照合する。
| 入力 | 条件 | 番号 |
|---|---|---|
| ボタン | 用途の頁が 0x09 (Variable は `min(count, usages)` 個、Array は用途の数だけ) | b、32 まで |
| hat | Variable の 0x10039 で span が 7 か 3 (幅の出し方は表の下)。その欄の flags に 64 を立てる | h、2 まで |
| 軸 | 絶対の Variable で span が 0 でない (幅の出し方は表の下)、用途が 0x10030〜0x10037 (X・Y・Z・Rx・Ry・Rz・Slider・Dial) か 0x200BA〜0x200C5 (Rudder・Throttle・Accelerator・Brake)。span が 65535 を越える間は 1 桁ずつ右へ寄せる | a、8 まで |
- **幅の出し方**: 軸も hat も `u32 span = f->max - (u32)f->min` (欄の min は i32、max は u32。符号の有無によらず正しい。max ≥ min は hid_report.c が確かめ済み)。i32 と u32 をそのまま比べない (min=-128・max=127 の軸が捨てられる)。hid_pad_host の正常例に min=-128・max=127 の軸を 1 本入れる。
**4-4. 既定の割り当て** — P0 §2 の 1 B の値。入力が無い所は 0。a(U) は用途 U の最初の軸の番号 (番号づけの時に局所の 8 項目に控える)。刻印と合わない機種は表に行を足す。
| 欄 | 値 |
|---|---|
| btn_src[0..3] 十字の上・下・左・右 | 0x41・0x44・0x48・0x42 (h0) |
| btn_src[4..9] START・BACK・L3・R3・LB・RB、[10..11]、[12..15] A・B・X・Y | 0x29・0x28・0x2a・0x2b・0x24・0x25 (b9・b8・b10・b11・b4・b5)、0・0、0x20・0x21・0x22・0x23 (b0〜b3) |
| axis_src[0..1] lx・ly | 0x60+a(X)・0x60+a(Y) (片方だけでも入れる。Y の向きは apply が直す) |
| axis_src[2..3] rx・ry | Z と Rz が両方在れば 0x60+a(Z)・0x60+a(Rz)。無くて Rx と Ry が両方在れば 0x60+a(Rx)・0x60+a(Ry)。ほかは 0 |
| axis_src[4..5] lt・rt | 右が Z・Rz で Rx と Ry が両方在れば 0x60+a(Rx)・0x60+a(Ry)。無ければ Brake と Accelerator が両方在る時 0x60+a(Brake)・0x60+a(Accelerator)。それも無ければ 0x26・0x27 (b6・b7) |
**4-5. 部品**
- hidpad_body.c は xgip_body.c と同じ形 (`hidpad_module_init`・`hidpad_module_ops`、`*out = &hid_pad_class`)。usb_driver_contract.h に `int hidpad_module_init(const struct usb_class **out);`、usb_core.h に `extern const struct usb_class hid_pad_class;`。表は部品の読み取り専用の領域 (最大 4,108 B)。行を入れる条件は P0 §1 のまま。
- import (16、確定は組んだ .o の `nm -u`): `hid_parse`・`hid_read`・`kmemset`・`kmemcpy`・`usb_ctrl_async`・`usb_ctrl_cancel_owner`・`usb_xfer_setup`・`usb_xfer_start`・`usb_xfer_unsetup_begin`・`usbp_mem_alloc`・`usbp_mem_free`・`in2_pad_attach`・`in2_pad_detach`・`in2_pad_report_native`・`input_src_register`・`input_src_release`。`usbp_input_release`・`usbp_input_src_alloc` が出たら止まって報告。
## 6. ファイルと大きさ
| 段 | ファイル |
|---|---|
| H1 | sys/dev/usb の usb_core.h・usb_enum.c・hid_iface.h (新)・hid_boot.h・hid_report.{c,h}・hid_kbd.c・hid_mouse.c (match と返却)、build/sources/common.mk・ownership.mk、tests の hid_enum.c・registry.toml・registry.config_sources.toml (hid_iface.h は、hid_boot.h を挙げている sources と xgip_host の sources に足す。xgip_host には hid_report.c・hid_report.h も足し、tests/input/xgip_host.py の enumeration に hid_report.c を足す)、USB_DESIGN.md §4-8 |
| H2 | hid_mouse.c、sys/include/usb_platform.h、sys/hal/input/usb_input.{c,h}・mouse_ext.c、sys/platform/pc98/usb_module_runtime.c、sys/platform/powermac/usb_key_report.c、sdk/include/os32/os32_in2.h、userland/diag/in2_test.c、tools/prototypes/usbmouse_imports.def |
| H4 | sys/dev/usb/hid_pad.c (新)、tests/input/hid_pad_host.py と台 (新)、ownership.mk、PADMAP_P0_DESIGN.md (§3 の用途の列・一意の条件の直し) |
| H5 | sys/dev/usb/hidpad_body.c (新)、sys/conf/modules.mk (行は xgip と同じ形、SRCS = hidpad_body.c hid_pad.c pad2_map.c pad2_table.S)、build/module.mk (padmap.bin の生成・`-I`・pad2_table.o の依存の 1 組)、tools/module_schema.py (行 28、`dependencies=(14,)`)、tools/prototypes/hidpad_imports.def (新)、usb_driver_contract.h・usb_core.h・config.h、sys/platform/pc98/usb_load.c (配列の末尾)、build/core.yaml、tools/ci/replay、THIRD_PARTY.md・README.OS32・USB_PARTS §3・RA266 |
| H6 | assets/padmap/devices.txt・README.OS32 |
- 大きさ (見積もり。実寸は段の報告に書く): usb.mod +約 0.3 KB、usbmouse.mod +約 0.2 KB、usbkbd.mod ほぼ同じ、hidpad.mod は本体 約 3.0 KB + 表 12 B〜 (ファイル 約 7.5 KB、RAM 1 ページ、挿さっている間は 1 台 約 4.6 KB)。PC-98 の常駐 +約 0.5 KB。起動 FD に USB の部品は無い。
- DMA: 17〜64 B の報告の緩衝は 16 枠 (control 8 + reports 8、ohci_dmamem.c)。鍵盤 4・マウス 4・パッド 4 で 12 (16 B 以下の報告は区切りの側)。足りなければ attach の失敗の行に出る。枠は増やさない。
## 7. 段と両機種
| 段 | 中身 | 前提 | 変異 (2 本まで) |
|---|---|---|---|
| H1 | §2 の全部と wildcard。両機種 | main に入れるのは、ヒープの直し (USB の service が kmalloc・kfree・krealloc の途中に入らない) が両機種で main に入った後。実装は先に進めてよい | boot でも先読み / 非 boot でも SET_PROTOCOL |
| H2 | §3。両機種 | H1 (並列にしない) | Wheel の相対の条件を外す / 古い口の `& 7` を外す |
| H4 | hid_pad.c をホストの検査 `hid_pad_host` まで (xgip_host と同じ台の形。記述子は F310 の D 形と ID 2 つの自作例。表に在る key と版違いは正常例で見る) | H1。H2 と並列にできる | hat の中立を上にする / ID 別の保持を外す |
| H5 | hidpad.mod (PC-98) と文書・許諾。報告に mem_size と実ページ数 | H4 | hidpad の登録を外す |
| H6 | F310 の D 形を表の最初の行に (PM) | H5 の実機とノートでの採取 | — |
| H7 | PowerMac の hidpad (os32powerpc) | H5 と P2 | 実装済み。実機は PPC-USB-RH |
- H1・H2 は共通のソースで、PowerMac はクラスが静的なまま効く (FD・CD の像の鍵盤も同じ)。段ごとに両機種で組む。H7 の条件: (1) P2 が済み、クラスを `usb_parts_load` で読む (2) pad2_core.c を PowerMac の常駐へ (pad2_absent.c を消す) (3) modules.mk の `MOD_hidpad_ON` に powermac を足し、既存の USB の 4 本と同じ形で NEED・LDFLAGS (memset)・RESIDENT も持たせる (padmap.bin の規則は共通の mk) (4) import の表は両機種で同じ名前だけ (5) common.mk の `hid_*.c` を明示の列に (H1 で済ませる) (6) root の一覧と許諾の文を PowerMac の配布物へ。全段の共通は USB_PARTS §8 と同じ。回す検査は os32-touched-checks で引く。要の物: H1・H2 は input_work_hid・xgip_host・b04_boot_lifetime・ppc_fd_boot、H5 は block_module_pairs・third_party_licenses。
## 8. 受入 (利用者の入口)
| 場 | 単位 | 手順と期待 |
|---|---|---|
| NP21/W | 回帰 | `[usb] no OHCI candidate` の 1 行だけ。GUI のマウスは今と同じ |
| QEMU の PowerMac | H1・H2 の後 | シェルの打鍵と GUI のマウス (クリック・ドラッグ) が今と同じ。H2 時点では in2_test が PowerMac の像に無いため、ホイールと 4・5 番目のボタンの表示は実機 Ra266 の (f) で見る (PM 決定 2026-12-24、H2 の点検) |
| 実機 Ra266、1 回目 | H1・H2・H5 をまとめて更新 1 回 | (a) `[usb]` の部品の 6 行が rc=0 (b) 今の鍵盤・マウスがシェルと GUI で今と同じ (c) F310 を X で挿す → `[usb] pad … rc=0`、D で挿し直す → `[usb] hidpad … rc=0`、in2_test に `HID pad vid=046D … map_src=2` (d) 左スティックの右いっぱいで lx=32767、上いっぱいで ly=32767、十字の上で bit 0、ボタンを順に押して bit が 1 つずつ出る (動作の確かめ) (e) 押したまま抜く → PADBTN の離しと NOTFOUND、挿し直して同じ slot (f) ホイールを回す → `WHEEL delta=±1`。4・5 番目のボタンが在れば押して離す → `changed=08`・`10`。GUI のクリックとドラッグは今と同じ |
| ノートの Ubuntu → 実機 Ra266、2 回目 | H6 の前に採取 1 回、H6 の像で 1 回 | D の F310 を挿し、bcdDevice・報告記述子・操作ごとの生の報告を採る (P0 §1 の採録の材料)。H6 の像では D の F310 が `map_src=1`、A・B・X・Y が刻印どおりの bit |
| PowerMac | H7 の後 | 部品の行が PC-98 と同じ。導入した HDD でパッドを挿し、/bin/in2_test.bin の能力・ボタン・軸と抜去時の表示を PC-98 と照合する |
## 9. 未決
無し (ユーザー 2026-12-23「1.2.OK 3.ない」)。
- 報告に書く 2 つ: 今回は in2_test とゲームの入口までで、GUI の画面はまだスクロールしない。鍵盤とマウスを 1 つの interface に同居させた機器は、鍵盤だけが動く。
- 持越し台帳に 1 行 (H1 の取り込みで立てる、組は「装置・像・道具が揃うのを待つ」): 「boot を名乗らない鍵盤・マウスの実機 (両方の app が在る物を含む)」。期待の出所は §2 とホストの検査 input_work_hid。
## 10. 作らない物・未確認
- 作らない: r1 §10 の列に、鍵盤とマウスの同居の両立 (H3)・記述子の貸し出し・挿した時の部品の読み込みを足す。
- 未確認: F310 の D 形の ID (046D:C216 のはず) と記述子、QEMU の usb-mouse の wheel の符号と 4・5 番目のボタン、usb-tablet の記述子、非 boot を挿した時に 1 回の service の中で `hid_parse` が最大 4 回走る時間 (測っていない)、hidpad.mod の実寸。
- 採否の形に足した細部 3 つ (採否と食い違う所は無い): (1) 2-5 の `f->flags & 0x1ffu` — hid_report.c は項目の値をそのまま flags に入れるので、上位が 0 でない記述子だと添字と混ざる (2) 4-2 の `!p->boot.stopped` — gone の後に入力元を取り直さない (3) 4-4 の lt・rt — r1 の「右が Rx・Ry なら Z・Rz をトリガに」は、2 本そろった時だけの決まりの下では起きない枝なので書いていない。

確定 (2026-12-23): Opus の最後の点検 (claude-opus-5-6) の 3 件 (幅の型・xgip_host の sources・H1 の前提) を PM が入れた。ユーザー「1.2.OK 3.ない」。
