// Port of fmgen_psg.cpp (Copyright (C) cisc 1997, 1999).
use crate::{state::Psg, tables::*};

const OVERSAMPLING: u32 = 2;
const TONE_SHIFT: u32 = 24;
const ENV_SHIFT: u32 = 22;
const NOISE_SHIFT: u32 = 14;

// Net signed amplitude of four ticks, indexed by the four gate bits.
const WEIGHT: [i32; 16] = [-4, -2, -2, 0, -2, 0, 0, 2, -2, 0, 0, 2, 0, 2, 2, 4];

fn weighted_row(level: i32) -> [i32; 16] {
    let two = level << 1;
    let four = level << 2;
    [
        -four, -two, -two, 0, -two, 0, 0, two, -two, 0, 0, two, 0, two, two, four,
    ]
}

fn clocked_delta(step: u32, ticks: u32) -> u32 {
    if ticks == 32 {
        step << 5
    } else {
        step.wrapping_mul(ticks)
    }
}

impl Psg {
    /// Initialize zeroed chip storage. Subsequent hardware resets preserve tone/noise phase.
    pub fn init(&mut self, prescaler: u8) {
        self.mask = 0x3f;
        self.tone_count = [0; 3];
        self.noise_count = 0;
        self.reset(prescaler);
    }

    pub fn reset(&mut self, prescaler: u8) {
        for reg in 0..16 {
            self.set_reg(
                reg,
                if matches!(reg, 7 | 14 | 15) { 255 } else { 0 },
                prescaler,
            );
        }
    }

    pub fn set_channel_mask(&mut self, muted: i32) {
        self.mask = !muted;
        for ch in 0..3 {
            self.update_level(ch);
        }
    }

    fn update_level(&mut self, ch: usize) {
        self.output_level[ch] = if self.mask & (1 << ch) != 0 {
            PSG_VOLUME[usize::from(self.registers[8 + ch] & 15) * 2 + 1] as u32
        } else {
            0
        };
    }

    pub fn set_clock(&mut self, prescaler: u8) {
        for reg in [0, 2, 4, 6, 11] {
            self.set_reg(reg, self.registers[reg], prescaler);
        }
        // SetClock halves the noise increment; SetReg(6) uses the full increment.
        self.noise_period /= 2;
    }

    pub fn set_reg(&mut self, reg: usize, data: u8, prescaler: u8) {
        if reg >= self.registers.len() {
            return;
        }
        self.registers[reg] = data;
        let p = usize::from(prescaler);
        match reg {
            0..=5 => {
                let ch = reg / 2;
                let period = self.word(ch * 2) & 0xfff;
                self.tone_period[ch] =
                    [TONE_BASE_P0[0], TONE_BASE_P1[0], TONE_BASE_P2[0]][p] / period.max(1);
            }
            6 => {
                self.noise_period = [NOISE_BASE_P0[0], NOISE_BASE_P1[0], NOISE_BASE_P2[0]][p]
                    / u32::from(data & 31).max(1)
            }
            8..=10 => self.update_level(reg - 8),
            11 | 12 => {
                let base = [ENV_BASE_P0[0], ENV_BASE_P1[0], ENV_BASE_P2[0]][p];
                let period = self.word(11);
                self.envelope_period = base.checked_div(period).unwrap_or(base * 2);
            }
            13 => self.envelope_count = 0,
            _ => {}
        }
    }

    fn word(&self, low: usize) -> u32 {
        u32::from(u16::from_le_bytes([
            self.registers[low],
            self.registers[low + 1],
        ]))
    }

    fn fold_envelope(&self, mut phase: u32, limit: u32) -> u32 {
        if phase >= limit {
            if self.registers[13] & 0x0b != 0x0a {
                phase |= limit / 2;
            }
            phase &= limit - 1;
        }
        phase
    }

