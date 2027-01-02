// Model only the event sink, focus sample and window identities.
extern crate self as os32api;
#[path = "../../../../sdk/rust/os32api/src/kbd_policy.rs"]
pub mod kbd_policy;
pub mod gui {
    pub mod proto {
        pub const OS32_ERR_NOSYS: i32 = -10;
        pub const GUI_MAX_WINDOWS: usize = 3;
        pub const GUI_EV_KEY: u8 = 1;
        pub const GUI_EV_BUTTON: u8 = 2;
        pub const GUI_EV_POINTER: u8 = 3;
        pub const GUI_COLOR_TEXT: u8 = 1;
        pub const GUI_COLOR_WINDOW: u8 = 2;
        pub const GUI_EV_TEXT: u8 = 4;
        #[derive(Copy, Clone)]
        pub struct GuiEvent { pub window: u32, pub kind: u8, pub sub: u8, pub payload: [u8; 8] }
    }
}
use gui::proto::*;
thread_local! {
    static ACQUIRE_GEN: std::cell::Cell<u32> = Default::default();
    static GENERATION: std::cell::Cell<u32> = Default::default();
    static RELEASED: std::cell::Cell<usize> = Default::default();
    static POLICY: std::cell::Cell<bool> = Default::default();
    static KEY: std::cell::Cell<Option<kbd_policy::KbdPolicyKey>> = Default::default();
    static BATCH: std::cell::RefCell<std::collections::VecDeque<kbd_policy::KbdPolicyKey>> = Default::default();
    static RAW: std::cell::RefCell<std::collections::VecDeque<i32>> = Default::default();
    static FLAGS: std::cell::Cell<u32> = Default::default();
}
pub mod av {
    pub const IN2_STATUS_ACQUIRE_GEN: usize = 0;
    #[allow(non_camel_case_types)]
    #[derive(Default)]
    pub struct IN2_Status { pub rsv: [u32; 3] }
    #[allow(non_camel_case_types)]
    pub struct IN2_WmState { pub size: u32, pub gen: u32, pub excl: u32, pub owner: i32 }
}
pub struct Api {
    pub av_focus_set: unsafe fn(i32) -> i32,
    pub kbd_inject: unsafe fn(*const u8, i32) -> i32,
    pub kbd_dropped_count: unsafe fn() -> u32,
    pub exec_abort_clear: unsafe fn() -> i32,
    pub get_tick: unsafe fn() -> u32,
    pub kbd_policy_key_read: unsafe fn(*mut kbd_policy::KbdPolicyKey, u32) -> i32,
    pub kbd_trygetrawkey: unsafe fn() -> i32,
    pub kbd_is_pressed: unsafe fn(i32) -> i32,
    pub in2_status: unsafe fn(&mut av::IN2_Status) -> i32,
    pub in2_wm_state: unsafe fn(&mut av::IN2_WmState) -> i32,
}
pub fn api() -> Api {
    Api {
        av_focus_set: |_| if multiapp::FAIL_NEXT.swap(false, std::sync::atomic::Ordering::Relaxed) { -1 } else { 0 },
        kbd_inject: |_, _| unreachable!(),
        kbd_dropped_count: || 0,
        exec_abort_clear: || { multiapp::STOP_TRACE.with(|t| t.borrow_mut().push(0)); 0 },
        get_tick: || 0,
        kbd_policy_key_read: |out, max| {
            if !POLICY.get() { return gui::proto::OS32_ERR_NOSYS; }
            if FLAGS.get() & excl::KBD != 0 { return ffi::OS32_ERR_BUSY; }
            if max == 0 { return 0; }
            if RELEASED.get() > 0 { return ffi::OS32_ERR_BUSY; }
            if let Some(key) = KEY.take().or_else(|| BATCH.with(|q| q.borrow_mut().pop_front())) { unsafe { *out = key; } 1 } else { 0 }
        },
        kbd_trygetrawkey: || {
            RELEASED.set(RELEASED.get().saturating_sub(1));
            RAW.with(|q| q.borrow_mut().pop_front().unwrap_or(-1))
        },
        kbd_is_pressed: |_| 0,
        in2_status: |s| { s.rsv[av::IN2_STATUS_ACQUIRE_GEN] = ACQUIRE_GEN.get(); 0 },
        in2_wm_state: |s| { s.gen = GENERATION.get(); s.excl = FLAGS.get(); 0 },
    }
}
#[path = "../../../../userland/gshell/src/excl.rs"]
mod excl;
mod wm {
    use super::*;
    use std::cell::{Cell, RefCell};
    pub struct Window { pub owner: i32, pub id: u32 }
    impl Window {
        pub fn id(&self, _: usize) -> u32 { self.id }
        pub fn client_origin(&self) -> (i32,i32) { (0,0) }
    }
    #[derive(Clone, Copy)]
    pub struct Rect { pub x: i32, pub y: i32, pub w: i32, pub h: i32 }
    impl Rect {
        pub fn new(x: i32, y: i32, w: i32, h: i32) -> Rect { Rect { x, y, w, h } }
        pub fn is_empty(&self) -> bool { self.w <= 0 || self.h <= 0 }
        pub fn intersect(&self, screen: &Rect) -> Rect {
            Rect::new(self.x, self.y, self.w.min(screen.w - self.x), self.h.min(screen.h - self.y))
        }
        pub fn intersects(&self, _: &Rect) -> bool { unreachable!() }
    }
    #[derive(Default)]
    pub struct Nav { pub sw_active: bool, pub sw_n: usize, pub sw_sel: usize, pub sw_ids: [u32; GUI_MAX_WINDOWS] }
    pub struct GuiState {
        pub kn: Nav, pub mouse_x: i32, pub mouse_y: i32,
        pub inited: bool, pub in_pump: bool, pub now: u32, pub last_kbd_dropped: u32,
        pub excl: excl::State, pub windows: [Window; GUI_MAX_WINDOWS], pub cursor: cursor::Cursor, pub screen_w: i32, pub screen_h: i32,
        pub pending_raw: [i32;128], pub pending_rank: [u8;128], pub pending_raw_n: usize,
        pub suppress_repeat: [bool; 256],
        pub pending_tab: bool, pub pending_switch: bool, pub pending_raw_dropped: u32,
        pub held_keys: [bool;128], pub stop_suppressed: bool, pub stop_tick: u32,
        pub abort_seen: bool, pub switching: bool, pub switches: usize,
        pub drag_index: i32, pub prev_buttons: u8, pub click_button: u8, pub delivered_button: u8,
        pub front: usize, pub space: Cell<usize>, pub events: RefCell<Vec<GuiEvent>>,
    }
    impl GuiState {
        pub fn front_popup(&self) -> Option<usize> { None }
        pub fn front_index(&self) -> Option<usize> { Some(self.front) }
        pub fn front_id(&self) -> u32 { self.windows[self.front].id }
        pub fn front_owner(&self) -> i32 { self.windows[self.front].owner }
        pub fn win_by_id(&self, id: u32) -> Option<usize> { self.windows.iter().position(|w| w.id == id) }
        pub fn slot_of_owner(&self, owner: i32) -> Option<usize> { self.windows.iter().position(|w| w.owner == owner) }
    }
    #[cfg(legacy_gui)]
    pub fn g() -> &'static mut GuiState {
        // Same single-threaded, non-reentrant entry as the registered WM pump.
        static mut STATE: *mut GuiState = std::ptr::null_mut();
        unsafe {
            if STATE.is_null() { STATE = Box::into_raw(Box::new(window_state())); }
            &mut *STATE
        }
    }
    pub fn activate_index(st: &mut GuiState, index: usize) {
        st.switches += 1;
        st.front = index;
    }
    pub fn drop_drag_frame(st: &mut GuiState) { st.drag_index = -1; }
    pub fn queue_present(_: &mut GuiState, _: Rect) {}
    pub fn flush_present() {}
}
#[path = "../../../../userland/gshell/src/cursor.rs"]
mod cursor;
mod ffi { pub const OS32_ERR_BUSY: i32 = -17; }
mod gx {
    thread_local! { pub static CALLS: std::cell::RefCell<Vec<(i32,i32,i32)>> = Default::default(); }
    pub fn cursor_create(_: i32, _: i32) -> Option<()> { Some(()) }
    pub unsafe fn cursor_image(_: (), _: super::wm::Rect, _: &[u8]) -> i32 { 0 }
    pub unsafe fn cursor_free(_: ()) {}
    pub fn cursor_move(x: i32, y: i32) -> i32 {
        CALLS.with(|c| c.borrow_mut().push((2,x,y)));
        0
    }
    pub fn cursor_show(show: bool) -> i32 {
        CALLS.with(|c| c.borrow_mut().push((show as i32,0,0)));
        0
    }
}
mod multiapp {
    use std::sync::atomic::{AtomicI32, Ordering};
    pub static OWNER: AtomicI32 = AtomicI32::new(2);
    pub static FAIL_NEXT: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
    const APP_ID_SHELL: i32 = 1;
    pub struct Multi { pub abort_clear_req: bool }
    fn m() -> Multi { Multi { abort_clear_req: false } }
    thread_local! { pub static STOP_TRACE: std::cell::RefCell<Vec<i32>> = Default::default(); }
    fn abort_target(st: &super::wm::GuiState) -> i32 { st.front_owner() }
    fn kill_for_request(id: i32) { STOP_TRACE.with(|t| t.borrow_mut().push(id)); }
    pub fn redirect_abort(_: &super::wm::GuiState, _: i32) { unreachable!() }
    mod stop_dispatch { include!("../../../../userland/gshell/src/stop_dispatch.rs"); }
    pub(crate) use stop_dispatch::top_level_abort;
    pub fn chain_tail(owner: i32) -> i32 {
        if owner == 2 { super::fullscreen::TAIL.get() } else { owner }
    }
    pub fn note_injected_key(_: i32) { unreachable!() }
    #[cfg(not(real_focus))]
    static WINDOW: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(10);
    #[cfg(not(real_focus))]
    pub fn av_window() -> u32 { WINDOW.load(Ordering::Relaxed) }
    #[cfg(not(real_focus))]
    pub fn av_owner() -> i32 { OWNER.load(Ordering::Relaxed) }
    #[cfg(not(real_focus))]
    pub fn sync_av_focus(st: &mut super::wm::GuiState) {
        if !FAIL_NEXT.swap(false, Ordering::Relaxed) {
            OWNER.store(st.front_owner(), Ordering::Relaxed);
            WINDOW.store(st.front_id(), Ordering::Relaxed);
        }
    }
    #[cfg(real_focus)]
    mod actual_focus {
        use crate::wm::GuiState;
        struct State { av_window: u32, av_owner: i32 }
        fn m() -> &'static mut State {
            static mut STATE: State = State { av_window: 10, av_owner: 2 };
            unsafe { &mut *std::ptr::addr_of_mut!(STATE) }
        }
        include!(env!("WM_FOCUS_ITEMS"));
    }
    #[cfg(real_focus)]
    pub use actual_focus::{av_window, av_owner, sync_av_focus};

}
mod fullscreen {
    use std::cell::Cell;
    thread_local! {
        pub static ACTIVE: Cell<bool> = Cell::new(false);
        pub static OWNER: Cell<i32> = Cell::new(0);
        pub static TAIL: Cell<i32> = Cell::new(2);
    }
    pub fn owner() -> i32 { OWNER.get() }
    pub fn active() -> bool { ACTIVE.get() }
    pub fn notice() {} // ACTIVE と OWNER は台が直接決める
}
mod modal {
    pub fn is_input() -> bool { false }
    pub fn on_key(_: &mut super::GuiState, _: u8, _: u8, _: u32) { unreachable!() }
    pub fn is_open() -> bool { false }
}
mod startmenu {
    pub fn on_key(_: &mut super::GuiState, _: u8) { unreachable!() }
    pub fn is_open() -> bool { false }
}
mod fep {
    use super::GuiState;
    #[derive(PartialEq)]
    pub enum Fed { Pass, Consumed }
    pub fn feed(_: &mut GuiState, _: u8, _: u8, _: u32) -> Fed { Fed::Pass }
    pub fn flush_text(_: &mut GuiState) {}
    pub fn toggle(_: &mut GuiState) { unreachable!() }
    pub fn request_toggle() { unreachable!() }
    pub fn apply_pending_commit(_: &mut GuiState) {}
    pub fn apply_pending_toggle(_: &mut GuiState) {}
    pub fn is_on() -> bool { false }
    pub fn toggle_pending() -> bool { false }
}
mod kbdnav {
    #[cfg(legacy_gui)]
    use super::{MOD_GRPH, SC_GRPH, GUI_MAX_WINDOWS, modal, wm};
    use super::wm::GuiState;
    #[cfg(legacy_gui)]
    include!(env!("WM_SHORTCUT_ITEM"));
    #[cfg(legacy_gui)]
    enum Shortcut { Close, Switch }
    #[cfg(legacy_gui)]
    fn run_shortcut(st: &mut GuiState, kind: Shortcut, back: bool) -> bool {
        assert!(matches!(kind, Shortcut::Switch));
        begin_switch(st, back);
        true
    }
    #[cfg(legacy_gui)]
    fn build_switch_list(st: &GuiState, ids: &mut [u32; GUI_MAX_WINDOWS]) -> usize {
        let mut n = 0;
        for offset in 0..GUI_MAX_WINDOWS {
            let id = st.windows[(st.front + offset) % GUI_MAX_WINDOWS].id;
            if id != 0 { ids[n] = id; n += 1; }
        }
        n
    }
    #[cfg(legacy_gui)]
    fn dirty_taskbar(_: &mut GuiState) {}
    #[cfg(legacy_gui)]
    fn switchable(st: &GuiState, id: u32) -> bool { st.win_by_id(id).is_some() }
    #[cfg(not(legacy_gui))]
    pub fn policy_shortcut(_: &mut GuiState, _: u32, _: bool, _: bool) { unreachable!() }
    pub fn pre(_: &mut GuiState, scan: u8, _: bool) -> bool { scan == 0x72 }
    pub fn is_wm_raw(_: &GuiState, raw: i32) -> bool { matches!(raw & 127, 15 | 96 | 114 | 115) }
    pub fn pump_delivered_make(_: &mut GuiState, _: u8) {}
    #[cfg(legacy_gui)]
    pub fn on_key(st: &mut GuiState, scan: u8, down: bool, _: u32, _: bool) -> bool {
        assert_eq!(scan, super::SC_TAB);
        if down { run_shortcut(st, Shortcut::Switch, false); }
        true
    }
    #[cfg(not(legacy_gui))]
    pub fn on_key(st: &mut GuiState, _: u8, down: bool, _: u32, _: bool) -> bool { st.switching = down; true }
    #[cfg(not(legacy_gui))]
    pub fn finish_if_released(st: &mut GuiState, _: u8, _: bool, mods: u32) -> bool {
        if !st.switching || mods & 8 != 0 { return false; }
        st.switching = false;
        st.switches += 1;
        true
    }
}
#[path = "../../../../userland/gshell/src/raw_keyboard.rs"]
mod raw_keyboard;
use wm::GuiState;
const SC_STOP: u8 = 0x60;
const SC_CTRL: u8 = 0x74;
const SC_SHIFT: u8 = 0x70;
const SC_TAB: u8 = 15;
const SC_GRPH: u8 = 0x73;
const MOD_CTRL: u32 = 16;
const MOD_GRPH: u32 = 8;
const STOP_SUPPRESS_TICKS: u32 = 50;
#[derive(Copy, Clone, PartialEq, Eq)]
pub enum Ctx { Pump, Wait, Standalone }
impl Ctx { fn wm_ui(self) -> bool { self != Ctx::Pump } }
#[cfg(legacy_gui)]
mod diagnostics { pub fn shortcut(_: u8, _: u32) -> bool { unreachable!() } }
#[cfg(legacy_gui)]
mod gserial { pub fn lost(_: &mut super::GuiState) { unreachable!() } }
mod input {
    #[cfg(legacy_gui)]
    use super::{fep, kbdnav, modal, raw_keyboard, ring, startmenu, SC_SHIFT, SC_CTRL, SC_STOP, MOD_CTRL};
    #[cfg(legacy_gui)]
    pub use super::Ctx;
    #[cfg(legacy_gui)]
    include!(env!("WM_KEYBOARD_ITEMS"));
    #[cfg(legacy_gui)]
    fn standalone_key(_: &mut GuiState, _: u8) { unreachable!() }
    #[cfg(legacy_gui)]
    fn capture_mouse(_: &mut GuiState, _: Ctx, _: bool) {}
    use super::wm::GuiState;
    pub(crate) use super::raw_keyboard::purge_boundary;
    pub fn cancel_capture(_: &mut GuiState) {}
    pub fn next_serial(_: &mut GuiState, _: usize) -> u16 { 0 }
}
mod ring {
    use super::*;
    pub fn space(st: &GuiState, _: usize) -> usize { st.space.get() }
    pub fn add_dropped(_: &mut GuiState, _: usize, _: u16) { unreachable!() }
    pub fn append(st: &wm::GuiState, slot: usize, ev: &GuiEvent) -> bool {
        #[cfg(legacy_gui)]
        assert_eq!(slot, st.front);
        if st.space.get() == 0 { return false; }
        st.space.set(st.space.get()-1);
        st.events.borrow_mut().push(*ev);
        true
    }
    pub fn ev_key(down: bool, window: u32, scan: u8, ch: u8, _: u8, _: u16) -> GuiEvent {
        let mut ev = GuiEvent {window, kind: GUI_EV_KEY, sub: down as u8, payload: [0;8]};
        ev.payload[0] = scan;
        ev.payload[1] = ch;
        ev
    }
    pub fn ev_text(window: u32, payload: [u8; 8], sub: u8, _: u16) -> GuiEvent {
        GuiEvent { window, kind: GUI_EV_TEXT, sub, payload }
    }
    pub fn ev_pointer(window: u32, _: i16, _: i16, sub: u8, _: u16) -> GuiEvent {
        GuiEvent {window, kind: GUI_EV_POINTER, sub, payload: [0;8]}
    }
    pub fn ev_button(down: bool, window: u32, _: i16, _: i16, button: u8, _: u16) -> GuiEvent {
        let mut ev = GuiEvent {window, kind: GUI_EV_BUTTON, sub: down as u8, payload: [0;8]};
        ev.payload[4] = button;
        ev
    }
}
fn window_state() -> wm::GuiState {
    wm::GuiState {
        kn: Default::default(), inited: true, in_pump: false, now: 0, last_kbd_dropped: 0,
        excl: excl::State::NEW, windows: [wm::Window {owner: 2, id: 10}, wm::Window {owner: 3, id: 11}, wm::Window {owner: 0, id: 0}],
        pending_raw: [0;128], pending_rank: [0;128], pending_raw_n: 0,
        suppress_repeat: [false; 256],
        pending_tab: false, pending_switch: false, pending_raw_dropped: 0,
        held_keys: [false;128], stop_suppressed: false, stop_tick: 0,
        abort_seen: false, switching: false, switches: 0,
        drag_index: -1, prev_buttons: 0, click_button: 0, delivered_button: 0,
        front: 0, mouse_x: 0, mouse_y: 0, cursor: cursor::Cursor::EMPTY, screen_w: 16, screen_h: 16, space: 2.into(), events: Default::default(),
    }
}
#[cfg(not(legacy_gui))]
fn main() {
    let mut st = window_state();
    assert!(excl::append(&mut st, 0, &ring::ev_key(true, 10, 42, 0, 0, 0)));
    assert!(excl::append(&mut st, 0, &ring::ev_pointer(10, 0, 0, 1, 0)));
    st.front = 1;
    multiapp::FAIL_NEXT.store(true, std::sync::atomic::Ordering::Relaxed);
    excl::observe(&mut st);
    excl::settle(&mut st);
    assert_eq!(multiapp::av_owner(), 2);
    st.space.set(1);
    assert!(!excl::append(&mut st, 1, &ring::ev_key(true, 11, 42, 0, 0, 0)));
    st.space.set(0);
    excl::observe(&mut st);
    excl::settle(&mut st);
    assert!(!st.excl.open(excl::KBD));
    assert_eq!(multiapp::av_owner(), 3);
    for expected in [GUI_EV_KEY, GUI_EV_BUTTON, GUI_EV_POINTER] {
        st.space.set(1);
        excl::settle(&mut st);
        let events = st.events.borrow();
        let last = events.last().unwrap();
        assert_eq!((last.window,last.kind,last.sub),(10,expected,0));
    }
    assert!(st.excl.open(excl::KBD));
    assert_eq!(st.events.borrow().len(),5);
    // A failed make creates no release obligation. Reuse the slot of a
    // successful make before settlement and leave the replacement untouched.
    assert!(!excl::append(&mut st, 1, &ring::ev_key(true, 11, 51, 0, 0, 0)));
    st.space.set(1);
    assert!(excl::append(&mut st, 1, &ring::ev_key(true, 11, 52, 0, 0, 0)));
    raw_keyboard::defer_raw(&mut st, i32::from(SC_TAB) | 256);
    st.windows[1].id = 12;
    multiapp::FAIL_NEXT.store(true, std::sync::atomic::Ordering::Relaxed);
    excl::observe(&mut st);
    excl::settle(&mut st);
    assert!(!st.excl.open(excl::KBD));
    st.space.set(8);
    excl::observe(&mut st);
    excl::settle(&mut st);
    assert!(st.excl.open(excl::KBD));
    assert_eq!(st.pending_raw_n, 0);
    assert_eq!(st.events.borrow().len(),6);

    // A full deferred queue and a full window ring must still admit WM controls.
    FLAGS.set(excl::KBD as u32);
    excl::observe(&mut st);
    excl::settle(&mut st);
    st.space.set(0);
    for _ in 0..128 { raw_keyboard::defer_raw(&mut st, 42 | 256); }
    let start = i32::from(SC_TAB) | 256 | ((MOD_GRPH as i32) << 9);
    let finish = i32::from(SC_GRPH);
    let stop = i32::from(SC_STOP) | 256 | ((MOD_CTRL as i32) << 9);
    RAW.with(|q| q.borrow_mut().extend([start, finish, start, finish, stop]));
    let mut captured = false;
    for _ in 0..5 {
        assert!(matches!(raw_keyboard::next(&mut st, Ctx::Pump, false, &mut captured),
                         raw_keyboard::Step::Consumed));
    }
    assert!(captured);
    for _ in 0..128 {
        match raw_keyboard::next(&mut st, Ctx::Wait, false, &mut captured) {
            raw_keyboard::Step::End => break,
            raw_keyboard::Step::Consumed => (),
            raw_keyboard::Step::Deliver(scan, down, _, _, _) => {
                assert!(!excl::append(&mut st, 1, &ring::ev_key(down, 12, scan, 0, 0, 0)));
            }
        }
    }
    assert_eq!(st.switches, 2);
    assert!(st.abort_seen);
    assert_eq!(multiapp::top_level_abort(&mut st), 3);
    assert_eq!(multiapp::top_level_abort(&mut st), 0);
    multiapp::STOP_TRACE.with(|trace| assert_eq!(trace.borrow().as_slice(), &[0, 3]));
    assert_eq!(st.events.borrow().len(), 6);
    st.space.set(8);
    for flags in [excl::KBD as u32, 0] {
        FLAGS.set(flags);
        excl::observe(&mut st);
        excl::settle(&mut st);
        RAW.with(|q| q.borrow_mut().push_back(42 | 256));
        if let raw_keyboard::Step::Deliver(scan, down, _, _, _) =
            raw_keyboard::next(&mut st, Ctx::Wait, true, &mut captured) {
            excl::deliver_window_key(&mut st, 1, 12, scan, down, b'a', 0);
        }
        let events = st.events.borrow();
        let delivered = &events[6..];
        if flags == 0 {
            assert_eq!(delivered.len(), 2);
            assert_eq!((delivered[0].window, delivered[0].kind), (12, GUI_EV_KEY));
            assert_eq!((delivered[1].window, delivered[1].kind, delivered[1].payload[0]),
                       (12, GUI_EV_TEXT, b'a'));
        } else {
            assert!(delivered.is_empty());
        }
    }

    // D8 §2.6: Esc held across fullscreen exit, release, then a fresh press.
    POLICY.set(true);
    raw_keyboard::defer_raw(&mut st, SC_SHIFT as i32);
    KEY.set(Some(kbd_policy::KbdPolicyKey { sc_down_repeat: 0x300, ..Default::default() }));
    raw_keyboard::next(&mut st, Ctx::Pump, true, &mut captured);
    assert_eq!(st.pending_raw_n, 2);
    let mut released = false;
    st.suppress_repeat.fill(true);
    let start = st.events.borrow().len();
    for (flags, count) in [(0x300, 0), (0x300, 0), (0, 0), (0x100, 1), (0x300, 2)] {
        KEY.set(Some(kbd_policy::KbdPolicyKey { sc_down_repeat: flags, ..Default::default() }));
        loop {
            match raw_keyboard::next(&mut st, Ctx::Wait, true, &mut captured) {
                raw_keyboard::Step::End => break,
                raw_keyboard::Step::Consumed => continue,
                raw_keyboard::Step::Deliver(scan, down, _, _, _) => {
                    released |= scan == 0 && !down;
                    excl::deliver_window_key(&mut st, 1, 12, scan, down, 0, 0);
                }
            }
        }
        assert_eq!(st.events.borrow().len() - start, count);
    }
    assert!(released); // excl drops breaks without a matching window make.
    let keys: Vec<_> = st.events.borrow()[start..].iter()
        .map(|e| (e.window, e.kind, e.payload[0], e.sub)).collect();
    assert_eq!(keys, [(12, GUI_EV_KEY, 0, 1), (12, GUI_EV_KEY, 0, 1)]);
    POLICY.set(false);

    cursor::install(&mut st);
    cursor::show(&mut st);
    st.drag_index = 1;
    FLAGS.set(excl::MOUSE);
    excl::observe(&mut st);
    excl::settle(&mut st);
    assert_eq!(st.drag_index, -1);
    assert!(!st.cursor.shown);
    gx::CALLS.with(|c| assert_eq!(c.take(), [(2,0,0),(1,0,0),(0,0,0)]));
    FLAGS.set(0);
    excl::observe(&mut st);
    excl::settle(&mut st);
    excl::restore_mouse_baseline(&mut st, 0, 0, 0);
    assert!(st.cursor.shown);
    gx::CALLS.with(|c| assert_eq!(c.take(), [(2,0,0),(1,0,0)]));

}

