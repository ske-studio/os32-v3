#![no_std]

mod driver;
mod ffi;
mod compiler;

#[cfg(all(feature = "guest", not(test)))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    unsafe { ffi::mucom_abort() }
}
