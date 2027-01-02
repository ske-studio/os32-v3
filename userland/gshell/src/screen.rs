//! Screen 設定。列挙は WM の表、選べる行の判定は起動・gfxmode と同じ pick。
use super::*;
use crate::{
    msg::{self, Arg},
    screenmode::ModeWant,
    settings::{put, put_i32, MSG_MAX},
};
use os32api::gfx2::{GFX2_HeadInfo, GFX2_ModeInfo};

const MAX_MODES: usize = 96;
const PROGRAM: &[u8] = b"/bin/gfxmodes.bin";
type Mode = [u16; 4]; // 幅、高さ、bit、Hz (0 は指定なし)
type Buf = [u8; MSG_MAX];

#[derive(Clone, Copy, PartialEq)]
enum Page {
    Main,
    Fixed,
    NoCfg,
    NoTest,
    Pick,
    Test,
    Running,
    Confirm,
    Save,
    Retry(i32),
    Saved,
    Failed(i32, i32),
}

struct Screen {
    page: Page,
    row: usize,
    now: Mode,
    choice: Mode,
    saved: Option<Mode>,
    missing: bool,
    choices: [Mode; MAX_MODES],
    count: usize,
}

struct Cell(core::cell::UnsafeCell<Screen>);
unsafe impl Sync for Cell {}
static SCREEN: Cell = Cell(core::cell::UnsafeCell::new(Screen {
    page: Page::Main,
    row: 0,
    now: [0; 4],
    choice: [0; 4],
    saved: None,
    missing: false,
    choices: [[0; 4]; MAX_MODES],
    count: 0,
}));

fn screen() -> &'static mut Screen {
    unsafe { &mut *SCREEN.0.get() }
}

fn modes(mut visit: impl FnMut(Mode, u32, bool) -> bool) {
    let x = gx::current();
    let mut head: GFX2_HeadInfo = unsafe { core::mem::zeroed() };
    if unsafe { crate::gx::gx_head_now(x.g, &mut head) } != 0 {
        return;
    }
    for fmt in 0..=3 {
        if head.fmt_scanout & (1 << fmt) == 0 {
            continue;
        }
        let count = unsafe { (x.table.mode_count)(x.a, head.head, fmt) };
        for i in 0..count {
            let mut m: GFX2_ModeInfo = unsafe { core::mem::zeroed() };
            if unsafe { (x.table.mode_get)(x.a, head.head, fmt, i as u32, &mut m) } != 0 {
                continue;
            }
            let bits = 4 << fmt;
            let hz = ((m.refresh_mhz + 500) / 1000) as u16;
            if visit([m.w, m.h, bits, hz], m.id, m.id == head.mode_id) {
                return;
            }
        }
    }
}

pub fn load(_st: &GuiState) {
    let s = screen();
    s.page = Page::Main;
    s.row = 0;
    let x = gx::current();
    s.now = [x.w as u16, x.h as u16, 4 << x.fmt, 0];
    s.count = 0;
    modes(|mode, _, active| {
        if active {
            s.now = mode;
        }
        active
    });
}

fn collect_modes(st: &GuiState) -> Page {
    let s = screen();
    let previous = (s.count != 0).then_some(s.choice);
    s.count = 0;
    let mut key = [0; 32];
    let saved = if unsafe { (os32api::api().bootcfg_get)(b"GFXMODE\0".as_ptr(), key.as_mut_ptr(), 32) } == 1 {
        crate::screenmode::saved_mode(&key)
    } else {
        None
    };
    s.saved = None;
    s.missing = key[0] != 0 && (saved.is_none() || (st.mode_key == key && st.applied == 0));
    let mut first = None;
    let mut multiple = false;
    let mut current = None;
    let g = gx::current().g;
    modes(|mode, id, active| {
        let want = ModeWant { w: mode[0], h: mode[1], bpp: mode[2], hz: mode[3], head: 0, conn: 0, zero: [0; 2] };
        let mut picked = unsafe { core::mem::zeroed() };
        let ok = unsafe { crate::screenmode::gfx2_draw_mode_pick(g, &want, &mut picked) } == 0
            && picked.id == id;
        if !ok && !active {
            return false;
        }
        if active {
            s.now = mode;
            if ok {
                current = Some(mode);
            }
        }
        if Some(id) == saved {
            s.saved = Some(mode);
        }
        if ok {
            s.choices[s.count] = mode;
            s.count += 1;
            if first.is_none() {
                first = Some(mode);
            }
            multiple |= first != Some(mode);
        }
        false
    });
    s.choice = previous.filter(|mode| s.choices[..s.count].contains(mode))
        .or(current).or(first).unwrap_or(s.now);
    if !multiple {
        Page::Fixed
    } else if !boot::cfg_usable() {
        Page::NoCfg
    } else if crate::os32x::classify_path(PROGRAM) != crate::os32x::Kind::FullScreen {
        Page::NoTest
    } else {
        Page::Pick
    }
}

