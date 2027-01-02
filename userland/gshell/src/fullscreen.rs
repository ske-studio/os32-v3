//! 画面取得から内部80の通知を top-level で処理するまで、WM の描画を止める。
use crate::{gx, wm};

struct Fs {
    /// 予約から終了処理まで。
    active: bool,
    taken: bool,
    /// 入力を向ける全画面の子 (0 = 起動中で ID がまだ分からない)。
    owner: i32,
    reservation: bool,
    restored: bool,
    released: bool,
    notify: bool,
    exit: (bool, i32, i32),
}

impl Fs {
    const NEW: Fs = Fs {
        active: false,
        taken: false,
        owner: 0,
        reservation: false,
        restored: false,
        released: false,
        notify: false,
        exit: (false, 0, 0),
    };
}

struct FsCell(core::cell::UnsafeCell<Fs>);
unsafe impl Sync for FsCell {}
static FS: FsCell = FsCell(core::cell::UnsafeCell::new(Fs::NEW));

#[inline]
fn f() -> &'static mut Fs {
    unsafe { &mut *FS.0.get() }
}

/// 全画面モード中か。**描画の門はすべてこれ 1 つを見る**。
#[inline]
pub fn active() -> bool {
    f().taken
}

/// ポンプと子から戻った時に、予約した子の画面取得を確認する。
pub fn notice() {
    let fs = f();
    if fs.active && !fs.taken && gx::screen_owner() > crate::multiapp::APP_ID_SHELL {
        fs.taken = true;
    }
}

/// 全画面の子の ID (予約中は取得前の子。0 = 全画面の子がまだ分からない)。
#[inline]
pub fn owner() -> i32 {
    let fs = f();
    if fs.active {
        fs.owner
    } else {
        0
    }
}

fn handoff_arm(enable: u32) -> i32 {
    let x = gx::current();
    unsafe { (x.table.handoff_arm)(x.a, enable) }
}

pub fn reserve(st: &mut wm::GuiState) -> Result<(), i32> {
    if f().reservation {
        return Err(crate::ffi::OS32_ERR_BUSY);
    }
    let rc = wm::flush_screen_dirty(st);
    if rc < 0 { return Err(rc); }
    wm::queue_present(st, wm::Rect::new(0, 0, st.screen_w, st.screen_h));
    let rc = wm::flush_present();
    if rc < 0 { return Err(rc); }
    let rc = gx::quiesce();
    if rc < 0 { return Err(rc); }
    let rc = handoff_arm(1);
    if rc < 0 { return Err(rc); }
    *f() = Fs { active: true, reservation: true, ..Fs::NEW };
    Ok(())
}

pub fn notify_on_failure(enable: bool) {
    f().notify = enable;
}

pub fn launch_failed() -> bool {
    let fs = f();
    // OWNER_EXIT の下位 2 バイトは EXEC_KIND と終了値。
    fs.notify && fs.released && !fs.restored &&
        matches!(fs.exit, (false, 1, 1..) | (false, 2, _))
}

pub fn take_result() -> (bool, i32, i32) {
    core::mem::take(&mut f().exit)
}

pub fn parent_restored(owner: i32, arg: u32) {
    let fs = f();
    // park 前は owner が未確定。親を復元した通知自体が子を特定する。
    if !fs.active || (fs.owner != 0 && fs.owner != owner) { return; }
    fs.exit = (true, arg as u8 as i32, (arg >> 8) as u8 as i32);
    fs.reservation = false;
    fs.restored = true;
    fs.taken = true;
}

pub fn launch_returned(rc: i32) {
    let fs = f();
    if !fs.reservation { return; } // park 前に実復元済み
    if rc < 0 {
        handoff_arm(0);
        *fs = Fs::NEW;
    } else if rc == 0 {
        fs.reservation = false;
        fs.released = true;
    } else {
        fs.owner = rc;
    }
}

pub fn child_exited(owner: i32, arg: u32) {
    let fs = f();
    if fs.reservation && fs.owner == 0 {
        // park 前は ID が未確定。予約の解除は launch_returned に任せる。
        fs.exit = (false, arg as u8 as i32, (arg >> 8) as u8 as i32);
    } else if fs.active && fs.owner == owner {
        fs.exit = (false, arg as u8 as i32, (arg >> 8) as u8 as i32);
        fs.reservation = false;
        fs.released = true;
    }
}

pub fn restore_pending() -> bool {
    let fs = f();
    fs.active && !fs.reservation && (fs.restored || fs.released)
}

/// 取り直しに失敗した DRAW には CUI へ抜けるまで触れない。
pub fn restore_failed() {
    let fs = f();
    fs.active = true;
    fs.taken = true;
}

/// [`observe`] が見つけた変化。
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Change {
    /// 全画面ではない (ふだん)。
    None,
    /// 予約中または全画面中。描画は active() で判断する。
    Fullscreen,
    /// 所有者が WM に戻った。呼ぶ側が復帰処理を行う。
    Restored,
}

pub fn observe(quit: bool) -> Change {
    notice();
    let fs = f();
    if !fs.active { return Change::None; }
    if quit { return Change::Fullscreen; }
    if fs.restored {
        *fs = Fs { exit: fs.exit, ..Fs::NEW };
        Change::Restored
    } else if fs.released {
        *fs = Fs { exit: fs.exit, ..Fs::NEW };
        Change::None
    } else {
        Change::Fullscreen
    }
}
