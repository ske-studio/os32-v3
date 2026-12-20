//! Kernel-only ADPCM-B. The caller owns disjoint, initially zeroed AudioState
//! and Ram storage and serializes all accesses including IRQ rendering.
use crate::{adpcm::{self, Ram}, state::AudioState};
use core::{mem::size_of, slice};

#[no_mangle]
extern "C" fn opna_b_size() -> u32 {
    size_of::<AudioState>() as u32
}

#[no_mangle]
extern "C" fn opna_b_init(s: &mut AudioState, ram: *mut u8) {
    s.adpcm.ram = ram;
    adpcm::init(s);
}

#[no_mangle]
extern "C" fn opna_b_reset(s: &mut AudioState) {
    adpcm::reset(s);
    s.adpcm.control1 = 0;
    s.adpcm.read_buffer = 0;
    s.prescaler = 0;
}

#[no_mangle]
unsafe extern "C" fn opna_b_write(s: &mut AudioState, reg: u32, value: u8) {
    // Match opna_sync_write. The timer divider never scales ADPCM delta-N.
    match reg {
        0x2e if s.prescaler != 0 => {}
        0x2d..=0x2f => s.prescaler = (reg - 0x2d) as u8,
        0x100..=0x110 => adpcm::write(s, &mut *s.adpcm.ram.cast::<Ram>(), reg as u16, value),
        _ => {}
    }
}

#[no_mangle]
unsafe extern "C" fn opna_b_read(s: &mut AudioState, reg: u32) -> u8 {
    if reg == 0x108 {
        adpcm::read(s, &mut *s.adpcm.ram.cast::<Ram>())
    } else {
        0
    }
}

#[no_mangle]
extern "C" fn opna_b_status(s: &mut AudioState, timers: u8) -> u8 {
    adpcm::status_ex(s, timers & 3) as u8
}

#[no_mangle]
unsafe extern "C" fn opna_b_render(s: &mut AudioState, lr: *mut i16, frames: u32) {
    if frames == 0 { return; }
    let ram = &*s.adpcm.ram.cast::<Ram>();
    // Keep the IRQ stack bounded even for a full period.
    for out in slice::from_raw_parts_mut(lr, frames as usize * 2).chunks_mut(64) {
        let mut samples = [0i32; 64];
        adpcm::mix_span(s, ram, &mut samples[..out.len()], true);
        for (dst, sample) in out.iter_mut().zip(samples) {
            *dst = (sample.clamp(-32768, 32767) as i16).to_le();
        }
    }
}
