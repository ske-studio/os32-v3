extern crate self as os32api;

#[path = "../../../../userland/gshell/src/fullscreen.rs"]
mod fullscreen;

use std::cell::{Cell, RefCell};

thread_local! {
    static EXIT_ARG: Cell<u32> = const { Cell::new(0) };
    static EXEC_RC: Cell<i32> = const { Cell::new(2) };
    static FAIL_STEP: Cell<i32> = const { Cell::new(0) };
    static OWNER: Cell<i32> = const { Cell::new(1) };
    static ARMED: Cell<bool> = const { Cell::new(false) };
    static TRACE: RefCell<Vec<&'static str>> = const { RefCell::new(Vec::new()) };
}

const OS32_ERR_INVAL: i32 = -2;
const OS32_ERR_NOSYS: i32 = -10;
const RUN_REFUSED: i32 = 0;
const APP_ID_SHELL: i32 = 1;

fn record(event: &'static str) { TRACE.with(|trace| trace.borrow_mut().push(event)); }
fn trace() -> Vec<&'static str> { TRACE.with(|trace| trace.take()) }

pub struct Api {
    exec_start: unsafe extern "C" fn(*const u8) -> i32,
    get_tick: unsafe extern "C" fn() -> u32,
}
unsafe extern "C" fn exec_start(_: *const u8) -> i32 {
    record("exec");
    let rc = EXEC_RC.get();
    if rc == 0 {
        // The kernel reclaims a child that exits before its first park.
        ARMED.set(false);
        gshell_gui_handler(80, EXIT_ARG.get(), 2);
    }
    rc
}
unsafe extern "C" fn get_tick() -> u32 { 0 }

pub fn api() -> &'static Api { &Api { exec_start, get_tick } }

mod wheel {
    pub fn discard(st: &mut super::wm::GuiState) { st.wheel_acc = 0; }
}

mod wm {
    pub fn may_leave(_: &mut GuiState, next: i32) -> bool {
        assert_eq!(next, 0);
        super::record("busy");
        false
    }
    use super::gx;
    #[derive(Clone, Copy, Debug, PartialEq)]
    pub struct Rect(pub i32, pub i32, pub i32, pub i32);
    impl Rect {
        pub fn new(x:i32, y:i32, w:i32, h:i32) -> Self { Self(x,y,w,h) }
        pub fn intersect(&self, other:&Self) -> Self { assert_eq!(self, other); *self }
        pub fn is_empty(&self) -> bool { false }
    }
    include!(env!("GFX2_PRESENT"));
    pub fn flush_screen_dirty(_: &mut GuiState) -> i32 { super::test_event(4) }
    pub fn composite_full(st: &mut GuiState) {
        super::record("composite");
        super::gx::current().empty = false;
        super::cursor::show(st);
    }

    pub struct GuiState { pub screen_w: i32, pub screen_h: i32, pub inited: bool, pub now: u32, pub quit: bool, pub abort_seen: bool, pub wheel_acc: i32, pub suppress_repeat: [bool; 256] }
    pub fn g() -> &'static mut GuiState {
        static mut STATE: GuiState = GuiState { screen_w: 640, screen_h: 480, inited: true, now: 0, quit: false, abort_seen: false, wheel_acc: 0, suppress_repeat: [false; 256] };
        unsafe { &mut *core::ptr::addr_of_mut!(STATE) }
    }
    impl GuiState {
        pub fn reclaim_owner(&mut self, _: i32) {}
        pub fn slot_of_owner(&self, _: i32) -> Option<usize> { None }
    }

}
mod cursor {
    pub fn show(_: &mut super::wm::GuiState) {
        assert!(!super::fullscreen::active());
        super::record("show");
    }
    pub fn hide(st: &mut super::wm::GuiState) {
        assert!(!st.quit && !super::fullscreen::active());
    }
}
mod os32x {
    pub enum Kind { CuiOnly, FullScreen, Plain }
    pub fn classify_path(_: &[u8; 256]) -> Kind { Kind::FullScreen }
}
mod se {
    pub struct Api;
    pub fn stop(_: &mut Api) {}
}
mod multiapp {
    pub const APP_ID_SHELL: i32 = 1;
    pub fn begin_start() {}
    pub fn end_start(_: i32) {}
    pub fn on_owner_exit(_: i32) {}
}
const GUI_MODAL_OK: i32 = 1;
mod msg {
    pub mod m { pub const LAUNCH_FAILED: &[u8] = b"failure"; }
    pub fn tr0(text: &'static [u8]) -> &'static [u8] { text }
}
mod modal {
    pub mod screen { pub fn running() -> bool { false } }
    pub const WM_PURPOSE_NOTIFY: i32 = 1;
    pub fn open_wm_message(_: &mut super::wm::GuiState, _: i32, _: &[u8], _: i32) {
        panic!("unexpected launch failure dialog");
    }
    pub fn reclaim_owner(_: &mut super::wm::GuiState, _: i32) {}
}
mod window_bind {
    pub fn after_restore(_: &mut super::wm::GuiState) { super::record("bind"); }
}
mod visible { pub fn recompute_and_expose(_: &mut super::wm::GuiState) { super::record("visible"); } }
mod input {
    pub fn discard_stop(_: &mut super::wm::GuiState) {}
    pub fn focus_after_exit(_: &mut super::wm::GuiState, _: i32) {}
}
mod session {
    pub fn clear() { super::record("clear"); }
    pub fn reclaim_owner(_: i32) {}
    pub fn set_wm(st: &mut super::wm::GuiState, action: i32, _: &[u8]) -> i32 {
        assert!(st.quit && action == super::GUI_SESSION_SWITCH_CUI);
        super::record("CUI notification");
        0
    }
}
pub mod gui {
    pub mod proto {
        pub const GUI_OP_SESSION_REQUEST: u32 = 66;
        pub const GUI_SESSION_SWITCH_CUI: i32 = 1;
    }
}

mod ffi {
    pub const OS32_ERR_BUSY: i32 = -17;
    pub const OS32_ERR_NOSYS: i32 = super::OS32_ERR_NOSYS;
    pub struct WmGfx {
        pub handoff_arm: unsafe extern "C" fn(u32, u32) -> i32,
    }
    pub unsafe extern "C" fn arm(a: u32, enable: u32) -> i32 {
        assert_eq!(a, 2);
        let rc = if enable == 1 { super::test_event(5) } else { super::record("cancel"); 0 };
        super::ARMED.set(enable == 1 && rc == 0);
        rc
    }
}

mod gx {
    pub fn screen_owner() -> i32 { super::OWNER.get() }
    use super::{ffi, record, wm::Rect};
    extern "C" {
        fn gx_flush() -> i32;
        fn gx_quiesce() -> i32;
        fn gx_screen_rebind() -> i32;
    }
    pub struct Gx { pub a: u32, pub table: ffi::WmGfx, pub empty: bool, pending: bool }
    pub fn current() -> &'static mut Gx {
        static mut X: Gx = Gx { a: 2, table: ffi::WmGfx { handoff_arm: ffi::arm },
                                 empty: false, pending: false };
        unsafe { &mut *core::ptr::addr_of_mut!(X) }
    }
    pub fn queue(r: Rect) {
        assert_eq!(r, Rect(0, 0, 640, 480));
        record("queue");
        current().pending = true;
    }
    pub fn has_pending() -> bool { current().pending }
    pub fn flush() -> i32 {
        let rc = unsafe { gx_flush() };
        if rc == 0 { current().pending = false; }
        rc
    }
    pub fn quiesce() -> i32 { unsafe { gx_quiesce() } }
    pub fn rebind() -> i32 { current().empty = true; unsafe { gx_screen_rebind() } }
    pub fn fill(_: Rect, _: u8) { record("fill"); }
}

