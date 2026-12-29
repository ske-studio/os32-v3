//! Only the GUI slot, GX calls and external dependencies are simulated.
use crate::{client, scroll::scroll, window};
use core::mem::{size_of, MaybeUninit};
use os32api::{
    gfx2::*,
    gui::{proto::*, stub::*, types::Rect},
    KernelAPI,
};

static mut SLOT: [u8; GUI_SLOT_SIZE] = [0; GUI_SLOT_SIZE];
static mut LOG: [u32; 128] = [0; 128];
static mut N: usize = 0;
static mut NEXT: u32 = 0;
static mut WIN: u32 = 10;
static mut FAIL: u32 = 0;
static mut INVALID: i32 = 0;
static mut POLLS: u32 = 0;
static mut COMMON: bool = false;
static mut UNBOUND: u32 = 0;
static mut GEN: u32 = 9;
static mut COMMIT: i32 = 0;

unsafe fn record(value: u32) {
    LOG[N] = value;
    N += 1;
}
unsafe fn trace(expected: &[u32]) -> bool {
    let ok = &LOG[..N] == expected;
    N = 0;
    ok
}
unsafe fn slot() -> *mut u8 {
    (&raw mut SLOT).cast()
}
unsafe extern "C" fn gui(op: u32, arg: u32) -> i32 {
    record(op);
    let resp = slot().add(GUI_SLOT_RESP_OFF);
    match op {
        1 => {
            if arg != 3 {
                return -1;
            }
            resp.cast::<GuiRespInit>().write_unaligned(GuiRespInit {
                adapter: 7,
                adapter_gen: 9,
                fmt: 1,
            });
        }
        2 => {
            if COMMON {
                let h = client::read_header();
                return h.ring_tail.wrapping_sub(h.ring_head) as i32;
            }
            POLLS += 1;
            if POLLS == 2 {
                return -20;
            }
        }
        27 => {
            let w = slot()
                .add(GUI_SLOT_REQ_OFF)
                .cast::<GuiReqWindow>()
                .read_unaligned()
                .window;
            record(w);
            resp.cast::<GuiRespBindInfo>()
                .write_unaligned(GuiRespBindInfo {
                    a: 7,
                    ag: GEN,
                    fmt: 1,
                    w: 80,
                    h: 60,
                    bound: (UNBOUND != w && UNBOUND != u32::MAX) as u32,
                });
        }
        3 if COMMON => return -20,
        4 => {
            record(arg);
            if COMMON && arg == 8 && COMMIT == OS32_ERR_STALE {
                UNBOUND = arg;
                return COMMIT;
            }
            if arg == 10 {
                return COMMIT;
            }
        }
        5 | 82 => {
            let req = slot().add(GUI_SLOT_REQ_OFF);
            let r = req.cast::<GuiReqInvalidate>().read_unaligned();
            if COMMON && op == 5 {
                record(r.window);
                return if (r.rect.x, r.rect.y, r.rect.w, r.rect.h) == (0, 0, 80, 60) {
                    0
                } else {
                    -90
                };
            }
            if arg != 0 || (r.window, r.rect.x, r.rect.y, r.rect.w, r.rect.h) != (10, 2, 3, 20, 10)
            {
                return -90;
            }
            if op == 5 {
                return INVALID;
            }
            let scroll = req.cast::<GuiReqScroll>().read_unaligned();
            if (scroll.dx, scroll.dy) != (2, -2) {
                return -91;
            }
        }
        16 => return WIN as i32,
        22 => resp.cast::<GuiRespRect>().write_unaligned(GuiRespRect {
            result: 0,
            rect: GuiRect16 {
                x: 15,
                y: 27,
                w: 80,
                h: 60,
            },
        }),
        19 | 26 => {
            let b = slot()
                .add(GUI_SLOT_REQ_OFF)
                .cast::<GuiReqWinBind>()
                .read_unaligned();
            if (b.a, b.ag, b.sg) != (7, GEN, b.sid + 100) {
                return -1;
            }
            if COMMON && op == 19 && FAIL != op {
                resize_reply(b);
            }
            for v in [b.window, b.sid, b.w, b.h] {
                record(v);
            }
        }
        _ => {}
    }
    if FAIL == op {
        -12
    } else {
        0
    }
}

