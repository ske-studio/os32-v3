//! Real Painter and GX, with a one-window WM model for issued and pending damage.
use crate::{app, client, shlib::*, uistate::s, widget, window};
use core::mem::{size_of, MaybeUninit};
use os32api::{
    gui::{
        proto::*,
        stub::*,
        types::{Rect, SurfaceId},
    },
    KernelAPI,
};

extern "C" {
    fn install_gx(api: *mut KernelAPI);
    fn pixel(sid: u32, x: u32, y: u32) -> u32;
    fn ops_begin();
    fn ops_one_glyph();
    fn run_flush_failed() -> !;
    fn check_run(width: i32, left: i32, right: i32, top: i32, bottom: i32);
}
static mut SLOT: [u8; GUI_SLOT_SIZE] = [0; GUI_SLOT_SIZE];
static mut ISSUED: bool = false;
static mut DISPLAY: u32 = 0;
static mut SCROLLS: u32 = 0;
static mut INVALIDATED: bool = false;
static mut MOVED: bool = false;
const BAND: Rect = Rect::new(2, 3, 20, 10);
static mut DIRECT: i32 = 0;
static mut ROUND: u32 = 0;

static mut RESTART: bool = false;

unsafe extern "C" fn gui(op: u32, arg: u32) -> i32 {
    let slot = (&raw mut SLOT).cast::<u8>();
    let resp = slot.add(GUI_SLOT_RESP_OFF);
    match op {
        1 => resp.cast::<GuiRespInit>().write_unaligned(GuiRespInit {
            adapter: 7,
            adapter_gen: 9,
            fmt: 3,
        }),
        27 => resp.cast::<GuiRespBindInfo>().write_unaligned(GuiRespBindInfo {
            a: 7, ag: if RESTART { 10 } else { 9 }, fmt: 3, w: 80, h: 60, bound: (!RESTART) as u32,
        }),
        16 => return 10,
        22 => resp.cast::<GuiRespRect>().write_unaligned(GuiRespRect {
            result: 0,
            rect: GuiRect16 {
                x: 0,
                y: 0,
                w: 80,
                h: 60,
            },
        }),
        2 => {
            ROUND += 1;
            if ROUND > 3 {
                return -20;
            }
            let ring = slot.add(GUI_SLOT_RING_OFF).cast::<GuiEvent>();
            let mut ev = GuiEvent {
                kind: GUI_EV_PAINT,
                sub: 0,
                serial: 1,
                window: 10,
                payload: [0; 8],
            };
            if ROUND == 1 || ROUND == 3 {
                let ring = ring.add(if ROUND == 1 { 0 } else { 3 });
                ring.write_unaligned(GuiEvent {
                    kind: GUI_EV_KEY,
                    sub: (ROUND == 3) as u8,
                    payload: [widget::SCAN_ROLLDOWN, 0, 0, 0, 0, 0, 0, 0],
                    ..ev
                });
                ev.payload
                    .as_mut_ptr()
                    .cast::<GuiRect16>()
                    .write_unaligned(GuiRect16 {
                        x: 70,
                        y: 50,
                        w: 1,
                        h: 1,
                    });
                ring.add(1).write_unaligned(ev);
                ISSUED = true;
                return 2;
            }
            if MOVED {
                ev.payload
                    .as_mut_ptr()
                    .cast::<GuiRect16>()
                    .write_unaligned(GuiRect16 {
                        x: 5,
                        y: 6,
                        w: 1,
                        h: 1,
                    });
                ring.add(2).write_unaligned(ev);
                return 1;
            }
        }
        4 if arg == 10 && ISSUED => {
            DISPLAY = pixel(1, 70, 50);
            ISSUED = false;
        }
        5 => {
            let d = slot
                .add(GUI_SLOT_REQ_OFF)
                .cast::<GuiReqInvalidate>()
                .read_unaligned();
            let r = Rect::new(d.rect.x, d.rect.y, d.rect.w, d.rect.h);
            if d.window == 10 {
                if ROUND == 3 {
                    INVALIDATED |= (r.x, r.y, r.w, r.h) == (BAND.x, BAND.y, BAND.w, BAND.h);
                } else if SCROLLS == 0 {
                    INVALIDATED |= r.contains(2, 2);
                } else {
                    MOVED |= r.contains(5, 6);
                }
            }
        }
        82 => SCROLLS += 1,
        _ => {}
    }
    0
}

