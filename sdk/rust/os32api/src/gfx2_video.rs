use crate::gfx2::{GFX2_ExtHeader, GXRect, GXSurface, GX};

#[repr(C)]
pub struct GFX2_VideoRef {
    pub sid: u32,
    pub gen: u32,
}

#[repr(C)]
pub struct GFX2_VideoFrame {
    pub fmt: u32,
    pub w: u32,
    pub h: u32,
    pub p: [GFX2_VideoRef; 3],
}

#[repr(C)]
pub struct GFX2_VideoDecode {
    pub h: GFX2_ExtHeader,
    pub action: u32,
    pub codec: u32,
    pub packet: GFX2_VideoRef,
    pub offset: u32,
    pub length: u32,
    pub dst: GFX2_VideoFrame,
}

#[repr(C)]
pub struct GFX2_VideoInput {
    pub base: u32,
    pub offset: u32,
    pub pitch: u32,
    pub bytes: u32,
}

#[repr(C)]
pub struct GFX2_VideoUpload {
    pub h: GFX2_ExtHeader,
    pub check: u32,
    pub f: GFX2_VideoFrame,
    pub r#in: [GFX2_VideoInput; 3],
}

#[repr(C)]
pub struct GFX2_VideoBlit {
    pub h: GFX2_ExtHeader,
    pub check: u32,
    pub f: GFX2_VideoFrame,
    pub dst: GFX2_VideoRef,
    pub src: GXRect,
    pub target: GXRect,
    pub op: u32,
    pub filter: u32,
    pub correct: u32,
    pub matrix: [i32; 12],
}

#[repr(C)]
pub struct GFX2_VideoAllocation {
    pub a: u32,
    pub ag: u32,
    pub frame: GFX2_VideoFrame,
}

#[repr(C)]
pub struct GFX2_VideoBlitArgs {
    pub check: u32,
    pub f: GFX2_VideoFrame,
    pub src: GXRect,
    pub target: GXRect,
    pub op: u32,
    pub filter: u32,
    pub correct: u32,
    pub matrix: [i32; 12],
}

pub const GFX2_VIDEO_START: u32 = 1;
pub const GFX2_VIDEO_INPUT: u32 = 2;
pub const GFX2_VIDEO_OUTPUT: u32 = 3;
pub const GFX2_VIDEO_DRAIN: u32 = 4;
pub const GFX2_VIDEO_RESET: u32 = 5;
pub const GFX2_VIDEO_MPEG1: u32 = 1;
pub const GFX2_VIDEO_MPEG2: u32 = 2;
pub const GFX2_VIDEO_FMT_YUY2: u32 = 1;
pub const GFX2_VIDEO_FMT_UYVY: u32 = 2;
pub const GFX2_VIDEO_FMT_I420: u32 = 3;
pub const GFX2_VIDEO_FMT_YV12: u32 = 4;
pub const GFX2_VIDEO_FMT_NV12: u32 = 5;
pub const GFX2_VIDEO_OP_UPLOAD: u32 = 1;
pub const GFX2_VIDEO_OP_CONVERT: u32 = 2;
pub const GFX2_VIDEO_OP_BLIT: u32 = 3;
pub const GFX2_VIDEO_FILTER_NONE: u32 = 0;
pub const GFX2_VIDEO_FILTER_NEAREST: u32 = 1;
pub const GFX2_VIDEO_FILTER_BILINEAR: u32 = 2;
pub const GFX2_VIDEO_FILTER_BICUBIC: u32 = 3;
pub const GFX2_VIDEO_CORRECT_NONE: u32 = 0;
pub const GFX2_VIDEO_CORRECT_MATRIX: u32 = 1;
pub const GFX2_VIDEO_CAP_CORRECT: u32 = 0x1000;

#[allow(non_snake_case)]
pub const fn GFX2_VIDEO_CAP(op: u32, f: u32, k: u32) -> u32 {
    0x10000 + (op << 8) + (f << 4) + k
}

extern "C" {
    pub fn gfx2_video_create(a: u32, ag: u32, fmt: u32, w: u32, h: u32, pool: u32,
                             out: *mut GFX2_VideoAllocation) -> i32;
    pub fn gfx2_video_free(a: u32, ag: u32, inout: *mut GFX2_VideoAllocation) -> i32;
    pub fn gfx2_video_upload(g: *mut GX, cmd: *const GFX2_VideoUpload) -> i32;
    pub fn gfx2_video_blit(g: *mut GX, dst: *mut GXSurface, args: *const GFX2_VideoBlitArgs) -> i32;
}

#[repr(C)]
pub struct GFX2_VideoOverlaySet {
    pub h: GFX2_ExtHeader,
    pub check: u32,
    pub f: GFX2_VideoFrame,
    pub head: u32,
    pub src: GXRect,
    pub target: GXRect,
    pub filter: u32,
    pub key_mode: u32,
    pub key: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_VideoOverlaySet>() == 96);

#[repr(C)]
pub struct GFX2_VideoOverlayOff {
    pub h: GFX2_ExtHeader,
    pub check: u32,
    pub head: u32,
}
