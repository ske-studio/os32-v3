//! Settings の起動ページ。設定ファイルに触るのは top-level の load / save だけ。
use crate::msg::{m, tr0};
use super::*;
use crate::settings::{self, put, put_i32, MSG_MAX};
use os32api::KernelAPI;

extern "C" {
    fn bootcfg_gfx_option(i: u32) -> *const u8;
    fn bootcfg_gfx_note(i: u32) -> *const u8;
    fn bootcfg_gfx_reason() -> *const u8;
    fn bootcfg_read_gfx(api: *const KernelAPI, out: *mut u8, cap: u32) -> i32;
    pub(super) fn bootcfg_save(api: *const KernelAPI, key: *const u8, val: *const u8, only_existing: i32) -> i32;
}

pub const VALUE_CAP: usize = 64;
const UNKNOWN: u8 = 0xff;

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Page { Main, Pick, Confirm }

#[derive(Clone, Copy, PartialEq, Eq)]
enum Outcome { None, Saved, Failed(i32) }

struct State {
    page: Page,
    usable: bool,
    ja: bool,
    count: u8,
    base: u8,
    cursor: u8,
    outcome: Outcome,
}

impl State {
    const NEW: Self = Self {
        page: Page::Main, usable: false, ja: false, count: 0, base: UNKNOWN, cursor: 0,
        outcome: Outcome::None,
    };

    fn writable(&self) -> bool {
        self.usable && self.count > 0
    }

    fn current(&self) -> &'static [u8] {
        if self.base == UNKNOWN { tr0(m::NOT_SET) } else { option(self.base) }
    }
}

// 親の Modal と同じく前景の WM だけが使う。
struct StateCell(core::cell::UnsafeCell<State>);
unsafe impl Sync for StateCell {}
static STATE: StateCell = StateCell(core::cell::UnsafeCell::new(State::NEW));

fn boot_state() -> &'static mut State {
    unsafe { &mut *STATE.0.get() }
}

// platform_bootgfx.h の静的な NUL 終端文字列。注意が無い候補は NULL。
unsafe fn bytes(p: *const u8) -> &'static [u8] {
    if p.is_null() { return b""; }
    core::ffi::CStr::from_ptr(p.cast()).to_bytes()
}

fn option(i: u8) -> &'static [u8] {
    unsafe { bytes(bootcfg_gfx_option(i.into())) }
}

pub fn load() {
    let b = boot_state();
    *b = State::NEW;
    let mut value = [0; VALUE_CAP];
    b.ja = unsafe { (os32api::api().bootcfg_get)(b"LANG\0".as_ptr(), value.as_mut_ptr(), VALUE_CAP as u32) } == 1
        && value.starts_with(b"ja\0");
    let rc = unsafe { bootcfg_read_gfx(os32api::api(), value.as_mut_ptr(), VALUE_CAP as u32) };
    b.usable = rc >= 0;
    let len = value.iter().position(|&c| c == 0).unwrap_or(VALUE_CAP);
    while b.count < 8 {
        let name = option(b.count);
        if name.is_empty() { break; }
        if rc == 1 && name == &value[..len] {
            b.base = b.count;
        }
        b.count += 1;
    }
}

pub(super) fn lang_ja() -> bool {
    boot_state().ja
}

pub fn mouse_keys() -> bool {
    let mut value = [0; VALUE_CAP];
    let rc = unsafe { (os32api::api().bootcfg_get)(b"GUI_MOUSE\0".as_ptr(), value.as_mut_ptr(), VALUE_CAP as u32) };
    rc == 1 && value.starts_with(b"KEYS\0")
}

pub fn save_mouse(keys: bool) -> i32 {
    let value = if keys { b"KEYS\0" } else { b"REAL\0" };
    unsafe { bootcfg_save(os32api::api(), b"GUI_MOUSE\0".as_ptr(), value.as_ptr(), 0) }
}

pub fn sound_on() -> bool {
    let mut value = [0; VALUE_CAP];
    let rc = unsafe { (os32api::api().bootcfg_get)(b"UISND\0".as_ptr(), value.as_mut_ptr(), VALUE_CAP as u32) };
    rc != 1 || !value.starts_with(b"0\0")
}

pub fn save_sound(on: bool) -> i32 {
    let value = if on { b"1\0" } else { b"0\0" };
    unsafe { bootcfg_save(os32api::api(), b"UISND\0".as_ptr(), value.as_ptr(), 0) }
}

pub fn save_lang(ja: bool) -> i32 {
    let value = if ja { b"ja\0" } else { b"en\0" };
    unsafe { bootcfg_save(os32api::api(), b"LANG\0".as_ptr(), value.as_ptr(), 0) }
}

pub fn save(st: &mut GuiState, idx: u8) {
    let rc = unsafe {
        bootcfg_save(os32api::api(), b"GFX\0".as_ptr(), bootcfg_gfx_option(idx.into()), 0)
    };
    let b = boot_state();
    if rc == 0 {
        b.base = idx;
        b.outcome = Outcome::Saved;
    } else {
        b.outcome = Outcome::Failed(rc);
    }
    if is_settings() && page() == Page::Pick {
        st.dirty_screen(state().rect);
    }
}

pub fn page() -> Page {
    boot_state().page
}

pub(super) fn writable() -> bool { boot_state().writable() }

pub(super) const RECOVERY: [crate::msg::Msg;4] = [m::RECOVER_0, m::RECOVER_1, m::RECOVER_2, m::RECOVER_3];

fn can_save() -> bool {
    let b = boot_state();
    b.writable() && b.cursor != b.base
}

pub(super) fn enter(st: &mut GuiState) {
    let b = boot_state();
    b.outcome = Outcome::None;
    b.cursor = if b.base == UNKNOWN { 0 } else { b.base };
    show(st, Page::Pick);
}

