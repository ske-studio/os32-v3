//! GX の本人面にローカル座標で描画する。
use crate::clip::{self, Target};
use crate::ffi;
use crate::textcore;
use crate::gstate::st;
use os32api::gfx2::*;
use os32api::gui::proto::{
    GUI_STYLE_DITHER50, GUI_STYLE_DOTTED, GUI_STYLE_TRANSPARENT_BG, GUI_STYLE_XOR,
};
use os32api::gui::types::{Rect, ScreenInfo, Style, SurfaceId};
use crate::font::AppEngine;
use os32_font::engine::{Cell as FontCell, Glyph, Resolved};
use os32_font::raster::PixelSize;

const CELL_H: i32 = os32_font::limits::CELL_H_PX as i32; /* セル高 (scale1、font crate の正典) */
const ANK_W: i32 = 8; /* 半角セル幅 */
const KANJI_W: i32 = 16; /* 全角セル幅 */

fn gx_rect(r: Rect) -> GXRect {
    GXRect { x: r.x.into(), y: r.y.into(), w: r.w.into(), h: r.h.into() }
}

fn index(value: u8) -> GXColor {
    GXColor { kind: GX_COLOR_INDEX, value: value.into() }
}

pub(crate) struct Painter {
    dst: *mut GXSurface,
    clip: Rect,
    offscreen: bool,
}

impl Painter {
    pub(crate) fn from_target(t: &Target) -> Painter {
        Painter { dst: st().surfaces[t.idx].surf, clip: t.clip, offscreen: t.offscreen }
    }

    fn in_clip(&self, x: i32, y: i32) -> bool {
        self.clip.contains(x, y)
    }

    pub(crate) fn put(&self, x: i32, y: i32, color: u8) {
        if self.in_clip(x, y) {
            let r = GXRect { x, y, w: 1, h: 1 };
            // bitmap の透過鍵だけはパレット外でも生の番号を書き込む。
            if self.offscreen && color == 255 {
                unsafe { gfx2_draw_put(self.dst, r, (&color as *const u8).cast(), 1) };
            } else {
                unsafe { gfx2_draw_fill(self.dst, r, index(color)) };
            }
        }
    }

    fn fill_solid(&self, rc: Rect, color: u8) {
        if self.offscreen && color == 255 {
            static KEY_ROW: [u8; 1024] = [255; 1024];
            for y in i32::from(rc.y)..rc.bottom() {
                let mut x = i32::from(rc.x);
                while x < rc.right() {
                    let w = (rc.right() - x).min(KEY_ROW.len() as i32);
                    let row = GXRect { x, y, w, h: 1 };
                    unsafe { gfx2_draw_put(self.dst, row, KEY_ROW.as_ptr().cast(), w as u32) };
                    x += w;
                }
            }
        } else {
            unsafe { gfx2_draw_fill(self.dst, gx_rect(rc), index(color)) };
        }
    }

    fn xor_rect(&self, rc: Rect, color: u8) {
        let mut op: GFX2_Op = unsafe { core::mem::zeroed() };
        op.op = 1; // GFX2_OP_FILL
        op.rop = 0x5a; // pattern XOR destination
        if unsafe { ffi::gx_pack(self.dst, index(color), &mut op.fg.v) } < 0 {
            return;
        }
        op.dx = rc.x;
        op.dy = rc.y;
        op.dw = rc.w as u16;
        op.dh = rc.h as u16;
        let cmd = ffi::MaskedRop {
            header: GFX2_ExtHeader { code: GFX2_EXT_MASKED_ROP,
                bytes: core::mem::size_of::<ffi::MaskedRop>() as u32 },
            op, planemask: u32::MAX,
        };
        unsafe { ffi::gfx2_draw_extended(st().gx, self.dst, core::ptr::null_mut(),
                                        core::ptr::null_mut(), &cmd.header) };
    }

