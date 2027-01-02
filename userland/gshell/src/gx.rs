//! 常駐 WM の所有 GX。DRAW への描画と画面への確定を分ける (詳細8 §2.6)。
use core::{cell::UnsafeCell, ptr};
use os32api::gfx2::*;
use os32api::gui::proto::GuiRgb;
use crate::{ffi::{self, WmGfx}, wm::{Rect, RectSet}};

extern "C" {
    fn gx_enter_wm(table: *const WmGfx, mode: u32, out: *mut *mut GX) -> i32;
    fn gx_bound_identity(s: *mut GXSurface, a: *mut u32, ag: *mut u32,
                         sid: *mut u32, sg: *mut u32) -> i32;
    pub(crate) fn gx_head_now(g: *mut GX, out: *mut GFX2_HeadInfo) -> i32;
    fn gx_screen_rebind(g: *mut GX) -> i32;
    fn gx_quiesce(g: *mut GX) -> i32;
}

pub struct Gx {
    pub(crate) g: *mut GX,
    screen: *mut GXSurface,
    pub(crate) table: &'static WmGfx,
    pub a: u32, pub ag: u32, pub w: i32, pub h: i32,
    pub fmt: u32, pub colors: u32,
    pub lease_mask: u32, pub lease_first: u32, pub lease_count: u32,
    pending: RectSet,
    pub card: bool,
    pub empty: bool,
}

// WM の単一の実行列だけが enter から close まで使う。
struct Owner(UnsafeCell<Option<Gx>>);
unsafe impl Sync for Owner {}
static OWNER: Owner = Owner(UnsafeCell::new(None));

pub fn current() -> &'static mut Gx {
    unsafe { (*OWNER.0.get()).as_mut().unwrap() }
}

pub fn enter() -> i32 {
    let Some(service) = ffi::shell_service() else { return ffi::OS32_ERR_NOSYS };
    let mut table = ptr::null();
    let rc = unsafe { (service.gfx_table_get)(1, 144, &mut table) };
    if rc < 0 { return rc; }
    let mut g = ptr::null_mut();
    let rc = unsafe { gx_enter_wm(table, 0, &mut g) };
    if rc < 0 { return rc; }
    unsafe {
        *OWNER.0.get() = Some(Gx {
            g, screen: ptr::null_mut(), table: &*table,
            a: 0, ag: 0, w: 0, h: 0, fmt: 0, colors: 0,
            lease_mask: 0, lease_first: 0, lease_count: 0,
            pending: RectSet::EMPTY, empty: true, card: false,
        });
    }
    let rc = refresh_info();
    if rc < 0 { close(); }
    rc
}

pub fn close() -> i32 {
    unsafe { gfx2_draw_close((*OWNER.0.get()).take().unwrap().g) }
}

// Ok は DRAW が使える時の設定結果。Err は close が必要。
pub fn set_mode(id: u32) -> Result<i32, i32> {
    let g = current().g;
    let mut head = unsafe { core::mem::zeroed() };
    let rc = unsafe { gx_head_now(g, &mut head) };
    if rc < 0 { return Ok(rc); }
    if head.mode_id == id { return Ok(0); }
    let mode_rc = unsafe { gfx2_draw_mode(g, id) };
    let rc = refresh_info();
    if rc < 0 {
        return Err(if mode_rc < 0 { mode_rc } else { rc });
    }
    Ok(mode_rc)
}

pub fn refresh_info() -> i32 {
    let x = current();
    unsafe {
        let rc = gfx2_draw_screen(x.g, &mut x.screen);
        if rc < 0 { return rc; }
        let (mut sid, mut sg) = (0, 0);
        let rc = gx_bound_identity(x.screen, &mut x.a, &mut x.ag, &mut sid, &mut sg);
        if rc < 0 { return rc; }
        let mut info: GFX2_SessionInfo = core::mem::zeroed();
        let rc = (x.table.session_info)(x.a, &mut info);
        if rc < 0 { return rc; }
        let mut desc: GFX2_SurfaceDesc = core::mem::zeroed();
        let rc = (x.table.surface_desc)(sid, &mut desc);
        if rc < 0 { return rc; }
        const GFX2_POOL_VRAM: u8 = 1; // os32_gfx2.h
        x.card |= desc.pool == GFX2_POOL_VRAM;
        x.w = desc.w as i32;
        x.h = desc.h as i32;
        x.fmt = info.transfer_fmt;
        x.colors = info.colors;
        x.lease_mask = info.lease_mask;
        x.lease_first = info.lease_first;
        x.lease_count = info.lease_count;
    }
    0
}

#[allow(dead_code)] // M2b-1
pub fn rebind() -> i32 {
    let rc = unsafe { gx_screen_rebind(current().g) };
    if rc < 0 { return rc; }
    current().empty = true;
    refresh_info()
}

#[allow(dead_code)] // M2b-1
pub fn quiesce() -> i32 { unsafe { gx_quiesce(current().g) } }

