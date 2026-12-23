// Each GUI process binds its own generated catalogue once, before creating widgets.
pub struct Msg(u32, &'static [u8]);

pub mod m {
    use super::Msg;
    include!(concat!(env!("OUT_DIR"), "/msg_", env!("CARGO_PKG_NAME"), ".rs"));
}

extern "C" {
    fn malloc(size: usize) -> *mut u8;
    fn os32_msg_bind(scope: *const u8, alloc: unsafe extern "C" fn(usize) -> *mut u8, cap: usize);
    fn os32_msg_load() -> i32;
    fn os32_msg(id: u32, en: *const u8) -> *const u8;
}

pub fn init() {
    let scope = concat!("app:", env!("CARGO_PKG_NAME"), "\0");
    unsafe {
        os32_msg_bind(scope.as_ptr(), malloc, m::BUF_BYTES);
        os32_msg_load();
    }
}

pub fn tr(msg: Msg) -> &'static [u8] {
    // The loaded table and the fallback literals live until process exit.
    unsafe {
        let p = os32_msg(msg.0, msg.1.as_ptr());
        core::ffi::CStr::from_ptr(p.cast()).to_bytes()
    }
}
