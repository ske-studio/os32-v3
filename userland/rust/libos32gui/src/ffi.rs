//! GX 内部の ABI (gx_internal.h, os32_gfx2_ext2d.h)。
use os32api::gfx2::*;

#[repr(C)]
pub struct MaskedRop {
    pub header: GFX2_ExtHeader,
    pub op: GFX2_Op,
    pub planemask: u32,
}

extern "C" {
    pub fn unicode_to_ank(cp: u32) -> u8;
    pub fn gx_index_colors(g: *mut GX, first: u32, n: u32, rgb: *const u32) -> i32;
    pub fn gx_pack(s: *mut GXSurface, color: GXColor, out: *mut u32) -> i32;
    pub fn gx_close(handle: *mut *mut GX) -> i32;
    pub fn gx_head_now(g: *mut GX, head: *mut GFX2_HeadInfo) -> i32;
    pub fn gx_bound_identity(
        s: *mut GXSurface,
        a: *mut u32,
        ag: *mut u32,
        sid: *mut u32,
        sg: *mut u32,
    ) -> i32;
    pub fn gfx2_draw_extended(
        g: *mut GX,
        dst: *mut GXSurface,
        src: *mut GXSurface,
        aux: *mut GXSurface,
        cmd: *const GFX2_ExtHeader,
    ) -> i32;
}
