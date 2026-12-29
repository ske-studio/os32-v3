//! GUI wire 3 の窓とクライアント面の対応 (詳細8 §2.6)。
use crate::{damage, ffi::OS32_ERR_BUSY, gx, handler::owned_index, reqs::*, slot, wm};
use crate::wm::GuiState;
use os32api::gui::proto::{OS32_ERR_INVAL, OS32_ERR_STALE};

#[derive(Clone, Copy)]
pub struct Bind {
    pub bound: bool,
    pub wake: bool,
    // M2a-5 の復帰時に照合する。
    pub a: u32,
    pub ag: u32,
}

impl Bind {
    pub const EMPTY: Self = Self { bound: false, wake: false, a: 0, ag: 0 };
}

pub fn op_init_resp(st: &GuiState, slot_no: usize) {
    let x = gx::current();
    slot::write_resp(st, slot_no, GuiRespInit {
        adapter: x.a, adapter_gen: x.ag, fmt: x.fmt,
    });
}

pub fn op_bind_info(st: &mut GuiState, owner: i32, slot_no: usize, _arg: u32) -> i32 {
    let r: GuiReqWindow = unsafe { slot::read_req(st, slot_no) };
    let i = match owned_index(st, owner, r.window) {
        Ok(i) => i,
        Err(e) => return e,
    };
    let x = gx::current();
    let (w, h) = st.windows[i].client_size();
    slot::write_resp(st, slot_no, GuiRespBindInfo {
        a: x.a, ag: x.ag, fmt: x.fmt, w: w as u32, h: h as u32,
        bound: st.windows[i].bind.bound as u32,
    });
    st.windows[i].bind.wake = false;
    0
}

pub fn op_bind(st: &mut GuiState, owner: i32, slot_no: usize, _arg: u32) -> i32 {
    request(st, owner, slot_no, false)
}

pub fn op_resize(st: &mut GuiState, owner: i32, slot_no: usize, _arg: u32) -> i32 {
    request(st, owner, slot_no, true)
}

fn request(st: &mut GuiState, owner: i32, slot_no: usize, resize: bool) -> i32 {
    let r: GuiReqWinBind = unsafe { slot::read_req(st, slot_no) };
    let result = match owned_index(st, owner, r.window) {
        Ok(i) => bind(st, i, slot_no, r, resize),
        Err(e) => e,
    };
    slot::write_resp(st, slot_no, GuiRespResult { result });
    result
}

fn bind(st: &mut GuiState, i: usize, slot_no: usize, r: GuiReqWinBind, resize: bool) -> i32 {
    let win = &st.windows[i];
    if resize && !win.bind.bound { return OS32_ERR_STALE; }
    if !resize && win.bind.bound { return OS32_ERR_BUSY; }
    let changed = win.client_size() != (r.w as i32, r.h as i32);
    let (w, h) = if win.popup() {
        (r.w as i32, r.h as i32)
    } else {
        ((r.w as i32).saturating_add(2 * wm::BORDER_W),
         (r.h as i32).saturating_add(2 * wm::BORDER_W + wm::TITLEBAR_H))
    };
    let reply = win.sent.filter(|(p, pos)| changed && resize
        && crate::ring::consumed(&slot::read_header(st, slot_no), *pos)
        && p.client_size() == (r.w as i32, r.h as i32));
    if changed && reply.is_none() {
        let (mw, mh) = wm::min_size(win);
        if !resize || w < mw || h < mh { return OS32_ERR_INVAL; }
    }
    let rc = unsafe {
        (gx::current().table.bind_window)(r.window, r.a, r.ag, r.sid, r.sg, r.w, r.h)
    };
    if rc != 0 { return rc; }

    st.windows[i].bind = Bind { bound: true, wake: false, a: r.a, ag: r.ag };
    st.windows[i].issued.clear();
    if !resize {
        crate::ring::remove_paint(st, slot_no, r.window);
    }
    if changed {
        crate::ring::remove_window(st, slot_no, r.window);
        if let Some((proposal, _)) = reply {
            st.windows[i].sent = None;
            wm::apply_outer(st, i, proposal);
            return 0;
        }
    }
    if changed {
        return wm::resize_window(st, st.windows[i].owner, r.window, w, h);
    }
    // 同寸法の出し直しは外形・最大化・Configure・リングを保つ。
    damage::set_dirty_full(&mut st.windows[i]);
    0
}

pub fn drop_bind(st: &mut GuiState, i: usize, wake: bool) {
    let win = &mut st.windows[i];
    if win.bind.bound {
        unsafe { (gx::current().table.unbind_window)(win.id(i)); }
        win.bind.bound = false;
    }
    win.bind.wake = wake;
}

// restore_screen からの呼び出しは M2b-1。
#[allow(dead_code)]
pub fn after_restore(st: &mut GuiState) {
    let (a, ag, card) = {
        let x = gx::current();
        (x.a, x.ag, x.card)
    };
    for i in 0..st.windows.len() {
        let b = st.windows[i].bind;
        if !b.bound { continue; }
        st.windows[i].issued.clear();
        damage::set_dirty_full(&mut st.windows[i]);
        if let Some(slot) = st.slot_of_owner(st.windows[i].owner) {
            crate::ring::remove_paint(st, slot, st.windows[i].id(i));
        }
        if card || b.a != a || b.ag != ag {
            drop_bind(st, i, true);
        }
    }
}

pub fn wake_pending(st: &GuiState, owner: i32) -> bool {
    st.windows.iter().any(|w| w.owner == owner && w.bind.wake)
}