#[no_mangle]
unsafe extern "C" fn gx_index_colors(_: *mut GX, _: u32, _: u32, _: *const u32) -> i32 {
    -1 // INDEX8 must never install a private palette.
}
#[no_mangle]
unsafe extern "C" fn gx_close(_: *mut *mut GX) -> i32 { 0 }
#[no_mangle]
unsafe extern "C" fn gfx2_draw_attach(a: u32, out: *mut *mut GX) -> i32 {
    record(100);
    slot().add(GUI_SLOT_RESP_OFF).write_bytes(0, 12);
    *out = a as *mut GX;
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_create(
    g: *mut GX,
    w: i32,
    h: i32,
    fmt: u32,
    usage: u32,
    out: *mut *mut GXSurface,
) -> i32 {
    record(101);
    if (g as u32, fmt, usage) != (7, 1, 1) {
        return -1;
    }
    record(w as u32);
    record(h as u32);
    if COMMON && w == 99 {
        return -4;
    }
    if FAIL == 101 {
        return -12;
    }
    NEXT += 1;
    *out = NEXT as *mut GXSurface;
    0
}
#[no_mangle]
unsafe extern "C" fn gx_bound_identity(
    s: *mut GXSurface,
    a: *mut u32,
    ag: *mut u32,
    sid: *mut u32,
    sg: *mut u32,
) -> i32 {
    *a = 7;
    *ag = GEN;
    *sid = s as u32;
    *sg = *sid + 100;
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_free(s: *mut GXSurface) -> i32 {
    record(102);
    record(s as u32);
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_flush(_: *mut GX) -> i32 {
    record(103);
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_copy(
    d: *mut GXSurface,
    dr: GXRect,
    s: *mut GXSurface,
    sr: GXRect,
    key: *const GXColor,
) -> i32 {
    record(104);
    if d != s
        || d as u32 != 3
        || !key.is_null()
        || (sr.x, sr.y, dr.x, dr.y, dr.w, dr.h) != (2, 5, 4, 3, 18, 8)
    {
        return -1;
    }
    if FAIL == 104 {
        -12
    } else {
        0
    }
}

struct Empty;
impl App for Empty {}

#[no_mangle]
pub unsafe extern "C" fn probe() -> i32 {
    extern "C" fn unexpected() {
        loop {}
    }
    let mut k = MaybeUninit::<KernelAPI>::uninit();
    for i in 0..size_of::<KernelAPI>() / 4 {
        k.as_mut_ptr()
            .cast::<usize>()
            .add(i)
            .write(unexpected as *const () as usize);
    }
    let api = k.assume_init_mut();
    api.kprintf = quiet_print;
    api.gui_call = gui;
    api.gfx2_session_info = session;
    api.shm_base = (slot() as u32).wrapping_sub(GUI_SHM_OFFSET);
    api.version = os32api::KAPI_VERSION;
    if crate::shlib::os32gui_shlib_init(api) != 0
        || crate::shlib::os32gui_client_init() != 0
        || !trace(&[1, 100])
    {
        return 1;
    }
    let spec = core::mem::zeroed();
    FAIL = 101;
    if window::create_raw(&spec) != Err(client::GuiErr(-12)) || !trace(&[16, 22, 101, 80, 60, 17]) {
        return 2;
    }
    FAIL = 26;
    if window::create_raw(&spec) != Err(client::GuiErr(-12))
        || !trace(&[16, 22, 101, 80, 60, 1, 0, 0, 80, 60, 0, 103, 26, 10, 1, 80, 60, 102, 1, 17])
    {
        return 3;
    }
    FAIL = 0;
    let mut id = 0;
    if crate::shlib::os32gui_win_create(&spec, &mut id) != 0
        || id != 10
        || !trace(&[16, 22, 101, 80, 60, 2, 0, 0, 80, 60, 0, 103, 26, 10, 2, 80, 60])
    {
        return 4;
    }
    if client::win_resize(10, 90, 70).is_err() || !trace(&[101, 90, 70, 3, 0, 0, 90, 70, 0, 103, 19, 10, 3, 90, 70, 102, 2])
    {
        return 5;
    }
    FAIL = 19;
    if client::win_resize(10, 91, 71) != Err(client::GuiErr(-12))
        || !trace(&[101, 91, 71, 4, 0, 0, 91, 71, 0, 103, 19, 10, 4, 91, 71, 102, 4])
    {
        return 6;
    }
    FAIL = 0;
    WIN = 8;
    if window::create_raw(&spec) != Ok(8) || !trace(&[16, 22, 101, 80, 60, 5, 0, 0, 80, 60, 0, 103, 26, 8, 5, 80, 60]) {
        return 7;
    }
    if client::commit(0).is_err() || !trace(&[103, 4, 10, 4, 8]) {
        return 8;
    }
    let info = crate::draw::screen_info();
    if (
        info.width,
        info.height,
        info.bpp,
        info.format,
        info.flags,
        info.lease_first,
        info.lease_count,
        info.lease_mask,
    ) != (640, 400, 4, 0, 0, 8, 4, 0xf00)
    {
        return 16;
    }
    let dst = window::surface_of(10);
    crate::clip::set_base_clip(dst, Rect::new(1, 2, 10, 10));
    crate::clip::push_clip(Rect::new(2, 1, 5, 5));
    let style = os32api::gui::types::Style::new(6, 7);
    crate::draw::fill_rect(dst, Rect::new(0, 0, 20, 20), style);
    crate::draw::fill_rect(
        dst,
        Rect::new(0, 0, 20, 20),
        style.with_flags(GUI_STYLE_XOR),
    );
    crate::clip::clear_base_clip();
    if !trace(&[3, 2, 2, 5, 4, 7, 3, 1, 1, 0x5a, 6]) {
        return 17;
    }
    COMMIT = -4;
    let retry = &[103, 4, 10, 19, 10, 3, 90, 70];
    if client::commit(0) != Err(client::GuiErr(-4)) || !trace(retry) {
        return 9;
    }
    let r = Rect::new(2, 3, 20, 10);
    let run = || scroll(10, r, 2, -2);
    if run() != Err(client::GuiErr(-4)) || !trace(retry) {
        return 10;
    }
    FAIL = 19;
    if run() != Err(client::GuiErr(-12)) || !trace(retry) {
        return 11;
    }
    COMMIT = 0;
    FAIL = 0;
    if run().is_err() || !trace(&[103, 4, 10, 104, 103, 82]) {
        return 12;
    }
    for op in [104, 82] {
        FAIL = op;
        for rc in [0, -15] {
            INVALID = rc;
            if run() != Err(client::GuiErr(if rc < 0 { rc } else { -12 })) {
                return 13;
            }
            if !trace(if op == 104 {
                &[103, 4, 10, 104, 5]
            } else {
                &[103, 4, 10, 104, 103, 82, 5]
            }) {
                return 14;
            }
        }
    }
    COMMIT = -4;
    FAIL = 0;
    let ret = crate::app::run_vt(&vtable_of::<Empty>(), (&raw mut APP).cast(), &mut Ui::new());
    if ret != Err(client::GuiErr(-20))
        || !trace(&[
            27, 10, 27, 8, 103, 2, 103, 4, 10, 19, 10, 3, 90, 70, 27, 10, 27, 8, 103, 2,
        ])
    {
        return 15;
    }
    FAIL = 17;
    window::drop_window(10);
    if !trace(&[17]) || window::surface_of(10).is_null() {
        return 18;
    }
    FAIL = 0;
    window::drop_window(10);
    if !trace(&[17, 102, 3]) || !window::surface_of(10).is_null() {
        return 19;
    }
    let rc = common_poll();
    if rc != 0 { return rc; }
    configure_callbacks();
    // 押下で窓を閉じ、同じ枠に作った窓のボタンの上で離す。
    let down = GuiEvent {
        kind: GUI_EV_BUTTON, sub: 1, window: 8, serial: 0, payload: [0, 0, 0, 0, 1, 0, 0, 0],
    };
    batch(&[down, GuiEvent { sub: 0, window: 12, ..down }], false);
    N = 0;
    let mut cb = ReplaceWindow { spec, ready: false, clicked: false };
    let ret = crate::shlib::os32gui_run(
        &vtable_of::<ReplaceWindow>(), (&raw mut cb).cast(), &mut Ui::new(),
    );
    if ret != -20 || !cb.ready || cb.clicked { return 38; }
    0
}

struct ReplaceWindow {
    spec: GuiWinSpec,
    ready: bool,
    clicked: bool,
}
impl App for ReplaceWindow {
    fn on_raw(&mut self, _: &mut Ui, ev: &GuiEvent) {
        if ev.sub == 0 { return; }
        window::drop_window(ev.window);
        unsafe { WIN = 12; }
        let Ok(12) = window::create_raw(&self.spec) else { return; };
        let Ok(button) = crate::widget::button(b"OK") else { return; };
        self.ready = window::set_root_of(12, button).is_ok();
    }
    fn on_click(&mut self, _: &mut Ui, _: WidgetId) {
        self.clicked = true;
    }
}
static mut APP: Empty = Empty;

#[no_mangle]
unsafe extern "C" fn gx_head_now(_: *mut GX, h: *mut GFX2_HeadInfo) -> i32 {
    (*h).w = 640;
    (*h).h = 400;
    0
}
unsafe extern "C" fn session(a: u32, info: *mut GFX2_SessionInfo) -> i32 {
    if a != 7 {
        return -1;
    }
    (*info).display_fmt = 0;
    (*info).lease_first = 8;
    (*info).lease_count = 4;
    (*info).lease_mask = 0xf00;
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_fill(d: *mut GXSurface, r: GXRect, c: GXColor) -> i32 {
    for v in [
        d as u32, r.x as u32, r.y as u32, r.w as u32, r.h as u32, c.value,
    ] {
        record(v);
    }
    0
}
#[no_mangle]
unsafe extern "C" fn gx_pack(_: *mut GXSurface, color: GXColor, out: *mut u32) -> i32 {
    *out = color.value;
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_extended(
    _: *mut GX,
    d: *mut GXSurface,
    _: *mut GXSurface,
    _: *mut GXSurface,
    h: *const GFX2_ExtHeader,
) -> i32 {
    let m = &*h.cast::<crate::ffi::MaskedRop>();
    for v in [
        d as u32,
        m.header.code,
        m.op.op.into(),
        m.op.rop.into(),
        m.op.fg.v,
    ] {
        record(v);
    }
    0
}
use core::ffi::c_void;
use os32api::cfg::CfgDb;
#[no_mangle]
extern "C" fn gfx2_draw_put(_: *mut GXSurface, _: GXRect, _: *const c_void, _: u32) -> i32 {
    -1
}
#[no_mangle]
extern "C" fn gfx2_draw_mono(
    _: *mut GXSurface,
    _: GXRect,
    _: *const c_void,
    _: u32,
    _: GXColor,
    _: *const GXColor,
) -> i32 {
    -1
}
#[no_mangle]
extern "C" fn unicode_to_ank(_: u32) -> u8 {
    0
}
#[no_mangle]
extern "C" fn cfg_open(_: *mut *mut CfgDb, _: i32) -> i32 {
    -1
}
#[no_mangle]
extern "C" fn cfg_close(_: *mut CfgDb) -> i32 {
    -1
}
#[no_mangle]
extern "C" fn cfg_get_int(_: *mut CfgDb, _: *const u8, _: *const u8, d: i32) -> i32 {
    d
}

extern "C" {
    fn poll_from_c(out: *mut GuiEvent, cap: u32) -> i32;
    fn resize_from_c(window: u32) -> i32;
    fn configure_move_ok(ok: i32);
    fn configure_resize_ok(ok: i32);
    fn quiet_print(attr: u8, fmt: *const u8, ...);
}

#[no_mangle]
unsafe extern "C" fn gfx2_draw_close(_: *mut GX) -> i32 {
    record(105);
    0
}

unsafe fn batch(events: &[GuiEvent], overflow: bool) {
    let mut h = client::read_header();
    h.flags = if overflow { GUI_HDR_FLAG_OVERFLOW } else { 0 };
    h.ring_head = u16::MAX;
    h.ring_tail = h.ring_head.wrapping_add(events.len() as u16);
    slot().cast::<GuiSlotHeader>().write_unaligned(h);
    for (i, ev) in events.iter().enumerate() {
        let at = h.ring_head.wrapping_add(i as u16) as usize % GUI_RING_CAPACITY;
        slot()
            .add(GUI_SLOT_RING_OFF)
            .cast::<GuiEvent>()
            .add(at)
            .write_unaligned(*ev);
    }
}

// 短い取得で残った他窓のイベントを保ち、確定と全面 PAINT を続ける。
unsafe fn resize_reply(b: GuiReqWinBind) {
    let h = client::read_header();
    // batch の先頭をまだ読んでいない自発 resize は提案への応答ではない。
    if h.ring_head == u16::MAX || h.ring_head == h.ring_tail { return; }
    let ring = slot().add(GUI_SLOT_RING_OFF).cast::<GuiEvent>();
    let mut events = [core::mem::zeroed::<GuiEvent>(); GUI_RING_CAPACITY];
    let mut n = 0;
    for i in 0..h.ring_tail.wrapping_sub(h.ring_head) {
        let ev = ring.add(h.ring_head.wrapping_add(i) as usize % GUI_RING_CAPACITY).read_unaligned();
        if ev.window != b.window || !matches!(ev.kind, GUI_EV_PAINT | GUI_EV_CONFIGURE) {
            events[n] = ev;
            n += 1;
        }
    }
    for kind in [GUI_EV_CONFIGURE, GUI_EV_PAINT] {
        let ev = &mut events[n];
        ev.kind = kind;
        ev.window = b.window;
        ev.payload[4..6].copy_from_slice(&(b.w as i16).to_ne_bytes());
        ev.payload[6..].copy_from_slice(&(b.h as i16).to_ne_bytes());
        n += 1;
    }
    let mut h = h;
    h.ring_tail = h.ring_head;
    for ev in &events[..n] {
        ring.add(h.ring_tail as usize % GUI_RING_CAPACITY).write_unaligned(*ev);
        h.ring_tail = h.ring_tail.wrapping_add(1);
    }
    slot().cast::<GuiSlotHeader>().write_unaligned(h);
}

struct Callbacks(bool);
impl Callbacks {
    fn resize(&self, marker: u32) {
        unsafe {
            record(marker);
            if self.0 {
                let _ = resize_from_c(8);
            } else {
                let _ = client::win_resize(8, 92, 72);
            }
        }
    }
}
impl App for Callbacks {
    fn on_overflow(&mut self, _: &mut Ui, _: u16) {
        self.resize(110);
    }
    fn on_raw(&mut self, _: &mut Ui, _: &GuiEvent) {
        self.resize(111);
    }
    fn on_key(&mut self, _: &mut Ui, _: u32, _: u8, _: u8, _: u8, _: bool) {
        self.resize(112);
    }
}

unsafe fn common_poll() -> i32 {
    COMMON = true;
    COMMIT = 0;
    window::drop_window(8);
    if window::create_raw(&core::mem::zeroed()) != Ok(8) {
        return 20;
    }
    WIN = 11;
    if window::create_raw(&core::mem::zeroed()) != Ok(11) {
        return 20;
    }
    N = 0;
    if client::call(2, 0) != Err(client::GuiErr::INVAL)
        || crate::shlib::os32gui_raw_call(2, 0) != OS32_ERR_INVAL
        || N != 0
    {
        return 21;
    }
    let key = GuiEvent {
        kind: GUI_EV_KEY,
        serial: 17,
        sub: 0,
        window: 11,
        payload: [0; 8],
    };
    let old = GuiEvent {
        kind: GUI_EV_CONFIGURE,
        window: 8,
        ..key
    };
    let paint = GuiEvent {
        kind: GUI_EV_PAINT,
        ..old
    };
    let proposal = |w: i16| {
        let mut ev = GuiEvent { sub: 1, ..old };
        ev.payload[4..6].copy_from_slice(&w.to_ne_bytes());
        ev.payload[6..].copy_from_slice(&72i16.to_ne_bytes());
        ev
    };
    let mut out = [key; 5];
    for c in [false, true] {
        let poll = |buf: &mut [GuiEvent]| {
            if c {
                poll_from_c(buf.as_mut_ptr(), buf.len() as u32)
            } else {
                client::poll(buf).map_or_else(|e| e.code(), |p| p.count as i32)
            }
        };
        batch(&[proposal(99), key, paint], false);
        if poll(&mut []) != 0 || client::read_header().ring_head != u16::MAX {
            return 22;
        }
        N = 0;
        if poll(&mut out[..2]) != 2 || client::read_header().ring_head != 1 {
            return 23;
        }
        let ev = out[0];
        if (ev.kind, ev.sub, ev.window, ev.serial) != (GUI_EV_RESIZE_FAILED, 0, 8, 17)
            || ev.payload[..4] != (-4i32).to_ne_bytes()
            || ev.payload[4..] != [0; 4]
            || (out[1].kind, out[1].window) != (GUI_EV_KEY, 11)
            || !trace(&[27, 8, 27, 11, 103, 2, 101, 99, 72])
        {
            return 24;
        }
        if poll(&mut out) != 1 || out[0].kind != GUI_EV_PAINT {
            return 25;
        }
        N = 0;
        let Ok(root) = crate::widget::label(b"") else { return 34; };
        if window::set_root_of(8, root).is_err() { return 34; }
        crate::app::flush_damage();
        batch(&[proposal(90), paint, key], false);
        let sid = NEXT + 1;
        if poll(&mut out[..1]) != 0 || poll(&mut out) != 3
            || (out[0].kind, out[0].window, out[0].serial) != (GUI_EV_KEY, 11, 17)
            || (out[1].kind, out[1].sub, out[2].kind) != (GUI_EV_CONFIGURE, 0, GUI_EV_PAINT)
            || out[1..3].iter().any(|ev| ev.window != 8 || (ev.rect().w, ev.rect().h) != (90, 72))
            || crate::surface::surface_size(window::surface_of(8)) != (90, 72)
            || window::bound_surface(8).map(|(_, e)| e.surf as u32) != Ok(sid)
        {
            return 35;
        }
        let rect = crate::widget::rect(root);
        if (rect.w, rect.h) != (90, 72) { return 36; }
        N = 0;
        batch(&[old, key, proposal(91), paint], false);
        if poll(&mut out) != 1 || out[0].kind != GUI_EV_KEY || window::client_size_of(8) != (91, 72)
        {
            return 26;
        }
        N = 0;
        FAIL = 19;
        batch(&[proposal(92), paint, key], false);
        let sid = NEXT + 1;
        if poll(&mut out) != 3
            || out[0].kind != GUI_EV_RESIZE_FAILED
            || out[0].payload[..4] != (-12i32).to_ne_bytes()
            || out[1].kind != GUI_EV_PAINT
            || !trace(&[
                27, 8, 27, 11, 103, 2, 101, 92, 72, sid, 0, 0, 92, 72, 0, 103, 19, 8, sid, 92, 72, 102, sid,
            ])
        {
            return 27;
        }
        FAIL = 0;
        batch(&[key, proposal(92)], true);
        let first = NEXT + 1;
        let mut cb = Callbacks(c);
        let ret = crate::shlib::os32gui_run(
            &vtable_of::<Callbacks>(),
            (&raw mut cb).cast(),
            &mut Ui::new(),
        );
        if ret != -20
            || !trace(&[
                27,
                8,
                27,
                11,
                103,
                2,
                101,
                92,
                72,
                first, 0, 0, 92, 72, 0, 103,
                19,
                8,
                first,
                92,
                72,
                102,
                first - 2,
                110,
                101,
                92,
                72,
                first + 1, 0, 0, 92, 72, 0, 103,
                19,
                8,
                first + 1,
                92,
                72,
                102,
                first,
                111,
                101,
                92,
                72,
                first + 2, 0, 0, 92, 72, 0, 103,
                19,
                8,
                first + 2,
                92,
                72,
                102,
                first + 1,
                112,
                101,
                92,
                72,
                first + 3, 0, 0, 92, 72, 0, 103,
                19,
                8,
                first + 3,
                92,
                72,
                102,
                first + 2,
                103,
                4,
                8,
                4,
                11,
                103,
                3,
            ])
        {
            return 28;
        }
        // 一方の失敗の後も、他窓の提案を処理する。
        let other = GuiEvent {
            window: 11,
            ..proposal(94)
        };
        batch(&[proposal(99), key, other], false);
        if poll(&mut out) != 2
            || out[0].kind != GUI_EV_RESIZE_FAILED
            || out[1].kind != GUI_EV_KEY
            || window::client_size_of(11) != (94, 72)
            || window::client_size_of(8) != (92, 72)
        {
            return 32;
        }
        if client::win_resize(11, 80, 60).is_err() || client::win_resize(8, 80, 60).is_err() {
            return 33;
        }
        N = 0;
    }
    batch(&[key], false);
    UNBOUND = 8;
    FAIL = 26;
    let sid = NEXT + 1;
    if client::poll(&mut out).err() != Some(client::GuiErr(-12))
        || !trace(&[27, 8, 102, sid - 1, 101, 80, 60, sid, 0, 0, 80, 60, 0, 103, 26, 8, sid, 80, 60, 102, sid, 27, 11])
    {
        return 29;
    }
    FAIL = 0;
    if client::poll(&mut out).map(|p| p.count) != Ok(1)
        || !trace(&[
            27, 8,
            101, 80, 60,
            sid + 1, 0, 0, 80, 60, 0, 103, 26, 8, sid + 1, 80, 60,
            5, 8,
            27, 11, 103, 2,
        ])
    {
        return 30;
    }
    GEN += 1;
    UNBOUND = u32::MAX;
    if client::poll(&mut out).is_err()
        || !trace(&[
            27, 8, 105, 100,
            101, 80, 60, sid + 2, 0, 0, 80, 60, 0, 103, 26, 8, sid + 2, 80, 60,
            5, 8,
            27, 11,
            101, 80, 60, sid + 3, 0, 0, 80, 60, 0, 103, 26, 11, sid + 3, 80, 60,
            5, 11,
            103, 2,
        ])
    {
        return 31;
    }
    UNBOUND = 0;
    COMMIT = OS32_ERR_STALE;
    let old = window::surface_of(8);
    if crate::surface::destroy_surface(old) != 0
        || client::commit(8) != Err(client::GuiErr::STALE)
        || client::poll(&mut out).is_err()
        || window::surface_of(8) == old
        || crate::surface::surface_size(window::surface_of(8)) != (80, 60)
        || !trace(&[102, sid + 2, 103, 4, 8, 27, 8, 101, 80, 60,
                    sid + 4, 0, 0, 80, 60, 0, 103, 26, 8, sid + 4, 80, 60, 5, 8, 27, 11, 103, 2])
    {
        return 37;
    }
    0
}

struct ConfigureCount(u32);
impl App for ConfigureCount {
    fn on_configure(&mut self, _: &mut Ui, _: u32) {
        self.0 += 1;
    }
}

unsafe fn configure_callbacks() {
    COMMIT = 0;
    window::drop_window(8);
    WIN = 8;
    configure_move_ok((window::create_raw(&core::mem::zeroed()) == Ok(8)) as i32);
    let configure = |sub, x: i16, w: i16, h: i16| {
        let mut ev = GuiEvent { kind: GUI_EV_CONFIGURE, sub, window: 8, serial: 0, payload: [0; 8] };
        ev.payload[..2].copy_from_slice(&x.to_ne_bytes());
        ev.payload[4..6].copy_from_slice(&w.to_ne_bytes());
        ev.payload[6..].copy_from_slice(&h.to_ne_bytes());
        ev
    };
    let mut cb = ConfigureCount(0);
    let run = |cb: &mut ConfigureCount| {
        N = 0;
        crate::shlib::os32gui_run(&vtable_of::<ConfigureCount>(), (cb as *mut ConfigureCount).cast(), &mut Ui::new())
    };
    batch(&[configure(0, 15, 80, 60), configure(0, 20, 80, 60)], false);
    configure_move_ok((run(&mut cb) == -20 && cb.0 == 0) as i32);

    // 共通 POLL が提案に応答し、未読の CONFIGURE を確定通知に置き換える。
    batch(&[configure(1, 20, 90, 72), configure(0, 20, 80, 60)], false);
    let mut out = [configure(0, 0, 0, 0)];
    N = 0;
    configure_resize_ok((client::poll(&mut out).map(|p| p.count) == Ok(0)
        && window::client_size_of(8) == (90, 72)) as i32);
    configure_resize_ok((run(&mut cb) == -20 && cb.0 == 1) as i32);
    batch(&[configure(0, 25, 90, 72)], false);
    configure_resize_ok((run(&mut cb) == -20 && cb.0 == 1) as i32);
}
