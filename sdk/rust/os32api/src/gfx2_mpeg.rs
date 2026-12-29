use crate::gfx2::{GFX2_ExtHeader, GX};
use crate::gfx2_video::{GFX2_VideoFrame, GFX2_VideoRef};

#[repr(C)]
pub struct GFX2_MpegTap {
    pub r#ref: u32,
    pub parity: u32,
    pub dx: i32,
    pub dy: i32,
}

#[repr(C)]
pub struct GFX2_MpegMacroblock {
    pub h: GFX2_ExtHeader,
    pub dst: GFX2_VideoFrame,
    pub src: [GFX2_VideoFrame; 2],
    pub mbx: u32,
    pub mby: u32,
    pub picture: u32,
    pub dct: u32,
    pub pred: u32,
    pub stage: u32,
    pub scale: u32,
    pub cbp: u32,
    pub tap: [[GFX2_MpegTap; 2]; 2],
    pub matrix: [[u8; 64]; 2],
    pub coeff: [[i16; 64]; 6],
}

#[repr(C)]
pub struct GFX2_MpegPicture {
    pub h: GFX2_ExtHeader,
    pub dst: GFX2_VideoFrame,
    pub src: [GFX2_VideoFrame; 2],
    pub picture: u32,
    pub refs: u32,
    pub res_y: GFX2_VideoRef,
    pub res_c: GFX2_VideoRef,
    pub map: GFX2_VideoRef,
}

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

extern "C" {
    pub fn gfx2_mpeg_route(allow: u32);
    pub fn gfx2_mpeg_macroblocks(g: *mut GX, mb: *const *const GFX2_MpegMacroblock, n: u32) -> i32;
}
