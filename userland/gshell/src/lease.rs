//! 詳細8 §2.6。要求は窓別、貸す前の元色は窓の破棄後も交換成功まで保持する。
use crate::{fullscreen, gx, ring, wm::{GuiState, Rect}};
use os32api::gui::proto::{GuiRgb, GUI_EV_PALETTE, OS32_ERR_INVAL, OS32_ERR_NOSPC, OS32_ERR_NOSYS};

#[derive(Clone, Copy)]
pub struct LeaseRec {
    win: u32, // 0 は空き
    mask: [u32; 8],
    rgb: [u32; 256],
}

impl LeaseRec {
    pub const EMPTY: Self = Self { win: 0, mask: [0; 8], rgb: [0; 256] };
}

pub struct Eff {
    win: u32,
    mask: [u32; 8],
    saved: [u32; 256],
    applied: [u32; 256], // 欄19 の実効色は DAC で丸められるため、成功した要求色を保持する。
}

impl Eff {
    pub const EMPTY: Self = Self { win: 0, mask: [0; 8], saved: [0; 256], applied: [0; 256] };
}

pub fn request(st: &mut GuiState, owner: i32, first: u16, count: u16, rgb: &[GuiRgb; 16]) -> i32 {
    let index = match st.front_index() {
        Some(i) if st.windows[i].owner == owner => i,
        _ => return OS32_ERR_INVAL,
    };
    if count == 0 {
        release_window(st, index);
        return 0;
    }
    let Some(colors) = rgb.get(..count as usize) else { return OS32_ERR_INVAL };
    if colors.iter().any(|c| c.r > 15 || c.g > 15 || c.b > 15) {
        return OS32_ERR_INVAL;
    }
    let x = gx::current();
    if x.colors == 0 { return OS32_ERR_NOSYS; }
    let start = first as u32;
    let end = start + count as u32;
    if end > x.colors || end > 256 { return OS32_ERR_INVAL; }
    if x.lease_count != 0 {
        if start < x.lease_first || end - x.lease_first > x.lease_count {
            return OS32_ERR_INVAL;
        }
    } else if end > 16 || (start..end).any(|i| x.lease_mask & (1 << i) == 0) {
        return OS32_ERR_INVAL;
    }

    let w = &mut st.windows[index];
    let slot = match w.lease {
        Some(i) => i,
        None => {
            let Some(i) = st.leases.iter().position(|r| r.win == 0) else {
                return OS32_ERR_NOSPC;
            };
            w.lease = Some(i);
            st.leases[i].win = w.id(index);
            i
        }
    };
    let rec = &mut st.leases[slot];
    for (i, c) in (start as usize..).zip(colors) {
        let value = ((c.r as u32) << 16 | (c.g as u32) << 8 | c.b as u32) * 17;
        let bit = 1 << (i % 32);
        if rec.mask[i / 32] & bit == 0 || rec.rgb[i] != value {
            rec.mask[i / 32] |= bit;
            rec.rgb[i] = value;
            st.lease_dirty = true;
        }
    }
    0
}

pub fn mono(st: &GuiState) -> bool {
    st.effective.win != 0
}

pub fn reconcile(st: &mut GuiState) -> i32 {
    if fullscreen::active() { return 0; }
    let slot = st.front_index().and_then(|i| st.windows[i].lease);
    let old = &st.effective;
    let win = slot.map_or(0, |i| st.leases[i].win);
    if old.win == win && (win == 0 || !st.lease_dirty) {
        st.lease_dirty = false;
        return 0;
    }

    let rc = gx::flush_draw();
    if rc < 0 { return rc; }
    let x = gx::current();
    let mut rgb = [0; 256];
    let rc = unsafe { (x.table.palette_get)(x.a, 0, x.colors, rgb.as_mut_ptr()) };
    if rc < 0 { return rc; }
    let mut next = Eff { win, ..Eff::EMPTY };
    if let Some(i) = slot { next.mask = st.leases[i].mask; }
    let mut changed = old.win != win || old.mask != next.mask;
    for i in 0..x.colors as usize {
        let bit = 1 << (i % 32);
        let current = rgb[i];
        let original = if old.mask[i / 32] & bit != 0 { old.saved[i] } else { current };
        rgb[i] = original;
        if let Some(j) = slot {
            if next.mask[i / 32] & bit != 0 {
                next.saved[i] = original;
                rgb[i] = st.leases[j].rgb[i];
                next.applied[i] = rgb[i];
                changed |= old.applied[i] != rgb[i];
            }
        }
    }
    if changed {
        let rc = unsafe { (x.table.palette_replace)(x.a, x.colors, rgb.as_ptr()) };
        if rc != 0 { return rc; }
        let prev = old.win;
        st.effective = next;
        if prev != 0 { notify(st, prev, false); }
        if win != 0 { notify(st, win, true); }
        st.dirty_screen(Rect::new(0, 0, st.screen_w, st.screen_h));
    }
    st.lease_dirty = false;
    0
}

/// `Palette{active}` をリース元のアプリへ届ける (契約 G8 / U2)。
fn notify(st: &mut GuiState, win_id: u32, active: bool) {
    let index = match st.win_by_id(win_id) {
        Some(i) => i,
        None => return,
    };
    let owner = st.windows[index].owner;
    if let Some(slot) = st.slot_of_owner(owner) {
        let ev = ring::ev_simple(GUI_EV_PALETTE, active as u8, win_id);
        ring::append(st, slot, &ev);
    }
}

pub fn release_window(st: &mut GuiState, index: usize) {
    if let Some(i) = st.windows[index].lease.take() {
        st.leases[i] = LeaseRec::EMPTY;
        st.lease_dirty = true;
    }
}

pub fn close(st: &mut GuiState) {
    for i in 0..st.windows.len() { release_window(st, i); }
    reconcile(st);
    gx::close();
    st.effective = Eff::EMPTY;
    st.lease_dirty = false;
}
