#![no_std]
#![allow(dead_code)]
extern crate self as os32api;

#[path = "../../../../sdk/rust/os32api/src/gfx2.rs"]
pub mod gfx2;
#[path = "../../../../sdk/rust/os32api/src/gfx2_ext2d.rs"]
mod gfx2_ext2d;
use gfx2_ext2d::*;
#[path = "../../../../sdk/rust/os32api/src/gfx2_video.rs"]
mod gfx2_video;
use gfx2_video::*;
#[path = "../../../../sdk/rust/os32api/src/gfx2_mpeg.rs"]
mod gfx2_mpeg;
use gfx2_mpeg::*;
#[path = "../../../../userland/gshell/src/ffi.rs"]
mod ffi;
use gfx2::{GXColor, GXRect, GXSurface};

#[path = "../../../../sdk/rust/os32api/src/av.rs"]
pub mod av;
#[path = "../../../../sdk/rust/os32api/src/kbd_policy.rs"]
pub mod kbd_policy;
#[path = "../../../../sdk/rust/os32api/src/install.rs"]
pub mod install;
#[path = "../../../../sdk/rust/os32api/src/kapi_generated.rs"]
pub mod kapi_generated;

include!(concat!(env!("OUT_DIR"), "/probe_slots.rs"));
const _: () = assert!(core::mem::offset_of!(kapi_generated::KernelAPI, gfx2_submit)
                      == 4 * (KAPI_FN_TABLE_FIRST + KAPI_SLOT_GFX2_SUBMIT));
fn slot_types(api: &kapi_generated::KernelAPI, legacy_shape: *mut u8) {
    let _ = || unsafe { (api.gfx2_check_op)(0, legacy_shape, 0, 0, 0, 0, core::ptr::null_mut()) };
    let _: unsafe extern "C" fn(u32, *const gfx2::GFX2_Op, u32, u32, *mut u32, *mut u32) -> i32 =
        api.gfx2_submit;
    let _: unsafe extern "C" fn(u32, u32, *const gfx2::GFX2_Op, *mut u32) -> i32 =
        api.gfx2_check_actual;
    let _: unsafe extern "C" fn(u32, u32, *const GFX2_ExtHeader) -> i32 = api.gfx2_extended;
    let _: unsafe extern "C" fn(u32, u32, u32, *mut GFX2_ExtCaps) -> i32 = api.gfx2_ext_caps;
}

fn rect_ok(r: GXRect) -> bool {
    r.x == -17 && r.y == 23 && r.w == 31 && r.h == 47
}

#[no_mangle]
pub extern "C" fn rust_copy(window: u32, r: GXRect, dx: i32, dy: i32) -> i32 {
    if window == 59 && rect_ok(r) && dx == -67 && dy == 73 { -11 } else { 1 }
}

#[no_mangle]
pub extern "C" fn rust_fill(d: *mut GXSurface, r: GXRect, c: GXColor) -> i32 {
    if d.is_null() && rect_ok(r) && c.kind == 1 && c.value == 0xf1234567 { -17 } else { 2 }
}

#[no_mangle]
pub unsafe extern "C" fn rust_extended(cmd: *const GFX2_ExtHeader) -> i32 {
    gfx2_draw_extended(0x1100 as *mut gfx2::GX, 0x2200 as *mut GXSurface,
                       0x3300 as *mut GXSurface, 0x4400 as *mut GXSurface, cmd)
}

#[no_mangle]
pub unsafe extern "C" fn rust_call(table: *const ffi::WmGfx) -> i32 {
    let r = GXRect { x: -17, y: 23, w: 31, h: 47 };
    let c = GXColor { kind: 1, value: 0xf1234567 };
    if ((*table).copy_window)(59, r, -67, 73) != -11 { return 3; }
    if gfx2::gfx2_draw_fill(core::ptr::null_mut(), r, c) != -17 { return 4; }
    // Check field offsets after the calls so a one-sided reorder exercises the ABI.
    if core::mem::offset_of!(GXRect, x) != 0 || core::mem::offset_of!(GXRect, y) != 4 ||
        core::mem::offset_of!(GXRect, w) != 8 || core::mem::offset_of!(GXRect, h) != 12 {
        return 8;
    }
    0
}

use gfx2::{GFX2_ExtHeader, GFX2_ExtCaps, GFX2_SessionInfo, GFX2_Op};
use ffi::WmGfx;
const _: unsafe extern "C" fn(*mut gfx2::GX, *mut GXSurface, *mut GXSurface,
                              *mut GXSurface, *const GFX2_ExtHeader) -> i32 = gfx2_draw_extended;
