extern crate self as os32api;

#[path = "../../../../userland/gshell/src/fullscreen.rs"]
mod fullscreen;

use std::cell::{Cell, RefCell};

thread_local! {
    static OWNER: Cell<i32> = const { Cell::new(1) };
    static EXEC_RC: Cell<i32> = const { Cell::new(2) };
    static SUSPEND_ERROR: Cell<i32> = const { Cell::new(0) };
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
    gfx_screen_owner: unsafe extern "C" fn() -> i32,
    exec_start: unsafe extern "C" fn(*const u8) -> i32,
    get_tick: unsafe extern "C" fn() -> u32,
}
unsafe extern "C" fn screen_owner() -> i32 { OWNER.get() }
unsafe extern "C" fn exec_start(_: *const u8) -> i32 {
    record("exec");
    let rc = EXEC_RC.get();
    if rc == 0 {
        // The kernel reclaims a child that exits before its first park.
        ARMED.set(false);
        gshell_gui_handler(80, 0, 2);
    }
    rc
}
unsafe extern "C" fn get_tick() -> u32 { 0 }
pub fn api() -> &'static Api { &Api { gfx_screen_owner: screen_owner, exec_start, get_tick } }

mod wm {
    pub struct GuiState { pub inited: bool, pub now: u32, pub quit: bool, pub abort_seen: bool }
    pub fn g() -> &'static mut GuiState {
        static mut STATE: GuiState = GuiState { inited: true, now: 0, quit: false, abort_seen: false };
        unsafe { &mut *core::ptr::addr_of_mut!(STATE) }
    }
    impl GuiState {
        pub fn reclaim_owner(&mut self, _: i32) {}
        pub fn slot_of_owner(&self, _: i32) -> Option<usize> { None }
    }
    pub fn save_palette() -> [u8; 48] { [7; 48] }
}
mod cursor { pub fn hide(_: &mut super::wm::GuiState) {} }
mod os32x {
    pub enum Kind { CuiOnly, FullScreen, Plain }
    pub fn classify_path(_: &[u8; 256]) -> Kind { Kind::FullScreen }
}
mod multiapp {
    pub const APP_ID_SHELL: i32 = 1;
    pub fn begin_start() {}
    pub fn end_start(_: i32) {}
    pub fn on_owner_exit(_: i32) {}
}
mod modal { pub fn reclaim_owner(_: &mut super::wm::GuiState, _: i32) {} }
mod visible { pub fn recompute_and_expose(_: &mut super::wm::GuiState) {} }
mod input {
    pub fn discard_stop(_: &mut super::wm::GuiState) {}
    pub fn focus_after_exit(_: &mut super::wm::GuiState, _: i32) {}
}
mod session {
    pub fn clear() {}
    pub fn reclaim_owner(_: i32) {}
    pub fn set_wm(_: &mut super::wm::GuiState, _: i32, _: &[u8]) -> i32 {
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
    pub struct ShellService {
        pub gfx_table_get: unsafe extern "C" fn(u32, u32, *mut *const WmGfx) -> i32,
    }
    unsafe extern "C" fn arm(a: u32, enable: u32) -> i32 {
        assert_eq!(a, 2);
        super::record(if enable == 1 { "arm" } else { "cancel" });
        super::ARMED.set(enable == 1);
        0
    }
    static TABLE: WmGfx = WmGfx { handoff_arm: arm };
    unsafe extern "C" fn get(v: u32, n: u32, out: *mut *const WmGfx) -> i32 {
        assert_eq!((v, n), (1, 140));
        unsafe { *out = &TABLE; }
        0
    }
    pub fn shell_service() -> Option<&'static ShellService> {
        Some(&ShellService { gfx_table_get: get })
    }
}

#[no_mangle]
extern "C" fn libos32gfx_active_adapter() -> i32 { 2 }
#[no_mangle]
extern "C" fn libos32gfx_attach_checked() -> i32 { record("attach"); 0 }
#[no_mangle]
extern "C" fn test_event(event: i32) -> i32 {
    record(match event { 1 => "flush", 2 => "unlock", 3 => "detach", _ => unreachable!() });
    if SUSPEND_ERROR.get() == event { -1 } else { 0 }
}
extern "C" { fn test_lease(); }