/// 画面を持つアプリの ID (1 = WM、読めなければ 0)。
pub fn screen_owner() -> i32 {
    let x = current();
    let mut info: GFX2_SessionInfo = unsafe { core::mem::zeroed() };
    unsafe { (x.table.session_info)(x.a, &mut info); }
    info.owner_app as i32
}

pub const INDEX8: u32 = 1; // os32_gfx2.h
pub fn is_pegc() -> bool {
    const LEDGER_SF_PEGC: u32 = 2; // sys/kern/mm/pgalloc.h
    let x = current();
    let mut caps: GFX2_Caps = unsafe { core::mem::zeroed() };
    let rc = unsafe { (x.table.caps)(x.a, &mut caps, core::mem::size_of::<GFX2_Caps>() as u32) };
    rc == 0 && caps.backend_kind == LEDGER_SF_PEGC
}

fn area(r: Rect) -> GXRect { GXRect { x: r.x, y: r.y, w: r.w, h: r.h } }
fn index(c: u8) -> GXColor { GXColor { kind: GX_COLOR_INDEX, value: c as u32 } }

pub fn fill(r: Rect, c: u8) {
    unsafe { gfx2_draw_fill(current().screen, area(r), index(c)); }
}
pub fn hline(x: i32, y: i32, w: i32, c: u8) { fill(Rect::new(x, y, w, 1), c); }
pub fn vline(x: i32, y: i32, h: i32, c: u8) { fill(Rect::new(x, y, 1, h), c); }
pub fn pixel(x: i32, y: i32, c: u8) { hline(x, y, 1, c); }
pub fn rect(r: Rect, c: u8) {
    hline(r.x, r.y, r.w, c);
    hline(r.x, r.bottom() - 1, r.w, c);
    vline(r.x, r.y, r.h, c);
    vline(r.right() - 1, r.y, r.h, c);
}
pub fn line(x: i32, y: i32, u: i32, v: i32, c: u8) {
    unsafe { gfx2_draw_line(current().screen, x, y, u, v, index(c)); }
}
pub unsafe fn mono(r: Rect, bits: *const u8, pitch: u32, fg: u8, bg: Option<u8>) {
    let bg = bg.map(index);
    gfx2_draw_mono(current().screen, area(r), bits.cast(), pitch, index(fg),
                   bg.as_ref().map_or(ptr::null(), ptr::from_ref));
}
pub unsafe fn get(r: Rect, px: *mut u8, pitch: u32) -> i32 {
    gfx2_draw_get(current().screen, area(r), px.cast(), pitch)
}
pub fn copy(dst: Rect, src: Rect) -> i32 {
    let s = current().screen;
    unsafe { gfx2_draw_copy(s, area(dst), s, area(src), ptr::null()) }
}

pub fn palette16(rgb444: &[GuiRgb; 16]) -> i32 {
    let rgb = rgb444.map(|c| ((c.r as u32) << 16 | (c.g as u32) << 8 | c.b as u32) * 17);
    unsafe { gfx2_draw_palette(current().g, 0, 16, rgb.as_ptr()) }
}

pub fn flush_draw() -> i32 {
    unsafe { gfx2_draw_flush(current().g) }
}

pub fn copy_window(id: u32, src: Rect, dst: Rect) -> i32 {
    unsafe { (current().table.copy_window)(id, area(src), dst.x, dst.y) }
}

pub fn present(r: Rect) -> i32 {
    unsafe { gfx2_draw_present(current().g, &area(r)) }
}

pub fn queue(r: Rect) {
    let p = &mut current().pending;
    if !p.push(r) { p.rects[0] = p.rects[0].union(&r); }
}

pub fn has_pending() -> bool { !current().pending.is_empty() }

pub fn flush() -> i32 {
    let x = current();
    let p = &mut x.pending;
    while p.len != 0 {
        let rc = unsafe { gfx2_draw_present(x.g, &area(p.rects[p.len - 1])) };
        if rc < 0 { return rc; }
        p.len -= 1;
    }
    0
}

pub fn cursor_create(w: i32, h: i32) -> Option<*mut GXSurface> {
    const ARGB8888: u32 = 4; // os32_gfx2.h
    let mut s = ptr::null_mut();
    let rc = unsafe { gfx2_draw_create(current().g, w, h, ARGB8888, GX_USAGE_CPU, &mut s) };
    (rc == 0).then_some(s)
}

pub unsafe fn cursor_image(s: *mut GXSurface, r: Rect, pixels: &[u8]) -> i32 {
    let rc = gfx2_draw_put(s, area(r), pixels.as_ptr().cast(), r.w as u32 * 4);
    if rc < 0 { return rc; }
    gfx2_draw_cursor_image(current().g, 0, s)
}

pub unsafe fn cursor_free(s: *mut GXSurface) { gfx2_draw_free(s); }
pub fn cursor_move(x: i32, y: i32) -> i32 {
    unsafe { gfx2_draw_cursor_move(current().g, 0, x, y) }
}
pub fn cursor_show(show: bool) -> i32 {
    unsafe { gfx2_draw_cursor_show(current().g, 0, show as u32) }
}
