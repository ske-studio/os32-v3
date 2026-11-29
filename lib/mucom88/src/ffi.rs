use core::mem::{align_of, size_of};

#[repr(C)]
pub struct Event {
    tick: u32,
    cursor: u32,
    bank: u8,
    reg: u8,
    value: u8,
    reserved: u8,
}

#[cfg(feature = "layout-test")]
#[no_mangle]
#[link_section = ".mucom_rust"]
pub static MUCOM_RUST_LAYOUT: [u8; 8] = {
    use core::mem::offset_of;
    [size_of::<Event>() as u8, align_of::<Event>() as u8, offset_of!(Event, tick) as u8,
     offset_of!(Event, cursor) as u8, offset_of!(Event, bank) as u8, offset_of!(Event, reg) as u8,
     offset_of!(Event, value) as u8, offset_of!(Event, reserved) as u8]
};

struct State {
    cursor: u32,
}

#[no_mangle]
pub extern "C" fn mucom_state_size() -> u32 { size_of::<State>() as u32 }
#[no_mangle]
pub extern "C" fn mucom_state_align() -> u32 { align_of::<State>() as u32 }

#[no_mangle]
pub unsafe extern "C" fn mucom_init(state: *mut u8, size: u32, _data: *const u8, len: u32) -> i32 {
    let state = state.cast::<State>();
    if state.is_null() || !state.is_aligned() || size < mucom_state_size() || len != 0 {
        return -1;
    }
    state.write(State { cursor: 0 });
    0
}

#[no_mangle]
pub unsafe extern "C" fn mucom_next(state: *mut u8, _tick: u32, rows: *mut Event, cap: u32) -> i32 {
    let state = state.cast::<State>();
    if state.is_null() || !state.is_aligned() || (cap != 0 && (rows.is_null() || !rows.is_aligned())) {
        return -1;
    }
    (*state).cursor as i32
}

#[no_mangle]
pub extern "C" fn mucom_compile(src: *const u8, len: u32, out: *mut u8, cap: u32,
                                diag: Option<extern "C" fn(i32, u32, u32)>) -> i32 {
    if (len != 0 && src.is_null()) || (cap != 0 && out.is_null()) { return -1; }
    if let Some(report) = diag { report(-1, 1, 1); }
    -1
}

#[cfg(feature = "guest")]
extern "C" { pub fn mucom_abort() -> !; }