#[derive(Clone, Copy, PartialEq, Eq)]
enum LaunchVia { Table, Other }
fn notify_cui_only(_: &mut wm::GuiState, _: &[u8; 256]) { unreachable!() }
fn repaint_full(_: &mut wm::GuiState, _: &[u8; 48]) { record("draw"); }
fn restore_screen(st: &mut wm::GuiState, saved: &[u8; 48]) {
    fullscreen::attach();
    repaint_full(st, saved);
}

const GUI_OP_OWNER_EXIT: u32 = 80;
const GUI_OP_INIT: u32 = 1;
fn op_init(_: &mut wm::GuiState, _: i32, _: u32) -> i32 { unreachable!() }
fn lookup(_: u32) -> Option<fn(&mut wm::GuiState, i32, usize, u32) -> i32> { None }

include!(env!("GFX2_WM_BODY"));

fn launch(rc: i32) -> i32 {
    fullscreen::reset();
    unsafe { test_lease(); }
    EXEC_RC.set(rc);
    run_program(wm::g(), &[0; 256], LaunchVia::Table)
}

fn main() {
    for (step, expected) in [(1, vec!["flush"]), (2, vec!["flush", "unlock"])] {
        SUSPEND_ERROR.set(step);
        assert_eq!(launch(2), -1);
        assert_eq!(trace(), expected, "failed flush/unlock must prevent exec");
        assert!(!fullscreen::active());
    }
    SUSPEND_ERROR.set(0);
    assert_eq!(launch(-8), -8);
    assert_eq!(trace(), ["flush", "unlock", "detach", "arm", "exec", "cancel", "attach"],
               "failed launch cancels reservation");
    assert_eq!(launch(2), 2);
    assert!(ARMED.get(), "park before acquisition must keep the reservation");
    assert_eq!(trace(), ["flush", "unlock", "detach", "arm", "exec"]);
    assert!(fullscreen::active());
    assert_eq!(fullscreen::owner(), 2, "keys can reach the parked child");
    assert!(!fullscreen_restore_pending(), "a reservation is not a restore request");
    assert_eq!(run_program(wm::g(), &[0; 256], LaunchVia::Table), ffi::OS32_ERR_BUSY);
    assert!(trace().is_empty(), "a second launch must leave the WM detached");
    assert_eq!(gshell_gui_handler(80, 0, 3), 0);
    assert!(after_exec(wm::g()), "an unrelated exit must leave WM drawing closed");
    assert!(trace().is_empty());
    // The resumed child consumes the kernel reservation. The C fixture
    // checks this transition through the real legacy gfx_init entry.
    assert!(ARMED.replace(false));
    OWNER.set(2);
    assert!(after_exec(wm::g()));
    assert!(trace().is_empty(), "no WM drawing while the child owns the display");
    OWNER.set(1);
    assert!(!after_exec(wm::g()));
    assert_eq!(trace(), ["attach", "draw"]);

    assert_eq!(launch(2), 2);
    assert_eq!(trace(), ["flush", "unlock", "detach", "arm", "exec"]);
    ARMED.set(false);
    assert_eq!(gshell_gui_handler(80, 0, 2), 0);
    assert!(!after_exec(wm::g()));
    assert_eq!(trace(), ["attach", "draw"], "exit releases an unacquired reservation");

    assert_eq!(launch(0), 0);
    assert_eq!(trace(), ["flush", "unlock", "detach", "arm", "exec", "attach", "draw"],
               "an unacquired child can exit before its first park");
    assert!(!fullscreen::active());

    OWNER.set(2);
    assert_eq!(launch(2), 2);
    assert_eq!(trace(), ["flush", "unlock", "detach", "arm", "exec"]);
    assert!(fullscreen::active());
    assert_eq!(gshell_gui_handler(66, 1, 2), OS32_ERR_INVAL);
    assert!(!wm::g().quit);
    assert_eq!(gshell_gui_handler(66, 1, 1), 0);
    assert!(wm::g().quit);
    assert_eq!(trace(), ["CUI notification"]);

    OWNER.set(1);
    assert!(!after_exec(wm::g()));
    assert_eq!(trace(), ["attach", "draw"], "acquired child restoration needs no cancellation");

    // An acquired child may exit synchronously, before the first owner query.
    assert!(fullscreen::reserve(&[7; 48]).is_ok());
    assert_eq!(gshell_gui_handler(80, 1 << 31, 2), 0);
    assert!(!after_exec(wm::g()));
    assert_eq!(trace(), ["flush", "detach", "arm", "attach", "draw"],
               "synchronous restoration consumes the WM reservation");
}
