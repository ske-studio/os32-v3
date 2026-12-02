#![no_std]
#![deny(clippy::float_arithmetic)]

pub mod adpcm;
pub mod channel;
pub mod operator;
pub mod psg;
mod registers;
pub mod rhythm;
pub mod state;
pub mod tables;
pub mod timer;

#[cfg(not(test))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! {
    extern "C" {
        fn synth_panic() -> !;
    }
    // Each link target supplies the non-returning C diagnostic endpoint.
    unsafe { synth_panic() }
}

// C owns the exclusive, disjoint buffers described in opna.h.
use adpcm::Ram;
use core::{mem::size_of, slice};
use state::{AudioState, OpnaState, TimerState};
const INVALID: i32 = -9;

fn valid<T>(p: *mut T) -> bool {
    !p.is_null() && p.is_aligned()
}

#[no_mangle]
unsafe extern "C" fn opna_init(
    s: *mut OpnaState,
    bytes: u32,
    ram: *mut Ram,
    ram_bytes: u32,
) -> i32 {
    if !valid(s)
        || (bytes as usize) < size_of::<OpnaState>()
        || !valid(ram)
        || ram_bytes as usize != size_of::<Ram>()
    {
        return INVALID;
    }
    s.write_bytes(0, 1);
    let s = &mut *s;
    s.audio.adpcm.ram = ram.cast();
    s.audio.psg.init(0);
    adpcm::init(&mut s.audio);
    opna_reset(s)
}

#[no_mangle]
unsafe extern "C" fn opna_reset(s: *mut OpnaState) -> i32 {
    if !valid(s) {
        return INVALID;
    }
    let s = &mut *s;
    s.audio.reset(&mut *s.audio.adpcm.ram.cast::<Ram>());
    s.timer.reset();
    s.clock = Default::default();
    0
}

#[no_mangle]
unsafe extern "C" fn opna_write(s: *mut OpnaState, reg: u32, value: u32) -> i32 {
    if !valid(s) || reg > 511 || value > 255 {
        return INVALID;
    }
    let s = &mut *s;
    s.timer.write(reg as u16, value as u8);
    s.audio.write(
        reg as u16,
        value as u8,
        &mut *s.audio.adpcm.ram.cast::<Ram>(),
    );
    0
}

#[no_mangle]
unsafe extern "C" fn opna_adpcm_write(s: *mut OpnaState, data: *const u8, count: u32) -> i32 {
    if !valid(s) || count as usize > size_of::<Ram>() || (count != 0 && data.is_null()) {
        return INVALID;
    }
    let a = &mut (*s).audio;
    if a.adpcm.control1 & 0x60 != 0x60 {
        return INVALID;
    }
    if count != 0 {
        adpcm::write_bytes(
            a,
            &mut *a.adpcm.ram.cast::<Ram>(),
            slice::from_raw_parts(data, count as usize),
        );
    }
    0
}

#[no_mangle]
unsafe extern "C" fn opna_read(s: *mut OpnaState, reg: u32, out: *mut u32) -> i32 {
    if !valid(s) || reg > 511 || !valid(out) {
        return INVALID;
    }
    let a = &mut (*s).audio;
    *out = match reg {
        0..=15 => a.psg.registers[reg as usize].into(),
        0x108 => adpcm::read(a, &mut *a.adpcm.ram.cast::<Ram>()).into(),
        0xff => 1,
        _ => 0,
    };
    0
}

#[no_mangle]
unsafe extern "C" fn opna_status(s: *mut OpnaState, bank: u32, out: *mut u32) -> i32 {
    if !valid(s) || bank > 1 || !valid(out) {
        return INVALID;
    }
    let s = &mut *s;
    *out = if bank == 0 {
        u32::from(s.timer.status & 3)
    } else {
        adpcm::status_ex(&mut s.audio, s.timer.status)
    };
    0
}

#[no_mangle]
unsafe extern "C" fn opna_rhythm_pack(s: *mut OpnaState, pack: *const u8, len: u32,
                                      pcm: *mut u8, pcm_bytes: u32) -> i32 {
    if !valid(s) || pack.is_null() || pcm.is_null() || !(86..=262144).contains(&len) { return INVALID; }
    if rhythm::install_pack(&mut (*s).audio, slice::from_raw_parts(pack, len as usize),
                            slice::from_raw_parts_mut(pcm, pcm_bytes as usize)) { 0 } else { INVALID }
}

#[no_mangle]
unsafe extern "C" fn opna_rhythm(
    s: *mut OpnaState,
    ch: u32,
    pcm: *const u8,
    frames: u32,
    rate: u32,
) -> i32 {
    if !valid(s) || !rhythm::install(&mut (*s).audio, ch as usize, pcm, frames, rate) {
        return INVALID;
    }
    0
}

#[no_mangle]
unsafe extern "C" fn opna_next_event(s: *mut OpnaState, out: *mut u32) -> i32 {
    if !valid(s) || !valid(out) {
        return INVALID;
    }
    *out = (*s).timer.next_event();
    0
}