    /// この矩形はクリップに全く掛からないか (セル単位の早期打ち切り用)。
    #[inline]
    pub(crate) fn cell_hidden(&self, lx: i32, ly: i32, w: i32, h: i32) -> bool {
        Rect::new(lx as i16, ly as i16, w as i16, h as i16)
            .intersect(&self.clip)
            .is_empty()
    }
}

fn clip_rect(t: &Target, r: Rect) -> Rect {
    r.intersect(&t.clip)
}

/* ================================================================ */
/*  塗り / 枠                                                        */
/* ================================================================ */

/// 矩形塗り (契約 G2)。`style.bg` を使う。
/// フラグ: `TRANSPARENT_BG` = 何もしない / `DITHER50` = 市松 (fg,bg) / `XOR` = 画素反転。
pub fn fill_rect(surface: SurfaceId, rect: Rect, style: Style) {
    let t = match clip::resolve_target(surface) {
        Some(t) => t,
        None => return,
    };
    let rc = clip_rect(&t, rect);
    if rc.is_empty() {
        return;
    }
    let p = Painter::from_target(&t);

    if style.has(GUI_STYLE_TRANSPARENT_BG) {
        return;
    }
    if style.has(GUI_STYLE_XOR) {
        p.xor_rect(rc, style.fg);
        return;
    }
    if style.has(GUI_STYLE_DITHER50) {
        let mut ly = rc.y as i32;
        let y1 = rc.bottom();
        while ly < y1 {
            let mut lx = rc.x as i32;
            let x1 = rc.right();
            while lx < x1 {
                let c = if (lx + ly) & 1 == 0 { style.fg } else { style.bg };
                p.put(lx, ly, c);
                lx += 1;
            }
            ly += 1;
        }
        return;
    }
    p.fill_solid(rc, style.bg);
}

/// 1px 枠 (契約 G2)。`style.fg`。`DOTTED` = 点線、`XOR` = 反転。
pub fn draw_rect(surface: SurfaceId, rect: Rect, style: Style) {
    if rect.is_empty() {
        return;
    }
    let x = rect.x as i32;
    let y = rect.y as i32;
    let w = rect.w as i32;
    let h = rect.h as i32;
    hline(surface, x, y, w, style);
    if h > 1 {
        hline(surface, x, y + h - 1, w, style);
    }
    if h > 2 {
        let inner_h = h - 2;
        vline(surface, x, y + 1, inner_h, style);
        if w > 1 {
            vline(surface, x + w - 1, y + 1, inner_h, style);
        }
    }
}

/* ================================================================ */
/*  線                                                              */
/* ================================================================ */

/// 水平線 (契約 G2)。`style.fg`。長さ `w`。`DOTTED` / `XOR` 対応。
pub fn hline(surface: SurfaceId, x: i32, y: i32, w: i32, style: Style) {
    if w <= 0 {
        return;
    }
    let t = match clip::resolve_target(surface) {
        Some(t) => t,
        None => return,
    };
    let rc = clip_rect(&t, Rect::new(x as i16, y as i16, w as i16, 1));
    if rc.is_empty() {
        return;
    }
    let p = Painter::from_target(&t);
    let plain = !style.has(GUI_STYLE_DOTTED) && !style.has(GUI_STYLE_XOR);
    if plain {
        p.fill_solid(rc, style.fg);
        return;
    }
    if style.has(GUI_STYLE_XOR) && !style.has(GUI_STYLE_DOTTED) {
        p.xor_rect(rc, style.fg);
        return;
    }
    let mut lx = rc.x as i32;
    let x1 = rc.right();
    let ly = rc.y as i32;
    while lx < x1 {
        span_pixel(&p, lx, ly, lx, &style);
        lx += 1;
    }
}

