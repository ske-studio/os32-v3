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
pub static MUCOM_RUST_LAYOUT: [u8; 13] = {
    use core::mem::offset_of;
    [size_of::<Event>() as u8, align_of::<Event>() as u8, offset_of!(Event, tick) as u8,
     offset_of!(Event, cursor) as u8, offset_of!(Event, bank) as u8, offset_of!(Event, reg) as u8,
     offset_of!(Event, value) as u8, offset_of!(Event, reserved) as u8,
     size_of::<PcmVoice>() as u8, align_of::<PcmVoice>() as u8, offset_of!(PcmVoice, start) as u8,
     offset_of!(PcmVoice, end) as u8, offset_of!(PcmVoice, volume) as u8]
};

use crate::driver::{Driver, PcmVoice, COUNTER_BYTES};

struct State<'a> {
    driver: Driver<'a>,
    counters: [u8; COUNTER_BYTES],
}

#[no_mangle]
pub extern "C" fn mucom_state_size() -> u32 { size_of::<State>() as u32 }
#[no_mangle]
pub extern "C" fn mucom_state_align() -> u32 { align_of::<State>() as u32 }

#[no_mangle]
pub unsafe extern "C" fn mucom_init(state: *mut u8, size: u32, data: *const u8, len: u32) -> i32 {
    let state = state.cast::<State>();
    if state.is_null() || !state.is_aligned() || size < mucom_state_size() || len as usize > isize::MAX as usize || (len != 0 && data.is_null()) {
        return -1;
    }
    let input = if len == 0 { &[] } else { core::slice::from_raw_parts(data, len as usize) };
    let Some(driver) = Driver::init(input) else { return -1; };
    core::ptr::addr_of_mut!((*state).driver).write(driver);
    // Initialize in caller storage to keep the guest stack small.
    let counters = core::ptr::addr_of_mut!((*state).counters).cast::<u8>();
    let top = input.get(5..).unwrap_or_default();
    let copied = top.len().min(COUNTER_BYTES);
    core::ptr::copy_nonoverlapping(top.as_ptr(), counters, copied);
    counters.add(copied).write_bytes(0, COUNTER_BYTES - copied);
    0
}

#[no_mangle]
pub unsafe extern "C" fn mucom_direct_rhythm(state: *const u8) -> i32 {
    let state = state.cast::<State>();
    if state.is_null() || !state.is_aligned() { return -1; }
    (*state).driver.direct_rhythm().map_or(-1, i32::from)
}

#[no_mangle]
pub unsafe extern "C" fn mucom_pcm_table(pcm: *const u8, len: u32, out: *mut [PcmVoice; 32]) -> i32 {
    if pcm.is_null() || out.is_null() || !out.is_aligned() || !(1024..=1024 + 262144).contains(&len) {
        return -1;
    }
    let header = core::slice::from_raw_parts(pcm, 1024);
    let mut table = [PcmVoice::default(); 32];
    for (entry, voice) in header.chunks_exact(32).zip(&mut table) {
        if entry[0] == 0 { continue; }
        let word = |i| u16::from_le_bytes([entry[i], entry[i + 1]]);
        let start = word(28);
        let length = word(30);
        let Some(end) = start.checked_add(length >> 2) else { return -1; };
        if u32::from(start) * 4 + u32::from(length) > len - 1024 { return -1; }
        *voice = PcmVoice { start, end, volume: word(26) };
    }
    out.write(table);
    0
}

#[no_mangle]
pub unsafe extern "C" fn mucom_set_pcm(state: *mut u8, table: *const [PcmVoice; 32]) -> i32 {
    let state = state.cast::<State>();
    if state.is_null() || !state.is_aligned() || table.is_null() || !table.is_aligned() { return -1; }
    (*state).driver.pcm = *table;
    0
}

#[no_mangle]
pub unsafe extern "C" fn mucom_play_step(state: *mut u8, action: u32,
    sink: Option<crate::driver::Sink>, context: *mut core::ffi::c_void) -> i32 {
    let state = state.cast::<State>();
    let Some(sink) = sink else { return -1; };
    if state.is_null() || !state.is_aligned() || action > 2 { return -1; }
    let State { driver, counters } = &mut *state;
    if driver.play(action, sink, context, counters) { 0 } else { -1 }
}

