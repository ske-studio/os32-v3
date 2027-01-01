//! Graphics ABI shared with the C SDK.

#[repr(C)]
pub struct GFX2_HeadInfo {
    pub head: u32, pub attached: u32, pub connector_mask: u32,
    pub x: i16, pub y: i16, pub w: u16, pub h: u16,
    pub rotation: u32, pub mode_id: u32, pub scanout_sid: u32,
    pub fmt_scanout: u32, pub max_w: u16, pub max_h: u16, pub reserved: [u32; 6],
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct GFX2_SessionInfo {
    pub owner_app: u32,
    pub adapter_gen: u32,
    pub display_fmt: u32,
    pub transfer_fmt: u32,
    pub colors: u32,
    pub lease_mask: u32,
    pub lease_first: u32,
    pub lease_count: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct GFX2_ExtHeader {
    pub code: u32,
    pub bytes: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct GFX2_ExtCaps {
    pub hw: u32,
    pub now_hw: u32,
    pub now_sw: u32,
    pub exact: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct GXRect {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct GXColor {
    pub kind: u32,
    pub value: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct GFX2_Color {
    pub v: u32,
    pub x: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct GFX2_Op {
    pub op: u16,
    pub rop: u16,
    pub flags: u32,
    pub dst: u32,
    pub src: u32,
    pub dx: i16,
    pub dy: i16,
    pub dw: u16,
    pub dh: u16,
    pub sx: i16,
    pub sy: i16,
    pub sw: u16,
    pub sh: u16,
    pub fg: GFX2_Color,
    pub bg: GFX2_Color,
    pub skey: GFX2_Color,
    pub dkey: GFX2_Color,
    pub data: u32,
    pub pitch: u32,
    pub cx: i16,
    pub cy: i16,
    pub cw: u16,
    pub ch: u16,
}

#[repr(C)]
pub struct GFX2_Caps {
    pub size: u32,
    pub adapter: u32,
    pub backend_kind: u32,
    pub tier3d_now: u32,
    pub tier3d_hw: u32,
    pub overlay_max_w: u32,
    pub overlay_hw: u32,
    pub overlay_fmt: u32,
    pub caps2d_hw: u32,
    pub caps2d_sw: u32,
    pub exact: u32,
    pub fmt_surface: u32,
    pub fmt_render2d: u32,
    pub fmt_scanout: u32,
    pub fmt_src_stretch: u32,
    pub max_w: u32,
    pub max_h: u32,
    pub max_pitch: u32,
    pub pitch_align: u32,
    pub offset_align: u32,
    pub scanout_align: u32,
    pub stretch_min_q16: u32,
    pub stretch_max_q16: u32,
    pub max_cmds: u32,
    pub vram_bytes: u32,
    pub vram_cpu_bytes: u32,
    pub gart_bytes: u32,
    pub gart_page: u32,
    pub fence_hw: u32,
    pub r#async: u32,
    pub heads: u32,
    pub connectors: u32,
    pub palette_entries: u32,
    pub gamma_bits: u32,
    pub cursor_w: u32,
    pub cursor_h: u32,
    pub cursor_fmt: u32,
    pub flip_vblank: u32,
    pub vblank_irq: u32,
    pub thermal: u32,
    pub cpu_direct: u32,
    pub sync_mode: u32,
    pub sync_profile: [i8; 16],
    pub vs_version: u32,
    pub ps_version: u32,
    pub max_tex_w: u32,
    pub max_tex_h: u32,
    pub max_tex_aspect: u32,
    pub max_tex_stages: u32,
    pub max_streams: u32,
    pub max_prim: u32,
    pub max_index: u32,
    pub max_rt: u32,
    pub tex_caps: u32,
    pub raster_caps: u32,
    pub zcmp_caps: u32,
    pub blend_caps: u32,
    pub max_tex_d: u32,
    pub max_aniso: u32,
    pub max_vp_const: u32,
    pub max_samples: u32,
    pub max_inline_words: u32,
    pub y_bias_256: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_Caps>() == 264);

#[repr(C)]
pub struct GFX2_ModeInfo {
    pub id: u32,
    pub w: u16,
    pub h: u16,
    pub fmt: u32,
    pub refresh_mhz: u32,
    pub pixclk_khz: u32,
    pub htotal: u16,
    pub vtotal: u16,
    pub hsync_khz10: u32,
    pub flags: u32,
    pub source: u8,
    pub scaling: u8,
    pub conn_mask: u16,
    pub reserved: u32,
}

#[repr(C)]
pub struct GFX2_SurfaceDesc {
    pub sid: u32,
    pub gen: u32,
    pub w: u16,
    pub h: u16,
    pub fmt: u8,
    pub pool: u8,
    pub usage: u8,
    pub tiling: u8,
    pub pitch: u32,
    pub bytes: u32,
    pub gpu_off: u32,
    pub state: u32,
}

#[repr(C)]
pub struct GX {
    _private: [u8; 0],
}

#[repr(C)]
pub struct GXSurface {
    _private: [u8; 0],
}

pub const GFX2_EXT_MASKED_ROP: u32 = 1;
pub const GFX2_EXT_COMPOSITE: u32 = 2;
pub const GFX2_EXT_VIDEO_UPLOAD: u32 = 3;
pub const GFX2_EXT_OVERLAY_SET: u32 = 4;
pub const GFX2_EXT_OVERLAY_OFF: u32 = 5;
pub const GFX2_EXT_MPEG_BLOCK: u32 = 6;
pub const GFX2_EXT_VIDEO_BLIT: u32 = 7;
pub const GFX2_EXT_TILED_SURFACE: u32 = 8;
pub const GFX2_EXT_3D_DRAW: u32 = 32;
pub const GFX2_EXT_3D_RASTER: u32 = 33;
pub const GFX2_EXT_3D_VERTEX: u32 = 34;
pub const GFX2_EXT_3D_TEXTURE: u32 = 35;
pub const GFX2_EXT_3D_PROGRAM: u32 = 36;
pub const GFX2_EXT_3D_CONSTANT: u32 = 37;
pub const GFX2_EXT_3D_TARGET: u32 = 38;
pub const GFX2_EXT_3D_CLEAR: u32 = 39;
pub const GFX2_EXT_3D_DEPTH_STENCIL: u32 = 40;
pub const GFX2_EXT_3D_BLEND: u32 = 41;
pub const GFX2_EXT_3D_QUERY: u32 = 42;
pub const GFX2_EXT_LIST: u32 = 43;
pub const GFX2_EXT_PROP: u32 = 9;
pub const GFX2_EXT_VIDEO_DECODE: u32 = 10;
pub const GFX2_EXT_PAL_BLIT: u32 = 11;
pub const GFX2_EXT_MPEG_PICTURE: u32 = 12;
pub const GX_COLOR_ARGB: u32 = 0;
pub const GX_COLOR_INDEX: u32 = 1;
pub const GX_USAGE_CPU: u32 = 0;
pub const GX_USAGE_REUSE: u32 = 1;

extern "C" {
    pub fn gfx2_draw_enter(mode: u32, out: *mut *mut GX) -> i32;
    pub fn gfx2_draw_attach(adapter: u32, out: *mut *mut GX) -> i32;
    pub fn gfx2_draw_borrow_display(owner: *mut GX, out: *mut *mut GX) -> i32;
    pub fn gfx2_draw_screen(g: *mut GX, borrowed: *mut *mut GXSurface) -> i32;
    pub fn gfx2_draw_mode(g: *mut GX, id: u32) -> i32;
    pub fn gfx2_draw_close(g: *mut GX) -> i32;
    pub fn gfx2_draw_create(g: *mut GX, w: i32, h: i32, fmt: u32, usage: u32, out: *mut *mut GXSurface) -> i32;
    pub fn gfx2_draw_free(s: *mut GXSurface) -> i32;
    pub fn gfx2_draw_palette(g: *mut GX, first: u32, n: u32, rgb: *const u32) -> i32;
    pub fn gfx2_draw_fill(d: *mut GXSurface, r: GXRect, c: GXColor) -> i32;
    pub fn gfx2_draw_line(d: *mut GXSurface, x: i32, y: i32, u: i32, v: i32, c: GXColor) -> i32;
    pub fn gfx2_draw_copy(d: *mut GXSurface, dr: GXRect, s: *mut GXSurface, sr: GXRect, raw_key: *const GXColor) -> i32;
    pub fn gfx2_draw_copy_sid(d: *mut GXSurface, dr: GXRect, sid: u32, sr: GXRect) -> i32;
    pub fn gfx2_draw_stretch(d: *mut GXSurface, dr: GXRect, s: *mut GXSurface, sr: GXRect, filter: i32) -> i32;
    pub fn gfx2_draw_alpha(d: *mut GXSurface, dr: GXRect, s: *mut GXSurface, sr: GXRect, opacity: u32) -> i32;
    pub fn gfx2_draw_mono(d: *mut GXSurface, r: GXRect, bits: *const core::ffi::c_void, pitch: u32, fg: GXColor, bg: *const GXColor) -> i32;
    pub fn gfx2_draw_put(d: *mut GXSurface, r: GXRect, pixels: *const core::ffi::c_void, pitch: u32) -> i32;
    pub fn gfx2_draw_get(s: *mut GXSurface, r: GXRect, pixels: *mut core::ffi::c_void, pitch: u32) -> i32;
    pub fn gfx2_draw_affine(d: *mut GXSurface, cx: i32, cy: i32, s: *mut GXSurface, angle: i32, scale: i32, key: GXColor) -> i32;
    pub fn gfx2_draw_rotated(d: *mut GXSurface, cx: i32, cy: i32, s: *mut GXSurface, angle: i32) -> i32;
    pub fn gfx2_draw_enter_200(out: *mut *mut GX, canvas: *mut *mut GXSurface) -> i32;
    pub fn gfx2_draw_present_200(g: *mut GX, canvas: *mut GXSurface) -> i32;
    pub fn gfx2_draw_raster_open(g: *mut GX, out: *mut *mut GXRaster) -> i32;
    pub fn gfx2_draw_raster_clear(t: *mut GXRaster) -> i32;
    pub fn gfx2_draw_raster_add(t: *mut GXRaster, line: i32, index: i32, rgb: GXColor) -> i32;
    pub fn gfx2_draw_raster_present(t: *mut GXRaster, src: *mut GXSurface) -> i32;
    pub fn gfx2_draw_raster_close(t: *mut GXRaster) -> i32;
    pub fn gfx2_draw_flush(g: *mut GX) -> i32;
    pub fn gfx2_draw_cursor_image(g: *mut GX, head: u32, image: *const GXSurface) -> i32;
    pub fn gfx2_draw_cursor_move(g: *mut GX, head: u32, x: i32, y: i32) -> i32;
    pub fn gfx2_draw_cursor_show(g: *mut GX, head: u32, show: u32) -> i32;
    pub fn gfx2_draw_scroll(g: *mut GX, top: i32) -> i32;
    pub fn gfx2_draw_present(g: *mut GX, r: *const GXRect) -> i32;
}

#[repr(C)]
pub struct GXRaster { _private: [u8; 0] }
