include!("wm_wire.rs");
use crate::{fullscreen, lease};

traps!(gfx2_draw_copy, gfx2_draw_get,
       gfx2_draw_put, gfx2_draw_palette, os32_resident_sbrk_stats, bootcfg_gfx_reason);

#[no_mangle]
extern "C" fn unicode_to_ank(cp: u32) -> u8 { if cp < 128 { cp as u8 } else { 0 } }
#[no_mangle]
extern "C" fn gfx2_draw_fill(_: *mut GXSurface, _: GXRect, _: GXColor) -> i32 { 0 }
#[no_mangle]
extern "C" fn gfx2_draw_line(_: *mut GXSurface, _: i32, _: i32, _: i32, _: i32, _: GXColor) -> i32 { 0 }
#[no_mangle]
extern "C" fn gfx2_draw_mono(_: *mut GXSurface, _: GXRect, _: *const core::ffi::c_void, _: u32,
                             _: GXColor, _: *const GXColor) -> i32 { 0 }

static mut REBOUND: bool = false;
static mut ROUND: bool = false;

#[no_mangle]
unsafe extern "C" fn gx_screen_rebind(_: *mut GX) -> i32 { REBOUND = true; 0 }
#[no_mangle]
unsafe extern "C" fn gfx2_draw_screen(_: *mut GX, out: *mut *mut GXSurface) -> i32 {
    *out = ptr::null_mut();
    0
}
#[no_mangle]
unsafe extern "C" fn gx_bound_identity(_: *mut GXSurface, a: *mut u32, ag: *mut u32,
                                      sid: *mut u32, sg: *mut u32) -> i32 {
    (*a, *ag, *sid, *sg) = (7, 9, 10, 12);
    0
}

static mut RGB: [u32; 256] = [0; 256];
static mut REPLACES: usize = 0;
static mut COPIES: usize = 0;
static mut SHOWS: usize = 0;
static mut STEP: usize = 0;
static mut WRONG: bool = false;

#[no_mangle]
extern "C" fn gx_quiesce(_: *mut GX) -> i32 { 0 }
#[no_mangle]
unsafe extern "C" fn gfx2_draw_flush(_: *mut GX) -> i32 { STEP = 1; 0 }
#[no_mangle]
unsafe extern "C" fn gfx2_draw_present(_: *mut GX, _: *const GXRect) -> i32 { SHOWS += 1; 0 }

fn configure(api: &mut KernelAPI, t: &mut WmGfx) {
    unsafe extern "C" fn ank(_: u8, out: *mut u8) { out.write_bytes(0, 16); }
    unsafe extern "C" fn jis(_: u32) -> u16 { 0 }
    api.kcg_read_ank = ank;
    api.unicode_to_jis = jis;
    unsafe extern "C" fn get(a: u32, first: u32, n: u32, out: *mut u32) -> i32 {
        WRONG |= (a, first, n, STEP) != (7, 0, 256, 1);
        STEP = 2;
        ptr::copy_nonoverlapping(ptr::addr_of!(RGB).cast(), out, 256);
        if ROUND {
            for i in 0..256 {
                let v = *out.add(i);
                *out.add(i) = (v & 0xfcfcfc) | ((v >> 6) & 0x030303);
            }
        }
        0
    }
    unsafe extern "C" fn replace(a: u32, n: u32, rgb: *const u32) -> i32 {
        WRONG |= (a, n, STEP) != (7, 256, 2);
        STEP = 0;
        REPLACES += 1;
        if RC != 0 { return RC; }
        ptr::copy_nonoverlapping(rgb, ptr::addr_of_mut!(RGB).cast(), 256);
        0
    }
    unsafe extern "C" fn copy(_: u32, _: GXRect, _: i32, _: i32) -> i32 { COPIES += 1; 0 }
    unsafe extern "C" fn arm(_: u32, _: u32) -> i32 { 0 }
    unsafe extern "C" fn info(_: u32, s: *mut GFX2_SessionInfo) -> i32 {
        (*s).owner_app = 3;
        (*s).transfer_fmt = 1;
        (*s).colors = 256;
        (*s).lease_first = 16;
        (*s).lease_count = 240;
        0
    }
    unsafe extern "C" fn desc(_: u32, d: *mut GFX2_SurfaceDesc) -> i32 {
        (*d).w = 640;
        (*d).h = 480;
        0
    }
    t.session_info = info;
    t.surface_desc = desc;
    t.palette_get = get;
    t.palette_replace = replace;
    t.copy_window = copy;
    t.handoff_arm = arm;
}

unsafe fn create() -> u32 {
    let mut spec: GuiWinSpec = core::mem::zeroed();
    spec.rect = GuiRect16 { x: 10, y: 10, w: 164, h: 122 };
    let req = slot::req_ptr(wm::g(), 0).cast_mut();
    req.cast::<GuiWinSpec>().write_unaligned(spec);
    let id = call(16, 0, 2) as u32;
    req.cast::<[u32; 7]>().write_unaligned([id,7,9,11,13,160,100]);
    if call(26, 0, 2) != 0 { return 0; }
    id
}

unsafe fn ask(first: u16, count: u16, r: u8) -> i32 {
    let rgb = [GuiRgb { r, g: 2, b: 15 }; 16];
    slot::req_ptr(wm::g(), 0).cast_mut().cast::<GuiReqLease>()
        .write_unaligned(GuiReqLease { first, count, rgb });
    call(7, 0, 2)
}

