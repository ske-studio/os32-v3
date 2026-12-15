//! WM の矢印は head 0 のカーソル層に置く。
use crate::{gx, wm::{GuiState, Rect}};

pub const CUR_W: i32 = 10;
pub const CUR_H: i32 = 16;
const NPIX: usize = (CUR_W * CUR_H) as usize;

/* 0 = 透明 / 1 = 輪郭 (TEXT) / 2 = 内側 (WINDOW) */
#[rustfmt::skip]
static SHAPE: [u8; NPIX] = [
    1,0,0,0,0,0,0,0,0,0,
    1,1,0,0,0,0,0,0,0,0,
    1,2,1,0,0,0,0,0,0,0,
    1,2,2,1,0,0,0,0,0,0,
    1,2,2,2,1,0,0,0,0,0,
    1,2,2,2,2,1,0,0,0,0,
    1,2,2,2,2,2,1,0,0,0,
    1,2,2,2,2,2,2,1,0,0,
    1,2,2,2,2,2,2,2,1,0,
    1,2,2,2,2,2,1,1,1,1,
    1,2,2,1,2,2,1,0,0,0,
    1,2,1,0,1,2,2,1,0,0,
    1,1,0,0,1,2,2,1,0,0,
    1,0,0,0,0,1,2,2,1,0,
    0,0,0,0,0,1,2,2,1,0,
    0,0,0,0,0,0,1,1,0,0,
];

#[derive(Clone, Copy)]
pub struct Cursor {
    pub shown: bool,
    pub x: i32,
    pub y: i32,
    shape: Option<&'static [u8; NPIX]>,
}

impl Cursor {
    pub const EMPTY: Cursor = Cursor { shown: false, x: 0, y: 0, shape: None };
}

/// 新しい GX には前の画像も表示要求も引き継がれない。
pub fn install(st: &mut GuiState) {
    st.cursor.shape = None;
    st.cursor.shown = false;
    replace(st, &SHAPE);
}

pub fn replace(st: &mut GuiState, shape: &'static [u8; NPIX]) {
    let Some(s) = gx::cursor_create(CUR_W, CUR_H) else { return; };
    let mut pixels = [0u8; NPIX * 4];
    for (pixel, &kind) in pixels.chunks_exact_mut(4).zip(shape) {
        match kind {
            1 => pixel[3] = 255,
            2 => pixel.fill(255),
            _ => {}
        }
    }
    let r = Rect::new(0, 0, CUR_W, CUR_H);
    let rc = unsafe { gx::cursor_image(s, r, &pixels) };
    // image が複製を持つ。交換できなかった時も一時面を返す。
    unsafe { gx::cursor_free(s); }
    if rc == 0 { st.cursor.shape = Some(shape); }
}

pub fn show(st: &mut GuiState) {
    move_to(st, st.mouse_x, st.mouse_y);
}

pub fn hide(st: &mut GuiState) {
    if st.cursor.shown && gx::cursor_show(false) == 0 {
        st.cursor.shown = false;
    }
}

pub fn move_to(st: &mut GuiState, x: i32, y: i32) {
    if crate::fullscreen::active() { return; }
    if st.cursor.shown && st.cursor.x == x && st.cursor.y == y { return; }
    if st.cursor.shape.is_some() && st.excl.cursor_allowed() {
        if gx::cursor_move(x, y) < 0 { return; }
        if !st.cursor.shown { st.cursor.shown = gx::cursor_show(true) == 0; }
    }
    st.cursor.x = x;
    st.cursor.y = y;
}
