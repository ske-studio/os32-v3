// 実物の配送とリングを、窓一つと WM 用の読み口で動かす。
extern crate self as os32api;
#[path = "../../../../sdk/rust/os32api/src/gui/proto.rs"]
pub mod proto;
pub mod gui { pub use crate::proto; }
#[path = "../../../../userland/gshell/src/ring.rs"]
mod ring;
#[path = "../../../../userland/gshell/src/wheel.rs"]
mod wheel;

use std::cell::{Cell, UnsafeCell};
use proto::*;
use wheel::{route, Dest::*, Scene};

mod av {
    pub struct IN2_MouseState { pub dx: i32, pub dy: i32, pub buttons: u32, pub wheel: i32 }
}
thread_local! { static DELTA: Cell<i32> = Cell::new(0); }
struct Api { in2_mouse_state: fn(&mut av::IN2_MouseState) -> i32 }
fn api() -> Api {
    Api { in2_mouse_state: |m| { m.wheel = DELTA.with(|d| d.replace(0)); 0 } }
}
mod wm {
    use super::*;
    pub struct GuiState {
        pub windows: [Window; 1], pub drag_index: i32, pub wheel_acc: i32,
        pub header: Cell<GuiSlotHeader>, pub events: UnsafeCell<[GuiEvent; GUI_RING_CAPACITY]>,
    }
    pub struct Window { pub sent: Option<(u32, u16)> }
    impl Window {
        pub fn id(&self, _: usize) -> u32 { 42 }
        pub fn client_rect_screen(&self) -> Rect { Rect }
    }
    impl GuiState {
        pub fn front_popup(&self) -> Option<usize> { None }
        pub fn win_by_id(&self, _: u32) -> Option<usize> { Some(0) }
        pub fn hit_window(&self, _: i32, _: i32) -> Option<usize> { Some(0) }
    }
}
use wm::*;
struct Rect;
impl Rect { fn contains(&self, _: i32, _: i32) -> bool { true } }
mod slot {
    use super::*;
    pub fn read_header(st: &GuiState, _: usize) -> GuiSlotHeader { st.header.get() }
    pub fn write_header(st: &GuiState, _: usize, h: &GuiSlotHeader) { st.header.set(*h); }
    pub fn ring_ptr(st: &GuiState, _: usize) -> *mut u8 { st.events.get().cast() }
}
mod input {
    use super::*;
    pub struct Ctx;
    impl Ctx { pub fn wm_ui(self) -> bool { true } }
    pub struct Target { pub slot: usize, pub win_id: u32, pub cox: i32, pub coy: i32 }
    pub fn target_of(_: &GuiState, win_id: u32) -> Option<Target> {
        Some(Target { slot: 0, win_id, cox: 10, coy: 20 })
    }
    pub fn next_serial(_: &mut GuiState, _: usize) -> u16 { 1 }
}
mod excl {
    pub use crate::ring::append as append_delivery;
    pub fn retry_pending(_: &super::GuiState, _: usize) -> bool { false }
}
mod kbdnav { pub fn request_close(_: &mut super::GuiState, _: usize) { unreachable!() } pub fn kmove_busy(_: &super::GuiState) -> bool { false } }
mod taskbar { pub fn hit(_: &super::GuiState, _: i32, _: i32) -> bool { false } }
mod modal {
    pub fn is_open() -> bool { false }
    pub fn over_list(_: i32, _: i32) -> bool { false }
    pub fn on_wheel(_: &mut super::GuiState, _: i32, _: i32, _: i32) { unreachable!() }
}
mod startmenu {
    pub fn is_open() -> bool { false }
    pub fn rect() -> super::Rect { super::Rect }
    pub fn on_wheel(_: &mut super::GuiState, _: i32) { unreachable!() }
}

fn main() {
    let mut s = Scene::default();
    assert_eq!(route(&s), Drop, "desktop");
    s.hit = Some((2, false));
    assert_eq!(route(&s), Drop, "frame");
    s.hit = Some((2, true));
    assert_eq!(route(&s), App(2), "pump client");
    s.wm_ui = true;
    assert_eq!(route(&s), App(2), "client");
    s.taskbar = true;
    assert_eq!(route(&s), Drop, "taskbar");
    s.menu = Some(false);
    assert_eq!(route(&s), Drop, "outside menu");
    s.menu = Some(true);
    assert_eq!(route(&s), Menu, "menu");
    s.modal = Some(false);
    assert_eq!(route(&s), Drop, "wheel routed past modal");
    s.modal = Some(true);
    assert_eq!(route(&s), Modal, "modal list");
    s.wm_ui = false;
    assert_eq!(route(&s), Hold, "pump modal");
    s.modal = None;
    assert_eq!(route(&s), Hold, "pump menu");
    s.busy = true;
    assert_eq!(route(&s), Drop, "drag");
    s.busy = false;
    s.gated = true;
    assert_eq!(route(&s), Drop, "mouse gate");

    let mut st = GuiState {
        windows: [Window { sent: None }], drag_index: -1, wheel_acc: 5,
        header: Cell::new(unsafe { std::mem::zeroed() }),
        events: UnsafeCell::new([ring::ev_simple(0, 0, 0); GUI_RING_CAPACITY]),
    };
    DELTA.with(|d| d.set(4));
    wheel::discard(&mut st);
    wheel::read(&mut st);
    assert_eq!(st.wheel_acc, 0, "stale wheel");
    for (x, y, delta) in [(12, 24, -2), (12, 24, 1), (13, 24, 1), (13, 25, 2)] {
        DELTA.with(|d| d.set(delta));
        wheel::read(&mut st);
        wheel::dispatch(&mut st, input::Ctx, x, y, false);
        assert_eq!(st.wheel_acc, 0, "wheel replay");
    }
    assert_eq!(ring::pending(&st, 0), 3, "wheel folded across positions");
    assert!(ring::append(&st, 0, &ring::ev_wheel(43, 3, 5, 1, 5)));
    assert_eq!(ring::pending(&st, 0), 4, "wheel folded across windows");
    let events = st.events.get_mut();
    for (ev, expected) in events.iter().zip([(2, 4, -3), (3, 4, 3), (3, 5, 6)]) {
        let w = ev.wheel();
        assert_eq!((ev.kind, ev.window, ev.sub, w._pad), (GUI_EV_WHEEL, 42, 0, [0; 2]));
        assert_eq!((w.x, w.y, w.lines), expected, "wheel line count");
    }
}
