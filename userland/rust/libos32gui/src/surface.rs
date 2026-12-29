//! 窓とオフスクリーンの本人面。公開 ID は世代付き。
use crate::client::{GuiErr, GuiResult};
use crate::gstate::{st, SurfaceEnt};
use os32api::gfx2::*;
use os32api::gui::types::{Rect, SurfaceId};

pub(crate) fn create(w: i16, h: i16, is_window: bool, usage: u32) -> GuiResult<*mut GXSurface> {
    if w <= 0 || h <= 0 {
        return Err(GuiErr::INVAL);
    }
    let s = st();
    // bitmap は TrueColor の窓でも黒と透過鍵を別の番号で保持する。
    const INDEX8: u32 = 1;
    let fmt = if is_window { s.fmt } else { INDEX8 };
    let mut surf = core::ptr::null_mut();
    let rc = unsafe { gfx2_draw_create(s.gx, w.into(), h.into(), fmt, usage, &mut surf) };
    if rc < 0 {
        Err(GuiErr(rc))
    } else {
        Ok(surf)
    }
}

pub(crate) fn alloc(w: i16, h: i16, is_window: bool) -> GuiResult<SurfaceId> {
    let surf = create(w, h, is_window, GX_USAGE_CPU)?;
    add(surf, w, h, is_window)
}

pub(crate) fn add(surf: *mut GXSurface, w: i16, h: i16, is_window: bool) -> GuiResult<SurfaceId> {
    let id = st().alloc(SurfaceEnt {
        used: true,
        generation: 0,
        w,
        h,
        surf,
        is_window,
    });
    if id.is_null() {
        unsafe { gfx2_draw_free(surf) };
        return Err(GuiErr::FULL);
    }
    Ok(id)
}

pub fn create_surface(w: i32, h: i32) -> SurfaceId {
    if !(1..=32767).contains(&w) || !(1..=32767).contains(&h) {
        return SurfaceId::NULL;
    }
    alloc(w as i16, h as i16, false).unwrap_or(SurfaceId::NULL)
}

pub fn create_window_surface(rect: Rect) -> SurfaceId {
    alloc(rect.w, rect.h, true).unwrap_or(SurfaceId::NULL)
}

pub fn destroy_surface(id: SurfaceId) -> i32 {
    let s = st();
    let Some(i) = s.resolve(id) else {
        return GuiErr::STALE.code();
    };
    if id == s.screen_surf { return GuiErr::INVAL.code(); }
    let rc = unsafe { gfx2_draw_free(s.surfaces[i].surf) };
    s.free(i);
    for win in &mut crate::uistate::s().windows {
        if win.used && win.surface == id {
            win.surface = SurfaceId::NULL;
            break;
        }
    }
    rc
}

/// 窓の client は全画面の GX を持たない。
pub fn screen_surface() -> SurfaceId {
    st().screen_surf
}

pub fn surface_size(id: SurfaceId) -> (i32, i32) {
    let s = st();
    match s.resolve(id) {
        Some(i) => (s.surfaces[i].w as i32, s.surfaces[i].h as i32),
        None => (0, 0),
    }
}
