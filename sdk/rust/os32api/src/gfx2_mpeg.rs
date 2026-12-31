use crate::gfx2::{GFX2_ExtHeader, GX};
use crate::gfx2_video::{GFX2_VideoFrame, GFX2_VideoRef};

#[repr(C)]
pub struct GFX2_MpegTap {
    pub r#ref: u8,
    pub parity: u8,
    pub dx: i16,
    pub dy: i16,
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

#[allow(non_snake_case)]
pub const fn GFX2_MPEG_WORD(i: u32, v: i16) -> u32 {
    ((v as u16 as u32) << 16) | (i << 1)
}

#[repr(C)]
pub struct GFX2_MpegHead {
    pub dst: GFX2_VideoFrame,
    pub src: [GFX2_VideoFrame; 2],
    pub picture: u32,
    pub matrix: [[u8; 64]; 2],
    pub dc_precision: u32,
    pub flags: u32,
}
pub const GFX2_MPEG_HEAD_MPEG1: u32 = 1;

#[repr(C)]
pub struct GFX2_MpegItem {
    pub mbx: u8,
    pub mby: u8,
    pub dct: u8,
    pub pred: u8,
    pub scale: u8,
    pub cbp: u8,
    pub n: [u8; 6],
    pub tap: [[GFX2_MpegTap; 2]; 2],
}

#[repr(C)]
pub struct GFX2_MpegRun {
    pub h: GFX2_ExtHeader,
    pub dst: GFX2_VideoFrame,
    pub src: [GFX2_VideoFrame; 2],
    pub picture: u32,
    pub count: u32,
    pub data: GFX2_VideoRef,
    pub words: u32,
}

const _: () = assert!(core::mem::size_of::<GFX2_MpegHead>() == 248);
const _: () = assert!(core::mem::size_of::<GFX2_MpegItem>() == 36);
const _: () = assert!(core::mem::size_of::<GFX2_MpegRun>() == 136);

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

extern "C" {
    pub fn gfx2_mpeg_items(
        g: *mut GX,
        head: *const GFX2_MpegHead,
        item: *const GFX2_MpegItem,
        count: u32,
        level: *const u32,
    ) -> i32;
    pub fn gfx2_mpeg_route(allow: u32);
}
