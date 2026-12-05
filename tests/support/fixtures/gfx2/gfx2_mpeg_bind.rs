#![no_std]

#[allow(dead_code)]
#[path = "../../../../sdk/rust/os32api/src/gui/export_table.rs"]
mod export_table;

use core::ffi::c_void;

#[no_mangle]
pub unsafe extern "C" fn mpeg_bind(
    base: u32, version: u32, count: usize, protocol: u32, api: *mut c_void,
    entries: *mut *const u32,
) -> i32 {
    let table = match export_table::resolve(base, version, count, protocol) {
        Ok(table) => table,
        Err((_, got, _)) if got != 0 => return -1,
        Err(_) => return -2,
    };
    let init: extern "C" fn(*mut c_void) -> i32 = export_table::function(table, 0);
    let rc = init(api);
    if rc == 0 {
        *entries = table;
    }
    rc
}
