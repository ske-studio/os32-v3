use crate::gfx2::{GFX2_ExtHeader, GX};
use crate::gfx2_video::GFX2_VideoFrame;

#[repr(C)]
pub struct GFX2_MpegTap {
    pub r#ref: u32,
    pub parity: u32,
    pub dx: i32,
    pub dy: i32,
}

#[repr(C)]
pub struct GFX2_MpegBlock {
    pub h: GFX2_ExtHeader,
    pub check: u32,
    pub dst: GFX2_VideoFrame,
    pub src: [GFX2_VideoFrame; 2],
    pub mbx: u32,
    pub mby: u32,
    pub component: u32,
    pub block: u32,
    pub picture: u32,
    pub dct: u32,
    pub pred: u32,
    pub stage: u32,
    pub scale: u32,
    pub tap: [[GFX2_MpegTap; 2]; 2],
    pub coeff: [i16; 64],
    pub matrix: [u8; 64],
}

pub const GFX2_MPEG_COMPONENT_Y: u32 = 0;
pub const GFX2_MPEG_COMPONENT_CB: u32 = 1;
pub const GFX2_MPEG_COMPONENT_CR: u32 = 2;
pub const GFX2_MPEG_PICTURE_FRAME: u32 = 0;
pub const GFX2_MPEG_PICTURE_TOP: u32 = 1;
pub const GFX2_MPEG_PICTURE_BOTTOM: u32 = 2;
pub const GFX2_MPEG_DCT_FRAME: u32 = 0;
pub const GFX2_MPEG_DCT_FIELD: u32 = 1;
pub const GFX2_MPEG_PRED_INTRA: u32 = 0;
pub const GFX2_MPEG_PRED_FRAME: u32 = 1;
pub const GFX2_MPEG_PRED_FIELD: u32 = 2;
pub const GFX2_MPEG_PRED_SPLIT16X8: u32 = 3;
pub const GFX2_MPEG_PRED_DUAL_PRIME: u32 = 4;
pub const GFX2_MPEG_STAGE_LEVEL: u32 = 0;
pub const GFX2_MPEG_STAGE_DEQUANT: u32 = 1;
pub const GFX2_MPEG_STAGE_ZERO: u32 = 2;

#[allow(non_snake_case)]
pub const fn GFX2_MPEG_CAPS_FORMAT(f: u32) -> u32 {
    0x10500 + (f << 4)
}

#[allow(non_snake_case)]
pub const fn GFX2_MPEG_CAPS_STAGE(f: u32, s: u32) -> u32 {
    GFX2_MPEG_CAPS_FORMAT(f) + ((s + 1) << 16)
}

extern "C" {
    pub fn gfx2_mpeg_block(g: *mut GX, cmd: *const GFX2_MpegBlock) -> i32;
}