/// 垂直線 (契約 G2)。`style.fg`。長さ `h`。`DOTTED` / `XOR` 対応。
pub fn vline(surface: SurfaceId, x: i32, y: i32, h: i32, style: Style) {
    if h <= 0 {
        return;
    }
    let t = match clip::resolve_target(surface) {
        Some(t) => t,
        None => return,
    };
    let rc = clip_rect(&t, Rect::new(x as i16, y as i16, 1, h as i16));
    if rc.is_empty() {
        return;
    }
    let p = Painter::from_target(&t);
    let plain = !style.has(GUI_STYLE_DOTTED) && !style.has(GUI_STYLE_XOR);
    if plain {
        p.fill_solid(rc, style.fg);
        return;
    }
    if style.has(GUI_STYLE_XOR) && !style.has(GUI_STYLE_DOTTED) {
        p.xor_rect(rc, style.fg);
        return;
    }
    let lx = rc.x as i32;
    let mut ly = rc.y as i32;
    let y1 = rc.bottom();
    while ly < y1 {
        span_pixel(&p, lx, ly, ly, &style);
        ly += 1;
    }
}

/// 点線/XOR を考慮した 1 画素 (parity は座標和で決める)。
#[inline]
fn span_pixel(p: &Painter, lx: i32, ly: i32, parity_src: i32, style: &Style) {
    if style.has(GUI_STYLE_DOTTED) && (parity_src & 1) != 0 {
        return; /* 点線: 1 個おき */
    }
    if style.has(GUI_STYLE_XOR) {
        if p.in_clip(lx, ly) {
            p.xor_rect(Rect::new(lx as i16, ly as i16, 1, 1), style.fg);
        }
    } else {
        p.put(lx, ly, style.fg);
    }
}

/// 任意直線 (契約 G2)。`style.fg`。Bresenham を 1 画素ごとにクリップ判定して描く
/// (クリップ外へ 1 画素も出さない)。`DOTTED` / `XOR` 対応。
pub fn line(surface: SurfaceId, x0: i32, y0: i32, x1: i32, y1: i32, style: Style) {
    let t = match clip::resolve_target(surface) {
        Some(t) => t,
        None => return,
    };
    if t.clip.is_empty() {
        return;
    }
    let p = Painter::from_target(&t);
    if !style.has(GUI_STYLE_DOTTED) && (y0 == y1 || x0 == x1) {
        let left = x0.min(x1).max(t.clip.x as i32);
        let right = x0.max(x1).min(t.clip.right() - 1);
        let top = y0.min(y1).max(t.clip.y as i32);
        let bottom = y0.max(y1).min(t.clip.bottom() - 1);
        if left <= right && top <= bottom {
            let rc = Rect::new(left as i16, top as i16,
                               (right - left + 1) as i16, (bottom - top + 1) as i16);
            if style.has(GUI_STYLE_XOR) { p.xor_rect(rc, style.fg); }
            else { p.fill_solid(rc, style.fg); }
        }
        return;
    }
    if style.has(GUI_STYLE_XOR) {
        let (mut x, mut y) = (x0, y0);
        let dx = (x1 - x0).abs();
        let dy = -(y1 - y0).abs();
        let sx = if x < x1 { 1 } else { -1 };
        let sy = if y < y1 { 1 } else { -1 };
        let horizontal = dx >= -dy;
        let mut err = dx + dy;
        let mut step = 0;
        let mut run: Option<(i32, i32, i32, i32)> = None;
        loop {
            let visible = p.in_clip(x, y) && (!style.has(GUI_STYLE_DOTTED) || step & 1 == 0);
            if visible {
                match run {
                    Some((ax, ay, bx, by)) if (horizontal && y == by && (x - bx).abs() == 1)
                        || (!horizontal && x == bx && (y - by).abs() == 1) => run = Some((ax, ay, x, y)),
                    _ => {
                        if let Some((ax, ay, bx, by)) = run {
                            p.xor_rect(Rect::new(ax.min(bx) as i16, ay.min(by) as i16,
                                ((ax - bx).abs() + 1) as i16, ((ay - by).abs() + 1) as i16), style.fg);
                        }
                        run = Some((x, y, x, y));
                    }
                }
            } else if let Some((ax, ay, bx, by)) = run.take() {
                p.xor_rect(Rect::new(ax.min(bx) as i16, ay.min(by) as i16,
                    ((ax - bx).abs() + 1) as i16, ((ay - by).abs() + 1) as i16), style.fg);
            }
            if x == x1 && y == y1 { break; }
            let e2 = 2 * err;
            if e2 >= dy { err += dy; x += sx; }
            if e2 <= dx { err += dx; y += sy; }
            step += 1;
        }
        if let Some((ax, ay, bx, by)) = run {
            p.xor_rect(Rect::new(ax.min(bx) as i16, ay.min(by) as i16,
                ((ax - bx).abs() + 1) as i16, ((ay - by).abs() + 1) as i16), style.fg);
        }
        return;
    }
    let mut x = x0 as i32;
    let mut y = y0 as i32;
    let xe = x1 as i32;
    let ye = y1 as i32;
    let dx = (xe - x).abs();
    let dy = -(ye - y).abs();
    let sx = if x < xe { 1 } else { -1 };
    let sy = if y < ye { 1 } else { -1 };
    let mut err = dx + dy;
    let mut step: i32 = 0;
    loop {
        span_pixel(&p, x, y, step, &style);
        if x == xe && y == ye {
            break;
        }
        let e2 = 2 * err;
        if e2 >= dy {
            err += dy;
            x += sx;
        }
        if e2 <= dx {
            err += dx;
            y += sy;
        }
        step += 1;
    }
}

