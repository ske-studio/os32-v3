//! Only the GUI slot, GX calls and external dependencies are simulated.
use crate::{client, scroll::scroll, window};
use core::mem::{size_of, MaybeUninit};
use os32api::{
    gfx2::*,
    gui::{proto::*, stub::*, types::Rect},
    KernelAPI,
};

static mut SLOT: [u8; GUI_SLOT_SIZE] = [0; GUI_SLOT_SIZE];
static mut LOG: [u32; 64] = [0; 64];
static mut N: usize = 0;
static mut NEXT: u32 = 0;
static mut WIN: u32 = 10;
static mut FAIL: u32 = 0;
static mut INVALID: i32 = 0;
static mut POLLS: u32 = 0;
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
            POLLS += 1;
            if POLLS == 2 {
                return -20;
            }
        }
        4 => {
            record(arg);
            if arg == 10 {
                return COMMIT;
            }
        }
        5 | 82 => {
            let req = slot().add(GUI_SLOT_REQ_OFF);
            let r = req.cast::<GuiReqInvalidate>().read_unaligned();
            if arg != 0 || (r.window, r.rect.x, r.rect.y, r.rect.w, r.rect.h) != (10, 2, 3, 20, 10) {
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
            if (b.a, b.ag, b.sg) != (7, 9, b.sid + 100) {
                return -1;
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
    if (g as u32, fmt, usage) != (7, 1, 0) {
        return -1;
    }
    record(w as u32);
    record(h as u32);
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
    *ag = 9;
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
        || !trace(&[16, 22, 101, 80, 60, 26, 10, 1, 80, 60, 102, 1, 17])
    {
        return 3;
    }
    FAIL = 0;
    let mut id = 0;
    if crate::shlib::os32gui_win_create(&spec, &mut id) != 0
        || id != 10
        || !trace(&[16, 22, 101, 80, 60, 26, 10, 2, 80, 60])
    {
        return 4;
    }
    if client::win_resize(10, 90, 70).is_err() || !trace(&[101, 90, 70, 19, 10, 3, 90, 70, 102, 2])
    {
        return 5;
    }
    FAIL = 19;
    if client::win_resize(10, 91, 71) != Err(client::GuiErr(-12))
        || !trace(&[101, 91, 71, 19, 10, 4, 91, 71, 102, 4])
    {
        return 6;
    }
    FAIL = 0;
    WIN = 8;
    if window::create_raw(&spec) != Ok(8) || !trace(&[16, 22, 101, 80, 60, 26, 8, 5, 80, 60]) {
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
    if ret != Err(client::GuiErr(-20)) || !trace(&[103, 2, 103, 4, 10, 19, 10, 3, 90, 70, 103, 2]) {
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
    0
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
