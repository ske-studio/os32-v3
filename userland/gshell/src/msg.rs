// Every entry includes a trailing NUL for the C lookup interface.
pub struct Msg(u32, &'static [u8]);

pub mod m {
    use super::Msg;
    include!(concat!(env!("OUT_DIR"), "/msg_gshell.rs"));
}

#[cfg(target_os = "none")]
extern "C" {
    fn malloc(size: usize) -> *mut u8;
    fn os32_msg_bind(scope: *const u8, alloc: unsafe extern "C" fn(usize) -> *mut u8, cap: usize);
    fn os32_msg_load() -> i32;
    fn os32_msg(id: u32, en: *const u8) -> *const u8;
}

pub fn init() {
    #[cfg(target_os = "none")]
    unsafe {
        os32_msg_bind(b"app:gshell\0".as_ptr(), malloc, m::BUF_BYTES);
        os32_msg_load();
    }
}

pub fn tr0(msg: Msg) -> &'static [u8] {
    #[cfg(target_os = "none")]
    unsafe {
        // Both the original and the loaded table live until gshell exits.
        let p = os32_msg(msg.0, msg.1.as_ptr());
        core::ffi::CStr::from_ptr(p.cast()).to_bytes_with_nul()
    }
    #[cfg(not(target_os = "none"))]
    msg.1
}

pub fn width(label: &[u8]) -> i32 {
    let mut i = 0;
    let mut pixels = 0;
    while i < label.len() && label[i] != 0 {
        let (len, cp) = crate::chrome::utf8_next(label, i);
        pixels += if (0x20..=0x7e).contains(&cp) {
            crate::text::ANK_W
        } else {
            crate::text::advance(cp)
        };
        i += len;
    }
    pixels
}