/* ================================================================ */
/*  ビットマップ転送 (契約 G2、カラーキー = 色 255)                  */
/* ================================================================ */

/// `bitmap` (オフスクリーンサーフェス) の `src_rect` を `(dx,dy)` へ転送する。
/// カラーキー 255 は転送しない。dst は画面サーフェスのみ (v1)。
pub fn blit(surface: SurfaceId, dx: i32, dy: i32, bitmap: SurfaceId, src_rect: Rect) {
    let t = match clip::resolve_target(surface) {
        Some(t) => t,
        None => return,
    };
    if t.offscreen {
        debug_assert!(false, "blit destination must be a screen surface in v1");
        return;
    }
    let s = st();
    let bidx = match s.resolve(bitmap) {
        Some(i) => i,
        None => return,
    };
    if s.surfaces[bidx].is_window { return; }
    let src = s.surfaces[bidx].surf;
    // 元の境界で切り落とした左上の分だけ、宛先も動かす。
    let sw = s.surfaces[bidx].w as i32;
    let sh = s.surfaces[bidx].h as i32;
    let srx = src_rect.x as i32;
    let sry = src_rect.y as i32;
    let sx0 = if srx < 0 { 0 } else { srx };
    let sy0 = if sry < 0 { 0 } else { sry };
    let sx1 = core::cmp::min(srx + src_rect.w as i32, sw);
    let sy1 = core::cmp::min(sry + src_rect.h as i32, sh);
    if sx1 <= sx0 || sy1 <= sy0 {
        return;
    }
    let cdx = dx + (sx0 - srx);
    let cdy = dy + (sy0 - sry);
    let cw = sx1 - sx0;
    let ch = sy1 - sy0;

    /* dst 矩形をクリップ。src 原点をクリップのぶんだけずらす。 */
    let dst_full = Rect::new(cdx as i16, cdy as i16, cw as i16, ch as i16);
    let dst = clip_rect(&t, dst_full);
    if dst.is_empty() {
        return;
    }
    let off_x = dst.x as i32 - cdx;
    let off_y = dst.y as i32 - cdy;
    let sr = GXRect {
        x: sx0 + off_x,
        y: sy0 + off_y,
        w: dst.w as i32,
        h: dst.h as i32,
    };
    unsafe {
        gfx2_draw_copy(s.surfaces[t.idx].surf, gx_rect(dst), src, sr, &index(255));
    }
}