const _: unsafe extern "C" fn(*mut gfx2::GX, *const GFX2_MpegBlock) -> i32 = gfx2_mpeg_block;
const _: () = {
    assert!(core::mem::size_of::<GFX2_MpegTap>() == 16);
    assert!(core::mem::offset_of!(GFX2_MpegTap, r#ref) == 0);
    assert!(core::mem::offset_of!(GFX2_MpegTap, parity) == 4);
    assert!(core::mem::offset_of!(GFX2_MpegTap, dx) == 8);
    assert!(core::mem::offset_of!(GFX2_MpegTap, dy) == 12);
    assert!(core::mem::size_of::<GFX2_MpegBlock>() == 412);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, h) == 0);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, check) == 8);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, dst) == 12);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, src) == 48);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, mbx) == 120);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, mby) == 124);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, component) == 128);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, block) == 132);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, picture) == 136);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, dct) == 140);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, pred) == 144);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, stage) == 148);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, scale) == 152);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, tap) == 156);
    assert!(core::mem::offset_of!(GFX2_MpegBlock, coeff) == 220, "GFX2_MpegBlock.coeff offset");
    assert!(core::mem::offset_of!(GFX2_MpegBlock, matrix) == 348);
    assert!(GFX2_MPEG_COMPONENT_Y == 0);
    assert!(GFX2_MPEG_COMPONENT_CB == 1);
    assert!(GFX2_MPEG_COMPONENT_CR == 2);
    assert!(GFX2_MPEG_PICTURE_FRAME == 0);
    assert!(GFX2_MPEG_PICTURE_TOP == 1);
    assert!(GFX2_MPEG_PICTURE_BOTTOM == 2);
    assert!(GFX2_MPEG_DCT_FRAME == 0);
    assert!(GFX2_MPEG_DCT_FIELD == 1);
    assert!(GFX2_MPEG_PRED_INTRA == 0);
    assert!(GFX2_MPEG_PRED_FRAME == 1);
    assert!(GFX2_MPEG_PRED_FIELD == 2);
    assert!(GFX2_MPEG_PRED_SPLIT16X8 == 3);
    assert!(GFX2_MPEG_PRED_DUAL_PRIME == 4);
    assert!(GFX2_MPEG_STAGE_LEVEL == 0);
    assert!(GFX2_MPEG_STAGE_DEQUANT == 1);
    assert!(GFX2_MPEG_STAGE_ZERO == 2);
    let mut f = 1;
    while f <= 5 {
        let base = 0x10500 + 16 * f;
        assert!(GFX2_MPEG_CAPS_FORMAT(f) == base);
        assert!(GFX2_MPEG_CAPS_STAGE(f, 0) == base + 0x10000);
        assert!(GFX2_MPEG_CAPS_STAGE(f, 1) == base + 0x20000);
        assert!(GFX2_MPEG_CAPS_STAGE(f, 2) == base + 0x30000);
        f += 1;
    }
};