fn advance(t: &mut TimerState, us: u32, mask: u8, on_csm: impl FnMut()) {
    let next = t.next_event();
    advance_from(t, us, mask, next, on_csm);
}

// The frame renderer already calculated the first deadline when choosing the
// interval. Recompute it only if the deadline sample covers another event.
fn advance_from(
    t: &mut TimerState,
    mut us: u32,
    mask: u8,
    mut next: u32,
    mut on_csm: impl FnMut(),
) {
    while us != 0 && next != u32::MAX {
        let step = us.min(next).min(32767);
        let events = t.count(step as u16, mask);
        if t.csm_due(events) {
            on_csm();
        }
        us -= step;
        if us != 0 {
            next = t.next_event();
        }
    }
}

#[no_mangle]
unsafe extern "C" fn opna_count(s: *mut OpnaState, us: u32, irq: *mut u32) -> i32 {
    if !valid(s) || !valid(irq) {
        return INVALID;
    }
    let s = &mut *s;
    advance(&mut s.timer, us, s.audio.status_mask as u8, || {
        s.audio.apply_csm()
    });
    *irq = s.timer.irq_level(&s.audio).into();
    0
}

#[no_mangle]
unsafe extern "C" fn opna_timer_write(t: *mut TimerState, reg: u32, value: u32) -> i32 {
    if !valid(t) || reg > 511 || value > 255 {
        return INVALID;
    }
    if (*t).step == 0 {
        (*t).reset();
    }
    (*t).write(reg as u16, value as u8);
    0
}

#[no_mangle]
unsafe extern "C" fn opna_timer_count(t: *mut TimerState, us: u32, event: *mut u32) -> i32 {
    if !valid(t) || !valid(event) {
        return INVALID;
    }
    let mut due = false;
    advance(&mut *t, us, 255, || due = true);
    *event = due.into();
    0
}

#[no_mangle]
unsafe extern "C" fn opna_apply_csm(a: *mut AudioState) -> i32 {
    if !valid(a) {
        return INVALID;
    }
    (*a).apply_csm();
    0
}

#[no_mangle]
unsafe extern "C" fn opna_render(s: *mut OpnaState, out: *mut u8, frames: u32) -> i32 {
    if !valid(s) || frames > 256 || (frames != 0 && out.is_null()) {
        return INVALID;
    }
    if frames == 0 {
        return 0;
    }
    let s = &mut *s;
    let samples = &mut s.stereo_scratch[..2 * frames as usize];
    samples.fill(0);
    let a = &mut s.audio;
    a.fm_mix(samples);
    a.psg.mix(samples);
    adpcm::mix(a, &*a.adpcm.ram.cast::<Ram>(), samples);
    rhythm::mix(a, samples);
    let bytes = slice::from_raw_parts_mut(out, 4 * frames as usize);
    for (sample, dest) in samples.iter().zip(bytes.chunks_exact_mut(2)) {
        dest.copy_from_slice(&((*sample).clamp(-32768, 32767) as i16).to_le_bytes());
    }
    0
}

/// Microsecond-clock oracle for the legacy interval equivalence test.
#[cfg(test)]
unsafe fn render_us_span(
    s: &mut OpnaState,
    out: *mut u8,
    limit: u32,
    stride: u32,
    phase: u32,
    rem: *mut u32,
) -> u32 {
    let deadline = s.timer.next_event();
    let mut frames = limit.min(256);
    if deadline <= (*rem + frames * 1_000_000) / 44100 {
        frames = (deadline * 44100 - *rem).div_ceil(1_000_000);
    }
    let used = mix_span(s, out, frames, stride, phase);
    let a = &mut s.audio;
    let elapsed = *rem + used as u32 * 1_000_000;
    *rem = elapsed % 44100;
    advance_from(
        &mut s.timer,
        elapsed / 44100,
        a.status_mask as u8,
        deadline,
        || a.apply_csm(),
    );
    used as u32
}

unsafe fn write_pcm<const STRIDE: usize>(samples: &[i32], mut ptr: *mut u8) {
    for stereo in samples.as_chunks::<2>().0.iter().step_by(STRIDE) {
        let left = stereo[0].clamp(-32768, 32767) as u16;
        let right = stereo[1].clamp(-32768, 32767) as u16;
        let packed = u32::from(left) | (u32::from(right) << 16);
        ptr.cast::<u32>().write_unaligned(packed.to_le());
        ptr = ptr.add(4);
    }
}

unsafe fn mix_span(s: &mut OpnaState, out: *mut u8, frames: u32, stride: u32, phase: u32) -> usize {
    let samples = &mut s.stereo_scratch[..2 * frames as usize];
    let a = &mut s.audio;
    let used = a.fm_span(samples, true);
    let samples = &mut samples[..2 * used];
    a.psg.mix(samples);
    adpcm::mix_span(a, &*a.adpcm.ram.cast::<Ram>(), samples, true);
    rhythm::mix(a, samples);
    if stride == 1 {
        write_pcm::<1>(samples, out);
    } else if used > phase as usize {
        write_pcm::<2>(&samples[2 * phase as usize..], out);
    }
    used
}