#[cfg(legacy_gui)]
#[path = "../../../../userland/gshell/src/pump.rs"]
mod pump;

#[cfg(legacy_gui)]
#[path = "../../../../userland/rust/t5a_display/src/launch.rs"]
mod launch;

#[cfg(legacy_gui)]
fn escape_delivery() {
    use kbd_policy::*;
    let mut st = window_state();
    st.space.set(16);
    POLICY.set(true);
    excl::observe(&mut st);
    excl::settle(&mut st);
    fullscreen::ACTIVE.set(true);
    fullscreen::OWNER.set(5);
    fullscreen::TAIL.set(5);
    let press = KBD_POLICY_SC_DOWN;
    let repeat = press | KBD_POLICY_SC_REPEAT;
    let send = |st: &mut GuiState, flags, keysym| {
        KEY.set(Some(KbdPolicyKey {
            sc_down_repeat: flags, keysym, kind: KBD_POLICY_KIND_CHAR, ..Default::default()
        }));
        input::capture_keyboard_observed(st, Ctx::Pump);
    };
    let mut attach = launch::Attach::new(1);
    let mut cancels = 0;
    let mut observe = |st: &GuiState| {
        let mut trace = Vec::new();
        for e in st.events.take() {
            assert_eq!(e.window, 10);
            trace.push((e.kind, e.sub, e.payload[0]));
            if e.kind == GUI_EV_KEY && e.sub == 1 && e.payload[0] == 0 && attach.escape(&mut launch::Paste::new()) {
                cancels += 1;
            }
        }
        (trace, cancels)
    };
    send(&mut st, press | 0x1d, b'a' as u32);
    for flags in [press, repeat, 0] { send(&mut st, flags, 27); }
    assert_eq!(observe(&st), (vec![
        (GUI_EV_KEY, 1, 0x1d), (GUI_EV_TEXT, 1, b'a'), (GUI_EV_TEXT, 1, 27)
    ], 0));

    fullscreen::ACTIVE.set(false);
    st.suppress_repeat.fill(true);
    send(&mut st, repeat, 27);
    assert_eq!(observe(&st), (vec![], 0));
    send(&mut st, press, 27);
    send(&mut st, 0, 27);
    assert_eq!(observe(&st), (vec![(GUI_EV_KEY, 1, 0), (GUI_EV_KEY, 0, 0)], 1));
}

