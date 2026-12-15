#![no_std]
#![no_main]

mod body;

use core::fmt::{self, Write};
use os32api::{api, gfx2::*, KernelAPI, ATTR_WHITE};

struct Console;
impl Write for Console {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        for ch in s.bytes() { unsafe { (api().shell_putchar)(ch, ATTR_WHITE) } }
        Ok(())
    }
}

#[no_mangle]
pub unsafe extern "C" fn main(_: i32, _: *const *const u8, kernel: *mut KernelAPI) -> i32 {
    os32api::os32_init(kernel);
    let mut g = core::ptr::null_mut();
    let rc = gfx2_draw_enter(0, &mut g);
    if rc != 0 {
        let _ = writeln!(Console, "mpegdiag: FAIL gfx2_draw_enter rc={rc}");
        return 1;
    }
    let mut screen = core::ptr::null_mut();
    gfx2_draw_screen(g, &mut screen);
    body::run(g, screen)
}