const _: () = {
    assert!(core::mem::size_of::<GFX2_VideoRef>() == 8);
    assert!(core::mem::offset_of!(GFX2_VideoRef, sid) == 0);
    assert!(core::mem::offset_of!(GFX2_VideoRef, gen) == 4);
    assert!(core::mem::size_of::<GFX2_VideoFrame>() == 36);
    assert!(core::mem::offset_of!(GFX2_VideoFrame, fmt) == 0);
    assert!(core::mem::offset_of!(GFX2_VideoFrame, w) == 4);
    assert!(core::mem::offset_of!(GFX2_VideoFrame, h) == 8);
    assert!(core::mem::offset_of!(GFX2_VideoFrame, p) == 12);
    assert!(core::mem::size_of::<GFX2_VideoInput>() == 16);
    assert!(core::mem::offset_of!(GFX2_VideoInput, base) == 0);
    assert!(core::mem::offset_of!(GFX2_VideoInput, offset) == 4);
    assert!(core::mem::offset_of!(GFX2_VideoInput, pitch) == 8);
    assert!(core::mem::offset_of!(GFX2_VideoInput, bytes) == 12);
    assert!(core::mem::size_of::<GFX2_VideoUpload>() == 96);
    assert!(core::mem::offset_of!(GFX2_VideoUpload, h) == 0);
    assert!(core::mem::offset_of!(GFX2_VideoUpload, check) == 8);
    assert!(core::mem::offset_of!(GFX2_VideoUpload, f) == 12);
    assert!(core::mem::offset_of!(GFX2_VideoUpload, r#in) == 48);
    assert!(core::mem::size_of::<GFX2_VideoBlit>() == 148);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, h) == 0);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, check) == 8);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, f) == 12);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, dst) == 48);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, src) == 56);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, target) == 72);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, op) == 88);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, filter) == 92);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, correct) == 96);
    assert!(core::mem::offset_of!(GFX2_VideoBlit, matrix) == 100);
    assert!(core::mem::size_of::<GFX2_VideoOverlaySet>() == 88);
    assert!(core::mem::offset_of!(GFX2_VideoOverlaySet, h) == 0);
    assert!(core::mem::offset_of!(GFX2_VideoOverlaySet, check) == 8);
    assert!(core::mem::offset_of!(GFX2_VideoOverlaySet, f) == 12);
    assert!(core::mem::offset_of!(GFX2_VideoOverlaySet, head) == 48);
    assert!(core::mem::offset_of!(GFX2_VideoOverlaySet, src) == 52);
    assert!(core::mem::offset_of!(GFX2_VideoOverlaySet, target) == 68);
    assert!(core::mem::offset_of!(GFX2_VideoOverlaySet, filter) == 84);
    assert!(core::mem::size_of::<GFX2_VideoOverlayOff>() == 16);
    assert!(core::mem::offset_of!(GFX2_VideoOverlayOff, h) == 0);
    assert!(core::mem::offset_of!(GFX2_VideoOverlayOff, check) == 8);
    assert!(core::mem::offset_of!(GFX2_VideoOverlayOff, head) == 12);
    assert!(core::mem::size_of::<GFX2_VideoAllocation>() == 44);
    assert!(core::mem::offset_of!(GFX2_VideoAllocation, a) == 0);
    assert!(core::mem::offset_of!(GFX2_VideoAllocation, ag) == 4);
    assert!(core::mem::offset_of!(GFX2_VideoAllocation, frame) == 8);
    assert!(core::mem::size_of::<GFX2_VideoBlitArgs>() == 132);
    assert!(core::mem::offset_of!(GFX2_VideoBlitArgs, check) == 0);
    assert!(core::mem::offset_of!(GFX2_VideoBlitArgs, f) == 4);
    assert!(core::mem::offset_of!(GFX2_VideoBlitArgs, src) == 40);
    assert!(core::mem::offset_of!(GFX2_VideoBlitArgs, target) == 56);
    assert!(core::mem::offset_of!(GFX2_VideoBlitArgs, op) == 72);
    assert!(core::mem::offset_of!(GFX2_VideoBlitArgs, filter) == 76);
    assert!(core::mem::offset_of!(GFX2_VideoBlitArgs, correct) == 80);
    assert!(core::mem::offset_of!(GFX2_VideoBlitArgs, matrix) == 84);
    assert!(core::mem::size_of::<GFX2_MaskedRop>() == 92);
    assert!(core::mem::offset_of!(GFX2_MaskedRop, h) == 0);
    assert!(core::mem::offset_of!(GFX2_MaskedRop, op) == 8);
    assert!(core::mem::offset_of!(GFX2_MaskedRop, planemask) == 88);
    assert!(core::mem::size_of::<GFX2_Composite>() == 68);
    assert!(core::mem::offset_of!(GFX2_Composite, h) == 0);
    assert!(core::mem::offset_of!(GFX2_Composite, dst) == 8);
    assert!(core::mem::offset_of!(GFX2_Composite, src) == 12);
    assert!(core::mem::offset_of!(GFX2_Composite, mask) == 16);
    assert!(core::mem::offset_of!(GFX2_Composite, rule) == 20);
    assert!(core::mem::offset_of!(GFX2_Composite, src_kind) == 24);
    assert!(core::mem::offset_of!(GFX2_Composite, mask_kind) == 28);
    assert!(core::mem::offset_of!(GFX2_Composite, solid) == 32);
    assert!(core::mem::offset_of!(GFX2_Composite, dx) == 36);
    assert!(core::mem::offset_of!(GFX2_Composite, dy) == 40);
    assert!(core::mem::offset_of!(GFX2_Composite, sx) == 44);
    assert!(core::mem::offset_of!(GFX2_Composite, sy) == 48);
    assert!(core::mem::offset_of!(GFX2_Composite, mx) == 52);
    assert!(core::mem::offset_of!(GFX2_Composite, my) == 56);
    assert!(core::mem::offset_of!(GFX2_Composite, w) == 60);
    assert!(core::mem::offset_of!(GFX2_Composite, hgt) == 64);
    assert!(gfx2::GFX2_EXT_MASKED_ROP == 1);
    assert!(gfx2::GFX2_EXT_COMPOSITE == 2);
    assert!(GFX2_RULE_CLEAR == 0);
    assert!(GFX2_RULE_SRC == 1);
    assert!(GFX2_RULE_DST == 2);
    assert!(GFX2_RULE_OVER == 3);
    assert!(GFX2_RULE_OVER_REVERSE == 4);
    assert!(GFX2_RULE_IN == 5);
    assert!(GFX2_RULE_IN_REVERSE == 6);
    assert!(GFX2_RULE_OUT == 7);
    assert!(GFX2_RULE_OUT_REVERSE == 8);
    assert!(GFX2_RULE_ATOP == 9);
    assert!(GFX2_RULE_ATOP_REVERSE == 10);
    assert!(GFX2_RULE_XOR == 11);
    assert!(GFX2_RULE_ADD == 12);
    assert!(GFX2_SRC_SURFACE == 0);
    assert!(GFX2_SRC_SOLID == 1);
    assert!(GFX2_MASK_NONE == 0);
    assert!(GFX2_MASK_A8 == 1);
    assert!(GFX2_MASK_COMPONENT == 2);
    assert!(core::mem::size_of::<GFX2_Op>() == 80);
    assert!(core::mem::size_of::<GXRect>() == 16);
    assert!(core::mem::size_of::<GXColor>() == 8);
    assert!(core::mem::offset_of!(GXColor, kind) == 0);
    assert!(core::mem::offset_of!(GXColor, value) == 4);
    assert!(core::mem::size_of::<GFX2_ExtHeader>() == 8);
    assert!(core::mem::offset_of!(GFX2_ExtHeader, code) == 0);
    assert!(core::mem::offset_of!(GFX2_ExtHeader, bytes) == 4);
    assert!(core::mem::size_of::<GFX2_ExtCaps>() == 16);
    assert!(core::mem::offset_of!(GFX2_ExtCaps, hw) == 0);
    assert!(core::mem::offset_of!(GFX2_ExtCaps, now_hw) == 4, "ExtCaps.now_hw offset");
    assert!(core::mem::offset_of!(GFX2_ExtCaps, now_sw) == 8);
    assert!(core::mem::offset_of!(GFX2_ExtCaps, exact) == 12);
    assert!(core::mem::size_of::<GFX2_SessionInfo>() == 32);
    assert!(core::mem::offset_of!(GFX2_SessionInfo, owner_app) == 0);
    assert!(core::mem::offset_of!(GFX2_SessionInfo, adapter_gen) == 4);
    assert!(core::mem::offset_of!(GFX2_SessionInfo, display_fmt) == 8);
    assert!(core::mem::offset_of!(GFX2_SessionInfo, transfer_fmt) == 12);
    assert!(core::mem::offset_of!(GFX2_SessionInfo, colors) == 16);
    assert!(core::mem::offset_of!(GFX2_SessionInfo, lease_mask) == 20);
    assert!(core::mem::offset_of!(GFX2_SessionInfo, lease_first) == 24);
    assert!(core::mem::offset_of!(GFX2_SessionInfo, lease_count) == 28);
    assert!(core::mem::size_of::<WmGfx>() == 144);
    assert!(core::mem::offset_of!(WmGfx, handoff_arm) == 136);
    assert!(core::mem::offset_of!(WmGfx, head_info) == 140);
    assert!(core::mem::offset_of!(WmGfx, version) == 0);
    assert!(core::mem::offset_of!(WmGfx, size) == 4);
    assert!(core::mem::offset_of!(WmGfx, display_enter) == 8);
    assert!(core::mem::offset_of!(WmGfx, display_leave) == 12);
    assert!(core::mem::offset_of!(WmGfx, adapter_gen) == 16);
    assert!(core::mem::offset_of!(WmGfx, caps) == 20);
    assert!(core::mem::offset_of!(WmGfx, session_info) == 24);
    assert!(core::mem::offset_of!(WmGfx, mode_count) == 28);
    assert!(core::mem::offset_of!(WmGfx, mode_get) == 32);
    assert!(core::mem::offset_of!(WmGfx, mode_set) == 36);
    assert!(core::mem::offset_of!(WmGfx, screen_surface) == 40);
    assert!(core::mem::offset_of!(WmGfx, surface_create) == 44);
    assert!(core::mem::offset_of!(WmGfx, surface_desc) == 48);
    assert!(core::mem::offset_of!(WmGfx, surface_free) == 52);
    assert!(core::mem::offset_of!(WmGfx, lock) == 56);
    assert!(core::mem::offset_of!(WmGfx, unlock) == 60);
    assert!(core::mem::offset_of!(WmGfx, check_op) == 64);
    assert!(core::mem::offset_of!(WmGfx, check_actual) == 68);
    assert!(core::mem::offset_of!(WmGfx, submit) == 72);
    assert!(core::mem::offset_of!(WmGfx, fence_wait) == 76);
    assert!(core::mem::offset_of!(WmGfx, fence_query) == 80);
    assert!(core::mem::offset_of!(WmGfx, palette_get) == 84);
    assert!(core::mem::offset_of!(WmGfx, palette) == 88);
    assert!(core::mem::offset_of!(WmGfx, present) == 92);
    assert!(core::mem::offset_of!(WmGfx, present_draw) == 96);
    assert!(core::mem::offset_of!(WmGfx, extended) == 100);
    assert!(core::mem::offset_of!(WmGfx, ext_caps) == 104);
    assert!(core::mem::offset_of!(WmGfx, cursor_image) == 108);
    assert!(core::mem::offset_of!(WmGfx, cursor_move) == 112);
    assert!(core::mem::offset_of!(WmGfx, cursor_show) == 116);
    assert!(core::mem::offset_of!(WmGfx, bind_window) == 120);
    assert!(core::mem::offset_of!(WmGfx, copy_window) == 124);
    assert!(core::mem::offset_of!(WmGfx, unbind_window) == 128);
    assert!(core::mem::offset_of!(WmGfx, palette_replace) == 132);
};