/* ================================================================ */
/*  文字 (UTF-8 → 字形 engine の 1bpp mask、欠字・失敗は KCG)       */
/* ================================================================ */
//
// T7b-b4 S5 (設計 t7bb34 §2-2・§3-1): 全字を同じ mask 経路で描く。
// - 幅は `decode_glyph` (= `textcore::cols_at`): ASCII = 8px、Latin-1・Latin 拡張
//   (U+00A0..=U+024F) = 8px (T7b-b5、PM 決定)、他の多バイト = 16px、不正バイトは 8px。
// - 経路: ASCII 0x20..=0x7E のうち **0x5C (¥) 以外**は TTF (`Cell::Half`)、Latin-1・
//   Latin 拡張は TTF (`Cell::Half` — Inconsolata だけ、東雲の全角の字形は使わない)、
//   他の多バイトは TTF (`Cell::Full`)。0x5C・U+00A5・制御字・不正バイトは ROM の ANK
//   (`kcg_read_ank(byte)`、U+00A5 も 8px の cell)。engine が使えない・欠字・raster 失敗は
//   KCG (ASCII は `kcg_read_ank(byte)`、多バイトは `unicode_to_ank` → `kcg_read_ank`、
//   0 なら `unicode_to_jis` (0 なら 0x2222) → `kcg_read_kanji`。半角の Latin はその
//   16×16 を横 1/2 に詰めて 8px の cell に入れる)。
// - TTF の字は `cell.y + ascent - top` から (face ごとの baseline)、KCG は cell の
//   先頭行から。**cell 矩形 (8|16 × 16) の外の画素は描かない**、その上で Painter の
//   clip で画素単位に切る (全角もオフスクリーンも同じ)。
// - engine は text() 1 回につき `begin` (face ごとの検証 1 回) 〜 `end`。cache に無い字
//   だけ raster する (整数だけ)。bitmap の借用は 1 字の間 (`release`)。

/// ROM の ¥ (ANK 0x5C)。Inconsolata の `\` は描かない (設計 P3-4)。
const ANK_YEN: u8 = 0x5C;
/// U+00A5 YEN SIGN。ROM の ¥ (ANK 0x5C) で描く。
const CP_YEN: u32 = 0xA5;
/// JIS に無い字の代わり (□、gfx_kcg.c と同じ)。
const JIS_FALLBACK: u16 = 0x2222;

/// 1 cell の 1bpp (行ごと u16、MSB = cell の左端、半角は上位 8 bit だけ)。
pub(crate) type CellRows = [u16; CELL_H as usize];

/// 1 コードポイントを取り出す。戻り: (バイト長, ASCII か, セル幅px)。末尾で不完全なら len=0。
fn decode_glyph(bytes: &[u8]) -> (usize, bool, i32) {
    if bytes.is_empty() {
        return (0, true, 0);
    }
    let n = textcore::seq_len(bytes[0]);
    if n == 1 {
        return (1, true, ANK_W); /* ASCII、継続/不正バイト: 1 個スキップ、半角扱い */
    }
    if bytes.len() < n {
        return (0, false, 0);
    }
    /* 幅の規則は textcore の 1 本 (edit_gui の桁・折り返しと同じ実体)。 */
    (n, false, textcore::cols_at(bytes) as i32 * ANK_W)
}

/// 多バイト列 (`decode_glyph` が長さ 2..=4 と判定したもの) のコードポイント。
fn decode_cp(seq: &[u8]) -> u32 {
    textcore::decode_cp(seq)
}

/// 1 字の行き先。
#[derive(Clone, Copy, PartialEq, Eq)]
enum Route {
    /// ROM の ANK (0x5C・U+00A5・制御字・不正バイト)。
    Ank(u8),
    /// 字形 engine。KCG に落ちたら `ank` (ASCII) か `cp` の KCG。
    Ttf { cp: u32, cell: FontCell, ank: u8 },
}