#[no_mangle]
extern "C" fn test_event(event: i32) -> i32 {
    record(["", "flush", "quiesce", "rebind", "dirty", "arm"][event as usize]);
    if FAIL_STEP.get() == event { -event } else { 0 }
}

use gui::proto::GUI_SESSION_SWITCH_CUI;
#[derive(Clone, Copy, PartialEq, Eq)]
enum LaunchVia { Table, Wm }
fn notify_cui_only(_: &mut wm::GuiState, _: &[u8; 256]) { unreachable!() }
const GUI_OP_OWNER_EXIT: u32 = 80;
const GUI_OP_INIT: u32 = 1;
fn op_init(_: &mut wm::GuiState, _: i32, _: u32) -> i32 { unreachable!() }
fn lookup(_: u32) -> Option<fn(&mut wm::GuiState, i32, usize, u32) -> i32> { None }

include!(env!("GFX2_WM_BODY"));

fn launch(rc: i32) -> i32 {
    EXEC_RC.set(rc);
    run_program(wm::g(), &[0; 256], LaunchVia::Table)
}

fn drawing(expected: bool) {
    wm::queue_present(wm::g(), wm::Rect(0, 0, 640, 480));
    assert_eq!(wm::flush_present(), 0);
    assert_eq!(trace(), if expected { vec!["queue", "flush"] } else { vec![] });
}