#[no_mangle]
pub unsafe extern "C" fn mucom_next(state: *mut u8, tick: u32, rows: *mut Event, cap: u32) -> i32 {
    drain(state, Some(tick), rows, cap)
}

#[no_mangle]
pub unsafe extern "C" fn mucom_finished(state: *const u8) -> i32 {
    let state = state.cast::<State>();
    if state.is_null() || !state.is_aligned() { return -1; }
    i32::from((*state).driver.finished())
}

#[no_mangle]
pub unsafe extern "C" fn mucom_stop(state: *mut u8, rows: *mut Event, cap: u32) -> i32 {
    drain(state, None, rows, cap)
}

unsafe fn drain(state: *mut u8, limit: Option<u32>, rows: *mut Event, cap: u32) -> i32 {
    let state = state.cast::<State>();
    if state.is_null() || !state.is_aligned() || (cap != 0 && (rows.is_null() || !rows.is_aligned())) {
        return -1;
    }
    let State { driver: s, counters } = &mut *state;
    if limit.is_none() { s.stop(); }
    let limit = limit.unwrap_or(s.tick);
    if cap == 0 {
        let pending = s.has_pending(limit, counters);
        return if s.invalid { -1 } else if pending { -2 } else { 0 };
    }
    let mut n = 0;
    while let Some((bank, reg, value)) = s.pending(limit, counters) {
        rows.add(n).write(Event { tick: s.tick, cursor: s.cursor, bank, reg, value, reserved: 0 });
        s.advance();
        n += 1;
        if n == cap as usize || n == i32::MAX as usize { break; }
    }
    if n == 0 && s.invalid { -1 } else { n as i32 }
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
    compile_bank(src, len, out, cap, diag, zero, bank, &mut CompileInfo::default())
}

use crate::compiler::CompileInfo;

#[cfg(feature = "layout-test")]
#[no_mangle]
#[link_section = ".mucom_info_rust"]
pub static MUCOM_INFO_LAYOUT: [u16; 11] = {
    use core::mem::offset_of;
    [size_of::<CompileInfo>() as u16, align_of::<CompileInfo>() as u16,
     offset_of!(CompileInfo, size) as u16, offset_of!(CompileInfo, version) as u16,
     offset_of!(CompileInfo, jump_count) as u16, offset_of!(CompileInfo, jump_line) as u16,
     offset_of!(CompileInfo, channels) as u16, offset_of!(CompileInfo, voice_count) as u16,
     offset_of!(CompileInfo, voices) as u16, offset_of!(CompileInfo, tag_size) as u16,
     offset_of!(CompileInfo, pcm_name) as u16]
};

#[no_mangle]
pub unsafe extern "C" fn mucom_compile_info(src: *const u8, len: u32, out: *mut u8, cap: u32,
    diag: Option<extern "C" fn(i32, u32, u32)>, bank: *const [u8; 8192], info: *mut CompileInfo,
    tags: *mut u8, tag_cap: u32) -> i32 {
    if info.is_null() || !info.is_aligned() || core::ptr::addr_of!((*info).size).read() < size_of::<CompileInfo>() as u32
        || core::ptr::addr_of!((*info).version).read() != 1 {
        if let Some(report) = diag { report(-1, 1, 1); }
        return -1;
    }
    let mut result = CompileInfo { size: (*info).size, version: 1, ..Default::default() };
    let n = compile_bank(src, len, out, cap, diag, core::ptr::null_mut(), bank, &mut result);
    if n >= 0 {
        let source = core::slice::from_raw_parts(src, len as usize);
        if crate::compiler::pcm_filename(source, &mut result.pcm_name).is_none() {
            if let Some(report) = diag { report(-1, 1, 1); }
            return -1;
        }
        if !tags.is_null() {
            if tag_cap as usize > isize::MAX as usize { return -1; }
            // The caller may provide uninitialized storage.
            core::ptr::write_bytes(tags, 0, tag_cap as usize);
            let Some(size) = crate::compiler::write_tags(source, core::slice::from_raw_parts_mut(tags, tag_cap as usize))
                else { if let Some(report) = diag { report(-1, 1, 1); } return -1; };
            result.tag_size = size as u32;
        }
        info.write(result);
    }
    n
}