#[path = "../../../../sdk/rust/os32api/src/gui/export_table.rs"]
mod export_table;

// The packaging step derives these typed stubs from the same ordered exports.
include!(concat!(env!("OUT_DIR"), "/probe_exports.rs"));

#[no_mangle]
pub unsafe extern "C" fn probe_bind(base: u32, api: *mut core::ffi::c_void, table: *mut *const u32) -> i32 {
    let Ok(entries) = export_table::resolve(base, EXPORT_VERSION, EXPORT_COUNT, 4) else {
        return 5;
    };
    let rc = import_probe_init(entries)(api);
    if rc == 0 { *table = entries; }
    rc
}

#[no_mangle]
pub unsafe extern "C" fn probe_copy(table: *const u32, w: u32, r: GXRect, x: i32, y: i32) -> i32 {
    if import_c_copy(table)(w, r, x, y) != -11 { return 6; }
    import_rust_copy(table)(w, r, x, y)
}

#[no_mangle]
pub unsafe extern "C" fn probe_fill(table: *const u32, r: GXRect, c: GXColor) -> i32 {
    if import_rust_fill(table)(core::ptr::null_mut(), r, c) != -17 { return 7; }
    import_gfx2_draw_fill(table)(core::ptr::null_mut(), r, c)
}

#[no_mangle]
pub unsafe extern "C" fn rust_video() -> i32 {
    let out = 0x1100 as *mut GFX2_VideoAllocation;
    let g = 0x2200 as *mut gfx2::GX;
    static SET: GFX2_VideoOverlaySet = unsafe {
        let mut set: GFX2_VideoOverlaySet = core::mem::zeroed();
        set.h.code = gfx2::GFX2_EXT_OVERLAY_SET;
        set.h.bytes = core::mem::size_of_val(&set) as u32;
        set.check = 1;
        set
    };
    let none = core::ptr::null_mut();
    if gfx2::gfx2_draw_cursor_image(g, 3, 0x6600 as *const GXSurface) != -35 ||
       gfx2::gfx2_draw_cursor_move(g, 3, -7, 9) != -36 ||
       gfx2::gfx2_draw_cursor_show(g, 3, 1) != -37 ||
       gfx2_draw_extended(g, none, none, none, &SET.h) != -38 {
        return 10;
    }
    if gfx2_video_create(7, 11, 3, 5, 9, out) != -31 ||
       gfx2_video_free(7, 11, out) != -32 ||
       gfx2_video_upload(g, 0x3300 as *const GFX2_VideoUpload) != -33 ||
       gfx2_video_blit(g, 0x4400 as *mut GXSurface, 0x5500 as *const GFX2_VideoBlitArgs) != -34 {
        return 10;
    }
    0
}