fn show(st: &mut GuiState, page: Page) {
    let b = boot_state();
    b.page = page;
    let m = state();
    let old = m.rect;
    m.nbtn = if page == Page::Pick && !b.writable() { 1 } else { 2 };
    m.focus_btn = usize::from(page == Page::Confirm);
    super::layout(st);
    st.dirty_screen(old);
    st.dirty_screen(state().rect);
    visible::recompute_and_expose(st);
}

fn activate(st: &mut GuiState, i: usize) {
    match page() {
        Page::Pick if i == 1 || !boot_state().writable() => show(st, Page::Main),
        Page::Pick if can_save() => show(st, Page::Confirm),
        Page::Confirm => {
            if i == 0 {
                settings::request_boot_save(boot_state().cursor);
            }
            show(st, Page::Pick);
        }
        _ => {}
    }
}

fn select(st: &mut GuiState, i: u8) {
    let b = boot_state();
    if i < b.count && i != b.cursor {
        b.cursor = i;
        st.dirty_screen(state().rect);
    }
}

pub(super) fn on_key(st: &mut GuiState, scan: u8) -> bool {
    match (page(), scan) {
        (Page::Pick, SC_UP) => select(st, boot_state().cursor.saturating_sub(1)),
        (Page::Pick, SC_DOWN) => select(st, boot_state().cursor + 1),
        (Page::Pick, SC_RETURN) => activate(st, 0),
        (Page::Confirm, SC_TAB | SC_LEFT | SC_RIGHT) => {
            let m = state();
            m.focus_btn ^= 1;
            st.dirty_screen(buttons_band(m));
        }
        (Page::Confirm, SC_RETURN | SC_SPACE) => activate(st, state().focus_btn),
        (_, SC_ESC) => activate(st, 1),
        _ => {}
    }
    false
}

pub(super) fn on_button(st: &mut GuiState, mx: i32, my: i32) -> bool {
    let m = state();
    for i in 0..m.nbtn {
        if button_rect(m, i).contains(mx, my) {
            activate(st, i);
            return false;
        }
    }
    if page() == Page::Pick {
        for i in 0..boot_state().count {
            if set_row_rect(m, i as usize + 1).contains(mx, my) {
                select(st, i);
                break;
            }
        }
    }
    false
}

pub(super) fn layout(st: &GuiState, m: &mut Modal) {
    let b = boot_state();
    let rows = if b.count == 0 { 1 } else if b.page == Page::Confirm { 7 } else { b.count as i32 + 3 };
    layout_rows(st, m, rows);
}

pub(super) fn layout_rows(st: &GuiState, m: &mut Modal, rows: i32) {
    let w = 504.min(st.screen_w - 16);
    let h = TITLE_H + 3 * PAD + rows * LINE_H + BTN_H;
    let wa = work_area(st);
    let x = wa.x + (wa.w - w) / 2;
    let y = wa.y + (wa.h - h) / 2;
    m.rect = Rect::new(x.max(0), y.max(0), w, h);
}

pub(super) fn button_label(i: usize) -> &'static [u8] {
    let b = boot_state();
    if i == 1 || !b.writable() { crate::msg::tr0(m::BACK) }
    else if b.page == Page::Confirm { crate::msg::tr0(m::SAVE) }
    else { crate::msg::tr0(m::SAVE_MENU) }
}

pub(super) fn draw(m: &Modal, mono: bool, face: u8) {
    let b = boot_state();
    let line = |row, sel, s: &[u8]| {
        let r = set_row_rect(m, row);
        let (fg, bg) = row_colors(sel, mono, face);
        gx::fill(r, bg);
        text::draw(r, r.x + SET_TEXT_X, r.y + 1, s, fg, bg);
    };
    if b.count == 0 {
        line(0, false, unsafe { bytes(bootcfg_gfx_reason()) });
        return;
    }
    let note = unsafe { bytes(bootcfg_gfx_note(b.cursor.into())) };
    let mut buf = [0; MSG_MAX];
    let mut n = 0;
    if b.page == Page::Confirm {
        put(&mut buf, &mut n, b"GFX : ");
        put(&mut buf, &mut n, b.current());
        put(&mut buf, &mut n, b" -> ");
        put(&mut buf, &mut n, option(b.cursor));
        line(0, false, &buf[..n]);
        line(1, false, tr0(m::BOOT_NEXT));
        line(2, false, note);
        for (i, s) in RECOVERY.into_iter().enumerate() {
            line(i + 3, false, tr0(s));
        }
        return;
    }
    put(&mut buf, &mut n, tr0(m::GFX_LABEL));
    put(&mut buf, &mut n, b.current());
    line(0, false, &buf[..n]);
    for i in 0..b.count {
        n = 0;
        put(&mut buf, &mut n, if i == b.base { b"* " } else { b"  " });
        put(&mut buf, &mut n, option(i));
        line(i as usize + 1, i == b.cursor, &buf[..n]);
    }
    line(b.count as usize + 1, false, note);
    n = 0;
    match b.outcome {
        Outcome::Saved => {
            use crate::msg::{self, Arg};
            msg::format(&mut buf, &mut n, m::GFX_NEXT_BOOT, &[Arg::Str(b.current())]);
        }
        Outcome::Failed(rc) => {
            put(&mut buf, &mut n, tr0(m::BOOT_FAILED));
            put_i32(&mut buf, &mut n, rc);
            put(&mut buf, &mut n, b")");
        }
        Outcome::None if !b.usable => {
            put(&mut buf, &mut n, tr0(m::BOOT_UNUSABLE));
        }
        Outcome::None => {}
    }
    line(b.count as usize + 2, false, &buf[..n]);
}
