use crate::gfx2::GFX2_ExtHeader;
#[allow(non_camel_case_types)] // C の型の名前に合わせる
pub type GFX2_F32 = u32;
pub const GFX2_SHAPE_2D: u32 = 0;
pub const GFX2_SHAPE_CUBE: u32 = 1;
pub const GFX2_SHAPE_VOLUME: u32 = 2;
pub const GFX2_SHAPE_BUFFER: u32 = 3;
pub const GFX2_FMT_Z16: u32 = 0x40;
pub const GFX2_FMT_Z24S8: u32 = 0x41;
pub const GFX2_FMT_ARGB4444: u32 = 0x42;
pub const GFX2_FMT_AL88: u32 = 0x43;
pub const GFX2_FMT_DXT1: u32 = 0x44;
pub const GFX2_FMT_DXT3: u32 = 0x45;
pub const GFX2_FMT_DXT5: u32 = 0x46;
pub const GFX2_FMT_RGBA16F: u32 = 0x47;
pub const GFX2_FMT_RGBA32F: u32 = 0x48;
pub const GFX2_FMT_R32F: u32 = 0x49;
pub const GFX2_FMT_GR16: u32 = 0x4a;
pub const GFX2_USE_TARGET: u32 = 0x20;
pub const GFX2_USE_BUFFER: u32 = 0x40;
pub const GFX2_LAYOUT_RAW: u32 = 1;
pub const GFX2_LIST_MAX: u32 = 65536;
pub const GFX2_LIST_SURFACES: u32 = 128;
pub const GFX2_CMP_NEVER: u32 = 0;
pub const GFX2_CMP_LESS: u32 = 1;
pub const GFX2_CMP_EQUAL: u32 = 2;
pub const GFX2_CMP_LEQUAL: u32 = 3;
pub const GFX2_CMP_GREATER: u32 = 4;
pub const GFX2_CMP_NOTEQUAL: u32 = 5;
pub const GFX2_CMP_GEQUAL: u32 = 6;
pub const GFX2_CMP_ALWAYS: u32 = 7;
pub const GFX2_STENCIL_KEEP: u32 = 0;
pub const GFX2_BLEND_ZERO: u32 = 0;
pub const GFX2_EQ_ADD: u32 = 0;
pub const GFX2_PRIM_POINTS: u32 = 1;
pub const GFX2_PRIM_LINES: u32 = 2;
pub const GFX2_PRIM_LINE_STRIP: u32 = 4;
pub const GFX2_PRIM_TRIANGLES: u32 = 5;
pub const GFX2_PRIM_TRISTRIP: u32 = 6;
pub const GFX2_PRIM_TRIFAN: u32 = 7;
pub const GFX2_WRAP_REPEAT: u32 = 0;
pub const GFX2_ENV_MODULATE: u32 = 0;
pub const GFX2_RS_FLAT: u32 = 0x1;
pub const GFX2_RS_FRONT_CCW: u32 = 0x2;
pub const GFX2_RS_SCISSOR: u32 = 0x4;
pub const GFX2_RS_FOG: u32 = 0x8;
pub const GFX2_RS_SPECULAR: u32 = 0x10;
pub const GFX2_RS_STIPPLE: u32 = 0x20;
pub const GFX2_RS_OFFSET_FILL: u32 = 0x40;
pub const GFX2_RS_OFFSET_LINE: u32 = 0x80;
pub const GFX2_RS_OFFSET_POINT: u32 = 0x100;
pub const GFX2_RS_LINE_SMOOTH: u32 = 0x200;
pub const GFX2_RS_POLY_SMOOTH: u32 = 0x400;
pub const GFX2_RS_TWO_SIDE: u32 = 0x800;
pub const GFX2_RS_DEPTH_CLAMP: u32 = 0x1000;
pub const GFX2_RS_MULTISAMPLE: u32 = 0x2000;
pub const GFX2_RS_ALPHA_COVERAGE: u32 = 0x4000;
pub const GFX2_RS_ALPHA_ONE: u32 = 0x8000;
pub const GFX2_ATTR_BGRA8: u32 = 0;
pub const GFX2_ATTR_S16N: u32 = 1;
pub const GFX2_ATTR_F32: u32 = 2;
pub const GFX2_TX_UNNORMALIZED: u32 = 1;
pub const GFX2_TX_KEY: u32 = 2;
pub const GFX2_TX_SRGB: u32 = 4;
pub const GFX2_TX_COMPARE: u32 = 8;
pub const GFX2_CLEAR_DEPTH: u32 = 1;
pub const GFX2_DS_TEST: u32 = 1;
pub const GFX2_BL_ALPHA_TEST: u32 = 1;
pub const GFX2_Q_BEGIN: u32 = 0;
pub const fn gfx2_3d_cap(usage: u32, fmt: u32) -> u32 {
    0x20000 | usage << 8 | fmt
}