fn route(seq: &[u8], is_ank: bool) -> Route {
    let b = seq[0];
    if is_ank {
        if (0x20..=0x7E).contains(&b) && b != ANK_YEN {
            return Route::Ttf { cp: u32::from(b), cell: FontCell::Half, ank: b };
        }
        return Route::Ank(b);
    }
    let cp = decode_cp(seq);
    if cp == CP_YEN {
        /* P3-4: U+00A5 も ROM の ¥。東雲16 は JIS X 0201 の名残で U+00A5 に `\` の
         * 字形を持つ (U+005C が ¥ の形) ので TTF に回さない。gshell は
         * unicode_to_ank → 0x5C で同じ ROM ¥ になる。cell 幅は 8px (T7b-b5)。 */
        return Route::Ank(ANK_YEN);
    }
    /* T7b-b5: Latin-1・Latin 拡張は半角 (Inconsolata)。幅は decode_glyph が同じ規則で 8px。 */
    let cell = if textcore::cp_is_half(cp) { FontCell::Half } else { FontCell::Full };
    Route::Ttf { cp, cell, ank: 0 }
}

/// ROM の ANK 8×16 (cell の先頭行から)。
fn kcg_ank(ank: u8) -> CellRows {
    let mut pat = [0u8; CELL_H as usize];
    unsafe { (os32api::api().kcg_read_ank)(ank, pat.as_mut_ptr()) };
    let mut rows: CellRows = [0; CELL_H as usize];
    for (r, b) in pat.iter().enumerate() {
        rows[r] = u16::from(*b) << 8;
    }
    rows
}

/// ROM の多バイト字: ANK に写る字 (半角カナ・全角英数・U+00A5) は ANK 8×16、
/// それ以外は漢字 16×16 (JIS に無ければ □)。gfx_kcg.c の kcg_draw_utf8 と同じ。
fn kcg_cp(cp: u32) -> CellRows {
    let ank = unsafe { ffi::unicode_to_ank(cp) };
    if ank != 0 {
        return kcg_ank(ank);
    }
    let mut jis = unsafe { (os32api::api().unicode_to_jis)(cp) };
    if jis == 0 {
        jis = JIS_FALLBACK;
    }
    let mut pat = [0u8; CELL_H as usize * 2];
    unsafe { (os32api::api().kcg_read_kanji)(jis, pat.as_mut_ptr()) };
    let mut rows: CellRows = [0; CELL_H as usize];
    for (r, row) in rows.iter_mut().enumerate() {
        *row = (u16::from(pat[2 * r]) << 8) | u16::from(pat[2 * r + 1]);
    }
    rows
}

/// 16×16 を横 1/2 の 8×16 に詰める (隣り合う 2 列の OR)。半角の Latin が TTF で
/// 描けないとき (欠字・KCG だけの設定) の ROM の字 (T7b-b5、gshell の text.rs と同じ)。
pub(crate) fn squeeze_half(full: &CellRows) -> CellRows {
    let mut rows: CellRows = [0; CELL_H as usize];
    for (r, out) in rows.iter_mut().enumerate() {
        let v = full[r];
        let mut c = 0;
        while c < 8 {
            if v & (0xC000 >> (2 * c)) != 0 {
                *out |= 0x8000 >> c;
            }
            c += 1;
        }
    }
    rows
}

/// engine の bitmap を cell (幅 `w`、16 行) に置く: 左上は (`left`, `ascent - top`)、
/// cell の外へ出る行・列は捨てる (G2 の cell 契約)。
pub(crate) fn cell_from_glyph(g: &Glyph, bits: &[u8], w: i32) -> CellRows {
    let mut rows: CellRows = [0; CELL_H as usize];
    let e = &g.entry;
    let pitch = usize::from(e.pitch);
    if pitch == 0 || pitch > 4 {
        return rows;
    }
    let oy = i32::from(g.ascent) - i32::from(e.top);
    let ox = i32::from(e.left);
    let wmask: u16 = if w >= KANJI_W { 0xFFFF } else { 0xFF00 };
    let mut r = 0usize;
    while r < usize::from(e.height) {
        let dy = oy + r as i32;
        if dy >= 0 && dy < CELL_H {
            let mut v: u32 = 0;
            let mut k = 0;
            while k < pitch {
                let b = bits.get(r * pitch + k).copied().unwrap_or(0);
                v |= u32::from(b) << (24 - 8 * k as u32);
                k += 1;
            }
            let shifted = if ox >= 32 || ox <= -32 {
                0
            } else if ox >= 0 {
                v >> ox
            } else {
                v << (-ox)
            };
            rows[dy as usize] = ((shifted >> 16) as u16) & wmask;
        }
        r += 1;
    }
    rows
}

