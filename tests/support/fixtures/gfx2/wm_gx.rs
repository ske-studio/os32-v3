// Loaded under fullscreen so the test can arm the real fullscreen gate.
use crate::{cursor, ffi::*, gx, wm::{self, Rect}};
use os32api::{gfx2::*, KernelAPI};
use std::{cell::RefCell, ffi::c_void, ptr};

#[derive(Default)]
struct Trace {
    sound: Vec<&'static str>,
    wheel: i32,
    reads: usize, sets: usize, switched: bool,
    mode_gets: usize,
    no_gfx: bool,
    test_exit: u32,
    labels: Vec<u8>,
    lang_ja: bool,
    mouse_mode: Option<&'static [u8]>,
    physical: bool,
    mouse_exclusive: bool,
    kana: std::collections::VecDeque<u32>,
    uisnd: Option<&'static [u8]>,
    words: Vec<(Vec<u8>, Vec<u8>)>,
    ime_pending: Vec<u8>,
    ime_candidate: Option<Vec<u8>>,
    ime_delivery: Vec<u8>,
    boot_writes: Vec<(Vec<u8>, Vec<u8>, i32)>,
    opened: Vec<u8>,
    executed: Vec<u8>,
    presents: Vec<[i32; 4]>,
    fail: usize,
    fail_op: Option<&'static str>,
    backend: u32,
    draws: Vec<(&'static str, [i32; 4], u32)>,
    format: u32,
    palette: Vec<u32>,
    returns: usize,
    staged: Vec<u8>,
    image: Vec<u8>,
    pos: (i32, i32),
    shown: bool,
    // Track the base pixel at Run on DRAW and after present.
    pixels: Vec<u8>,
    draw_tip: u8,
    front_tip: u8,
}
thread_local! { static TRACE: RefCell<Trace> = RefCell::default(); }
fn trace<T>(f: impl FnOnce(&mut Trace) -> T) -> T { TRACE.with(|t| f(&mut t.borrow_mut())) }

#[no_mangle]
static mut __os32_aux: *const ShellService = ptr::null();
extern "C" {
    fn mode_message(attr: u8, fmt: *const u8, ...);
    static mut warnings: i32;
}

unsafe extern "C" fn read_mode(key: *const u8, out: *mut u8, cap: u32) -> i32 {
    let name = std::ffi::CStr::from_ptr(key.cast()).to_bytes();
    if name == b"UISND" || name == b"GUI_MOUSE" {
        let Some(value) = trace(|t| if name == b"UISND" { t.uisnd } else { t.mouse_mode }) else { return 0; };
        assert!(cap as usize >= value.len(), "UISND capacity");
        ptr::copy_nonoverlapping(value.as_ptr(), out, value.len());
        return 1;
    }
    if name == b"LANG" {
        if !trace(|t| t.lang_ja) { return 0; }
        assert!(cap >= 3);
        ptr::copy_nonoverlapping(b"ja\0".as_ptr(), out, 3);
        return 1;
    }
    assert_eq!(name, b"GFXMODE");
    assert_eq!(cap, 32);
    trace(|t| t.reads += 1);
    let value = b"800x600-16bpp@60\0";
    ptr::copy_nonoverlapping(value.as_ptr(), out, value.len());
    1
}

#[no_mangle]
unsafe extern "C" fn gfx2_draw_mode_pick(g: *mut GX, want: *const u16, out: *mut GFX2_ModeInfo) -> i32 {
    assert_eq!(g, OWNER);
    let row = std::slice::from_raw_parts(want, 4);
    if trace(|t| t.test_exit != 0) {
        (*out).id = match row {
            [640,480,8,60] => 1,
            [800,600,16,60] => 17,
            [800,600,16,75] => 18,
            [800,600,8,60] => 19,
            _ => return -1,
        };
        return 0;
    }
    assert_eq!(row, &[800, 600, 16, 60]);
    (*out).id = 17;
    if trace(|t| t.fail_op == Some("missing")) { -1 } else { 0 }
}
#[no_mangle]
unsafe extern "C" fn gx_head_now(_: *mut GX, head: *mut GFX2_HeadInfo) -> i32 {
    (*head).mode_id = 1;
    (*head).fmt_scanout = 6;
    0
}
#[no_mangle]
extern "C" fn gfx2_draw_mode(g: *mut GX, id: u32) -> i32 {
    assert_eq!((g, id), (OWNER, 17));
    trace(|t| {
        t.sets += 1;
        t.palette.clear();
        if t.fail_op == Some("set") { return -1; }
        t.switched = true;
        t.format = 2;
        0
    })
}

fn screen_modes() {
    let mut st = wm::GuiState::NEW;
    for (fresh, fail, sets, reads, lines) in [
        (true, None, 1, 1, 0),
        (false, None, 2, 1, 0),
        (true, Some("missing"), 2, 2, 1),
        (true, Some("set"), 3, 3, 2),
    ] {
        trace(|t| {
            t.format = 1;
            t.fail_op = fail;
            t.switched = false;
            t.palette.clear();
        });
        assert_eq!(crate::screenmode::enter_screen(&mut st, fresh), 0);
        trace(|t| {
            assert_eq!(t.reads, reads, "boot key reads");
            assert_eq!(t.sets, sets, "mode sets");
            assert_eq!(t.palette[6], 0xcccccc);
            assert_eq!(t.palette.len(), 16);
        });
        let expected = if fail.is_none() { (800, 600, 17) } else { (640, 480, 0) };
        assert_eq!((st.screen_w, st.screen_h, st.applied), expected, "updated dimensions");
        assert_eq!(unsafe { warnings }, lines, "fallback warning");
        gx::close();
    }
    trace(|t| *t = Trace::default());
}

const OWNER: *mut GX = 1 as _;
const SCREEN: *mut GXSurface = 2 as _;
// 480-line desktop, 2px border and 18px menu rows (gui_gate.start_row).
static mut SCANS: usize = 0;

unsafe extern "C" fn list_programs(_: *const u8, cb: *mut u8, ctx: *mut u8) -> i32 {
    SCANS += 1;
    if SCANS <= 2 {
        let emit: extern "C" fn(*const u8, *mut u8) = core::mem::transmute(cb);
        let mut entry = [0u32; 66];
        let name = entry.as_mut_ptr().cast::<u8>();
        name.copy_from_nonoverlapping(b"A.BIN\0x".as_ptr(), 7);
        emit(name, ctx);
    }
    if SCANS == 1 { -1 } else { 0 }
}

fn program_cache(st: &mut wm::GuiState) {
    use crate::startmenu::*;
    reset();
    for (calls, rows) in [(1, 0), (2, 1), (2, 1), (3, 0), (3, 0)] {
        if calls == 3 && unsafe { SCANS } == 2 {
            invalidate_cache();
        }
        toggle_start(st);
        on_key(st, 0x1c);
        x3_cycle(st);
        x3_cycle(st);
        assert_eq!(unsafe { SCANS }, calls, "program scan retry");
        assert_eq!(program_rows(), rows, "program scan rows");
        close(st);
    }
    reset();
}

const fn start_y(row: i32) -> i32 {
    480 - crate::taskbar::TASKBAR_H - 2 - (crate::startmenu::ROOT_ITEMS as i32 - row) * 18 + 9
}
const RUN: (i32, i32) = (82, start_y(2));
const WHOLE: [i32; 4] = [0, 0, 640, 480];

// Both C tables contain word-sized function slots. Fill unused ones with a trap.
unsafe fn table<T>() -> Box<T> {
    extern "C" fn unexpected() { panic!("unexpected service call"); }
    let mut t = Box::<T>::new_uninit();
    let words = t.as_mut_ptr().cast::<*const ()>();
    for i in 0..size_of::<T>() / size_of::<usize>() {
        words.add(i).write(unexpected as *const ());
    }
    t.assume_init()
}
unsafe extern "C" fn service(v: u32, size: u32, out: *mut *const WmGfx) -> i32 {
    assert_eq!((v, size), (1, 144));
    let mut t = table::<WmGfx>();
    t.version = v;
    t.size = size;
    unsafe extern "C" fn count(_: u32, _: u32, fmt: u32) -> i32 {
        if trace(|t| t.fail_op == Some("fixed")) { 0 } else if fmt == 1 { 4 } else { 2 }
    }
    unsafe extern "C" fn get(_: u32, _: u32, fmt: u32, i: u32, m: *mut GFX2_ModeInfo) -> i32 {
        trace(|t| t.mode_gets += 1);
        let (id,w,h,hz) = if fmt == 1 {
            [(1,640,480,60),(2,640,350,60),(3,720,400,220),(19,800,600,60)][i as usize]
        } else { [(17,800,600,60),(18,800,600,75)][i as usize] };
        ((*m).id, (*m).w, (*m).h, (*m).fmt, (*m).refresh_mhz) = (id,w,h,fmt,hz*1000);
        0
    }
    t.mode_count = count;
    t.mode_get = get;
    t.handoff_arm = handoff_arm;
    t.caps = caps;
    t.surface_desc = desc;
    t.session_info = session;
    *out = Box::leak(t);
    0
}
unsafe extern "C" fn handoff_arm(a: u32, enable: u32) -> i32 {
    assert_eq!((a, enable), (7, 1));
    0
}
#[no_mangle]
extern "C" fn gx_screen_rebind(_: *mut GX) -> i32 { 0 }
#[no_mangle]
extern "C" fn gx_quiesce(_: *mut c_void) -> i32 { 0 }
unsafe extern "C" fn caps(a: u32, out: *mut GFX2_Caps, size: u32) -> i32 {
    assert_eq!((a, size as usize), (7, size_of::<GFX2_Caps>()));
    (*out).backend_kind = trace(|t| t.backend);
    0
}
unsafe extern "C" fn session(a: u32, out: *mut GFX2_SessionInfo) -> i32 {
    assert_eq!(a, 7);
    (*out).owner_app = 2;
    (*out).transfer_fmt = trace(|t| t.format);
    (*out).lease_first = 8;
    (*out).lease_count = 4;
    0
}
unsafe extern "C" fn desc(sid: u32, out: *mut GFX2_SurfaceDesc) -> i32 {
    assert_eq!(sid, 9);
    ((*out).w, (*out).h) = if trace(|t| t.switched) { (800, 600) } else { (640, 480) };
    0
}
#[no_mangle]
unsafe extern "C" fn gx_enter_wm(t: *const WmGfx, mode: u32, out: *mut *mut GX) -> i32 {
    assert_eq!(((*t).version, mode), (1, 0));
    *out = OWNER;
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_screen(g: *mut GX, out: *mut *mut GXSurface) -> i32 {
    assert_eq!(g, OWNER);
    *out = SCREEN;
    0
}
#[no_mangle]
unsafe extern "C" fn gx_bound_identity(s: *mut GXSurface, a: *mut u32, ag: *mut u32,
                                      sid: *mut u32, sg: *mut u32) -> i32 {
    assert_eq!(s, SCREEN);
    (*a, *ag, *sid, *sg) = (7, 8, 9, 10);
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_palette(g: *mut GX, first: u32, count: u32, rgb: *const u32) -> i32 {
    assert_eq!((g, first, count), (OWNER, 0, 16));
    trace(|t| t.palette = std::slice::from_raw_parts(rgb, 16).to_vec());
    0
}
#[no_mangle]
extern "C" fn gfx2_draw_close(g: *mut GX) -> i32 { assert_eq!(g, OWNER); 0 }

fn record(s: *mut GXSurface, op: &'static str, r: GXRect, v: u32) -> i32 {
    assert_eq!(s, SCREEN);
    trace(|t| {
        t.draws.push((op, [r.x, r.y, r.w, r.h], v));
        if t.fail_op == Some(op) { -7 } else { 0 }
    })
}
#[no_mangle]
extern "C" fn gfx2_draw_fill(s: *mut GXSurface, r: GXRect, c: GXColor) -> i32 {
    assert_eq!(c.kind, GX_COLOR_INDEX);
    if Rect::new(r.x, r.y, r.w, r.h).contains(RUN.0, RUN.1) {
        trace(|t| t.draw_tip = c.value as u8);
    }
    trace(|t| {
        if !t.pixels.is_empty() {
            for y in r.y..r.y + r.h {
                let i = (y * 640 + r.x) as usize;
                t.pixels[i..i + r.w as usize].fill(c.value as u8);
            }
        }
    });
    record(s, "fill", r, c.value)
}
#[no_mangle]
extern "C" fn gfx2_draw_line(s: *mut GXSurface, x: i32, y: i32, w: i32, h: i32, c: GXColor) -> i32 {
    assert_eq!(c.kind, GX_COLOR_INDEX);
    record(s, "line", GXRect {x, y, w, h}, c.value)
}
#[no_mangle]
extern "C" fn gfx2_draw_copy(d: *mut GXSurface, r: GXRect, s: *mut GXSurface, src: GXRect, key: *const GXColor) -> i32 {
    assert!(s == SCREEN && key.is_null());
    trace(|t| {
        if t.pixels.is_empty() { return; }
        let before = t.pixels.clone();
        for y in 0..r.h {
            let i = ((src.y+y)*640 + src.x) as usize;
            let j = ((r.y+y)*640 + r.x) as usize;
            t.pixels[j..j+r.w as usize].copy_from_slice(&before[i..i+r.w as usize]);
        }
    });
    record(d, "copy", r, 0)
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_get(s: *mut GXSurface, r: GXRect, px: *mut c_void, pitch: u32) -> i32 {
    if (r.x, r.y) == RUN {
        trace(|t| *px.cast::<u8>() = t.draw_tip);
    }
    record(s, "get", r, pitch)
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_create(g: *mut GX, w: i32, h: i32, fmt: u32, usage: u32,
                                      out: *mut *mut GXSurface) -> i32 {
    assert_eq!((g,w,h,fmt,usage), (OWNER,10,16,4,GX_USAGE_CPU));
    if trace(|t| t.fail_op == Some("create")) { return OS32_ERR_NOSPC; }
    *out = IMAGE;
    0
}
const IMAGE: *mut GXSurface = 3 as _;
#[no_mangle]
unsafe extern "C" fn gfx2_draw_put(s: *mut GXSurface, r: GXRect, px: *const c_void, pitch: u32) -> i32 {
    assert_eq!((s,r.x,r.y,r.w,r.h,pitch), (IMAGE,0,0,10,16,40));
    trace(|t| t.staged = std::slice::from_raw_parts(px.cast(), 640).to_vec());
    0
}
#[no_mangle]
extern "C" fn gfx2_draw_cursor_image(g: *mut GX, head: u32, s: *const GXSurface) -> i32 {
    assert_eq!((g,head,s), (OWNER,0,IMAGE.cast_const()));
    trace(|t| {
        if t.fail_op == Some("image") { return OS32_ERR_NOSPC; }
        t.image.clone_from(&t.staged);
        0
    })
}
#[no_mangle]
extern "C" fn gfx2_draw_free(s: *mut GXSurface) -> i32 {
    assert_eq!(s, IMAGE);
    trace(|t| { t.returns += 1; t.staged.clear(); });
    0
}
#[no_mangle]
extern "C" fn gfx2_draw_cursor_move(g: *mut GX, head: u32, x: i32, y: i32) -> i32 {
    assert_eq!((g,head), (OWNER,0));
    trace(|t| t.pos = (x,y));
    0
}
#[no_mangle]
extern "C" fn gfx2_draw_cursor_show(g: *mut GX, head: u32, show: u32) -> i32 {
    assert_eq!((g,head), (OWNER,0));
    trace(|t| { assert!(!t.image.is_empty()); t.shown = show != 0; });
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_mono(s: *mut GXSurface, r: GXRect, px: *const c_void, pitch: u32,
                             c: GXColor, bg: *const GXColor) -> i32 {
    assert!(bg.is_null() && c.kind == GX_COLOR_INDEX);
    if (r.x, r.y) == RUN && *px.cast::<u8>() & 0x80 != 0 {
        trace(|t| t.draw_tip = c.value as u8);
    }
    trace(|t| {
        if !t.pixels.is_empty() {
            for y in 0..r.h {
                for x in 0..r.w {
                    let byte = *px.cast::<u8>().add(y as usize * pitch as usize + x as usize / 8);
                    if byte & (0x80 >> (x % 8)) != 0 {
                        t.pixels[((r.y + y) * 640 + r.x + x) as usize] = c.value as u8;
                    }
                }
            }
        }
    });
    record(s, "mono", r, pitch)
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_present(g: *mut GX, r: *const GXRect) -> i32 {
    assert_eq!(g, OWNER);
    trace(|t| {
        t.presents.push([(*r).x, (*r).y, (*r).w, (*r).h]);
        if t.presents.len() == t.fail { return -7; }
        if Rect::new((*r).x, (*r).y, (*r).w, (*r).h).contains(RUN.0, RUN.1) {
            t.front_tip = t.draw_tip;
        }
        0
    })
}

#[no_mangle]
extern "C" fn bootcfg_gfx_option(i: u32) -> *const u8 {
    let names: &[&[u8]] = &[b"auto\0", b"pc98\0", b"pegc\0", b"cirrus\0"];
    if trace(|t| t.no_gfx) { return ptr::null(); }
    names.get(i as usize).map_or(ptr::null(), |s| s.as_ptr())
}

#[no_mangle]
extern "C" fn bootcfg_gfx_note(_: u32) -> *const u8 { ptr::null() }

#[no_mangle]
extern "C" fn bootcfg_gfx_reason() -> *const u8 { b"unused\0".as_ptr() }

#[no_mangle]
unsafe extern "C" fn bootcfg_read_gfx(_: *const KernelAPI, out: *mut u8, cap: u32) -> i32 {
    if trace(|t| t.fail_op == Some("cfg")) { return -1; }
    if cap < 5 { return -1; }
    ptr::copy_nonoverlapping(b"pegc\0".as_ptr(), out, 5);
    1
}

#[no_mangle]
unsafe extern "C" fn bootcfg_save(_: *const KernelAPI, key: *const u8, val: *const u8, only: i32) -> i32 {
    let bytes = |p: *const u8| std::ffi::CStr::from_ptr(p.cast()).to_bytes().to_vec();
    trace(|t| t.boot_writes.push((bytes(key), bytes(val), only)));
    if trace(|t| t.fail_op == Some("save")) { -5 } else { 0 }
}

fn screen_page(st: &mut wm::GuiState) {
    use crate::{modal::{self, boot, screen}, settings};
    let mut path = [0; 256];
    let name = b"/bin/gfxmodes.bin";
    path[..name.len()].copy_from_slice(name);
    for (exit, expected) in [(257, true), (1, false), (0x80000101, false), (2, true), (3, false)] {
        trace(|t| { t.test_exit = exit; t.no_gfx = false; t.fail_op = None; });
        assert_eq!(crate::run_program(st, &path, crate::LaunchVia::Wm), 0);
        assert_eq!(modal::is_open(), expected, "fullscreen failure dialog");
        modal::reset();
    }
    let key = |st: &mut wm::GuiState, scan| modal::on_key(st,scan,0,0);
    let enter = |st: &mut wm::GuiState| {
        boot::load();
        trace(|t| t.mode_gets = 0);
        screen::load(st);
        trace(|t| assert_eq!(t.mode_gets, usize::from(t.fail_op != Some("fixed")), "Settings current lookup"));
        assert!(modal::open_wm_settings(st,&settings::GuiCfg::NEW));
        for scan in [0x3d,0x3d,0x3d,0x3d,0x3d,0x3c] { key(st,scan); }
        assert_eq!(wm::flush_screen_dirty(st),0);
    };
    let drawn = |label: &str| trace(|t| t.labels.windows(label.len()).any(|w| w == label.as_bytes()));
    for (fail,reason) in [("fixed","fixed modes"), ("fd","not on this boot medium"), ("cfg","cannot use /etc/system.cfg")] {
        trace(|t| { t.test_exit = 1; t.no_gfx = false; t.fail_op = Some(fail); });
        trace(|t| t.labels.clear());
        enter(st);
        assert!(drawn(reason) && drawn("Back") && !drawn("Test"), "{fail} reason and Back");
        assert!(!key(st,0x1c));
        assert!(key(st,0));
        assert!(!screen::pending());
    }
    for (code,keep) in [(12,false),(11,false),(1,false),(10,false),(10,true)] {
        trace(|t| {
            t.boot_writes.clear();
            t.fail_op = None;
            t.test_exit = (1<<31) | (code<<8) | 1;
        });
        enter(st);
        assert_eq!(trace(|t| t.mode_gets), 7, "current lookup and one Screen enumeration");
        for scan in [0x3c,0x3d,0x3c,0x3d,0x3b] { key(st,scan); }
        assert_eq!(trace(|t| t.mode_gets), 7, "Screen bump must use cached modes");
        assert!(key(st,0x1c));
        assert!(!modal::is_open());
        if code == 12 {
            assert!(!screen::consume(st));
            assert!(!settings::pending(), "allow polling by parked test");
            super::child_exited(3, (10<<8) | 1);
            assert!(!super::restore_pending());
            super::parent_restored(2, trace(|t| t.test_exit));
            assert!(!screen::consume(st));
            pending_wheel(st);
            assert!(!crate::after_exec(st));
            assert_eq!((st.wheel_acc, trace(|t| t.wheel)), (0, 0), "wheel after fullscreen");
        }
        assert!(screen::consume(st));
        trace(|t| assert_eq!(t.executed,b"/bin/gfxmodes.bin test 800x600 16 75"));
        assert!(modal::is_settings());
        assert_eq!(wm::flush_screen_dirty(st),0);
        assert!(trace(|t| t.shown), "screen test cursor restored");
        assert_eq!(modal::focus_btn(),0);
        if code != 10 || keep {
            key(st,0x3c);
            assert_eq!(modal::focus_btn(),usize::from(code == 10),"screen confirmation");
        }
        assert_eq!(key(st,0x1c), !keep);
        trace(|t| assert!(t.boot_writes.is_empty()));
        if keep {
            trace(|t| { t.labels.clear(); t.fail_op = Some("save"); });
            assert!(screen::consume(st));
            assert_eq!(wm::flush_screen_dirty(st),0);
            assert!(drawn("Save failed (-5)") && !drawn("Saved"));
            key(st,0x3c);
            assert_eq!(modal::focus_btn(),1,"Retry after save failure");
            trace(|t| { assert_eq!(t.boot_writes.len(),1); t.boot_writes.clear(); t.fail_op = None; });
            key(st,0x1c);
            assert!(screen::consume(st));
            assert!(!screen::consume(st));
            trace(|t| assert_eq!(t.boot_writes,[(b"GFXMODE".to_vec(),b"800x600-16bpp@75".to_vec(),0)]));
            assert!(key(st,0x1c));
        }
    }
    // A held foreground app must keep polling while the Busy message is open.
    st.windows[0].owner = 2;
    trace(|t| { t.fail_op = None; t.executed.clear(); });
    enter(st);
    assert!(key(st, 0x1c));
    assert!(screen::pending());
    screen::consume(st);
    assert!(modal::is_open() && !modal::is_settings());
    assert!(!settings::pending(), "refused screen test blocked polling");
    assert!(trace(|t| t.executed.is_empty()));
    assert!(key(st, 0x1c));
    assert!(!screen::consume(st) && !modal::is_open(), "spurious test failure");
    trace(|t| t.test_exit = 0);
}

fn boot_page(st: &mut wm::GuiState) {
    use crate::{modal::{self, boot::{self, Page}}, settings};
    let key = |st: &mut wm::GuiState, scan| modal::on_key(st, scan, 0, 0);
    for empty in [false, true] {
        trace(|t| { t.no_gfx = empty; t.boot_writes.clear(); });
        boot::load();
        assert!(modal::open_wm_settings(st, &settings::GuiCfg::NEW));
        for scan in [0x3d, 0x3d, 0x3d, 0x34] { key(st, scan); }
        assert!(boot::page() == Page::Pick);
        assert_eq!(wm::flush_screen_dirty(st), 0);
        key(st, 0x1c);
        if empty {
            assert!(boot::page() == Page::Main);
            assert!(!settings::consume_boot(st));
            trace(|t| assert!(t.boot_writes.is_empty()));
        } else {
            assert!(boot::page() == Page::Pick, "boot same value");
            key(st, 0x3d);
            key(st, 0x1c);
            assert!(boot::page() == Page::Confirm);
            assert_eq!(wm::flush_screen_dirty(st), 0);
            assert!(!settings::consume_boot(st));
            key(st, 0x1c); // 既定の Back
            assert!(boot::page() == Page::Pick);
            assert!(!settings::consume_boot(st));
            for scan in [0x1c, 0x0f, 0x1c] { key(st, scan); }
            assert!(boot::page() == Page::Pick);
            trace(|t| assert!(t.boot_writes.is_empty()));
            assert!(settings::consume_boot(st));
            trace(|t| assert_eq!(t.boot_writes, [(b"GFX".to_vec(), b"cirrus".to_vec(), 0)]));
            key(st, 0);
        }
        assert!(key(st, 0));
    }
    // Cancel、変更を戻して OK、両方向の保存。GFX の候補なしでも選べる。
    for (ja, flips, exit, expected) in [
        (false, 1, 0, ""), (false, 2, 0x1c, ""),
        (false, 1, 0x1c, "ja"), (true, 1, 0x1c, "en"),
    ] {
        trace(|t| { t.lang_ja = ja; t.boot_writes.clear(); });
        boot::load();
        assert!(modal::open_wm_settings(st, &settings::GuiCfg::NEW));
        for _ in 0..4 { key(st, 0x3d); }
        assert_eq!(modal::settings_values().2, 4);
        for _ in 0..flips { key(st, 0x34); }
        assert!(key(st, exit));
        trace(|t| assert!(t.boot_writes.is_empty()));
        assert_eq!(settings::pending(), !expected.is_empty());
        settings::consume_boot(st);
        trace(|t| {
            if expected.is_empty() { assert!(t.boot_writes.is_empty()); }
            else { assert_eq!(t.boot_writes, [(b"LANG".to_vec(), expected.as_bytes().to_vec(), 0)]); }
        });
    }
}

fn add_word(st: &mut wm::GuiState) {
    use crate::{modal, startmenu};
    for (reading, cancel, expected) in [
        ("あ", 1, ""),
        ("い", 2, ""),
        ("abc", 0, "reading must be hiragana, up to 10 kana"),
        ("", 0, "reading must be hiragana, up to 10 kana"),
        ("あいうえおかきくけこさ", 0, "reading must be hiragana, up to 10 kana"),
        ("カナ", 0, "reading must be hiragana, up to 10 kana"),
        ("あいうえおかきくけこ", 0, "Word added"),
        ("おーえす", 0, "Word added"),
    ] {
        startmenu::toggle_start(st);
        assert!(startmenu::on_button(st, 82, start_y(4)));
        startmenu::take_swallow_up();
        assert_eq!(modal::msg_bytes(), b"Reading (hiragana)");
        modal::insert_commit(st, reading.as_bytes());
        assert!(modal::on_key(st, if cancel == 1 { 0 } else { 0x1c }, 0, 0));
        if cancel != 1 && expected != "reading must be hiragana, up to 10 kana" {
            assert_eq!(modal::msg_bytes(), b"Word");
            modal::insert_commit(st, b"OS32");
            assert!(modal::on_key(st, if cancel == 2 { 0 } else { 0x1c }, 0, 0));
        }
        if cancel == 0 {
            assert_eq!(modal::msg_bytes(), expected.as_bytes());
            assert!(modal::on_key(st, 0x1c, 0, 0));
        }
        assert!(!modal::is_open());
    }
    trace(|t| assert_eq!(t.words, [
        ("あいうえおかきくけこ".as_bytes().to_vec(), b"OS32".to_vec()),
        ("おーえす".as_bytes().to_vec(), b"OS32".to_vec()),
    ]));
}

fn mouse_word(st: &mut wm::GuiState) {
    use crate::{fep, modal};
    for (pending, candidate, cancel) in [("かな", None, false), ("かな", Some("仮名"), false), ("", None, false), ("かな", None, true)] {
        modal::open_wm_input(st, b"Reading (hiragana)\0", modal::WM_PURPOSE_WORD_YOMI);
        modal::insert_commit(st, "あ".as_bytes());
        assert!(modal::on_key(st, 0x1c, 0, 0));
        modal::insert_commit(st, b"OS32");
        fep::state().on = true;
        trace(|t| {
            t.words.clear();
            t.ime_pending = pending.as_bytes().to_vec();
            t.ime_candidate = candidate.map(|word| word.as_bytes().to_vec());
        });
        let r = modal::rect();
        // English OK and Cancel are 72 px wide, right-aligned with a 12 px gap.
        let x = r.right() - 10 - 36 - if cancel { 0 } else { 72 + 12 };
        assert!(modal::on_button(st, x, r.bottom() - 10 - 10));
        if cancel {
            trace(|t| assert!(t.words.is_empty() && t.ime_pending.is_empty()));
            assert!(!modal::is_open());
        } else {
            let expected = format!("OS32{}", candidate.unwrap_or(pending));
            trace(|t| assert_eq!(t.words, [("あ".as_bytes().to_vec(), expected.into_bytes())], "mouse OK commit"));
            assert!(modal::on_key(st, 0x1c, 0, 0));
        }
        fep::state().on = false;
    }
}

unsafe extern "C" fn mouse_state(out: *mut os32api::av::IN2_MouseState) -> i32 {
    (*out).wheel = trace(|t| std::mem::take(&mut t.wheel));
    0
}

// The Japanese dialog tests run separately, without draw_and_present.
pub(crate) fn install_mouse_api() {
    let mut api = unsafe { table::<KernelAPI>() };
    api.in2_mouse_state = mouse_state;
    os32api::os32_init(Box::leak(api));
}

fn pending_wheel(st: &mut wm::GuiState) {
    st.wheel_acc = 2;
    trace(|t| t.wheel = 1);
}

fn run_cursor(st: &mut wm::GuiState) {
    use crate::{modal, session, startmenu};
    startmenu::toggle_start(st);
    assert_eq!(wm::flush_screen_dirty(st), 0);
    cursor::move_to(st, RUN.0, RUN.1);
    pending_wheel(st);
    assert!(startmenu::on_button(st, RUN.0, RUN.1));
    assert_eq!((st.wheel_acc, trace(|t| t.wheel)), (0, 0), "wheel after Start");
    startmenu::take_swallow_up();
    assert!(modal::is_input());
    assert_eq!(wm::flush_screen_dirty(st), 0);
    modal::insert_commit(st, b"/usr/bin/gui_busy.bin /dir/file");
    pending_wheel(st);
    assert!(modal::on_key(st, 0x1c, 0, 0)); // Return
    assert_eq!((st.wheel_acc, trace(|t| t.wheel)), (0, 0), "wheel after modal");
    assert_eq!(wm::flush_screen_dirty(st), 0);
    let mut path = [0; 256];
    assert!(session::copy_path(&mut path) > 0);
    session::clear();
    let bg = st.cfg.desktop_color;
    trace(|t| assert!(t.shown && t.pos == RUN && t.front_tip == bg));
    assert_eq!(crate::run_program(st, &path, crate::LaunchVia::Wm), 0);
    trace(|t| {
        assert_eq!(t.opened, b"/usr/bin/gui_busy.bin", "Run executable path");
        assert_eq!(t.executed, b"/usr/bin/gui_busy.bin /dir/file");
    });
    assert!(trace(|t| t.shown), "Run cursor residue");
    assert_eq!(crate::os32x::classify_path(b"osriview.bin /dir/file\0"),
               crate::os32x::Kind::CuiOnly, "bare osriview");
    // A pump can move the cursor before the next desktop composition.
    for (x, y) in [(0, 0), (320, 240), (400, 150)] {
        cursor::move_to(st, x, y);
        trace(|t| assert_eq!((t.draw_tip, t.front_tip), (bg, bg), "Run cursor residue"));
    }
}

// GUI_SE_DESIGN §8 E2. Record device and handoff order on the same bus.
fn sound_api(api: &mut KernelAPI) {
    use os32api::av::*;
    unsafe extern "C" fn zero() -> u32 { 0 }
    unsafe extern "C" fn none() -> i32 { 0 }
    unsafe extern "C" fn focus(_: i32) -> i32 { 0 }
    unsafe extern "C" fn state(out: *mut IN2_WmState) -> i32 {
        (*out).excl = trace(|t| if t.mouse_exclusive { crate::excl::MOUSE } else { 0 });
        0
    }
    unsafe extern "C" fn status(_: *mut IN2_Status) -> i32 { 0 }
    unsafe extern "C" fn key(out: *mut os32api::kbd_policy::KbdPolicyKey, _: u32) -> i32 {
        let Some(scan) = trace(|t| t.kana.pop_front()) else { return 0; };
        (*out).sc_down_repeat = scan;
        (*out).keysym = match scan as u8 {
            0x47 => b'5' as u32,
            0x4e => b'0' as u32,
            _ => 0,
        };
        (*out).physical_mods = if scan == 0x72 { 0 } else { 4 };
        1
    }
    unsafe extern "C" fn noop(_: *mut u8) {}
    unsafe extern "C" fn clear() {}
    unsafe extern "C" fn active(_: i32) {}
    unsafe extern "C" fn switch(_: *const u8) -> i32 { trace(|t| t.sound.push("cui")); 0 }
    unsafe extern "C" fn count() -> i32 { 1 }
    unsafe extern "C" fn info(_: u32, d: *mut SND2_DevInfo) -> i32 { (*d).kind = 2; 0 }
    unsafe extern "C" fn open(_: u32, h: *mut u32) -> i32 {
        *h = 1;
        trace(|t| t.sound.push("open"));
        0
    }
    unsafe extern "C" fn write(_: u32, w: *const SND2_RegW, n: u32) -> i32 {
        let mut pitch = 0;
        for r in std::slice::from_raw_parts(w, n as usize) {
            match r.reg {
                0xa4 => pitch = (r.val as u16) << 8,
                0xa0 => pitch |= r.val as u16,
                0x28 if r.val == 0xf0 => trace(|t| t.sound.push(match pitch {
                    0x326a => "menu",
                    0x2a6a => "startup",
                    0x2c10 => "notice",
                    0x2b0b => "ask",
                    _ => "other",
                })),
                _ => {}
            }
        }
        0
    }
    unsafe extern "C" fn close(_: u32) -> i32 { trace(|t| t.sound.push("close")); 0 }
    unsafe extern "C" fn stat(_: i32, _: *mut u8, _: u32) -> i32 { -1 }
    api.mem_stat = stat;
    api.get_tick = zero;
    api.sys_time = zero;
    api.host_notice_serial = zero;
    api.kbd_dropped_count = zero;
    api.kbd_policy_key_read = key;
    api.kbd_is_pressed = focus;
    api.in2_wm_state = state;
    api.in2_status = status;
    unsafe extern "C" fn poll(out: *mut u8) {
        if trace(|t| t.physical) {
            // MouseInfo: x, y, dx, dy, buttons, mode
            ptr::copy_nonoverlapping([41i16, 50, 0, 0].as_ptr().cast(), out, 8);
            *out.add(8) = 1;
        }
    }
    api.mouse_poll = poll;
    api.av_focus_set = focus;
    api.exec_stop_culprit = none;
    api.launch_pending = none;
    api.ime_set_render = noop;
    api.tvram_clear = clear;
    api.rshell_set_active = active;
    api.sys_switch_shell = switch;
    api.snd2_dev_count = count;
    api.snd2_dev_info = info;
    api.snd2_chip_open = open;
    api.snd2_chip_write = write;
    api.snd2_chip_close = close;
}

fn sound_events() -> Vec<&'static str> {
    trace(|t| std::mem::take(&mut t.sound))
}

fn mouse_modes() {
    use crate::{cursor, excl, input::{capture, capture_keyboard, Ctx}, kbdnav, modal, ring, settings, slot};
    use os32api::{gui::proto::*, kbd_policy::KBD_POLICY_SC_REPEAT};

    let st = &mut wm::GuiState::NEW;
    wm::read_screen_info(st);
    st.inited = true;
    for value in [None, Some(&b"KEYS!\0"[..]), Some(b"KEYS\0"), Some(b"REAL\0")] {
        trace(|t| t.mouse_mode = value);
        assert_eq!(modal::boot::mouse_keys(), value == Some(b"KEYS\0"));
    }

    static mut SLOT: [u32; GUI_SLOT_SIZE / 4] = [0; GUI_SLOT_SIZE / 4];
    st.shm_base = u32::try_from(ptr::addr_of_mut!(SLOT) as usize).unwrap() - wm::GUI_SHM_OFFSET;
    let app = st.alloc_slot(2).unwrap();
    slot::init_header(st, app);
    st.z_count = 1;
    let w = &mut st.windows[0];
    (w.used, w.visible, w.owner, w.gen, w.w, w.h) = (true, true, 2, 1, 200, 150);
    let window = st.front_id();
    // This window never drains its short ring, so entry zero stays at the head.
    let events = |st: &wm::GuiState| {
        let p = slot::ring_ptr(st, app).cast::<GuiEvent>();
        (0..ring::pending(st, app))
            .map(|i| unsafe { p.add(i as usize).read_unaligned() })
            .filter(|ev| ev.window == window && matches!(ev.kind, GUI_EV_BUTTON | GUI_EV_KEY | GUI_EV_TEXT))
            .map(|ev| (ev.kind, ev.sub, ev.payload[if ev.kind == GUI_EV_BUTTON { 4 } else { 0 }]))
            .collect::<Vec<_>>()
    };
    excl::observe(st);
    excl::settle(st);
    assert!(st.excl.open(excl::MOUSE));
    cursor::install(st);
    let ime = crate::fep::is_on();
    trace(|t| t.kana.extend([0x172, 0x147, 0x47, 0x72]));
    capture(st, Ctx::Pump);
    assert_eq!(st.pending_raw_n, 4);
    capture(st, Ctx::Wait);
    assert_eq!(st.pending_raw_n, 0);
    assert_eq!(crate::fep::is_on(), ime);
    assert!(!st.kn.mk_on && !kbdnav::is_wm_raw(st, 0x147 | (4 << 9)));
    assert!(!kbdnav::on_key(st, 0x47, true, 4, true));
    assert_eq!(crate::input::translate(0x47, 4), b'5');
    capture(st, Ctx::Wait);
    // Drop the earlier Kana/5 sequence before observing the press.
    slot::init_header(st, app);
    trace(|t| t.physical = true);
    capture(st, Ctx::Wait);
    let down = (GUI_EV_BUTTON, 1, 1);
    let up = (GUI_EV_BUTTON, 0, 1);
    assert_eq!(events(st), [down]);
    for keys in [true, false] {
        let before = events(st).len();
        assert_eq!(events(st).last(), Some(&down));
        trace(|t| t.boot_writes.clear());
        assert!(modal::open_wm_settings(st, &settings::GuiCfg::NEW));
        for _ in 0..7 { modal::on_key(st, 0x3d, 0, 0); }
        modal::on_key(st, 0x34, 0, 0);
        assert!(modal::on_key(st, 0x1c, 0, 0));
        assert!(settings::consume_boot(st));
        assert_eq!(st.kn.mk_on, keys);
        let value = if keys { b"KEYS" } else { b"REAL" };
        trace(|t| {
            assert_eq!(t.boot_writes, [(b"GUI_MOUSE".to_vec(), value.to_vec(), 0)]);
            t.mouse_mode = Some(if keys { b"KEYS\0" } else { b"REAL\0" });
        });
        assert_eq!(&events(st)[before..], &[up], "mouse mode release");
        assert_eq!((st.prev_buttons, st.click_button, st.delivered_button, st.synth_buttons), (0,0,0,0));
        let pos = (st.mouse_x, st.mouse_y);
        pending_wheel(st);
        for ctx in [Ctx::Pump, Ctx::Wait] {
            capture(st, ctx);
            assert_eq!(&events(st)[before..], &[up]);
            assert_eq!((st.mouse_x, st.mouse_y), if keys { pos } else { (41, 50) });
            assert_eq!((st.prev_buttons, st.delivered_button, st.wheel_acc, trace(|t| t.wheel)), (0,0,0,0));
        }
        if keys {
            assert!(kbdnav::on_key(st, 0x48, true, 0, true));
            let moved = (st.mouse_x, st.mouse_y);
            assert_ne!(moved, pos);
            for exclusive in [true, false] {
                trace(|t| t.mouse_exclusive = exclusive);
                excl::observe(st);
                excl::settle(st);
                capture(st, Ctx::Wait);
                assert_eq!(st.cursor.shown, !exclusive);
            }
            assert_eq!((st.cursor.x, st.cursor.y), moved);
            trace(|t| assert!(t.shown && t.pos == moved));
            trace(|t| t.kana.push_back(0x14e));
            capture(st, Ctx::Wait);
            assert_eq!(events(st), [down, up, down]);
        }
    }
    trace(|t| {
        t.physical = false;
        t.kana.extend([0x14e | KBD_POLICY_SC_REPEAT, 0x4e]);
    });
    capture_keyboard(st, Ctx::Wait);
    assert_eq!(events(st), [down, up, down, up], "held keypad 0 leaked");
    trace(|t| t.kana.extend([0x14e, 0x4e]));
    capture_keyboard(st, Ctx::Wait);
    assert_eq!(&events(st)[4..], &[
        (GUI_EV_KEY, 1, 0x4e), (GUI_EV_TEXT, 1, b'0'), (GUI_EV_KEY, 0, 0x4e),
    ]);

    // A terminal changed the saved mode while this GUI was running.
    trace(|t| {
        t.mouse_mode = Some(b"KEYS\0");
        t.boot_writes.clear();
    });
    assert!(modal::open_wm_settings(st, &settings::GuiCfg::NEW));
    modal::on_key(st, 0x1c, 0, 0);
    assert!(settings::consume_boot(st) && st.kn.mk_on, "apply saved mouse mode");
    trace(|t| assert_eq!(t.boot_writes, [(b"GUI_MOUSE".to_vec(), b"KEYS".to_vec(), 0)]));

    // The shell saved REAL. Hold keypad 5 on the dialog's OK button.
    trace(|t| t.mouse_mode = Some(b"REAL\0"));
    assert!(modal::open_wm_settings(st, &settings::GuiCfg::NEW));
    let ok = modal::settings_hit_rects().2;
    (st.mouse_x, st.mouse_y) = (ok.x + ok.w / 2, ok.y + ok.h / 2);
    trace(|t| t.kana.push_back(0x147));
    capture(st, Ctx::Wait);
    assert!(!modal::is_open());
    assert!(settings::consume_boot(st) && !st.kn.mk_on);
    let n = ring::pending(st, app);
    trace(|t| t.kana.extend([0x147 | KBD_POLICY_SC_REPEAT, 0x47]));
    capture_keyboard(st, Ctx::Wait);
    assert_eq!(ring::pending(st, app), n, "held keypad 5 leaked");
    // Selecting the live mode must also replace a different saved mode.
    trace(|t| {
        t.mouse_mode = Some(b"KEYS\0");
        t.boot_writes.clear();
    });
    assert!(modal::open_wm_settings(st, &settings::GuiCfg::NEW));
    for _ in 0..7 { modal::on_key(st, 0x3d, 0, 0); }
    modal::on_key(st, 0x34, 0, 0);
    modal::on_key(st, 0x1c, 0, 0);
    assert!(settings::consume_boot(st) && !st.kn.mk_on);
    trace(|t| {
        assert_eq!(t.boot_writes, [(b"GUI_MOUSE".to_vec(), b"REAL".to_vec(), 0)]);
        t.mouse_mode = None;
    });
    cursor::hide(st);
    crate::multiapp::reset();
}

fn sound_handoffs() {
    use crate::{modal, multiapp, se, session, startmenu};
    use os32api::gui::proto::{GUI_MODAL_OK, GUI_MODAL_YES_NO, GUI_SESSION_SWITCH_CUI};
    se::set_on(&mut se::Api, true);
    multiapp::reset();
    assert!(sound_events().iter().all(|e| *e == "exec"), "off silent");
    for fullscreen in [false, true] {
        let mut st = wm::GuiState::NEW;
        assert_eq!(gx::enter(), 0);
        wm::read_screen_info(&mut st);
        st.inited = true;
        if fullscreen {
            super::reserve(&mut st).unwrap();
            super::notice();
        } else {
            assert!(modal::open(&mut st, 0, 2, 0, GUI_MODAL_OK, b"OK", 2) > 0);
            assert!(!modal::open_wm_message(&mut st, GUI_MODAL_YES_NO, b"?\0", modal::WM_PURPOSE_NOTIFY));
            se::step(&mut se::Api);
            modal::reset();
            assert!(modal::open_wm_message(&mut st, GUI_MODAL_YES_NO, b"?\0", modal::WM_PURPOSE_NOTIFY));
            se::step(&mut se::Api);
            modal::reset();
            se::stop(&mut se::Api);
            assert_eq!(sound_events(), ["open", "notice", "ask", "close"], "successful dialogs only");

            for value in [None, Some(&b"1\0"[..]), Some(b"00\0"), Some(b"0\0")] {
                trace(|t| t.uisnd = value);
                assert_eq!(modal::boot::sound_on(), value != Some(b"0\0"), "UISND default");
            }
            popup_actions();
            mouse_modes();
            se::request(se::SE_NOTICE);
            se::step(&mut se::Api);
            assert_eq!(sound_events(), ["open", "notice"], "sound before Settings");
            for value in [b"0", b"1"] {
                trace(|t| t.boot_writes.clear());
                assert!(modal::open_wm_settings(&mut st, &crate::settings::GuiCfg::NEW), "sound Settings");
                for _ in 0..6 { modal::on_key(&mut st, 0x3d, 0, 0); }
                modal::on_key(&mut st, 0x34, 0, 0);
                assert!(modal::on_key(&mut st, 0x1c, 0, 0), "sound OK");
                assert!(crate::settings::pending() && trace(|t| t.boot_writes.is_empty())
                    && sound_events().is_empty(), "sound save deferred");
                assert!(crate::settings::consume_boot(&mut st), "sound save consumed");
                trace(|t| assert_eq!(t.boot_writes, [(b"UISND".to_vec(), value.to_vec(), 0)], "UISND saved"));
                if value == b"0" {
                    assert_eq!(sound_events(), ["close"], "sound off stops");
                    se::request(se::SE_MENU);
                    se::step(&mut se::Api);
                    assert!(sound_events().is_empty(), "sound off silent");
                }
            }

            multiapp::adopt_running(2);
            assert!(!multiapp::should_park(&st, 2), "idle app");
            startmenu::toggle_start(&mut st);
            assert!(multiapp::should_park(&st, 2), "menu yields");
            assert!(sound_events().is_empty(), "menu deferred");
            multiapp::note_parked(2, None);
            se::step(&mut se::Api);
            startmenu::close(&mut st);
            multiapp::on_owner_exit(2);
            assert_eq!(session::set_wm_launch(&mut st, b"/usr/bin/gui_busy.bin"), 0);
            assert!(crate::session_handoff(&mut st));
            assert_eq!(sound_events(), ["open", "menu", "close", "exec"], "menu close before exec");
        }
        assert_eq!(session::set_wm(&mut st, GUI_SESSION_SWITCH_CUI, b""), 0);
        crate::run_standalone(&mut st);
        if fullscreen {
            assert_eq!(sound_events(), ["cui"], "fullscreen silent");
            super::launch_returned(0);
            assert_eq!(super::observe(false), super::Change::None);
        } else {
            assert_eq!(sound_events(), ["open", "startup", "close", "cui"], "startup close before cui");
        }
    }
    se::set_on(&mut se::Api, false);
}

// Compare a partial repaint with the same scene composed from scratch.
fn paint_cases(height: i32) {
    use crate::{fep, modal, taskbar};
    let mut st = wm::GuiState::NEW;
    st.screen_w = 640;
    st.screen_h = height;
    st.inited = true;
    let whole = Rect::new(0, 0, 640, height);
    st.z_count = 2;
    for i in 0..2 {
        st.zorder[i] = i;
        let w = &mut st.windows[i];
        w.gen = 1;
        w.flags = os32api::gui::proto::GUI_WF_DEFAULT;
        (w.used, w.visible, w.x, w.y, w.w, w.h) =
            (true, true, 140 + i as i32 * 70, height/2 - 14, 220, 110);
    }
    trace(|t| { t.pixels = vec![71; 640 * height as usize]; t.fail = 0; });
    let pixels = || trace(|t| t.pixels.clone());
    let clear = || trace(|t| t.draws.clear());
    // FILL stores only: aligned stosd plus byte tails, or one byte
    // per intersected group of eight pixels per plane.
    let measure = |name: &str| trace(|t| {
        let mut area = 0;
        let mut stores = 0;
        for &(op, [x, _, w, h], _) in &t.draws {
            if op != "fill" { continue; }
            area += w*h;
            let lead = ((4 - (x & 3)) & 3).min(w);
            stores += h * if height == 400 { 4 * ((x+w+7)/8 - x/8) }
                          else { lead + (w-lead)/4 + (w-lead)%4 };
        }
        eprintln!("paint {height} {name} {area} {stores}");
        area
    });
    wm::composite_rect(&st, whole);
    modal::open_wm_input(&mut st, b"Run: absolute path\0", modal::WM_PURPOSE_RUN);
    wm::flush_screen_dirty(&mut st);
    let dialog = modal::rect();
    clear();
    modal::insert_commit(&mut st, b"a");
    wm::flush_screen_dirty(&mut st);
    let area = measure("type");
    assert!(area > 0 && area <= (dialog.w - 20)*20, "Run field fill");
    let typed = pixels();
    wm::composite_rect(&st, whole);
    assert!(typed == pixels(), "partial Run pixels");
    for r in [Rect::new(dialog.x-5, dialog.y, 10, 12), taskbar::rect(&st)] {
        gx::fill(r, 99);
        wm::composite_rect(&st, r);
        assert!(typed == pixels(), "crossing or bar damage");
    }
    (fep::GSHELL_IME_RENDER_GFX.putc)(0, fep::PREEDIT_ROW as i32, b'a', 7);
    fep::pre_cycle(&mut st);
    wm::flush_screen_dirty(&mut st);
    fep::post_cycle(&mut st);
    let pre = fep::rect();
    assert!(!pre.is_empty());
    let shown = pixels();
    st.dirty_screen(pre);
    wm::flush_screen_dirty(&mut st);
    assert!(shown == pixels(), "preedit repaint");
    (fep::GSHELL_IME_RENDER_GFX.clear_row)(fep::PREEDIT_ROW as i32, 0);
    fep::pre_cycle(&mut st);
    wm::flush_screen_dirty(&mut st);
    fep::post_cycle(&mut st);
    clear();
    modal::on_key(&mut st, 0, 0, 0);
    wm::flush_screen_dirty(&mut st);
    measure("close");
    assert!(!modal::is_open());
    crate::visible::recompute_and_expose(&mut st);
    st.windows[1].dirty.clear();
    let old = st.windows[1].outer();
    st.drag_index = 1;
    st.drag_frame = old.translate(40, 20);
    crate::input::draw_live_frame(&mut st, &[]);
    clear();
    crate::movecopy::move_window(&mut st, 1, old.x+40, old.y+20);
    let new = st.windows[1].outer();
    let draws = trace(|t| t.draws.clone());
    assert!(!st.screen_dirty.as_slice().iter().any(|r| *r == old || *r == new),
            "move recomposed");
    assert!(st.screen_dirty.is_empty(), "matching frame redrawn");
    wm::flush_screen_dirty(&mut st);
    measure("move");
    let moved = pixels();
    wm::composite_rect(&st, whole);
    assert!(moved == pixels(), "drag outline remains");
    clear();
    wm::composite_rect(&st, old);
    wm::composite_rect(&st, new);
    trace(|t| assert!(draws.iter().filter(|d| d.0 != "copy").eq(t.draws.iter()),
                      "one composition per outer"));
    // 着地の外形と違う枠は、外形の外の線も消す。
    crate::visible::recompute_and_expose(&mut st);
    st.windows[1].dirty.clear();
    st.drag_index = 1;
    st.drag_frame = new.translate(-30, 30);
    crate::input::draw_live_frame(&mut st, &[]);
    crate::movecopy::move_window(&mut st, 1, new.x-20, new.y+20);
    wm::flush_screen_dirty(&mut st);
    let landed = pixels();
    wm::composite_rect(&st, whole);
    assert!(landed == pixels(), "other frame outline remains");
    trace(|t| { t.pixels.clear(); t.draws.clear(); t.presents.clear(); });
}

#[test]
fn draw_and_present() {
    unsafe extern "C" fn ank(c: u8, p: *mut u8) {
        trace(|t| if t.test_exit != 0 { t.labels.push(c); });
        p.write_bytes(0, 16);
    }
    unsafe extern "C" fn jis(_: u32) -> u16 { 0 }
    unsafe extern "C" fn kanji(_: u16, p: *mut u8) { p.write_bytes(0, 32); }
    unsafe extern "C" fn register(y: *const u8, w: *const u8) -> i32 {
        let y = std::ffi::CStr::from_ptr(y.cast()).to_bytes();
        let w = std::ffi::CStr::from_ptr(w.cast()).to_bytes();
        trace(|t| t.words.push((y.to_vec(), w.to_vec())));
        if y == b"abc" { os32api::gui::proto::OS32_ERR_INVAL } else { 0 }
    }
    unsafe extern "C" fn ime(key: i32) -> i32 {
        trace(|t| {
            if key == 0x6000 {
                t.ime_pending.clear();
                t.ime_candidate = None;
                t.ime_delivery.clear();
                return -1;
            }
            if key == 0x1c0d && !t.ime_pending.is_empty() {
                let reading = std::mem::take(&mut t.ime_pending);
                t.ime_delivery = t.ime_candidate.take().unwrap_or(reading);
            }
            if !t.ime_delivery.is_empty() { return t.ime_delivery.remove(0) as i32; }
            key
        })
    }
    unsafe extern "C" fn ime_active() -> i32 { crate::fep::state().on as i32 }
    unsafe extern "C" fn open(path: *const u8, _: i32) -> i32 {
        trace(|t| t.opened = std::ffi::CStr::from_ptr(path.cast()).to_bytes().to_vec());
        trace(|t| match t.opened.as_slice() {
            b"/bin/gfxmodes.bin" if t.fail_op != Some("fd") => 3,
            b"/usr/bin/gui_busy.bin" | b"/bin/osriview.bin" => 3,
            _ => -1,
        })
    }
    unsafe extern "C" fn read(_: i32, buf: *mut u8, _: u32) -> i32 {
        use crate::os32x::{HDR_SIZE, MAGIC};
        let mut header = [0; HDR_SIZE];
        header[..4].copy_from_slice(&MAGIC.to_le_bytes());
        header[4..8].copy_from_slice(&(HDR_SIZE as u32).to_le_bytes());
        if trace(|t| t.opened == b"/bin/osriview.bin") {
            let flags = crate::os32x::FLAG_GFX | crate::os32x::FLAG_CUI_ONLY;
            header[12..16].copy_from_slice(&flags.to_le_bytes());
        }
        if trace(|t| t.opened == b"/bin/gfxmodes.bin") {
            header[12..16].copy_from_slice(&crate::os32x::FLAG_GFX.to_le_bytes());
        }
        buf.copy_from_nonoverlapping(header.as_ptr(), HDR_SIZE);
        HDR_SIZE as i32
    }
    unsafe extern "C" fn close(_: i32) {}
    unsafe extern "C" fn exec(path: *const u8) -> i32 {
        trace(|t| t.sound.push("exec"));
        trace(|t| t.executed = std::ffi::CStr::from_ptr(path.cast()).to_bytes().to_vec());
        let exit = trace(|t| t.test_exit);
        if exit == (1<<31) | (12<<8) | 1 { return 2; }
        if exit >> 31 != 0 { super::parent_restored(2, exit); }
        else if exit != 0 { super::child_exited(2, exit); }
        0
    }
    unsafe {
        let mut api = table::<KernelAPI>();
        extern "C" fn held(id: i32) -> i32 { if id == 2 { 7 } else { 2 } }
        extern "C" fn no_child(_: i32) -> i32 { 0 }
        api.exec_app_state = held;
        api.launch_child = no_child;
        api.in2_mouse_state = mouse_state;
        api.kcg_read_ank = ank;
        api.unicode_to_jis = jis;
        api.kcg_read_kanji = kanji;
        api.ime_feed_key = ime;
        api.ime_is_active = ime_active;
        api.ime_user_add = register;
        api.sys_ls = list_programs;
        api.sys_open = open;
        api.sys_read = read;
        api.sys_close = close;
        sound_api(&mut api);
        api.exec_start = exec;
        api.bootcfg_get = read_mode;
        api.kprintf = mode_message;
        os32api::os32_init(Box::leak(api));
        unsafe extern "C" fn boot_settled() {}
        unsafe extern "C" fn boot_rescue() -> i32 { -1 }
        __os32_aux = Box::leak(Box::new(ShellService {
            magic: SHELL_SERVICE_MAGIC, version: SHELL_SERVICE_VERSION, generation: 1,
            font_source_open: None, font_source_read_at: None, font_source_validate: None,
            font_source_close: None, font_guard_run: None, gfx_table_get: service, boot_settled, boot_rescue,
        }));
    }
    let mut st = wm::GuiState::NEW;
    program_cache(&mut st);
    screen_modes();
    trace(|t| t.format = 1);
    assert_eq!(gx::enter(), 0);
    wm::read_screen_info(&mut st);
    assert_eq!((st.screen_w, st.screen_h, gx::current().lease_first, gx::current().lease_count), (640, 480, 8, 4));
    st.inited = true;
    trace(|t| t.backend = 3); // Cirrus, same size and INDEX8 as PEGC
    assert!(!crate::gserial::px_available(&st), "Cirrus px na");
    trace(|t| t.backend = 2);
    assert!(crate::gserial::px_available(&st));
    wm::install_system_palette();
    trace(|t| {
        assert_eq!(t.palette.len(), 16);
        for (i, c) in os32api::gui::proto::GUI_SYSTEM_PALETTE.iter().enumerate() {
            assert_eq!(t.palette[i].to_be_bytes(), [0, c.r * 17, c.g * 17, c.b * 17]);
        }
    });
    let a = Rect::new(1, 2, 3, 4);
    gx::fill(a, 5);
    gx::line(1, 2, 3, 4, 6);
    gx::copy(a, a);
    trace(|t| assert_eq!(t.draws, [("fill", [1,2,3,4], 5), ("line", [1,2,3,4], 6), ("copy", [1,2,3,4], 0)]));
    for op in ["create", "image"] {
        for reenter in [false, true] {
            if reenter {
                cursor::install(&mut st);
                cursor::move_to(&mut st, 12, 13);
                cursor::hide(&mut st);
                assert_eq!(gx::close(), 0);
                assert_eq!(gx::enter(), 0);
                wm::install_system_palette();
            }
            trace(|t| {
                t.draws.clear();
                t.image.clear();
                t.returns = 0;
                t.fail_op = Some(op);
            });
            cursor::install(&mut st);
            cursor::move_to(&mut st, 31, 32);
            assert_eq!((st.cursor.x, st.cursor.y, st.cursor.shown), (31,32,false));
            trace(|t| {
                assert!(!t.shown && t.image.is_empty() && t.draws.is_empty());
                assert_eq!(t.returns, (op == "image") as usize, "cursor surface returns");
                t.fail_op = None;
            });
        }
        cursor::install(&mut st);
        cursor::move_to(&mut st, 637, 478);
        let old = trace(|t| {
            assert_eq!(&t.image[..8], &[0,0,0,255,0,0,0,0]);
            assert_eq!(&t.image[84..88], &[255;4]);
            t.fail_op = Some(op);
            t.returns = 0;
            t.image.clone()
        });
        cursor::replace(&mut st, &[2;160]);
        assert_eq!((st.cursor.x, st.cursor.y, st.cursor.shown), (637,478,true));
        trace(|t| {
            assert_eq!(t.returns, (op == "image") as usize, "cursor surface returns");
            assert!(t.image == old && t.shown && t.pos == (637,478));
            assert!(t.draws.is_empty() && t.presents.is_empty());
            t.fail_op = None;
        });
        cursor::hide(&mut st);
    }
    super::reserve(&mut st).unwrap();
    super::notice();
    trace(|t| t.presents.clear());
    assert!(!wm::present_lanbench(&mut st, b"0000002a"));
    wm::queue_present(&st, a);
    assert!(!gx::has_pending());
    gx::queue(a);
    assert!(gx::has_pending());
    assert_eq!(wm::flush_present(), 0);
    assert!(gx::has_pending());
    trace(|t| assert!(t.presents.is_empty()));
    super::launch_returned(0);
    assert_eq!(super::observe(false), super::Change::None);
    assert_eq!(wm::flush_present(), 0);
    trace(|t| { assert_eq!(t.presents, [[1,2,3,4]]); t.presents.clear(); });
    wm::queue_present(&st, a);
    wm::queue_present(&st, Rect::new(-1, 3, 6, 7));
    trace(|t| t.fail = 2);
    assert_eq!(wm::flush_present(), -7);
    assert_eq!(wm::flush_present(), 0);
    assert_eq!(wm::flush_present(), 0);
    trace(|t| assert_eq!(t.presents, [[0,3,5,7], [1,2,3,4], [1,2,3,4]], "retry pending"));

    trace(|t| { t.presents.clear(); t.fail = 0; });
    for x in 0..17 { wm::queue_present(&st, Rect::new(x, 0, 1, 1)); }
    assert_eq!(wm::flush_present(), 0);
    trace(|t| {
        assert_eq!(t.presents.len(), 16);
        assert_eq!(t.presents[15], [0, 0, 17, 1]);
    });

    trace(|t| t.format = gx::INDEX8);
    assert_eq!(gx::refresh_info(), 0);
    run_cursor(&mut st);
    assert!(crate::modal::open(&mut st, 0, 7, 0, os32api::gui::proto::GUI_MODAL_OK, b"x", 1) > 0);
    pending_wheel(&mut st);
    crate::modal::reclaim_owner(&mut st, 7);
    assert_eq!((st.wheel_acc, trace(|t| t.wheel)), (0, 0), "wheel after reclaim");
    add_word(&mut st);
    mouse_word(&mut st);
    boot_page(&mut st);

    // LAN_BULK_DESIGN §7 M0/N4: completion follows this ID's successful present.
    st.z_count = 1;
    let w = &mut st.windows[0];
    (w.used, w.visible, w.x, w.y, w.w, w.h) = (true, true, -4, -24, 100, 100);
    let client = w.client_rect_screen().intersect(&Rect::new(0, 0, 640, 480));
    wm::flush_screen_dirty(&mut st);
    trace(|t| t.pixels = vec![0; 640 * 480]);
    wm::composite_rect(&st, crate::taskbar::rect(&st));
    let before = trace(|t| {
        for y in client.y..client.y + client.h {
            for x in client.x..client.x + client.w {
                t.pixels[(640 * y + x) as usize] = 71;
            }
        }
        t.pixels.clone()
    });
    trace(|t| { t.presents.clear(); t.fail = 1; });
    assert!(!wm::present_lanbench(&mut st, b"0000002a"));
    trace(|t| { assert_eq!(t.presents, [[576,460,64,16]]); t.fail = 0; });
    assert!(wm::present_lanbench(&mut st, b"0000002b"));

    trace(|t| assert_ne!(before, t.pixels));
    assert_eq!(wm::flush_screen_dirty(&mut st), 0);
    trace(|t| { assert!(before == t.pixels, "client or taskbar pixels changed"); t.pixels.clear(); });

    paint_cases(480);
    paint_cases(400);
    // A visible window makes normal desktop fills smaller than the whole DRAW.
    st.z_count = 1;
    let w = &mut st.windows[0];
    (w.used, w.visible, w.x, w.y, w.w, w.h) = (true, true, 30, 40, 80, 60);
    for (fail, empty) in [(1, true), (0, true), (0, false)] {
        trace(|t| { t.presents.clear(); t.fail = fail; t.draws.clear(); });
        wm::composite_full(&mut st);
        trace(|t| {
            assert_eq!(t.draws.iter().filter(|d| d.0 == "fill" && d.1 == WHOLE).count(),
                       empty as usize, "empty fill");
            if empty { assert_eq!(t.draws[0], ("fill", WHOLE, st.cfg.desktop_color as u32)); }
            assert_eq!(t.presents[0], WHOLE);
        });
    }
    crate::visible::recompute_and_expose(&mut st);
    for (x, failure) in [(50, None), (70, Some("copy"))] {
        st.windows[0].dirty.clear();
        trace(|t| { t.draws.clear(); t.fail_op = failure; });
        crate::movecopy::move_window(&mut st, 0, x, 40);
        trace(|t| assert!(t.draws.iter().any(|d| d.0 == "copy")));
        let win = &st.windows[0];
        if failure.is_some() {
            let (w, h) = win.client_size();
            assert!(win.dirty.as_slice() == [Rect::new(0, 0, w, h)], "failed copy full paint");
        } else {
            assert!(win.dirty.as_slice().is_empty());
        }
    }
    screen_page(&mut st);
    assert!(st.windows[0].used && st.windows[0].visible);
    st.windows[1] = st.windows[0];
    st.windows[1].owner = 3;
    st.windows[1].x = 300;
    st.zorder[..2].copy_from_slice(&[1, 0]);
    st.z_count = 2;
    assert_eq!(st.hit_window(320, 60), Some(1));
    assert!(!crate::modal::is_open());
    static mut SLOT: [u32; os32api::gui::proto::GUI_SLOT_SIZE / 4] = [0; os32api::gui::proto::GUI_SLOT_SIZE / 4];
    st.shm_base = u32::try_from(core::ptr::addr_of_mut!(SLOT) as usize).unwrap() - wm::GUI_SHM_OFFSET;
    let slot = st.alloc_slot(2).unwrap();
    crate::multiapp::sync_av_focus(&st);
    crate::excl::observe(&mut st);
    crate::excl::settle(&mut st);
    let (x, y) = st.windows[0].client_origin();
    crate::input::edge_x3(&mut st, x + 5, y + 5, 1, true);
    assert_eq!(crate::ring::pending(&st, slot), 1);
    wm::activate_index(&mut st, 1);
    assert!(crate::modal::is_open());
    crate::input::edge_x3(&mut st, x + 5, y + 5, 1, false);
    assert_eq!(crate::ring::pending(&st, slot), 2, "lost release on refused switch");
    crate::modal::on_key(&mut st, 0x1c, 0, 0);
    assert!(!crate::modal::is_open());
    crate::input::edge_x3(&mut st, 320, 60, 1, true);
    assert_eq!(st.front_owner(), 2);
    assert!(crate::modal::is_open());
    crate::input::edge_x3(&mut st, 320, 60, 1, false);
    crate::modal::on_key(&mut st, 0x1c, 0, 0);
    assert!(!crate::modal::is_open());
    assert_eq!(crate::ring::pending(&st, slot), 2, "refused click reached front window");
    assert_eq!(gx::close(), 0);
    sound_handoffs();
}

// standalone_loop links Settings and LAN commands even in an idle cycle.
use os32api::cfg::CfgDb;
macro_rules! unused_service {
    ($name:ident($($arg:ty),*) $(-> $ret:ty)?) => {
        #[no_mangle]
        extern "C" fn $name($(_: $arg),*) $(-> $ret)? { panic!(stringify!($name)) }
    };
}
unused_service!(cfg_open(*mut *mut CfgDb, i32) -> i32);
unused_service!(cfg_close(*mut CfgDb) -> i32);
unused_service!(cfg_last_close_error() -> i32);
unused_service!(cfg_schema_version(*const CfgDb) -> i32);
unused_service!(cfg_status(*const CfgDb) -> i32);
unused_service!(cfg_last_sqlite(*const CfgDb) -> i32);
unused_service!(cfg_get_int(*mut CfgDb, *const u8, *const u8, i32) -> i32);
unused_service!(cfg_begin(*mut CfgDb) -> i32);
unused_service!(cfg_set_int(*mut CfgDb, *const u8, *const u8, i32) -> i32);
unused_service!(cfg_commit(*mut CfgDb) -> i32);
unused_service!(lanbench_start(*const c_void, *const u8) -> i32);
unused_service!(lanbench_step());
unused_service!(lanbench_active() -> i32);
unused_service!(lanbench_report(*mut u8, u32) -> i32);
#[no_mangle]
extern "C" fn lanbench_cancel() {}
#[no_mangle]
extern "C" fn gfx2_draw_flush(_: *mut GX) -> i32 { 0 }

fn popup_actions() {
    use crate::{input::edge_x3, ring, slot};
    use os32api::gui::{menu::{self, Item}, proto::*};
    let mut items = [Item { id: 1, ..Item::EMPTY }; 5];
    items[0] = Item { separator: true, ..Item::EMPTY };
    items[2].disabled = true;
    items[3].id = 9;
    items[4].disabled = true;
    let enabled = |i: usize| items[i].enabled();
    assert_eq!(menu::first(&[]), Err(OS32_ERR_INVAL));
    assert_eq!(menu::first(&[items[1]; 17]), Err(OS32_ERR_INVAL));
    assert_eq!(menu::first(&items[..1]), Err(OS32_ERR_INVAL));
    assert_eq!(menu::first(&items), Ok(1));
    assert_eq!(menu::cursor(0, 0, 5, enabled), 1);
    assert_eq!(menu::cursor(5, -1, 5, enabled), 3, "menu disabled selected");
    assert_eq!(menu::cursor(1, 1, 5, enabled), 3, "menu disabled selected");
    assert_eq!(menu::cursor(3, -1, 5, enabled), 1);
    assert_eq!(menu::cursor(1, -1, 5, enabled), 1);
    assert_eq!(menu::cursor(3, 1, 5, enabled), 3);

    static mut SLOT: [u32; GUI_SLOT_SIZE / 4] = [0; GUI_SLOT_SIZE / 4];
    let st = &mut wm::GuiState::NEW;
    wm::read_screen_info(st);
    st.inited = true;
    st.shm_base = u32::try_from(ptr::addr_of_mut!(SLOT) as usize).unwrap() - wm::GUI_SHM_OFFSET;
    let app = st.alloc_slot(2).unwrap();
    slot::init_header(st, app);
    let spec = GuiWinSpec { title: [0;40], min_w: 0, min_h: 0, flags: GUI_WF_DEFAULT,
        rect: GuiRect16 { x: 0, y: 0, w: 300, h: 200 } };
    let parent = wm::create_window(st, 2, &spec) as u32;
    crate::multiapp::sync_av_focus(st);
    crate::excl::observe(st);
    crate::excl::settle(st);
    let last = |st: &wm::GuiState| unsafe {
        slot::ring_ptr(st, app).cast::<GuiEvent>().add(ring::pending(st, app) as usize - 1).read_unaligned()
    };
    edge_x3(st, 60, 50, 2, true);
    assert_eq!((last(st).window, last(st).button().button), (parent, 2));
    edge_x3(st, 60, 50, 2, false);
    let popup = wm::create_window(st, 2, &GuiWinSpec { flags: GUI_WF_POPUP,
        rect: GuiRect16 { x: 60, y: 50, w: 160, h: 94 }, ..spec }) as u32;
    assert_eq!(st.front_id(), parent);
    crate::multiapp::sync_av_focus(st);
    assert_eq!(wm::show_window(st, 2, popup, true), 0);
    crate::multiapp::sync_av_focus(st);
    crate::excl::observe(st);
    crate::excl::settle(st);
    for (y, result) in [(51, None), (60, None), (90, None), (110, Some(9))] {
        edge_x3(st, 80, y, 1, true);
        let ev = last(st);
        assert_eq!((ev.window, ev.kind, ev.sub), (popup, GUI_EV_BUTTON, 1));
        let b = ev.button();
        assert_eq!(menu::pressed(&items, 160, b.button, b.x as i32, b.y as i32), result);
        edge_x3(st, 80, y, 1, false);
    }
    for button in [1, 2] {
        let n = ring::pending(st, app);
        edge_x3(st, 30, 40, button, true);
        edge_x3(st, 30, 40, button, false);
        assert_eq!((ring::pending(st, app), last(st).kind, last(st).window),
                   (n + 1, GUI_EV_CLOSE, popup), "popup outside close");
    }
    wm::show_window(st, 2, popup, false);
    wm::destroy_window(st, 2, popup);
    assert_eq!(st.front_id(), parent);
    crate::multiapp::sync_av_focus(st);
}