struct Input(WidgetId);
impl App for Input {
    fn on_raw(&mut self, _: &mut Ui, ev: &GuiEvent) {
        if ev.kind == GUI_EV_KEY && ev.sub == 0 {
            let _ = widget::textarea_scroll(self.0, 1, &[], -1, 0);
        }
    }
    fn on_key(&mut self, _: &mut Ui, win: u32, scan: u8, _: u8, _: u8, down: bool) {
        if down && scan == widget::SCAN_ROLLDOWN {
            unsafe { DIRECT = os32gui_scroll(win, BAND, 0, -2) };
        }
    }
    fn on_paint(&mut self, _: &mut Ui, _: u32, surface: SurfaceId, rect: Rect) {
        os32gui_fill_rect(surface.raw(), rect, 2 << 8);
    }
    fn after_commit(&mut self, _: &mut Ui) {
        s().quit = true;
    }
}

unsafe extern "C" fn no_font(_: u32) -> *mut u8 {
    core::ptr::null_mut()
}
unsafe extern "C" fn ank(_: u8, out: *mut u8) {
    out.write_bytes(0x80, 16);
}

unsafe extern "C" fn jis(_: u32) -> u16 { 0x467c }
unsafe extern "C" fn kanji(_: u16, out: *mut u8) {
    for y in 0..16 {
        out.add(2 * y).write(0x55 ^ y as u8);
        out.add(2 * y + 1).write(0xa3 ^ y as u8);
    }
}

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
    api.version = os32api::KAPI_VERSION;
    api.gui_call = gui;
    api.shm_base = ((&raw mut SLOT) as u32).wrapping_sub(GUI_SHM_OFFSET);
    api.mem_alloc = no_font;
    api.kcg_read_ank = ank;
    api.unicode_to_jis = jis;
    api.kcg_read_kanji = kanji;
    install_gx(api);
    if os32gui_shlib_init(api) != 0
        || os32gui_client_init() != 0
        || window::create_raw(&core::mem::zeroed()) != Ok(10)
    {
        return 20;
    }
    crate::gstate::st().screen_valid = true;
    let dst = window::surface_of(10).raw();
    let bitmap = os32gui_create_surface(3, 1);
    let bounds = Rect::new(0, 0, 80, 60);
    os32gui_set_base_clip(dst, bounds);
    os32gui_fill_rect(dst, bounds, 4 << 8);
    os32gui_fill_rect(bitmap, Rect::new(0, 0, 3, 1), 255 << 8);
    for (x, c) in [(0, 6), (2, 2)] {
        os32gui_line(bitmap, x as i32, 0, x as i32, 0, c);
    }
    os32gui_blit(dst, 0, 0, bitmap, Rect::new(0, 0, 3, 1));
    os32gui_text(dst, 0, 20, b"\\".as_ptr(), 1, 1 | (2 << 8));
    os32gui_clear_base_clip();
    if client::flush().is_err() || pixel(2, 1, 0) != 255 {
        return 21;
    }
    ops_begin();
    os32gui_set_base_clip(dst, bounds);
    os32gui_text(dst, 0, 20, b"\\".as_ptr(), 1, 1 | (2 << 8));
    os32gui_clear_base_clip();
    if client::flush().is_err() {
        return 21;
    }
    ops_one_glyph();
    if (pixel(1, 0, 0), pixel(1, 1, 0), pixel(1, 2, 0)) != (0xcccccc, 0x00aa00, 0x666666) {
        return 22;
    }
    if (pixel(1, 0, 20), pixel(1, 1, 20)) != (0x000088, 0x666666) {
        return 23;
    }

    // 右側に 1 字ずつ置いた見本を作り、左側の一括描画と比較する。
    let line = "A日B".as_bytes();
    for style in [0x201, 0x201 | ((GUI_STYLE_TRANSPARENT_BG as u32) << 16)] {
        for (l, r, t, b) in [(0, 32, 0, 16), (3, 29, 2, 15), (19, 23, 0, 16)] {
            os32gui_set_base_clip(dst, bounds);
            os32gui_fill_rect(dst, Rect::new(0, 40, 80, 16), 4 << 8);
            for (x, ch) in [(40, &line[..1]), (48, &line[1..4]), (64, &line[4..])] {
                os32gui_text(dst, x, 40, ch.as_ptr(), ch.len() as u32, style);
            }
            os32gui_clear_base_clip();
            if client::flush().is_err() { run_flush_failed(); }
            ops_begin();
            os32gui_set_base_clip(dst, Rect::new(l, 40 + t, r - l, b - t));
            let width = os32gui_text(dst, 0, 40, line.as_ptr(), line.len() as u32, style);
            os32gui_clear_base_clip();
            if client::flush().is_err() { run_flush_failed(); }
            check_run(width, l.into(), r.into(), t.into(), b.into());
        }
    }

    let Ok(id) = widget::textarea() else {
        return 24;
    };
    let w = &mut s().widgets[widget::resolve(id).unwrap()];
    w.window = 10;
    w.rect = Rect::new(0, 0, 40, 40);
    let mut input = Input(id);
    let mut run = || {
        app::run_vt(
            &vtable_of::<Input>(),
            (&raw mut input).cast(),
            &mut Ui::new(),
        )
    };
    if run().is_err() || DISPLAY != 0x666666 || SCROLLS != 0 || !INVALIDATED {
        return 25;
    }

    // A stale green source is moved before the original damage reaches WM.
    os32gui_set_base_clip(dst, bounds);
    os32gui_fill_rect(dst, Rect::new(5, 6, 1, 1), 1 << 8);
    os32gui_clear_base_clip();
    s().damage.push(10, Rect::new(3, 8, 1, 1));
    if os32gui_scroll(10, Rect::new(2, 3, 20, 10), 2, -2) != 0
        || SCROLLS != 1
        || pixel(1, 5, 6) != 0x00aa00
    {
        return 26;
    }
    app::flush_damage();
    s().quit = false;
    if run().is_err() || pixel(1, 5, 6) != 0x666666 {
        return 27;
    }

    // PageDown and an uncovered pixel outside the band arrive in one POLL.
    os32gui_set_base_clip(dst, bounds);
    os32gui_fill_rect(dst, Rect::new(70, 50, 1, 1), 4 << 8);
    os32gui_clear_base_clip();
    DISPLAY = 0;
    INVALIDATED = false;
    s().quit = false;
    if run().is_err() || DIRECT >= 0 || SCROLLS != 1 || !INVALIDATED || DISPLAY != 0x666666 {
        return 29;
    }

    crate::gstate::st().fmt = 1;
    let planar = os32gui_create_window_surface(bounds);
    os32gui_set_base_clip(planar, bounds);
    os32gui_fill_rect(planar, bounds, 7 << 8);
    os32gui_line(planar, 0, 0, 3, 3, 16);
    os32gui_hline(planar, 0, 4, 4, 255 | ((GUI_STYLE_DOTTED as u32) << 16));
    os32gui_fill_rect(
        planar,
        Rect::new(0, 5, 2, 1),
        0xff10 | ((GUI_STYLE_DITHER50 as u32) << 16),
    );
    if client::flush().is_err() || (0..6).any(|y| (0..4).any(|x| pixel(3, x, y) != 7)) {
        return 28;
    }

    RESTART = true;
    if window::rebind(10).is_err() { return 30; }
    crate::gstate::st().screen_valid = true;
    let dst = window::surface_of(10).raw();
    os32gui_set_base_clip(dst, bounds);
    os32gui_fill_rect(dst, bounds, 6 << 8);
    os32gui_clear_base_clip();
    if client::flush().is_err() || pixel(4, 0, 0) != 0xcccccc { return 31; }
    0
}
use os32api::cfg::CfgDb;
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
