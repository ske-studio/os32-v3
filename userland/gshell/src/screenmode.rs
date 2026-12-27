//! GUI 起動時だけ保存した鍵を解決する。CUI 切替失敗時は同じ行に戻す。
use crate::{gx, wm};
use os32api::gfx2::*;

#[repr(C)]
pub(crate) struct ModeWant {
    pub w: u16, pub h: u16, pub bpp: u16, pub hz: u16,
    pub head: u8, pub conn: u8, pub zero: [u8; 2],
}

extern "C" {
    fn bootjson_mode(key: *const u8, n: u32, w: *mut u32, h: *mut u32,
                     bpp: *mut u32, hz: *mut u32) -> i32;
    pub(crate) fn gfx2_draw_mode_pick(g: *mut GX, want: *const ModeWant, out: *mut GFX2_ModeInfo) -> i32;
}

pub(crate) fn saved_mode(key: &[u8]) -> Option<u32> {
    let n = key.iter().position(|&b| b == 0)?;
    let (mut w, mut h, mut bpp, mut hz) = (0, 0, 0, 0);
    unsafe {
        if bootjson_mode(key.as_ptr(), n as u32, &mut w, &mut h, &mut bpp, &mut hz) != 1 {
            return None;
        }
        let want = ModeWant { w: w as u16, h: h as u16, bpp: bpp as u16, hz: hz as u16, head: 0, conn: 0, zero: [0; 2] };
        let mut mode = core::mem::zeroed();
        (gfx2_draw_mode_pick(gx::current().g, &want, &mut mode) == 0).then_some(mode.id)
    }
}

fn draw_error(rc: i32) -> i32 {
    unsafe {
        (os32api::api().kprintf)(os32api::ATTR_WHITE,
            b"GFXMODE: cannot open the default DRAW (rc=%d)\n\0".as_ptr(), rc);
    }
    rc
}

pub fn enter_screen(st: &mut wm::GuiState, fresh: bool) -> i32 {
    let rc = gx::enter();
    if rc < 0 { return draw_error(rc); }
    let mut id = Some(st.applied);
    if fresh {
        let key = &mut st.mode_key;
        if unsafe { (os32api::api().bootcfg_get)(b"GFXMODE\0".as_ptr(), key.as_mut_ptr(), key.len() as u32) } == 1
            && key[0] != 0 {
            id = saved_mode(key);
        }
    }
    let mode_rc = match id {
        Some(0) => 0,
        Some(id) => match gx::set_mode(id) {
            Ok(rc) => rc,
            Err(rc) => { gx::close(); return draw_error(rc); }
        },
        None => 0,
    };
    let applied = id.is_some() && mode_rc == 0;
    st.applied = if applied { id.unwrap_or(0) } else { 0 };
    if !applied {
        unsafe {
            let print = os32api::api().kprintf;
            if id.is_none() {
                print(os32api::ATTR_WHITE,
                    b"GFXMODE %s: not in the mode list of this device and monitor, using the default\n\0".as_ptr(),
                    st.mode_key.as_ptr());
            } else {
                print(os32api::ATTR_WHITE,
                    b"GFXMODE %s: cannot set mode (rc=%d), using the default\n\0".as_ptr(),
                    st.mode_key.as_ptr(), mode_rc);
            }
        }
    }
    wm::read_screen_info(st);
    let rc = wm::install_system_palette();
    if rc < 0 && gx::current().fmt != gx::INDEX8 { gx::close(); return rc; }
    0
}
