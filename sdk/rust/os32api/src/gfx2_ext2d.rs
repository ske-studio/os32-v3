use crate::gfx2::{GFX2_ExtHeader, GFX2_Op, GX, GXSurface};

#[repr(C)]
pub struct GFX2_MaskedRop {
    pub h: GFX2_ExtHeader,
    pub op: GFX2_Op,
    pub planemask: u32,
}

#[repr(C)]
pub struct GFX2_Composite {
    pub h: GFX2_ExtHeader,
    pub dst: u32,
    pub src: u32,
    pub mask: u32,
    pub rule: u32,
    pub src_kind: u32,
    pub mask_kind: u32,
    pub solid: u32,
    pub dx: i32,
    pub dy: i32,
    pub sx: i32,
    pub sy: i32,
    pub mx: i32,
    pub my: i32,
    pub w: u32,
    pub hgt: u32,
}

pub const GFX2_RULE_CLEAR: u32 = 0;
pub const GFX2_RULE_SRC: u32 = 1;
pub const GFX2_RULE_DST: u32 = 2;
pub const GFX2_RULE_OVER: u32 = 3;
pub const GFX2_RULE_OVER_REVERSE: u32 = 4;
pub const GFX2_RULE_IN: u32 = 5;
pub const GFX2_RULE_IN_REVERSE: u32 = 6;
pub const GFX2_RULE_OUT: u32 = 7;
pub const GFX2_RULE_OUT_REVERSE: u32 = 8;
pub const GFX2_RULE_ATOP: u32 = 9;
pub const GFX2_RULE_ATOP_REVERSE: u32 = 10;
pub const GFX2_RULE_XOR: u32 = 11;
pub const GFX2_RULE_ADD: u32 = 12;
pub const GFX2_SRC_SURFACE: u32 = 0;
pub const GFX2_SRC_SOLID: u32 = 1;
pub const GFX2_MASK_NONE: u32 = 0;
pub const GFX2_MASK_A8: u32 = 1;
pub const GFX2_MASK_COMPONENT: u32 = 2;

extern "C" {
    pub fn gfx2_draw_extended(
        g: *mut GX, dst: *mut GXSurface, src: *mut GXSurface,
        aux: *mut GXSurface, cmd: *const GFX2_ExtHeader,
    ) -> i32;
}

#[repr(C)]
pub struct GFX2_PalBlit {
    pub h: GFX2_ExtHeader,
    pub op: GFX2_Op,
    pub pal: [u32; 256],
}