/// TTF の 1 字を cell の mask に。描けなければ None (呼び手が KCG)。
/// cache に無い字だけ raster する (整数だけ、F6 で fp_scope を撤去)。
fn engine_cell(e: &mut AppEngine, cp: u32, cell: FontCell, w: i32) -> Option<CellRows> {
    let mut g = Glyph::default();
    let mut r = e.peek(cp, PixelSize::Px16, &mut g);
    if r == Resolved::Miss {
        r = e.resolve(cp, cell, PixelSize::Px16, &mut g);
    }
    match r {
        Resolved::Bitmap => {
            let rows = cell_from_glyph(&g, e.bitmap(&g), w);
            e.release();
            Some(rows)
        }
        Resolved::Space => Some([0; CELL_H as usize]),
        Resolved::Kcg | Resolved::Missing | Resolved::Miss => None,
    }
}

const RUN_PITCH: usize = 640 / 8;
type RunBits = [u8; RUN_PITCH * CELL_H as usize];

/// 先頭と末尾は clip に掛かる cell。左で切るのは先頭の 16px 未満。
fn put_run(p: &Painter, x: i32, y: i32, width: usize, bits: &mut RunBits, fg: u8, bg: Option<u8>) {
    let rect = Rect::new(x as i16, y as i16, (width * 8) as i16, CELL_H as i16);
    let rc = rect.intersect(&p.clip);
    let top = (rc.y - rect.y) as usize;
    let left = (rc.x - rect.x) as usize;
    let shift = left % 8;
    /* gfx2 は pitch が実幅より広いと 1 行 1 命令に割る。
     * 出力位置は常に読取位置以下なので、先頭から同じ配列に詰められる。 */
    let pitch = (rc.w as usize).div_ceil(8);
    for i in 0..rc.h as usize {
        let src = (top + i) * RUN_PITCH + left / 8;
        let dst = i * pitch;
        if shift == 0 {
            bits.copy_within(src..src + pitch, dst);
        } else {
            for j in 0..pitch {
                let next = if j * 8 + 8 < rc.w as usize + shift { bits[src + j + 1] } else { 0 };
                bits[dst + j] = (bits[src + j] << shift) | (next >> (8 - shift));
            }
        }
    }
    let bg = bg.map(index);
    unsafe { gfx2_draw_mono(p.dst, gx_rect(rc), bits.as_ptr().cast(), pitch as u32,
                            index(fg), bg.as_ref().map_or(core::ptr::null(), core::ptr::from_ref)) };
}