    /// Add PSG output to interleaved i32 stereo frames.
    pub fn mix(&mut self, stereo: &mut [i32]) {
        let enabled = !self.registers[7];
        if enabled & 63 == 0
            && (self.registers[8] | self.registers[9] | self.registers[10]) & 31 == 0
        {
            return;
        }
        let envelope = core::array::from_fn::<_, 3, _>(|ch| {
            self.mask & (1 << ch) != 0 && self.registers[8 + ch] & 16 != 0
        });
        let use_env = envelope.contains(&true);
        let frames = (stereo.len() / 2) as u32;
        let ticks = frames << OVERSAMPLING;
        // Noise that no sounding voice mixes in only advances its phase.
        let tones_only = !use_env
            && (0..3).all(|ch| enabled & (8 << ch) == 0 || self.output_level[ch] == 0);
        if tones_only && enabled & 0x38 != 0 {
            self.noise_count = self
                .noise_count
                .wrapping_add(self.noise_period.wrapping_mul(ticks));
        }
        // Games leave the mixer enabled through rests. Only the phases
        // need to advance until the next volume register write.
        if !use_env && self.output_level == [0; 3] {
            for (phase, step) in self.tone_count.iter_mut().zip(self.tone_period) {
                *phase = phase.wrapping_add(step.wrapping_mul(ticks));
            }
            self.advance_idle_envelope(frames);
            return;
        }
        if tones_only {
            // Four substeps of a square wave. Each high contributes +level
            // and each low -level. Even silent oscillators retain their phase.
            let levels: [i32; 3] = core::array::from_fn(|ch| {
                if enabled & (1 << ch) != 0 && self.tone_period[ch] <= 1 << TONE_SHIFT {
                    self.output_level[ch] as i32
                } else {
                    0
                }
            });
            let dc = -(self.output_level.iter().sum::<u32>() as i32) * 4;
            const BLOCK_FRAMES: usize = 64;
            for block in stereo.chunks_mut(2 * BLOCK_FRAMES) {
                let count = block.len() / 2;
                let mut storage = [core::mem::MaybeUninit::uninit(); BLOCK_FRAMES];
                let changes = storage[..count].write_copy_of_slice(&[0; BLOCK_FRAMES][..count]);
                let mut running = dc;
                for (ch, &level) in levels.iter().enumerate() {
                    let step = self.tone_period[ch];
                    let phase = self.tone_count[ch];
                    let delta = if count == BLOCK_FRAMES {
                        step << 8
                    } else {
                        step.wrapping_mul(4 * count as u32)
                    };
                    self.tone_count[ch] = phase.wrapping_add(delta);
                    if level != 0 {
                        running += Self::add_square(changes, phase, step, level);
                    }
                }
                for (frame, change) in block.chunks_exact_mut(2).zip(changes.iter()) {
                    running += change;
                    let sample = running / 4;
                    frame[0] = frame[0].wrapping_add(sample);
                    frame[1] = frame[1].wrapping_add(sample);
                }
            }
            self.advance_idle_envelope(frames);
            return;
        }
        self.mix_clocked(stereo, enabled, envelope, use_env);
        if !use_env {
            self.advance_idle_envelope(frames);
        }
    }

    /// Record only the changes in the four-tick sum. At an edge inside
    /// a frame, the new level affects its remaining ticks and the entire
    /// next frame. The caller integrates these changes once for all voices.
    fn add_square(changes: &mut [i32], mut phase: u32, step: u32, level: i32) -> i32 {
        const HALF: u32 = 1 << (TONE_SHIFT + OVERSAMPLING);
        let initial = if phase & HALF != 0 { 8 * level } else { 0 };
        let mut delta = if phase & HALF != 0 {
            -2 * level
        } else {
            2 * level
        };
        let end = 4 * changes.len() as u32;
        let mut pos = 0;
        while pos < end {
            let n = Self::run_ticks(!phase & (HALF - 1), step, end - pos);
            pos += n;
            if pos == end {
                break;
            }
            phase = phase.wrapping_add(step * n);
            let frame = (pos >> 2) as usize;
            let ticks = (pos & 3) as i32;
            changes[frame] += delta * (4 - ticks);
            if ticks != 0 && frame + 1 < changes.len() {
                changes[frame + 1] += delta * ticks;
            }
            delta = -delta;
        }
        initial
    }

