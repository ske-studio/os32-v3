use crate::{state::AudioState, tables::TOTAL_LEVEL};

pub fn reset(s: &mut AudioState) {
    s.rhythm_key = 0;
}

/// Install a stopped voice. The caller keeps 2*frames readable bytes alive
/// until replacement, including across chip resets.
pub fn install(s: &mut AudioState, ch: usize, samples: *const u8, frames: u32, rate: u32) -> bool {
    if ch >= 6 || samples.is_null() || frames == 0 || frames > u32::MAX / 1024 || rate == 0 {
        return false;
    }
    let v = &mut s.rhythm[ch];
    v.packed = false;
    v.samples_s16le = samples;
    v.frames = frames;
    v.step = ((u64::from(rate) * 1024) / 44100) as u32;
    v.position = frames * 1024;
    s.rhythm_ready = u8::from(s.rhythm.iter().all(|v| !v.samples_s16le.is_null()));
    true
}

// Integer part of 16 * (11/10)^index.
const STEPS: [i32; 49] = [
    16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
    494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
    1552,
];
const INDEX: [i32; 8] = [-1, -1, -1, -1, 2, 5, 7, 9];

fn decode(acc: &mut i16, index: &mut u8, code: u8) {
    let m = usize::from(code & 7);
    let delta = (2 * m as i32 + 1) * STEPS[*index as usize] / 8;
    *acc = (i32::from(*acc) + if code & 8 == 0 { delta } else { -delta }) as i16 & 4095;
    *index = (*index as i32 + INDEX[m]).clamp(0, 48) as u8;
}

pub fn install_pack(s: &mut AudioState, bytes: &[u8]) -> bool {
    if !(86..=262144).contains(&bytes.len()) || &bytes[..8] != b"RPAK\x01\0\x06\0" {
        return false;
    }
    let mut end = 80u64;
    let mut desc = [(0usize, 0u32, 0u32); 6];
    for (entry, row) in desc.iter_mut().zip(bytes[8..80].chunks_exact(12)) {
        let field = |i: usize| u32::from_le_bytes([row[i], row[i + 1], row[i + 2], row[i + 3]]);
        let (offset, n, hz) = (field(0), field(4), field(8));
        if u64::from(offset) != end || n == 0 || !(4000..=96000).contains(&hz) {
            return false;
        }
        end += u64::from(n).div_ceil(2);
        if end > bytes.len() as u64 {
            return false;
        }
        *entry = (offset as usize, n, hz);
    }
    if end != bytes.len() as u64 {
        return false;
    }
    for (ch, (offset, n, hz)) in desc.into_iter().enumerate() {
        install(s, ch, bytes[offset..].as_ptr(), n, hz);
        s.rhythm[ch].packed = true;
    }
    true
}

pub fn write(s: &mut AudioState, reg: u16, data: u8) {
    match reg {
        0x10 if data & 0x80 != 0 => s.rhythm_key &= !data,
        0x10 => {
            s.rhythm_key |= data & 63;
            for (i, v) in s.rhythm.iter_mut().enumerate() {
                if data & (1 << i) != 0 {
                    v.position = 0;
                    v.acc = 0;
                    v.index = 0;
                }
            }
        }
        0x11 => s.rhythm_level = (!data & 63) as i8,
        0x18..=0x1d => {
            let v = &mut s.rhythm[(reg & 7) as usize];
            v.pan = data >> 6;
            v.level = (!data & 31) as i8;
        }
        _ => {}
    }
}

pub fn volume(db: i32) -> i32 {
    (-(i64::from(db.min(20)) * 2) / 3) as i32
}

/// # Safety
/// All installed PCM buffers must satisfy the lifetime and size contract of install.
pub unsafe fn mix(s: &mut AudioState, dest: &mut [i32]) {
    if s.rhythm_key == 0 || s.rhythm_ready == 0 || s.rhythm_volume >= 128 {
        return;
    }
    for (i, v) in s.rhythm.iter_mut().enumerate() {
        let end = v.frames * 1024;
        if s.rhythm_key & (1 << i) == 0 || v.position >= end {
            continue;
        }
        let db = (i64::from(s.rhythm_level)
            + i64::from(s.rhythm_volume)
            + i64::from(v.level)
            + i64::from(v.volume))
        .clamp(-31, 127);
        let gain = TOTAL_LEVEL[(32 + db) as usize] >> 4;
        let pan = if s.rhythm_mask & (1 << i) != 0 {
            0
        } else {
            v.pan
        };
        let count = (dest.len() / 2) as u32;
        let remaining = end - v.position;
        let advance = count.saturating_mul(v.step);
        let used = if advance <= remaining {
            count
        } else {
            remaining.div_ceil(v.step)
        };
        let mut position = v.position;
        v.position += advance.min(remaining);
        if !v.packed && (pan == 0 || gain == 0) {
            continue;
        }
        for frame in dest[..used as usize * 2].chunks_exact_mut(2) {
            let target = position / 1024;
            let pcm = if v.packed {
                let first = if position == 0 {
                    0
                } else {
                    (position - v.step) / 1024 + 1
                };
                for n in first..=target {
                    let byte = *v.samples_s16le.add((n / 2) as usize);
                    let code = if n & 1 == 0 { byte >> 4 } else { byte & 15 };
                    decode(&mut v.acc, &mut v.index, code);
                }
                v.acc << 4
            } else {
                let ptr = v.samples_s16le.add(target as usize * 2);
                i16::from_le_bytes([*ptr, *ptr.add(1)])
            };
            let sample = i32::from(pcm).wrapping_mul(gain) >> 12;
            position = position.wrapping_add(v.step);
            if pan & 2 != 0 {
                frame[0] = frame[0].wrapping_add(sample);
            }
            if pan & 1 != 0 {
                frame[1] = frame[1].wrapping_add(sample);
            }
        }
    }
}