unsafe fn compile_bank(src: *const u8, len: u32, out: *mut u8, cap: u32,
    diag: Option<extern "C" fn(i32, u32, u32)>, zero: *mut u8, bank: *const [u8; 8192], info: &mut CompileInfo) -> i32 {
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
        crate::compiler::compile_info(core::slice::from_raw_parts(src, len as usize),
                                 core::slice::from_raw_parts_mut(out, capacity), &mut used_voice_zero, bank.as_ref().unwrap_or(crate::compiler::VOICES), info)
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

#[cfg(test)]
mod tests {
    use super::*;
    use core::{mem::MaybeUninit, ptr::null_mut};

    #[test]
    fn pcm_ram_limits() {
        let mut pcm = [0u8; 1024 + 262144 + 1];
        pcm[0] = b'K';
        pcm[28..30].copy_from_slice(&u16::MAX.to_le_bytes());
        pcm[30] = 3;
        pcm[32 + 28..32 + 32].fill(255); // An unused record may contain stale offsets.
        let mut table = [PcmVoice::default(); 32];
        let limit = (pcm.len() - 1) as u32;
        unsafe {
            assert_eq!(mucom_pcm_table(pcm.as_ptr(), limit, &mut table), 0);
            assert_eq!((table[0].start, table[0].end), (65535, 65535));
            assert_eq!((table[1].start, table[1].end), (0, 0));
            assert_eq!(mucom_pcm_table(pcm.as_ptr(), limit + 1, &mut table), -1);
            assert_eq!(mucom_pcm_table(pcm.as_ptr(), limit - 2, &mut table), -1);
            pcm[30] = 4;
            assert_eq!(mucom_pcm_table(pcm.as_ptr(), limit, &mut table), -1);
        }
    }

    #[test]
    fn note_trace() {
        let mub = include_bytes!("../../../tests/support/fixtures/mucom88/reference/note.mub");
        let start = u32::from_le_bytes(mub[4..8].try_into().unwrap()) as usize;
        let len = u32::from_le_bytes(mub[8..12].try_into().unwrap());
        let csv = include_str!("../../../tests/support/fixtures/mucom88/reference/note.csv");
        for cap in [1, 7, 64] {
            let mut state = MaybeUninit::<State>::uninit();
            let ptr = state.as_mut_ptr().cast();
            let mut rows = [const { MaybeUninit::<Event>::uninit() }; 64];
            let mut expected = csv.lines().enumerate();
            unsafe {
                assert_eq!(mucom_init(ptr, mucom_state_size(), mub[start..].as_ptr(), len), 0);
                for (tick, stopping) in [(0,false), (1,false), (24,false), (25,false), (52,false), (52,true)] {
                    let call = |out, n| if stopping { mucom_stop(ptr, out, n) }
                        else { mucom_next(ptr, tick, out, n) };
                    assert_eq!(call(null_mut(), 0), -2);
                    loop {
                        let n = call(rows.as_mut_ptr().cast(), cap);
                        assert!(n >= 0 && n <= cap as i32);
                        if n == 0 { break; }
                        for slot in &rows[..n as usize] {
                            let row = slot.assume_init_ref();
                            let (i, line) = expected.next().expect("note: extra row");
                            let mut fields = line.split(',').map(|v| v.parse::<u32>().unwrap());
                            let want = core::array::from_fn(|_| fields.next().unwrap());
                            assert_eq!([row.tick, row.bank.into(), row.reg.into(), row.value.into()],
                                       want, "note tick {} row {i}", want[0]);
                            assert_eq!((row.cursor, row.reserved), (i as u32, 0));
                        }
                    }
                }
                assert!(expected.next().is_none(), "note: missing rows");
            }
        }
    }
    fn song_data(mub: &[u8]) -> &[u8] {
        let start = u32::from_le_bytes(mub[4..8].try_into().unwrap()) as usize;
        let len = u32::from_le_bytes(mub[8..12].try_into().unwrap()) as usize;
        &mub[start..start + len]
    }

    fn expect_invalid(name: &str, data: &[u8]) {
        let mut state = MaybeUninit::<State>::uninit();
        let ptr = state.as_mut_ptr().cast();
        let mut event = MaybeUninit::<Event>::uninit();
        unsafe {
            assert_eq!(mucom_init(ptr, mucom_state_size(), data.as_ptr(), data.len() as u32), 0);
            let mut result = 1;
            while result == 1 {
                result = mucom_next(ptr, 44, event.as_mut_ptr(), 1);
            }
            assert_eq!(result, -1, "{name} must return MUCOM_INVALID");
        }
    }

    #[test]
    fn range_errors() {
        macro_rules! mub {
            ($name:literal) => {
                song_data(include_bytes!(concat!("../../../tests/support/fixtures/mucom88/reference/", $name, ".mub")))
            };
        }
        for (name, data) in [("SSG @33", mub!("ssg33")), ("SSG @46", mub!("ssg46")), ("R127", mub!("r127"))] {
            expect_invalid(name, data);
        }
        // Keep the note fixture's header and point one part at an external command stream.
        let bad_part = |name: &str, ch: usize, part: &[u8]| {
            let mut data = mub!("note").to_vec();
            let start = (data.len() - 5) as u16;
            data[6 + 4 * ch..8 + 4 * ch].copy_from_slice(&start.to_le_bytes());
            data.extend_from_slice(part);
            expect_invalid(name, &data);
        };
        bad_part("SSG @16", 3, &[0xf0, 16, 1, 0x50, 0]);
        bad_part("rhythm pan 6", 6, &[0xf8, 0x36, 1, 0x50, 0]);
        bad_part("R index 28", 0, &[0xf1, 19, 0xf3, 3, 0xff, 0xf3, 37, 8, 0x50, 0]);
        for ch in [0, 3, 6, 10] {
            for pitch in 12..=15 {
                bad_part("invalid semitone", ch, &[1, 0x50 | pitch, 0]);
            }
        }
        let mut voice = mub!("voice").to_vec();
        let table = usize::from(u16::from_le_bytes([voice[1], voice[2]]));
        voice[table] = 0; // The record bytes still exist after the declared empty table.
        expect_invalid("undeclared FM slot", &voice);
        voice[table] = 1;
        voice.truncate(table + 25);
        expect_invalid("short FM record", &voice);
        let mut many = mub!("voices32").to_vec();
        let table = usize::from(u16::from_le_bytes([many[1], many[2]]));
        many.truncate(table + 1 + 30 * 25);
        expect_invalid("short wrapped FM slot", &many);
    }

    #[test]
    fn part_traces() {
        macro_rules! fixture {
            ($name:literal, $ext:literal) => {
                include_bytes!(concat!("../../../tests/support/fixtures/mucom88/reference/", $name, $ext)).as_slice()
            };
        }
        for (name, mub, rows) in [
            ("repeat", fixture!("repeat", ".mub"), fixture!("repeat", ".rows")),
            ("macro", fixture!("macro", ".mub"), fixture!("macro", ".rows")),
            ("timing", fixture!("timing", ".mub"), fixture!("timing", ".rows")),
            ("lfo", fixture!("lfo", ".mub"), fixture!("lfo", ".rows")),
            ("voice", fixture!("voice", ".mub"), fixture!("voice", ".rows")),
            ("voices32", fixture!("voices32", ".mub"), fixture!("voices32", ".rows")),
            ("nested", fixture!("nested", ".mub"), fixture!("nested", ".rows")),
            ("looprepeat", fixture!("looprepeat", ".mub"), fixture!("looprepeat", ".rows")),
            ("escape", fixture!("escape", ".mub"), fixture!("escape", ".rows")),
            ("end_l", fixture!("end_l", ".mub"), fixture!("end_l", ".rows")),
            ("nested_l", fixture!("nested_l", ".mub"), fixture!("nested_l", ".rows")),
            ("inner_l", fixture!("inner_l", ".mub"), fixture!("inner_l", ".rows")),
            ("banks", fixture!("banks", ".mub"), fixture!("banks", ".rows")),
            ("large", fixture!("large", ".mub"), fixture!("large", ".rows")),
            ("double", fixture!("double", ".mub"), fixture!("double", ".rows")),
            ("ssg", fixture!("ssg", ".mub"), fixture!("ssg", ".rows")),
            ("envelope", fixture!("envelope", ".mub"), fixture!("envelope", ".rows")),
            ("rhythm", fixture!("rhythm", ".mub"), fixture!("rhythm", ".rows")),
            ("effects", fixture!("effects", ".mub"), fixture!("effects", ".rows")),
            ("fmrev30", fixture!("fmrev30", ".mub"), fixture!("fmrev30", ".rows")),
            ("pcmLfoMod", fixture!("pcmLfoMod", ".mub"), fixture!("pcmLfoMod", ".rows")),
            ("c_limits", fixture!("c_limits", ".mub"), fixture!("c_limits", ".rows")),
            ("repeat_zero", fixture!("repeat_zero", ".mub"), fixture!("repeat_zero", ".rows")),
            ("table_carrier", fixture!("table_carrier", ".mub"), fixture!("table_carrier", ".rows")),
            ("sampl1", fixture!("sampl1", ".mub"), fixture!("sampl1", ".rows")),
            ("sampl2", fixture!("sampl2", ".mub"), fixture!("sampl2", ".rows")),
            ("sampl3", fixture!("sampl3", ".mub"), fixture!("sampl3", ".rows")),
            ("note282", fixture!("note", ".mub"), fixture!("note282", ".rows")),
        ] {
            let start = u32::from_le_bytes(mub[4..8].try_into().unwrap()) as usize;
            let len = u32::from_le_bytes(mub[8..12].try_into().unwrap()) as usize;
            let last = u32::from_le_bytes(rows[rows.len()-7..rows.len()-3].try_into().unwrap());
            assert_eq!(rows.len() % 7, 0);
            for cap in [1, 7, 64] {
                let mut state = MaybeUninit::<State>::uninit();
                let ptr = state.as_mut_ptr().cast();
                let mut batch = [const { MaybeUninit::<Event>::uninit() }; 64];
                let mut expected = rows.chunks_exact(7).enumerate();
                unsafe {
                    assert_eq!(mucom_init(ptr, mucom_state_size(), mub[start..start + len].as_ptr(), len as u32), 0,
                               "{name} init");
                    if mub[24..28] != [0; 4] {
                        let offset = u32::from_le_bytes(mub[20..24].try_into().unwrap()) as usize;
                        let size = u32::from_le_bytes(mub[24..28].try_into().unwrap());
                        let mut table = [PcmVoice::default(); 32];
                        assert_eq!(mucom_pcm_table(mub[offset..offset + size as usize].as_ptr(), size, &mut table), 0);
                        assert_eq!(mucom_set_pcm(ptr, &table), 0);
                    }
                    for stopping in [false, true] {
                        let call = |out, n| if stopping { mucom_stop(ptr, out, n) }
                            else { mucom_next(ptr, last, out, n) };
                        loop {
                            let pending = call(null_mut(), 0);
                            let n = call(batch.as_mut_ptr().cast(), cap);
                            assert!((0..=cap as i32).contains(&n), "{name} batch");
                            assert_eq!(pending, if n == 0 { 0 } else { -2 }, "{name} capacity zero");
                            if n == 0 { break; }
                            for slot in &batch[..n as usize] {
                                let event = slot.assume_init_ref();
                                let (i, row) = expected.next().expect(name);
                                let tick = u32::from_le_bytes(row[..4].try_into().unwrap());
                                assert_eq!((event.tick, event.bank, event.reg, event.value),
                                           (tick, row[4], row[5], row[6]), "{name} tick {tick} row {i}");
                                assert_eq!((event.cursor, event.reserved), (i as u32, 0),
                                           "{name} cursor tick {tick} row {i} cap {cap}");
                            }
                        }
                    }
                }
                assert_eq!(expected.len(), 0, "{name} missing rows");
            }
        }
    }
}