    fn mix_clocked(&mut self, stereo: &mut [i32], enabled: u8, envelope: [bool; 3], use_env: bool) {
        const ENV_LIMIT: u32 = 1 << (ENV_SHIFT + OVERSAMPLING + 6);
        let shape = usize::from(self.registers[13] & 15) * 64;
        let frames = (stereo.len() / 2) as u32;
        let use_noise = (0..3)
            .any(|ch| enabled & (8 << ch) != 0 && (envelope[ch] || self.output_level[ch] != 0));
        if !use_noise {
            self.noise_count = self
                .noise_count
                .wrapping_add(self.noise_period.wrapping_mul(frames * 4));
        }
        let tone_enabled: [bool; 3] = core::array::from_fn(|ch| {
            enabled & (1 << ch) != 0
                && self.tone_period[ch] <= 1 << TONE_SHIFT
                && (envelope[ch] || self.output_level[ch] != 0)
        });
        let levels: [i32; 3] = core::array::from_fn(|ch| {
            if envelope[ch] {
                0
            } else {
                self.output_level[ch] as i32
            }
        });
        let rows = levels.map(weighted_row);
        // Each bit is one oversample. OR combines the tone and noise gates
        // before any rounding, including edges inside an output frame.
        for block in stereo.chunks_mut(16) {
            let ticks = (block.len() / 2 * 4) as u32;
            let noise = if use_noise {
                let bits = Self::noise_bits(self.noise_count, self.noise_period, ticks);
                self.noise_count = self
                    .noise_count
                    .wrapping_add(clocked_delta(self.noise_period, ticks));
                bits
            } else {
                0
            };
            let gates: [u32; 3] = core::array::from_fn(|ch| {
                let phase = self.tone_count[ch];
                let step = self.tone_period[ch];
                self.tone_count[ch] = phase.wrapping_add(clocked_delta(step, ticks));
                let tone = if tone_enabled[ch] {
                    Self::square_bits(phase, step, ticks)
                } else {
                    0
                };
                if enabled & (8 << ch) != 0 {
                    tone | noise
                } else {
                    tone
                }
            });
            let mut sums = [0i32; 8];
            for ch in 0..3 {
                if levels[ch] != 0 {
                    let mut pattern = gates[ch];
                    for sum in &mut sums[..(ticks / 4) as usize] {
                        *sum += rows[ch][(pattern & 15) as usize];
                        pattern >>= 4;
                    }
                }
            }
            if use_env && self.envelope_period >= 1 << ENV_SHIFT {
                self.add_dense_envelope(&mut sums[..(ticks / 4) as usize], gates, envelope, shape);
            } else if use_env {
                const WIDTH: u32 = 1 << (ENV_SHIFT + OVERSAMPLING);
                let mut start = 0;
                while start < ticks {
                    let phase = self.envelope_count;
                    let n =
                        Self::run_ticks(!phase & (WIDTH - 1), self.envelope_period, ticks - start);
                    let level = PSG_ENVELOPE[shape + (phase / WIDTH) as usize];
                    for ch in 0..3 {
                        if envelope[ch] {
                            Self::add_gated(&mut sums, gates[ch], level, start, start + n);
                        }
                    }
                    self.envelope_count =
                        self.fold_envelope(phase + self.envelope_period * n, ENV_LIMIT);
                    start += n;
                }
            }
            for (frame, sum) in block.chunks_exact_mut(2).zip(sums) {
                let sample = sum / 4;
                frame[0] = frame[0].wrapping_add(sample);
                frame[1] = frame[1].wrapping_add(sample);
            }
        }
    }

    // `last` is the distance to the final phase position in this run.
    // Skip the division if even the last sampled tick is still in range.
    // The tone filter bounds step to 2^24 over at most 256 ticks. The
    // clocked path uses smaller steps over at most 32 ticks.
    fn run_ticks(last: u32, step: u32, remaining: u32) -> u32 {
        if step * (remaining - 1) <= last {
            remaining
        } else {
            last / step + 1
        }
    }

    fn square_bits(mut phase: u32, step: u32, ticks: u32) -> u32 {
        const HALF: u32 = 1 << (TONE_SHIFT + OVERSAMPLING);
        let mut pos = 0;
        let mut bits = 0;
        while pos < ticks {
            let n = Self::run_ticks(!phase & (HALF - 1), step, ticks - pos);
            if phase & HALF != 0 {
                bits |= (u32::MAX >> (32 - n)) << pos;
            }
            phase = phase.wrapping_add(step * n);
            pos += n;
        }
        bits
    }