// 選んだ列を循環。同じ値の候補では残りの列の一致を優先する。
fn bump(s: &mut Screen, right: bool) {
    let old = s.choice;
    let value = |v: Mode| match s.row {
        0 => (v[0], v[1]),
        i => (v[i + 1], 0),
    };
    let mut best = None;
    for &v in &s.choices[..s.count] {
        if value(v) == value(old) {
            continue;
        }
        let (a, b) = value(v);
        let order = if right { (a, b) } else { (!a, !b) };
        let cost =
            ((value(v) > value(old)) != right, order, v[..2] != old[..2], v[2] != old[2], v[3] != old[3], v);
        if best.map_or(true, |prev| cost < prev) {
            best = Some(cost);
        }
    }
    if let Some(cost) = best {
        s.choice = cost.5;
    }
}

#[derive(PartialEq)]
enum Form {
    Label,
    Command,
    Key,
}
fn describe(v: Mode, form: Form) -> (Buf, usize) {
    let mut buf = [0; MSG_MAX];
    let mut n = 0;
    if form == Form::Command {
        put(&mut buf, &mut n, PROGRAM);
        put(&mut buf, &mut n, b" test ");
    }
    for (i, num) in v.into_iter().enumerate() {
        if i == 3 && num == 0 {
            break;
        }
        let sep: &[u8] = match (i, &form) {
            (0, _) => b"",
            (1, _) => b"x",
            (2, Form::Key) => b"-",
            (3, Form::Key) => b"@",
            _ => b" ",
        };
        put(&mut buf, &mut n, sep);
        put_i32(&mut buf, &mut n, num.into());
        match (i, &form) {
            (2, Form::Key) => put(&mut buf, &mut n, b"bpp"),
            (2, Form::Label) => put(&mut buf, &mut n, b"bit"),
            (3, Form::Label) => put(&mut buf, &mut n, b"Hz"),
            _ => {}
        }
    }
    (buf, n)
}

pub(super) fn menu(buf: &mut Buf, n: &mut usize) {
    let (label, len) = describe(screen().now, Form::Label);
    msg::format(buf, n, m::SCREEN_MENU, &[Arg::Str(&label[..len])]);
}

pub(super) fn active() -> bool {
    screen().page != Page::Main
}
// 実行中に top-level の予約を立てると pick_poll が試験の子を起こせない。
pub fn running() -> bool {
    matches!(screen().page, Page::Running)
}

pub fn pending() -> bool {
    match screen().page {
        Page::Running => crate::fullscreen::owner() == 0,
        Page::Test | Page::Save => true,
        _ => false,
    }
}

fn show(st: &mut GuiState, page: Page) {
    screen().page = page;
    let m = state();
    let old = m.rect;
    m.focus_btn = 0;
    m.nbtn = if matches!(page, Page::Main | Page::Pick | Page::Confirm | Page::Retry(_)) { 2 } else { 1 };
    super::layout(st);
    st.dirty_screen(old);
    st.dirty_screen(state().rect);
    visible::recompute_and_expose(st);
}

pub(super) fn enter(st: &mut GuiState) {
    let page = collect_modes(st);
    show(st, page);
}

fn activate(st: &mut GuiState, i: usize) -> bool {
    match screen().page {
        Page::Pick if i == 0 => {
            screen().page = Page::Test;
            finish(st, MODAL_RESULT_CANCEL);
            return true;
        }
        Page::Confirm | Page::Retry(_) if i == 1 => screen().page = Page::Save,
        Page::Save => {}
        Page::Pick | Page::NoCfg | Page::Fixed | Page::NoTest => show(st, Page::Main),
        _ => {
            screen().page = Page::Main;
            finish(st, MODAL_RESULT_CANCEL);
            return true;
        }
    }
    false
}

pub fn consume(st: &mut GuiState) -> bool {
    if !pending() || st.quit {
        return false;
    }
    if screen().page == Page::Save {
        let (key, _) = describe(screen().choice, Form::Key);
        let rc = unsafe { boot::bootcfg_save(os32api::api(), b"GFXMODE\0".as_ptr(), key.as_ptr(), 0) };
        show(st, if rc == 0 { Page::Saved } else { Page::Retry(rc) });
        return true;
    }
    let mut rc = 0;
    if screen().page == Page::Test {
        if !wm::may_leave(st, 0) {
            screen().page = Page::Main;
            return false;
        }
        let (cmd, n) = describe(screen().choice, Form::Command);
        let mut path = [0; 256];
        path[..n].copy_from_slice(&cmd[..n]);
        // 起動を断られた時に以前の全画面アプリの結果を読まない。
        crate::fullscreen::take_result();
        screen().page = Page::Running;
        st.suppress_repeat.fill(true);
        rc = crate::run_program(st, &path, crate::LaunchVia::Wm);
    }
    if st.quit || (rc >= 0 && crate::fullscreen::owner() != 0) {
        return false;
    }
    if is_open() {
        return false;
    }
    let page = match crate::fullscreen::take_result() {
        _ if rc < 0 => Page::Failed(0, rc),
        (true, 1, 10) => Page::Confirm,
        (_, kind, code) => Page::Failed(kind, code),
    };
    open_wm(st, GUI_MODAL_OK_CANCEL, b"\0", WM_PURPOSE_SETTINGS);
    show(st, page);
    true
}