#[cfg(legacy_gui)]
fn main() {
    if std::env::args().nth(1).as_deref() == Some("escape") { return escape_delivery(); }
    if std::env::args().nth(1).as_deref() == Some("focus") {
        focus_batches();
        return;
    }
    let expected = std::env::args().nth(1).unwrap().as_bytes()[0];
    let raw: i32 = std::env::args().nth(2).unwrap().parse().unwrap();
    let fields: Vec<u32> = std::env::args().skip(3).map(|s| s.parse().unwrap()).collect();
    if !fields.is_empty() {
        let words: [u32; 12] = fields[..12].try_into().unwrap();
        KEY.set(Some(unsafe { core::mem::transmute(words) }));
        POLICY.set(true);
    }
    wm::g().space.set(8);
    RAW.with(|q| q.borrow_mut().push_back(raw));
    pump::gshell_gui_pump();
    pump::gshell_gui_pump();
    let events = wm::g().events.borrow();
    assert_eq!(events.len(), 2);
    let (key, text) = (&events[0], &events[1]);
    assert_eq!((key.window, key.kind, key.sub, key.payload[0]), (10, GUI_EV_KEY, 1, 0x1d));
    assert_eq!((text.window, text.kind, text.sub, text.payload[0]), (10, GUI_EV_TEXT, 1, expected));
    drop(events);
    if POLICY.get() {
        let st = wm::g();
        let mut captured = false;
        let key = kbd_policy::KbdPolicyKey {
            sc_down_repeat: 0x1ff, keysym: b'q' as u32, ..Default::default()
        };
        KEY.set(Some(key));
        pump::gshell_gui_pump();
        let events = st.events.borrow();
        assert_eq!(events.len(), 3);
        assert_eq!((events[2].kind, events[2].payload[0]), (GUI_EV_TEXT, b'q'));
        drop(events);
        KEY.set(Some(kbd_policy::KbdPolicyKey {action: kbd_policy::KBD_POLICY_ACTION_SWITCH_APP, ..key}));
        assert!(matches!(raw_keyboard::next(st, Ctx::Wait, true, &mut captured),
                         raw_keyboard::Step::Consumed));
        assert_eq!(st.switches, 1);
        assert_eq!(st.events.borrow().len(), 3);
        st.events.take();
        st.front = 0;
        st.space.set(16);
        for event in fields[12..].chunks_exact(12) {
            let words: [u32; 12] = event.try_into().unwrap();
            KEY.set(Some(unsafe { core::mem::transmute(words) }));
            pump::gshell_gui_pump();
        }
        let events = st.events.borrow();
        let byte = if expected == b'A' { b'c' } else { 3 };
        assert_eq!(events.len(), if byte == 3 { 2 } else { 3 });
        assert_eq!((events[0].kind, events[0].sub, events[0].payload[1]), (GUI_EV_KEY, 1, byte));
        if byte != 3 { assert_eq!((events[1].kind, events[1].payload[0]), (GUI_EV_TEXT, byte)); }
        let last = events.last().unwrap();
        assert_eq!((last.kind, last.sub, last.payload[0]), (GUI_EV_KEY, 0, 0x2b));
    }

}

