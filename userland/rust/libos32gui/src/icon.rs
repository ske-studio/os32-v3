//! icon.rs — 16x16 標準アイコン (票 C4、契約 V12-I)。
//!
//! 論理形式は [`GuiIcon16`] (160B) 1 種類だけ。WM (gshell) と libos32gui は
//! **同じ形**を使う。PNG / BMP / ICO の解読は v1.4 以降 (契約 §8)。
//!
//! ```text
//!   pixels[128]  16*16*4bpp row-major。even x = 上位ニブル / odd x = 下位ニブル
//!   mask[32]     16*16*1bpp row-major。bit7 が左端。1 = 不透明 / 0 = 透明
//! ```
//!
//! - 色 index は GUI system 16 色 (`proto::GUI_COLOR_*`)。
//! - `mask = 0` の画素は**書かない** (下地がそのまま見える)。
//! - clipping は必ず守る (基底クリップの外へ 1 画素も出さない)。
//! - 拡大縮小しない。
//! - 9801 planar / PEGC PACKED8 / Cirrus の違いは GX が吸収するので
//!   呼び出し側からは見えない (契約 V12-I)。

use crate::clip;
use os32api::gfx2::{gfx2_draw_fill, GXColor, GXRect, GX_COLOR_INDEX};
use os32api::gui::types::SurfaceId;

pub use os32api::gui::stub::GuiIcon16;

/// アイコンの一辺 (px)。v1.2 は 16 固定。
pub const ICON16_SIZE: i32 = 16;

/// アイコンを `(x, y)` (サーフェスローカル座標) の左上へ描く (契約 V12-I)。
///
/// `mask` が 0 の画素は書かない。クリップ (基底 + push_clip) の外へも書かない。
/// 拡大縮小はしない。窓のクライアント面に描けるのは `Paint` 処理中だけ (契約 G2)。
pub fn draw_icon16(surface: SurfaceId, x: i32, y: i32, icon: &GuiIcon16) {
    let t = match clip::resolve_target(surface) {
        Some(t) => t,
        None => return,
    };
    if t.clip.is_empty() {
        return;
    }
    let dst = crate::gstate::st().surfaces[t.idx].surf;
    let left = i32::from(t.clip.x).saturating_sub(x).max(0);
    let right = t.clip.right().saturating_sub(x).min(ICON16_SIZE);
    for row in i32::from(t.clip.y).saturating_sub(y).max(0)..t.clip.bottom().saturating_sub(y).min(ICON16_SIZE) {
        let pixel = |col: i32| {
            let mask = icon.mask[(row * 2 + col / 8) as usize];
            if mask & (0x80 >> (col & 7)) == 0 { return None; }
            let pair = icon.pixels[(row * 8 + col / 2) as usize];
            Some(if col & 1 == 0 { pair >> 4 } else { pair & 15 })
        };
        let mut col = left;
        while col < right {
            let start = col;
            let color = pixel(col);
            col += 1;
            while col < right && pixel(col) == color { col += 1; }
            if let Some(value) = color {
                let rect = GXRect { x: x + start, y: y + row, w: col - start, h: 1 };
                let color = GXColor { kind: GX_COLOR_INDEX, value: value.into() };
                unsafe { gfx2_draw_fill(dst, rect, color) };
            }
        }
    }
}