pub(super) fn on_key(st: &mut GuiState, scan: u8) -> bool {
    let s = screen();
    match scan {
        SC_ESC => return activate(st, if s.page == Page::Pick { 1 } else { 0 }),
        SC_RETURN | SC_SPACE => return activate(st, state().focus_btn),
        SC_UP if s.page == Page::Pick => s.row = s.row.saturating_sub(1),
        SC_DOWN if s.page == Page::Pick => s.row = (s.row + 1).min(2),
        SC_LEFT | SC_RIGHT if s.page == Page::Pick => bump(s, scan == SC_RIGHT),
        SC_TAB | SC_LEFT | SC_RIGHT if state().nbtn == 2 => state().focus_btn ^= 1,
        _ => {}
    }
    st.dirty_screen(state().rect);
    false
}

pub(super) fn on_button(st: &mut GuiState, x: i32, y: i32) -> bool {
    let m = state();
    for i in 0..m.nbtn {
        if button_rect(m, i).contains(x, y) {
            return activate(st, i);
        }
    }
    if screen().page == Page::Pick {
        for i in 0..3 {
            if set_row_rect(m, i + 1).contains(x, y) {
                if screen().row == i {
                    bump(screen(), true);
                }
                screen().row = i;
                st.dirty_screen(m.rect);
            }
        }
    }
    false
}

pub(super) fn button_label(i: usize) -> &'static [u8] {
    tr0(match (screen().page, i) {
        (Page::Pick, 0) => m::SCREEN_TEST,
        (Page::Confirm, 1) => m::SCREEN_KEEP,
        (Page::Retry(_), 1) => m::SCREEN_RETRY,
        _ => m::BACK,
    })
}

pub(super) fn draw(m: &Modal, mono: bool, face: u8) {
    let s = screen();
    let line = |i, sel, label: &[u8]| {
        let r = set_row_rect(m, i);
        let (fg, bg) = row_colors(sel, mono, face);
        gx::fill(r, bg);
        text::draw(r, r.x + SET_TEXT_X, r.y + 1, label, fg, bg);
    };
    let mut buf = [0; MSG_MAX];
    let mut n = 0;
    let (now, len) = describe(s.now, Form::Label);
    match s.page {
        Page::Pick => {
            if s.missing {
                line(0, false, tr0(m::SCREEN_MISSING));
            } else {
                line(0, false, &now[..len]);
            }
            for (i, label) in [m::SCREEN_SIZE, m::SCREEN_COLORS, m::SCREEN_REFRESH].into_iter().enumerate() {
                let range = [0..2, 2..3, 3..4][i].clone();
                let matches = |v: Mode| v[range.clone()] == s.choice[range.clone()];
                n = 0;
                put(&mut buf, &mut n, if matches(s.now) { b"*" } else { b" " });
                put(&mut buf, &mut n, if s.saved.is_some_and(matches) { b"= " } else { b"  " });
                put(&mut buf, &mut n, tr0(label));
                for j in range {
                    if j == 1 {
                        put(&mut buf, &mut n, b"x");
                    }
                    if j == 3 && s.choice[j] == 0 {
                        put(&mut buf, &mut n, b"-");
                    } else {
                        put_i32(&mut buf, &mut n, s.choice[j].into());
                    }
                }
                line(i + 1, i == s.row, &buf[..n]);
            }
            line(4, false, tr0(m::SCREEN_HINT));
        }
        Page::Confirm => {
            let (value, len) = describe(s.choice, Form::Label);
            msg::format(&mut buf, &mut n, m::SCREEN_CONFIRM, &[Arg::Str(&value[..len])]);
            line(0, false, &buf[..n]);
            line(1, false, tr0(m::SCREEN_NEXT));
            for (i, id) in boot::RECOVERY.into_iter().enumerate() {
                line(i + 2, false, tr0(id));
            }
        }
        Page::Retry(rc) => {
            msg::format(&mut buf, &mut n, m::SCREEN_SAVE_FAILED, &[Arg::Int(rc)]);
            line(0, false, &buf[..n]);
        }
        Page::Failed(1, 11) => line(0, false, tr0(m::SCREEN_CANCEL)),
        Page::Failed(1, 12) => line(0, false, tr0(m::SCREEN_TIMEOUT)),
        Page::Failed(kind, code) => {
            msg::format(&mut buf, &mut n, m::SCREEN_FAILED, &[Arg::Int(kind), Arg::Int(code)]);
            line(0, false, &buf[..n]);
        }
        Page::Saved => line(0, false, tr0(m::SCREEN_SAVED)),
        _ => {
            line(0, false, &now[..len]);
            line(
                1,
                false,
                tr0(match s.page {
                    Page::NoCfg => m::BOOT_UNUSABLE,
                    Page::NoTest => m::SCREEN_ABSENT,
                    _ => m::SCREEN_FIXED,
                }),
            );
        }
    }
}