fn divider(s: &OpnaState) -> u32 {
    [144, 72, 48][s.audio.prescaler as usize]
}

fn irq_edge(s: &mut OpnaState) -> u32 {
    let causes = (u32::from(s.clock.flags) | s.audio.status)
        & s.audio.status_mask & u32::from(s.audio.reg29);
    let rising = !s.clock.irq;
    s.clock.irq = causes != 0;
    if rising { causes } else { 0 }
}

#[no_mangle]
unsafe extern "C" fn opna_sync_write(s: &mut OpnaState, reg: u32, value: u8) -> u32 {
    s.clock.write(reg, value);
    if reg != 0x2e || s.audio.prescaler == 0 {
        let old = divider(s);
        s.audio.write(reg as u16, value, &mut *s.audio.adpcm.ram.cast::<Ram>());
        let new = divider(s);
        if old != new { s.clock.divider_phase = s.clock.divider_phase * new / old; }
    }
    irq_edge(s)
}

#[no_mangle]
unsafe extern "C" fn opna_sync_adpcm_write(s: &mut OpnaState, data: *const u8, bytes: u32) -> i32 {
    let rc = opna_adpcm_write(s, data, bytes);
    if rc == 0 { irq_edge(s) as i32 } else { rc }
}

#[no_mangle]
unsafe extern "C" fn opna_sync_read(s: &mut OpnaState, reg: u32, status: u32, value: &mut u32) -> u32 {
    *value = if status == 0 {
        let mut data = 0;
        opna_read(s, reg, &mut data);
        data
    } else if reg < 256 {
        u32::from(s.clock.flags)
    } else {
        adpcm::status_ex(&mut s.audio, s.clock.flags)
    };
    irq_edge(s)
}

#[no_mangle]
unsafe extern "C" fn opna_render_span(s: &mut OpnaState, out: *mut u8, limit: u32, stride: u32,
                                     phase: u32, edge: &mut u32) -> u32 {
    let div = divider(s);
    let limit = s.clock.limit(div, limit.min(256));
    let limit = adpcm::eos_limit(&s.audio.adpcm, limit);
    let used = mix_span(s, out, limit, stride, phase) as u32;
    for _ in 0..s.clock.advance(used, div) { s.audio.apply_csm(); }
    *edge = irq_edge(s);
    used
}

// C layout in os32_opna_snapshot.h. Reading this has no register side effects.
#[repr(C)]
struct OpnaSnapshot {
    address: u32,
    fifo_count: u32,
    flags: u8,
    status: u8,
    pending: u8,
    playing: u8,
    cpu_stream: u8,
    irq: u8,
    reserved: [u8; 2],
}

#[no_mangle]
extern "C" fn opna_clock_snapshot(s: &OpnaState, out: &mut OpnaSnapshot) {
    *out = OpnaSnapshot {
        address: s.audio.adpcm.address,
        fifo_count: s.audio.adpcm.fifo_count,
        flags: s.clock.flags,
        status: s.audio.status as u8,
        pending: s.audio.status_next as u8,
        playing: s.audio.adpcm.playing,
        cpu_stream: s.audio.adpcm.cpu_stream,
        irq: u8::from(s.clock.irq),
        reserved: [0; 2],
    };
}

#[cfg(feature = "kernel")]
mod kernel {
    use super::*;

    #[no_mangle]
    unsafe extern "C" fn opna_kernel_init(s: *mut OpnaState, bytes: u32, ram: *mut Ram,
                                          ram_bytes: u32, level: &mut u32) -> i32 {
        let rc = opna_init(s, bytes, ram, ram_bytes);
        if rc == 0 { *level = u32::from((*s).clock.irq); }
        rc
    }

    #[no_mangle]
    unsafe extern "C" fn opna_kernel_read(s: &mut OpnaState, reg: u32, status: u32,
                                          value: &mut u32, level: &mut u32) -> u32 {
        let edge = opna_sync_read(s, reg, status, value);
        *level = u32::from(s.clock.irq);
        edge
    }

    #[no_mangle]
    unsafe extern "C" fn opna_kernel_write(s: &mut OpnaState, reg: u32, data: u8,
                                           level: &mut u32) -> u32 {
        let edge = opna_sync_write(s, reg, data);
        *level = u32::from(s.clock.irq);
        edge
    }

    #[no_mangle]
    unsafe extern "C" fn opna_kernel_render(s: &mut OpnaState, out: *mut u8, limit: u32,
                                            stride: u32, phase: u32, edge: &mut u32,
                                            level: &mut u32) -> u32 {
        let used = opna_render_span(s, out, limit, stride, phase, edge);
        *level = u32::from(s.clock.irq);
        used
    }
}