/// UTF-8 文字列を `(x,y)` から描く (契約 G2)。半角 8px / 全角 16px の cell、字形は
/// 字形 engine (欠字・失敗は KCG)。clip は画素単位、不透過は cell を塗ってから、
/// `TRANSPARENT_BG` は fg の画素だけ。戻り値: 送り幅 px (`measure_text` と同じ)。
pub fn text(surface: SurfaceId, x: i32, y: i32, utf8: &[u8], style: Style) -> i32 {
    let t = match clip::resolve_target(surface) {
        Some(t) => t,
        None => return 0,
    };
    let p = Painter::from_target(&t);
    let bg = if style.has(GUI_STYLE_TRANSPARENT_BG) { None } else { Some(style.bg) };

    /* text() 1 回につき face ごとの検証 1 回 (§2-4)。使えなければ全字 KCG。 */
    let mut eng = crate::font::ensure_open();
    let usable = match eng.as_mut() {
        Some(e) => e.begin(),
        None => false,
    };

    let mut bits = [0; RUN_PITCH * CELL_H as usize];
    let mut width = 0;
    let mut start = x;
    let ly = y;
    let mut penx = x;
    let mut i = 0usize;
    while i < utf8.len() {
        let (len, is_ank, cw) = decode_glyph(&utf8[i..]);
        if len == 0 {
            break; /* 末尾の不完全シーケンス: UTF-8 境界で切る */
        }
        if utf8[i] == 0 {
            break; /* NUL 終端も尊重 */
        }
        /* cell が clip に掛からなければ字を引かない (raster もしない)。 */
        if !p.cell_hidden(penx, ly, cw, CELL_H) {
            let rows = match route(&utf8[i..i + len], is_ank) {
                Route::Ank(b) => kcg_ank(b),
                Route::Ttf { cp, cell, ank } => {
                    let drawn = match eng.as_mut() {
                        Some(e) if usable => engine_cell(e, cp, cell, cw),
                        _ => None,
                    };
                    match drawn {
                        Some(rows) => rows,
                        None if ank != 0 => kcg_ank(ank),
                        None if cw == ANK_W => squeeze_half(&kcg_cp(cp)),
                        None => kcg_cp(cp),
                    }
                }
            };
            let bytes = cw as usize / 8;
            if width + bytes > RUN_PITCH || (width != 0 && penx != start + (width * 8) as i32) {
                put_run(&p, start, ly, width, &mut bits, style.fg, bg);
                width = 0;
            }
            if width == 0 {
                start = penx;
            }
            for (line, row) in bits.chunks_exact_mut(RUN_PITCH).zip(rows) {
                line[width..width + bytes].copy_from_slice(&row.to_be_bytes()[..bytes]);
            }
            width += bytes;
        }
        penx += cw;
        i += len;
    }
    if width != 0 {
        put_run(&p, start, ly, width, &mut bits, style.fg, bg);
    }
    if let Some(e) = eng {
        e.end();
    }
    penx - x
}

/// レイアウト用の寸法 (契約 G2)。半角 8px (ASCII・Latin-1/拡張) / 全角 16px、高さ 16px (scale1)。
pub fn measure_text(utf8: &[u8]) -> (i32, i32) {
    let mut w = 0i32;
    let mut i = 0usize;
    while i < utf8.len() {
        if utf8[i] == 0 {
            break;
        }
        let (len, _ank, cw) = decode_glyph(&utf8[i..]);
        if len == 0 {
            break;
        }
        w += cw;
        i += len;
    }
    (w, CELL_H)
}

/* ================================================================ */
/*  能力とカウンタ (契約 G5 / G7)                                    */
/* ================================================================ */

pub fn screen_info() -> ScreenInfo {
    // 所有 GX のモード変更で借用が失効していないか欄46で確かめる。
    if !st().screen_surf.is_null() {
        return crate::gstate::refresh_screen_info();
    }
    crate::gstate::screen_info_cached()
}

/// このライブラリが基底未設定の窓面描画を拒んだ累計 (テスト観測用)。
pub fn base_violation_count() -> u32 {
    st().base_violations
}

/// Paint で発行された範囲だけを写す。
pub fn surface_copy_sid(surface: SurfaceId, x: i32, y: i32, sid: u32) -> i32 {
    use os32api::gui::proto::OS32_ERR_INVAL;
    let Some(t) = clip::resolve_target(surface) else { return OS32_ERR_INVAL };
    let mut desc: GFX2_SurfaceDesc = unsafe { core::mem::zeroed() };
    let rc = unsafe { (os32api::api().gfx2_surface_desc)(sid, core::ptr::addr_of_mut!(desc).cast()) };
    if rc != 0 { return rc; }
    let mut dst = gx_rect(t.clip);
    let right = (dst.x + dst.w).min(x.saturating_add(desc.w.into()));
    let bottom = (dst.y + dst.h).min(y.saturating_add(desc.h.into()));
    dst.x = dst.x.max(x);
    dst.y = dst.y.max(y);
    if right <= dst.x || bottom <= dst.y { return 0; }
    dst.w = right - dst.x;
    dst.h = bottom - dst.y;
    let src = GXRect { x: dst.x - x, y: dst.y - y, ..dst };
    unsafe { gfx2_draw_copy_sid(st().surfaces[t.idx].surf, dst, sid, src) }
}