unsafe fn cases() -> i32 {
    if call(1, 3, 2) != 0 || call(1, 3, 3) != 1 { return 1; }
    wm::g().cursor.x = 640;
    let a = create();
    current().colors = 0;
    if ask(1,1,1) != OS32_ERR_NOSYS { return 2; }
    current().colors = 16;
    current().lease_mask = 2;
    if ask(1,2,1) != OS32_ERR_INVAL || ask(1,1,1) != 0 || ask(0,0,0) != 0 { return 3; }
    current().colors = 256;
    current().lease_first = 16;
    current().lease_count = 240;
    for i in 0..256 { RGB[i] = 0x123400 + i as u32; }
    let base = RGB;
    if ask(31,2,1) != 0 || ask(255,1,3) != 0 || call(7,0,3) != OS32_ERR_INVAL { return 4; }
    for (i,n,r) in [(15,1,1),(255,2,1),(65535,2,1),(32,1,16),(31,17,1)] {
        if ask(i,n,r) != OS32_ERR_INVAL { return 5; }
    }
    slot::req_ptr(wm::g(), 0).cast_mut().cast::<GuiReqLease>().write_unaligned(core::mem::zeroed());
    if call(7,1,2) != OS32_ERR_INVAL { return 24; }
    let mut first = base;
    first[31] = 0x1122ff;
    first[32] = 0x1122ff;
    first[255] = 0x3322ff;
    if call(4,a,2) != 0 || RGB != first || REPLACES != 1 || events(GUI_EV_PALETTE) != 1 { return 6; }
    wm::g().screen_dirty.clear();
    if ask(31,2,1) != 0 || call(4,a,2) != 0 || REPLACES != 1 ||
        events(GUI_EV_PALETTE) != 1 || !wm::g().screen_dirty.is_empty() { return 7; }

    let b = create();
    if ask(32,1,4) != 0 || ask(80,1,5) != 0 || call(2,0,2) <= 0 { return 8; }
    let issued = wm::g().windows[1].issued.len;
    COPIES = 0;
    SHOWS = 0;
    RC = -77;
    if issued == 0 || call(4,b,2) != -77 || COPIES != 0 || SHOWS != 0 ||
        wm::g().windows[1].issued.len != issued || RGB != first || REPLACES != 2 { return 9; }
    if events(GUI_EV_PALETTE) != 1 { return 10; }
    RC = 0;
    let mut second = base;
    second[32] = 0x4422ff;
    second[80] = 0x5522ff;
    if call(4,b,2) != 0 || RGB != second || REPLACES != 3 || COPIES == 0 ||
        events(GUI_EV_PALETTE) != 3 || wm::g().screen_dirty.is_empty() { return 11; }
    let h = slot::read_header(wm::g(), 0);
    let ring = slot::ring_ptr(wm::g(), 0).cast::<GuiEvent>();
    let mut notices = (h.ring_head..h.ring_tail)
        .map(|i| ring.add(i as usize).read_unaligned())
        .filter(|ev| ev.kind == GUI_EV_PALETTE)
        .map(|ev| (ev.window, ev.sub));
    if !notices.by_ref().eq([(a,1), (a,0), (b,1)]) { return 23; }
    if ask(0,0,0) != 0 || call(4,b,2) != 0 || RGB != base { return 12; }

    if ask(80,1,5) != 0 || call(4,b,2) != 0 { return 13; }
    wm::g().screen_dirty.clear();
    wm::g().chrome_active = b;
    if fullscreen::reserve(wm::g()).is_err() { return 14; }
    fullscreen::notice();
    let before = REPLACES;
    let parent = RGB;
    RGB = base;
    if ask(80,1,6) != 0 || lease::reconcile(wm::g()) != 0 || REPLACES != before { return 15; }
    RGB = parent;
    if call(GUI_OP_OWNER_EXIT,1 << 31,3) != 0 || crate::after_exec(wm::g()) ||
        !REBOUND || RGB != parent || ask(0,0,0) != 0 || REPLACES != before { return 26; }
    if call(4,b,2) != 0 || RGB != base || REPLACES != before + 1 { return 16; }
    if ask(80,1,5) != 0 || call(4,b,2) != 0 || call(17,b,2) != 0 { return 17; }
    RC = -77;
    if call(4,a,2) != -77 { return 18; }
    RC = 0;
    if call(4,a,2) != 0 || RGB != first { return 19; }
    let front = create();
    if ask(31,1,1) != 0 || call(4,front,2) != 0 || call(17,a,2) != 0 { return 27; }
    let before = (REPLACES, events(GUI_EV_PALETTE));
    wm::g().screen_dirty.clear();
    ROUND = true;
    if call(4,front,2) != 0 || before != (REPLACES, events(GUI_EV_PALETTE)) ||
        !wm::g().screen_dirty.is_empty() { return 25; }
    ROUND = false;
    for _ in 0..3 {
        if create() == 0 || ask(50,1,7) != 0 { return 20; }
    }
    let fifth = create();
    if ask(60,1,8) != OS32_ERR_NOSPC { return 21; }
    if call(4,fifth,2) != 0 || RGB != base || WRONG { return 22; }
    0
}