#[repr(C)]
pub struct GFX2_SurfaceSpec {
    pub w: u16,
    pub h: u16,
    pub d: u16,
    pub fmt: u8,
    pub pool: u8,
    pub usage: u8,
    pub shape: u8,
    pub levels: u8,
    pub samples: u8,
    pub tiling: u8,
    pub zero: [u8; 3],
    pub bytes: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_SurfaceSpec>() == 20);

#[repr(C)]
pub struct GFX2_SurfaceLevel {
    pub off: u32,
    pub pitch: u32,
    pub slice_bytes: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_SurfaceLevel>() == 12);

#[repr(C)]
pub struct GFX2_SurfaceLayout {
    pub bytes: u32,
    pub face_bytes: u32,
    pub levels: u32,
    pub flags: u32,
    pub level: [GFX2_SurfaceLevel; 13],
}
const _: () = assert!(core::mem::size_of::<GFX2_SurfaceLayout>() == 172);

#[repr(C)]
pub struct GFX2_ExtList {
    pub h: GFX2_ExtHeader,
    pub check: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_ExtList>() == 12);

#[repr(C)]
pub struct GFX2_3dRef {
    pub sid: u32,
    pub level: u32,
    pub face: u32,
    pub slice: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dRef>() == 16);

#[repr(C)]
pub struct GFX2_3dDraw {
    pub h: GFX2_ExtHeader,
    pub prim: u32,
    pub first: u32,
    pub count: u32,
    pub index_sid: u32,
    pub index_off: u32,
    pub index_bits: u32,
    pub restart: u32,
    pub restart_index: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dDraw>() == 40);

#[repr(C)]
pub struct GFX2_3dRaster {
    pub h: GFX2_ExtHeader,
    pub flags: u32,
    pub vx: i32,
    pub vy: i32,
    pub vw: u32,
    pub vh: u32,
    pub scale: [GFX2_F32; 4],
    pub translate: [GFX2_F32; 4],
    pub znear: GFX2_F32,
    pub zfar: GFX2_F32,
    pub sx: i32,
    pub sy: i32,
    pub sw: u32,
    pub sh: u32,
    pub cull: u32,
    pub fill_front: u32,
    pub fill_back: u32,
    pub clip_planes: u32,
    pub sample_off: u32,
    pub offset_factor: GFX2_F32,
    pub offset_units: GFX2_F32,
    pub point_size: GFX2_F32,
    pub line_width: u32,
    pub sprite: u32,
    pub fog_color: u32,
    pub stipple: [u32; 32],
}
const _: () = assert!(core::mem::size_of::<GFX2_3dRaster>() == 256);

#[repr(C)]
pub struct GFX2_3dAttr {
    pub slot: u32,
    pub sid: u32,
    pub offset: u32,
    pub stride: u32,
    pub r#type: u32,
    pub count: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dAttr>() == 24);

#[repr(C)]
pub struct GFX2_3dVertex {
    pub h: GFX2_ExtHeader,
    pub n: u32,
    pub inline_words: u32,
    pub a: [GFX2_3dAttr; 1],
}
const _: () = assert!(core::mem::size_of::<GFX2_3dVertex>() == 40);

