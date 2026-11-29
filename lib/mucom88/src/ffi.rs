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
pub unsafe extern "C" fn mucom_compile(src: *const u8, len: u32, out: *mut u8, cap: u32,
                                       diag: Option<extern "C" fn(i32, u32, u32)>) -> i32 {
    mucom_compile_bank(src, len, out, cap, diag, core::ptr::null_mut(), core::ptr::null())
}

#[no_mangle]
pub unsafe extern "C" fn mucom_compile_with_voices(src: *const u8, len: u32, out: *mut u8, cap: u32,
                                       diag: Option<extern "C" fn(i32, u32, u32)>, zero: *mut u8) -> i32 {
    mucom_compile_bank(src, len, out, cap, diag, zero, core::ptr::null())
}

// Private CLI adapter. Report the used FM table after a successful compile.
#[no_mangle]
pub unsafe extern "C" fn mucom_compile_bank(src: *const u8, len: u32, out: *mut u8, cap: u32,
                                       diag: Option<extern "C" fn(i32, u32, u32)>, zero: *mut u8, bank: *const [u8; 8192]) -> i32 {
    let mut used_voice_zero = false;
    let valid_span = |ptr: *const u8, size: u32| {
        !ptr.is_null() && size as usize <= isize::MAX as usize
            && (ptr as usize).checked_add(size as usize).is_some()
    };
    let result = if len == 0 || cap == 0 || !valid_span(src, len) || !valid_span(out, cap) {
        Err((1, 1))
    } else {
        // DATA offsets are 16-bit. C may supply uninitialized storage.
        let capacity = cap.min(u16::MAX as u32) as usize;
        core::ptr::write_bytes(out, 0, capacity);
        crate::compiler::compile(core::slice::from_raw_parts(src, len as usize),
                                 core::slice::from_raw_parts_mut(out, capacity), &mut used_voice_zero, bank.as_ref().unwrap_or(crate::compiler::VOICES))
    };
    match result {
        Ok(size) => {
            if !zero.is_null() { zero.write(u8::from(used_voice_zero)); }
            size as i32
        }
        Err((line, byte)) => {
            if let Some(report) = diag { report(-1, line, byte); }
            -1
        }
    }
}

#[cfg(feature = "guest")]
extern "C" { pub fn mucom_abort() -> !; }

#[no_mangle]
pub unsafe extern "C" fn mucom_voice_filename(src: *const u8, len: u32, dest: *mut u8, cap: u32) -> u32 {
    if src.is_null() || dest.is_null() || len as usize > isize::MAX as usize || cap as usize > isize::MAX as usize {
        return 0;
    }
    core::ptr::write_bytes(dest, 0, cap as usize);
    crate::compiler::voice_filename(core::slice::from_raw_parts(src, len as usize),
                                    core::slice::from_raw_parts_mut(dest, cap as usize)) as u32
}
