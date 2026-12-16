//! GUI_OP_SCROLL: §3-6 の有効画素だけを複写し、残りを Paint に戻す。
use crate::{damage, fep, gx, input, modal, reqs, slot, startmenu, taskbar, visible, wm};
use crate::wm::{GuiState, Rect, RectSet};

fn clip(set: &RectSet, rect: Rect) -> RectSet {
    let mut out = RectSet::EMPTY;
    for r in set.as_slice() { out.push(r.intersect(&rect)); }
    out
}

pub(super) fn request(st: &mut GuiState, owner: i32, slot_no: usize, _arg: u32) -> i32 {
    let req: reqs::GuiReqScroll = unsafe { slot::read_req(st, slot_no) };
    let idx = match super::owned_index(st, owner, req.window) {
        Ok(i) => i,
        Err(e) => return e,
    };
    if !st.windows[idx].bind.bound { return super::OS32_ERR_STALE; }
    let rect = Rect::new(req.rect.x as i32, req.rect.y as i32,
                         req.rect.w as i32, req.rect.h as i32);
    if crate::fullscreen::active() {
        // 本人面は移動済み。露出分と移動先の両方を再描画する。
        damage::add_dirty(&mut st.windows[idx], rect);
        return 0;
    }
    scroll(st, idx, rect, req.dx as i32, req.dy as i32)
}

fn scroll(st: &mut GuiState, idx: usize, rect: Rect, dx: i32, dy: i32) -> i32 {
    let org = st.windows[idx].client_origin();
    let rv = clip(&st.windows[idx].vis, rect);
    if rv.is_empty() { return 0; }
    let mut rc = gx::flush_draw();
    let (mut valid, mut complete) = visible::region_subtract_region(&rv, &st.windows[idx].dirty);
    let (next, all) = visible::region_subtract_region(&valid, &st.windows[idx].issued);
    valid = next;
    complete &= all && rc >= 0 && !st.windows[idx].vis_capped;
    let touched = rect.translate(org.0, org.1);
    let edges = input::live_frame_edges_hit(st, touched);
    for top in [modal::rect(), taskbar::rect(st), startmenu::rect(), fep::rect()]
        .into_iter().chain(edges.into_iter().flatten()) {
        let (next, all) = visible::region_subtract_rect(&valid, top.translate(-org.0, -org.1));
        valid = next;
        complete &= all;
    }
    // 画面外の元画素には保存内容がない。
    valid = clip(&valid, Rect::new(-org.0, -org.1, st.screen_w, st.screen_h));
    let mut cp = RectSet::EMPTY;
    if complete && dx.abs() < rect.w && dy.abs() < rect.h {
        for r in valid.as_slice() {
            let dst = r.translate(dx, dy).intersect(&rect);
            for vis in st.windows[idx].vis.as_slice() {
                complete &= cp.push(dst.intersect(vis));
            }
        }
    }
    if !complete { cp.clear(); }
    let (mut paint, all) = visible::region_subtract_region(&rv, &cp);
    // 容量超過は部分複写を始める前に全域再描画へ落とす。
    if !all { cp.clear(); paint = rv; }
    for &dst in cp.as_slice() {
        // client が既に S を動かしているので、S の読み出しも移動先の座標。
        rc = super::transfer(st, idx, dst, dst.translate(org.0, org.1));
        if rc < 0 { paint = rv; break; }
    }
    for r in paint.as_slice() { damage::add_dirty(&mut st.windows[idx], *r); }
    if edges.is_some() { input::draw_live_outline(st); }
    let mut regions = [Rect::EMPTY; 5];
    regions[0] = touched;
    if let Some(es) = edges {
        regions[1..5].copy_from_slice(&es);
    }
    let overlays = wm::overlays_to_refresh(st, &regions);
    wm::refresh_overlays(st, &overlays);
    wm::flush_present();
    rc
}
