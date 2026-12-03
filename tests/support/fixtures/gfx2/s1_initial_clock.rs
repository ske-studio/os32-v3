// Exercise the diagnostic file reader with the bytes produced by the host tool.
extern crate self as os32api;
use std::{ffi::CStr, fs::File, io::Read, sync::Mutex};
#[path = "../../../../userland/gshell/src/s1_initial_clock.rs"]
mod s1_initial_clock;
use s1_initial_clock::Initial;
#[path = "../../../../userland/gshell/src/s1_phases.rs"]
mod phases;

static mut TICK: u64 = 0;
static mut READS: u32 = 0;
fn now() -> Option<u64> {
    unsafe { READS += 1; Some(TICK) }
}

fn check_phases() {
    phases::enter(phases::CLIENT);
    assert_eq!(unsafe { READS }, 0, "inactive sample read the clock");
    phases::begin(Some(0));
    unsafe { TICK = 2; }
    phases::enter(phases::CLIENT);
    unsafe { TICK = 5; }
    phases::wm(|| {
        unsafe { TICK = 11; } // WM redraw before present
        let caller = phases::enter(phases::PRESENT);
        unsafe { TICK = 14; }
        phases::enter(caller);
        unsafe { TICK = 15; }
    });
    unsafe { TICK = 19; }
    let caller = phases::enter(phases::HALT);
    unsafe { TICK = 21; }
    phases::enter(caller);
    assert_eq!(phases::end(Some(23)), Some([9, 9, 2, 3]), "WM redraw timing");
}

struct Api {
    sys_open: unsafe fn(*const u8, i32) -> i32,
    sys_read: unsafe fn(i32, *mut u8, usize) -> i32,
    sys_close: unsafe fn(i32),
}

static FILE: Mutex<Option<File>> = Mutex::new(None);
unsafe fn open(name: *const u8, flags: i32) -> i32 {
    assert_eq!(CStr::from_ptr(name.cast()).to_bytes(), b"/s1clock.bin");
    assert_eq!(flags, 0);
    let file = File::open("s1clock.bin").ok();
    let fd = if file.is_some() { 3 } else { -1 };
    *FILE.lock().unwrap() = file;
    fd
}
unsafe fn read(fd: i32, dst: *mut u8, len: usize) -> i32 {
    assert_eq!(fd, 3);
    FILE.lock().unwrap().as_mut().unwrap().read(std::slice::from_raw_parts_mut(dst, len)).unwrap() as i32
}
unsafe fn close(fd: i32) {
    assert_eq!(fd, 3);
    FILE.lock().unwrap().take();
}
fn api() -> Api { Api { sys_open: open, sys_read: read, sys_close: close } }

fn main() {
    check_phases();
    let path = b"/s1clock.bin\0".as_ptr();
    let mut clock = Initial::Unread;
    let before = 8 * 3600 + 40 * 60;
    assert_eq!(clock.initial_time(|| before), Some(before));
    assert!(!clock.matches_replay(-1), "accepted missing replay");
    std::fs::copy("record.bin", "s1clock.bin").unwrap();
    let mut replay = Initial::Unread;
    assert_eq!(replay.initial_time(|| before + 3600), Some(before), "initial replay consulted RTC");
    assert_eq!(replay.initial_time(|| before + 7200), Some(before));
    let fd = unsafe { open(path, 0) };
    assert!(replay.matches_replay(fd));
    let mut update = [0u8; 8];
    assert_eq!(unsafe { read(fd, update.as_mut_ptr(), 8) }, 8);
    assert_eq!(update, [1, 0, 0, 0, 123, 0, 0, 0]);
    unsafe { close(fd); }
    for bad in [&b""[..], b"S1C1", b"BAD!\0\0\0\0"] {
        std::fs::write("s1clock.bin", bad).unwrap();
        let mut invalid = Initial::Unread;
        assert_eq!(invalid.initial_time(|| before), None);
        let fd = unsafe { open(path, 0) };
        assert!(!invalid.matches_replay(fd));
        unsafe { close(fd); }
    }
}