#[cfg(legacy_gui)]
fn focus_batches() {
    use std::io::Read;
    let mut bytes = Vec::new();
    std::io::stdin().read_to_end(&mut bytes).unwrap();
    let mut words = bytes.chunks_exact(4).map(|w| i32::from_le_bytes(w.try_into().unwrap()));
    let st = wm::g();
    POLICY.set(true);
    // Other phases use the existing sole front window.
    st.windows[1].id = 0;
    #[derive(Clone, Copy, PartialEq)]
    enum Phase { Before, Acquire, ExclusiveChord, Released, Full, SingleSwitch, Reset, Unmapped, ReleaseBeforePump }
    use Phase::*;
    let mut switches = 0;
    for phase in [Before, Acquire, ExclusiveChord, Released, Full, SingleSwitch, Reset, Unmapped, ReleaseBeforePump] {
        let exclusive = matches!(phase, Acquire | ExclusiveChord);
        FLAGS.set(if exclusive { excl::KBD } else { 0 });
        if phase == ReleaseBeforePump {
            RAW.with(|q| q.borrow_mut().extend(words.by_ref().take(4)));
            RELEASED.set(4);
        }
        loop {
            let rc = words.next().unwrap();
            if rc != 1 {
                assert_eq!(rc, if exclusive { ffi::OS32_ERR_BUSY } else { 0 });
                break;
            }
            let data: [u32; 12] = std::array::from_fn(|_| words.next().unwrap() as u32);
            BATCH.with(|q| q.borrow_mut().push_back(unsafe { core::mem::transmute(data) }));
        }
        for raw in words.by_ref() {
            if raw == -1 { break; }
            RAW.with(|q| q.borrow_mut().push_back(raw));
        }
        if phase == Acquire { RAW.with(|q| assert!(q.borrow().is_empty())); }
        st.space.set(512);
        excl::observe(st);
        excl::settle(st);
        if phase == ReleaseBeforePump {
            pump::gshell_gui_pump();
            input::capture_keyboard(st, Ctx::Wait);
            input::capture_keyboard(st, Ctx::Wait);
            switches += 2;
        } else if matches!(phase, Before | ExclusiveChord | SingleSwitch) {
            input::capture_keyboard(st, Ctx::Wait);
            switches += 1;
        } else {
            pump::gshell_gui_pump();
            pump::gshell_gui_pump();
        }
        let events = st.events.take();
        assert!(events.iter().all(|e| e.window == 10));
        match phase {
            Released => {
                assert_eq!(events.len(), 2);
                assert_eq!((events[0].kind, events[0].sub, events[0].payload[0]), (GUI_EV_KEY, 1, 0x1d));
                assert_eq!((events[1].kind, events[1].payload[0]), (GUI_EV_TEXT, b'a'));
            }
            Full => {
                assert_eq!(events.len(), 255);
                for pair in events[..254].chunks_exact(2) {
                    assert_eq!((pair[0].kind, pair[0].sub, pair[0].payload[0]), (GUI_EV_KEY, 1, 0x1d));
                    assert_eq!((pair[1].kind, pair[1].payload[0]), (GUI_EV_TEXT, b'a'));
                }
                assert_eq!((events[254].kind, events[254].sub, events[254].payload[0]), (GUI_EV_KEY, 0, 0x1d));
            }
            Unmapped => {
                assert_eq!(events.len(), 1);
                assert_eq!((events[0].kind, events[0].payload[0]), (GUI_EV_TEXT, b'q'));
            }
            _ => assert!(events.is_empty()),
        }
        assert_eq!(st.switches, switches);
        RAW.with(|q| q.borrow_mut().clear());
    }
    st.windows[1] = wm::Window {owner: 2, id: 11};
    let front = st.front;
    let count = st.switches;
    FLAGS.set(excl::KBD);
    GENERATION.set(words.next().unwrap() as u32);
    ACQUIRE_GEN.set(words.next().unwrap() as u32);
    assert_eq!(words.next(), Some(ffi::OS32_ERR_BUSY));
    for raw in words.by_ref().take_while(|&raw| raw >= 0) {
        RAW.with(|q| q.borrow_mut().push_back(raw));
    }
    pump::gshell_gui_pump();
    assert!(st.pending_raw_n > 0);
    assert_eq!(st.switches, count);
    FLAGS.set(0);
    GENERATION.set(words.next().unwrap() as u32);
    ACQUIRE_GEN.set(words.next().unwrap() as u32);
    assert_eq!(words.next(), None);
    excl::observe(st);
    excl::settle(st);
    input::capture_keyboard(st, Ctx::Wait);
    assert_eq!((st.switches, st.front), (count, front), "switch after reacquisition without input");
    for (shift, target) in [(false, 1usize), (true, 2usize)] {
        st.front = 0;
        excl::observe(st);
        excl::settle(st);
        let count = st.switches;
        let mods = MOD_GRPH | u32::from(shift);
        let tab = kbd_policy::KbdPolicyKey {
            sc_down_repeat: 0x100 | SC_TAB as u32, physical_mods: mods,
            logical_mods: kbd_policy::KBD_POLICY_MOD_ALT, action: kbd_policy::KBD_POLICY_ACTION_SWITCH_APP,
            ..Default::default()
        };
        BATCH.with(|q| q.borrow_mut().extend([tab, kbd_policy::KbdPolicyKey {
            sc_down_repeat: SC_GRPH as u32, ..Default::default()
        }]));
        RAW.with(|q| q.borrow_mut().extend([0x100 | SC_TAB as i32 | ((mods as i32) << 9), SC_GRPH as i32]));
        input::capture_keyboard(st, Ctx::Wait);
        assert_eq!(st.front, target);
        excl::observe(st);
        excl::settle(st);
        input::capture_keyboard(st, Ctx::Wait);
        assert_eq!(st.switches, count + 1);
        RAW.with(|q| q.borrow_mut().clear());
        st.windows[2] = wm::Window {owner: 2, id: 12};
    }
}