    fn noise_bits(mut phase: u32, step: u32, ticks: u32) -> u32 {
        const WIDTH: u32 = 1 << (NOISE_SHIFT + OVERSAMPLING + 1);
        if step >= WIDTH / 8 {
            const WORD_WIDTH: u32 = 32 * WIDTH;
            const LAST_WORD: u32 = u32::MAX / WORD_WIDTH;
            // Keep the block's position relative to its first table word.
            // Even at the fastest prescaler, 32 steps fit comfortably in i32.
            let first = (phase % WORD_WIDTH) as i32;
            let mut pos = first + clocked_delta(step, ticks) as i32 - step as i32;
            let first_word = phase / WORD_WIDTH;
            let mut bits = 0;
            loop {
                let word_offset = pos as u32 / WORD_WIDTH;
                let index = (first_word + word_offset) & LAST_WORD;
                let word = PSG_NOISE[index as usize];
                let lower = first.max((word_offset * WORD_WIDTH) as i32);
                // Descending taps append at bit zero. The last word stops
                // at the first requested tick, including partial blocks.
                while pos >= lower {
                    let cell = (pos as u32 / WIDTH) & 31;
                    bits = (bits << 1) | ((word >> cell) & 1);
                    pos -= step as i32;
                }
                if pos < first {
                    return bits;
                }
            }
        }
        let mut bits = 0;
        let mut pos = 0;
        while pos < ticks {
            let bit = phase / WIDTH;
            let word = PSG_NOISE[((bit >> 5) & 2047) as usize] >> (bit & 31);
            let mut last = !phase & (WIDTH - 1);
            let reach = step * (ticks - pos - 1);
            let mut cell = bit & 31;
            let mut following = word;
            // On this path step < WIDTH / 8, so a 32-tick mask spans at
            // most four further cells. Stop at a table-word boundary too.
            while last < reach && cell < 31 && (following ^ (following >> 1)) & 1 == 0 {
                last += WIDTH;
                following >>= 1;
                cell += 1;
            }
            let n = Self::run_ticks(last, step, ticks - pos);
            if word & 1 != 0 {
                bits |= (u32::MAX >> (32 - n)) << pos;
            }
            phase = phase.wrapping_add(step * n);
            pos += n;
        }
        bits
    }

    fn add_gated(sums: &mut [i32; 8], gates: u32, level: u32, mut pos: u32, end: u32) {
        if level == 0 {
            return;
        }
        if pos == 0 && end == 32 {
            let row = weighted_row(level as i32);
            let mut pattern = gates;
            for sum in sums {
                *sum += row[(pattern & 15) as usize];
                pattern >>= 4;
            }
            return;
        }
        while pos < end {
            let n = (4 - (pos & 3)).min(end - pos);
            let pattern = (gates >> pos) & ((1 << n) - 1);
            sums[(pos / 4) as usize] += (WEIGHT[pattern as usize] + (4 - n) as i32) * level as i32;
            pos += n;
        }
    }

    // At short envelope periods keep the four different amplitudes, but
    // reuse the packed gates and the sum of these amplitudes for all voices.
    fn add_dense_envelope(
        &mut self,
        sums: &mut [i32],
        mut gates: [u32; 3],
        envelope: [bool; 3],
        shape: usize,
    ) {
        const SHIFT: u32 = ENV_SHIFT + OVERSAMPLING;
        let mut phase = self.envelope_count;
        for sum in sums {
            let levels: [i32; 4] = core::array::from_fn(|_| {
                let level = PSG_ENVELOPE[shape + (phase >> SHIFT) as usize];
                phase = self.fold_envelope(phase + self.envelope_period, 1 << (SHIFT + 6));
                level as i32
            });
            let total: i32 = levels.iter().sum();
            for ch in 0..3 {
                if envelope[ch] {
                    let nibble = gates[ch] & 15;
                    *sum += match nibble {
                        0 => -total,
                        15 => total,
                        _ => {
                            let mut signed = 0;
                            for (i, &level) in levels.iter().enumerate() {
                                signed += if nibble & (1 << i) != 0 {
                                    level
                                } else {
                                    -level
                                };
                            }
                            signed
                        }
                    };
                    gates[ch] >>= 4;
                }
            }
        }
        self.envelope_count = phase;
    }

    fn advance_idle_envelope(&mut self, frames: u32) {
        let limit = 1 << (ENV_SHIFT + OVERSAMPLING + 6 - 8);
        // Truncate the increment before multiplying. Over at most 256 frames
        // the sum fits u32. Once a holding shape crosses the limit, each
        // subsequent wrap retains the high half, just as one final fold does.
        let delta = (self.envelope_period >> (8 - OVERSAMPLING)).wrapping_mul(frames);
        let phase = (self.envelope_count >> 8).wrapping_add(delta);
        self.envelope_count = self.fold_envelope(phase, limit) << 8;
    }
}