#[repr(C)]
pub struct GFX2_3dTexture {
    pub h: GFX2_ExtHeader,
    pub unit: u32,
    pub sid: u32,
    pub wrap_s: u32,
    pub wrap_t: u32,
    pub wrap_r: u32,
    pub min: u32,
    pub mag: u32,
    pub mip: u32,
    pub aniso: u32,
    pub border: u32,
    pub cmp: u32,
    pub flags: u32,
    pub key: u32,
    pub env: u32,
    pub env_color: u32,
    pub lod_bias: i32,
    pub lod_min: u32,
    pub lod_max: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dTexture>() == 80);

#[repr(C)]
pub struct GFX2_3dProgram {
    pub h: GFX2_ExtHeader,
    pub stage: u32,
    pub lang: u32,
    pub sid: u32,
    pub offset: u32,
    pub words: u32,
    pub in_mask: u32,
    pub out_mask: u32,
    pub control: u32,
    pub code: [u32; 1],
}
const _: () = assert!(core::mem::size_of::<GFX2_3dProgram>() == 44);

#[repr(C)]
pub struct GFX2_3dConstant {
    pub h: GFX2_ExtHeader,
    pub first: u32,
    pub count: u32,
    pub v: [GFX2_F32; 4],
}
const _: () = assert!(core::mem::size_of::<GFX2_3dConstant>() == 32);

#[repr(C)]
pub struct GFX2_3dTarget {
    pub h: GFX2_ExtHeader,
    pub op: u32,
    pub ncolor: u32,
    pub color: [GFX2_3dRef; 4],
    pub depth: GFX2_3dRef,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dTarget>() == 96);

#[repr(C)]
pub struct GFX2_3dCopy {
    pub h: GFX2_ExtHeader,
    pub op: u32,
    pub filter: u32,
    pub src: GFX2_3dRef,
    pub dst: GFX2_3dRef,
    pub sx: i32,
    pub sy: i32,
    pub sw: u32,
    pub sh: u32,
    pub dx: i32,
    pub dy: i32,
    pub dw: u32,
    pub dh: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dCopy>() == 80);

#[repr(C)]
pub struct GFX2_3dClear {
    pub h: GFX2_ExtHeader,
    pub mask: u32,
    pub color: u32,
    pub depth: u32,
    pub stencil: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dClear>() == 24);

#[repr(C)]
pub struct GFX2_3dStencil {
    pub func: u32,
    pub r#ref: u32,
    pub mask: u32,
    pub wmask: u32,
    pub fail: u32,
    pub zfail: u32,
    pub zpass: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dStencil>() == 28);

#[repr(C)]
pub struct GFX2_3dDepthStencil {
    pub h: GFX2_ExtHeader,
    pub flags: u32,
    pub zfunc: u32,
    pub front: GFX2_3dStencil,
    pub back: GFX2_3dStencil,
    pub bounds_min: GFX2_F32,
    pub bounds_max: GFX2_F32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dDepthStencil>() == 80);

#[repr(C)]
pub struct GFX2_3dBlend {
    pub h: GFX2_ExtHeader,
    pub flags: u32,
    pub afunc: u32,
    pub aref: u32,
    pub src_rgb: u32,
    pub dst_rgb: u32,
    pub src_a: u32,
    pub dst_a: u32,
    pub eq_rgb: u32,
    pub eq_a: u32,
    pub color: u32,
    pub logic: u32,
    pub mask_off: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dBlend>() == 56);

#[repr(C)]
pub struct GFX2_3dQuery {
    pub h: GFX2_ExtHeader,
    pub op: u32,
    pub id: u32,
    pub wait: u32,
    pub out: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dQuery>() == 24);

#[repr(C)]
pub struct GFX2_3dResult {
    pub ready: u32,
    pub lo: u32,
    pub hi: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_3dResult>() == 12);

#[repr(C)]
pub struct GFX2_Prop {
    pub h: GFX2_ExtHeader,
    pub head: u32,
    pub item: u32,
    pub set: u32,
    pub value: u32,
    pub out: u32,
}
const _: () = assert!(core::mem::size_of::<GFX2_Prop>() == 28);
