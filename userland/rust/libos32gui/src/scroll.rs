//! 窓の本人面を移動してから WM に知らせる。
use crate::client::{self, GuiErr, GuiResult};
use os32api::gfx2::{gfx2_draw_copy, GXRect};
use os32api::gui::proto::{GuiRect16, GuiReqScroll, GUI_OP_SCROLL};
use os32api::gui::types::Rect;

pub fn scroll(window: u32, rect: Rect, dx: i16, dy: i16) -> GuiResult<()> {
    let (_, ent) = crate::window::bound_surface(window)?;
    // 先行 COMMIT でスクロール範囲外の未描画 PAINT まで消費しない。
    let paint = &crate::uistate::s().paint;
    if paint.items[..paint.len].iter().any(|p| p.window == window) {
        client::invalidate(window, rect)?;
        return Err(GuiErr(os32api::gui::proto::OS32_ERR_AGAIN));
    }
    client::commit(window)?;
    let result = (|| {
        let area = rect.intersect(&ent.bounds());
        let (x, y) = (i32::from(dx), i32::from(dy));
        let w = i32::from(area.w) - x.abs();
        let h = i32::from(area.h) - y.abs();
        if w > 0 && h > 0 {
            let src = GXRect {
                x: i32::from(area.x) - x.min(0),
                y: i32::from(area.y) - y.min(0),
                w,
                h,
            };
            let dst = GXRect {
                x: src.x + x,
                y: src.y + y,
                ..src
            };
            let rc = unsafe { gfx2_draw_copy(ent.surf, dst, ent.surf, src, core::ptr::null()) };
            if rc < 0 {
                return Err(GuiErr(rc));
            }
            // WM がまだ知らない損傷は、対で切った移動先も再描画する。
            let damage = &mut crate::uistate::s().damage;
            let from = Rect::new(src.x as i16, src.y as i16, w as i16, h as i16);
            for i in 0..damage.len {
                let d = damage.items[i];
                if d.window == window {
                    let r = d.rect.intersect(&from);
                    if !r.is_empty() {
                        damage.push(window, Rect::new(r.x + dx, r.y + dy, r.w, r.h));
                    }
                }
            }
        }
        client::flush()?;
        client::write_req(&GuiReqScroll {
            window,
            rect: GuiRect16 {
                x: rect.x,
                y: rect.y,
                w: rect.w,
                h: rect.h,
            },
            dx,
            dy,
        });
        client::call(GUI_OP_SCROLL, 0).map(|_| ())
    })();
    if result.is_err() {
        client::invalidate(window, rect)?;
    }
    result
}