fn park() {
    assert_eq!(launch(2), 2);
    assert_eq!(trace(), ["dirty", "queue", "flush", "quiesce", "arm", "exec"]);
    assert!(ARMED.get());
    assert_eq!(fullscreen::owner(), 2);
    assert!(!fullscreen_restore_pending());
    drawing(true);
    OWNER.set(2);
    after_exec(wm::g());
    drawing(false);
}

fn exit(arg: u32) {
    OWNER.set(1);
    ARMED.set(false);
    assert_eq!(gshell_gui_handler(80, arg, 2), 0);
    assert_eq!(trace(), ["visible"]);
    assert!(fullscreen_restore_pending());
}

fn main() {
    assert_eq!(run_program(wm::g(), &[0; 256], LaunchVia::Wm), RUN_REFUSED);
    assert_eq!(trace(), ["busy"]);
    if std::env::args().nth(1).unwrap() == "fault" {
        park();
        assert_eq!(gshell_gui_handler(66, 1, 2), OS32_ERR_INVAL);
        assert!(!wm::g().quit);
        assert_eq!(gshell_gui_handler(66, 1, 1), 0);
        assert_eq!(trace(), ["clear", "CUI notification"]);
        exit(0);
        assert!(after_exec(wm::g()));
        drawing(false);
        return;
    }
    let order = ["dirty", "queue", "flush", "quiesce", "arm", "exec"];
    for (step, n) in [(4, 1), (1, 3), (2, 4), (5, 5)] {
        FAIL_STEP.set(step);
        assert_eq!(launch(2), -step);
        assert_eq!(trace(), &order[..n]);
        FAIL_STEP.set(0);
        drawing(true);
    }
    assert_eq!(launch(-8), -8);
    assert_eq!(trace(), ["dirty", "queue", "flush", "quiesce", "arm", "exec", "cancel"]);
    drawing(true);
    park();
    assert_eq!(launch(3), ffi::OS32_ERR_BUSY);
    assert!(trace().is_empty());
    assert_eq!(gshell_gui_handler(80, 0, 3), 0);
    assert_eq!(trace(), ["visible"]);
    assert!(after_exec(wm::g()));
    assert!(!wm::g().suppress_repeat[0]);
    wm::g().wheel_acc = 2;
    drawing(false);
    exit(0);
    assert!(!after_exec(wm::g()));
    assert_eq!(wm::g().wheel_acc, 0, "wheel after fullscreen");
    assert!(wm::g().suppress_repeat[0]);
    assert!(trace().is_empty());
    drawing(true);

    assert_eq!(launch(0), 0);
    assert_eq!(trace(), ["dirty", "queue", "flush", "quiesce", "arm", "exec", "visible"]);
    drawing(true);
    EXIT_ARG.set(1 << 31);
    wm::g().suppress_repeat.fill(false);
    assert_eq!(launch(0), 0);
    assert_eq!(trace(), ["dirty", "queue", "flush", "quiesce", "arm", "exec", "visible",
                         "rebind", "visible", "composite", "show", "bind"]);
    drawing(true);
    assert!(wm::g().suppress_repeat[0]);

    park();
    exit(1 << 31);
    assert_eq!(launch(-8), -8);
    assert!(!after_exec(wm::g()));
    assert_eq!(trace(), ["rebind", "visible", "composite", "show", "bind", "dirty", "queue", "flush",
                         "quiesce", "arm", "exec", "cancel"]);
    assert!(!gx::current().empty);
    drawing(true);

    park();
    exit(1 << 31);
    FAIL_STEP.set(3);
    assert!(after_exec(wm::g()));
    assert!(wm::g().quit);
    assert!(launch(3) < 0);
    assert!(after_exec(wm::g()));
    assert_eq!(trace(), ["rebind", "clear", "CUI notification"]);
    drawing(false);
}
