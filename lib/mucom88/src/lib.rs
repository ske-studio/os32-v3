#![no_std]

mod driver;
mod ssg;
mod ffi;
mod compiler;
mod reverb;

#[cfg(all(feature = "guest", not(test)))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    unsafe { ffi::mucom_abort() }
}
