// Compiled with the frozen one-frame implementation and again with the candidate.
// Compare state at register and render boundaries, including silent intervals.
extern crate std;
use std::io::Write;

fn main() {
    exercise_fm_wave();
    exercise_psg();
    for (cap, stride) in [(1, 1), (2, 2), (255, 1), (256, 2)] {
        exercise(cap, stride);
    }
}

// Sweep every sine phase at both edges of the audible log table. Negative
// SSG-EG levels can become audible after the sine and AM offsets are added.
fn exercise_fm_wave() {
    let mut op: state::Operator = unsafe { core::mem::zeroed() };
    let clock = operator::Clock::new(0);
    op.eg_count = 1;
    op.sensitivity = 0x30;
    op.amplitude_modulation = 1;
    let mut out = std::io::BufWriter::new(std::io::stdout());
    for level in [-9000, -5296, -4280, -4272, -8, 0, 8, 6648, 6656, 6664, 8184] {
        op.eg_out = level;
        #[cfg(candidate)]
        { op.wave_level = level.max(-8192) as u32; }
        for lfo in [None, Some(operator::Lfo { pm: 0, am: 255 })] {
            for angle in 0..1024 {
                let sample = op.calc(angle * 2, clock, lfo);
                out.write_all(&sample.to_le_bytes()).unwrap();
            }
        }
    }
}

// Compare unclipped stereo samples and the phases carried into the next call
// on the scalar reference and the interval renderer.
fn exercise_psg() {
    let mut psg: state::Psg = unsafe { core::mem::zeroed() };
    psg.init(0);
    let mut out = std::io::BufWriter::new(std::io::stdout());
    psg.noise_count = u32::MAX - 12345;
    psg.set_reg(0, 73, 0);
    let mut silent = [12345; 512];
    for (mixer, frames) in [(0x38, 256), (0x18, 255)] {
        psg.set_reg(7, mixer, 0);
        psg.mix(&mut silent[..2 * frames]);
        assert!(silent.iter().all(|&sample| sample == 12345));
        for phase in psg.tone_count.into_iter().chain([psg.noise_count, psg.envelope_count]) {
            out.write_all(&phase.to_le_bytes()).unwrap();
        }
    }
    for prescaler in 0..3 {
        for shape in 0..16 {
            let noise = if shape & 1 == 0 { 31 } else { 0 };
            let env = if shape & 2 == 0 { 111 } else { 1 };
            for (reg, value) in [
                (0, 37), (2, 51), (4, 123), (6, noise), (11, env),
                (13, shape), (8, 16), (9, 12), (10, 16),
            ] {
                psg.set_reg(reg, value, prescaler);
            }
            for mixer in [0x38, 0x07, 0x00, 0x15] {
                psg.set_reg(7, mixer, prescaler);
                for frames in [1, 7, 8, 9, 37, 256] {
                    let mut pcm = [12345; 512];
                    psg.mix(&mut pcm[..2 * frames]);
                    for v in &pcm[..2 * frames] {
                        out.write_all(&v.to_le_bytes()).unwrap();
                    }
                    for v in psg.tone_count.into_iter().chain([psg.noise_count, psg.envelope_count]) {
                        out.write_all(&v.to_le_bytes()).unwrap();
                    }
                }
            }
        }
    }
}

fn exercise(cap: u32, stride: u32) {
    unsafe {
        let mut state: OpnaState = core::mem::zeroed();
        let mut ram = [0x5a; 262144];
        opna_init(&mut state, size_of::<OpnaState>() as u32, &mut ram, 262144);
        let s = &mut state;
        let mut rem = 0;
        let mut cursor = 0;
        let rhythm = [0xa5; 62];
        for ch in 0..6 {
            opna_rhythm(s, ch, rhythm.as_ptr(), 31, 8000 + ch * 11025);
        }
        for ch in 0..3 {
            for slot in [0, 4, 8, 12] {
                for (reg, val) in [(0x30, 1), (0x40, 0), (0x50, 31), (0x60, 0x88), (0x80, 0x1f)] {
                    opna_write(s, reg + ch + slot, val);
                }
            }
            opna_write(s, 0xa4 + ch, 0x22);
            opna_write(s, 0xa0 + ch, 0x91);
        }
        for (reg, val) in [
            (0x28, 0xf0),
            (0x28, 0xf2),
            (0xb6, 0xf7),
            (0x22, 15),
            (0x11, 63),
            (0x18, 0xdf),
            (0x10, 63),
            (0, 53), // audible tone with edges inside a four-tick frame
            (7, 0x3e),
            (8, 15),
            (11, 1),
            (13, 9),
            (0x101, 0xc0),
            (0x104, 0),
            (0x10b, 255),
        ] {
            opna_write(s, reg, val);
        }
        for i in 0..88 {
            match i {
                1 => {
                    opna_write(s, 0x2e, 0);
                }
                2 => {
                    opna_write(s, 0x92, 12);
                }
                3 => {
                    opna_write(s, 0x28, 2);
                }
                9 => { opna_write(s, 0x28, 0xf2); }
                10 | 12 => {
                    let channel = if i == 10 { 2 } else { 0 };
                    opna_write(s, 0x28, channel as u32);
                    for op in &mut s.audio.channels[channel].operators {
                        op.eg_level = 1023;
                        op.eg_count = op.eg_count_delta + 1;
                    }
                }
                14 => {
                    opna_write(s, 0x28, 0xf0);
                }
                16 => {
                    opna_write(s, 0xad, 0x30);
                    opna_write(s, 0xa9, 0x55);
                    opna_write(s, 0x27, 0x40);
                }
                17 => {
                    opna_write(s, 0x27, 0);
                }
                18 => {
                    opna_write(s, 7, 0x36);
                }
                19 => {
                    opna_write(s, 8, 16);
                }
                20 => {
                    opna_write(s, 7, 0x3e);
                }
                21 => {
                    opna_write(s, 0x28, 0xf2);
                }
                22 => {
                    opna_write(s, 8, 16);
                }
                23 => {
                    opna_write(s, 0x24, 255);
                    opna_write(s, 0x25, 3);
                    opna_write(s, 0x26, 255);
                    opna_write(s, 0x27, 0x8f);
                }
                25 => {
                    opna_write(s, 0x27, 0);
                }
                30 | 32 | 34 | 65 | 67 => {
                    opna_write(s, 0x10a, if i == 30 || i == 65 { 64 } else { 255 });
                    opna_write(s, 0x100, 0xa0);
                }
                36..=51 => {
                    opna_write(s, 0xb0, (i / 2) % 8);
                    opna_write(s, 0x22, (i & 1) * 8);
                }
                53 | 54 => {
                    opna_write(s, 0x27, 0);
                    opna_write(s, 0x2d, 0);
                    opna_write(s, 0x24, 255);
                    opna_write(s, 0x25, 0);
                    opna_write(s, 0x26, 255);
                    opna_write(s, 0x27, if i == 53 { 0x85 } else { 0x0a });
                    rem = 0;
                }
                55 => { opna_write(s, 0x27, 0); }
                59 | 62 => {
                    opna_write(s, 0x28, 0xf2);
                }
                60 | 63 => {
                    opna_write(s, 0x28, 2);
                    // Put all four release deadlines on sample two.
                    for op in &mut s.audio.channels[2].operators {
                        op.eg_level = 1023;
                        op.eg_count = op.eg_count_delta + 1;
                    }
                }
                80 => {
                    // Two active voices, initially on opposite stereo outputs.
                    opna_write(s, 0x92, 0);
                    opna_write(s, 0x28, 0);
                    opna_write(s, 0x28, 2);
                    opna_write(s, 0xb0, 0x3f);
                    opna_write(s, 0xb2, 0x3a);
                    opna_write(s, 0xb4, 0x80);
                    opna_write(s, 0xb6, 0x47);
                    opna_write(s, 0x22, 15);
                    opna_write(s, 0x28, 0xf0);
                    opna_write(s, 0x28, 0xf2);
                }
                82 => { opna_write(s, 0xb4, 0x40); }
                84 => { opna_write(s, 0x22, 0); }
                86 => { opna_write(s, 0xb4, 0); }
                _ => {}
            }
            let frames = if i == 54 {
                37
            } else if i == 2 {
                1
            } else {
                [37, 201, 113, 256, 1][i as usize % 5]
            };
            let mut pcm = [0; 1024];
            if (60..80).contains(&i) {
                opna_render(s, pcm.as_mut_ptr(), frames);
                std::io::stdout()
                    .write_all(&pcm[..4 * frames as usize])
                    .unwrap();
            } else {
                let mut n = 0;
                let mut written = 0;
                while n < frames {
                    let phase = cursor % stride;
                    #[cfg(candidate)]
                    let used = render_us_span(
                        s,
                        pcm.as_mut_ptr().add(written),
                        cap.min(frames - n),
                        stride,
                        phase,
                        &mut rem,
                    );
                    #[cfg(not(candidate))]
                    let used = {
                        let _ = cap;
                        let mut sample = [0; 4];
                        opna_render(s, sample.as_mut_ptr(), 1);
                        if phase == 0 {
                            pcm[written..written + 4].copy_from_slice(&sample);
                        }
                        let mut irq = 0;
                        rem += 1_000_000;
                        opna_count(s, rem / 44100, &mut irq);
                        rem %= 44100;
                        1
                    };
                    assert!(used > 0 && used <= frames - n);
                    // Compare every internal stereo sample across the first odd
                    // boundary, including the discarded head of the second span.
                    if i < 2 && stride == 2 {
                        for sample in &s.stereo_scratch[..2 * used as usize] {
                            std::io::stdout().write_all(&((*sample).clamp(-32768, 32767) as i16).to_le_bytes()).unwrap();
                        }
                    }
                    #[cfg(candidate)]
                    if cap == 256 && n == 0 {
                        let expected = match i {
                            0 => Some(37), // no deadline
                            1 => { assert_eq!(phase, 1); None }
                            10 => Some(2), // only channel 3 releases
                            53 => Some(4), // Timer A expires at 73 us
                            54 => Some(13), // Timer B expires at 289 us
                            _ => None,
                        };
                        if let Some(expected) = expected { assert_eq!(used, expected); }
                    }
                    written += ((used + stride - 1 - phase) / stride * 4) as usize;
                    cursor += used;
                    n += used;
                }
                std::io::stdout().write_all(&pcm[..written]).unwrap();
            }
            let a = &s.audio;
            let ad = &a.adpcm;
            for v in [
                rem,
                a.psg.envelope_count,
                a.lfo_count,
                a.pm_value as u32,
                a.status,
                s.timer.count_a as u32,
                s.timer.count_b as u32,
                s.timer.status as u32,
                ad.address,
                ad.playing as u32,
                ad.phase as u32,
                ad.current_mix as u32,
                ad.previous_mix as u32,
                ad.output as u32,
            ] {
                std::io::stdout().write_all(&v.to_le_bytes()).unwrap();
            }
            for v in a
                .psg
                .tone_count
                .into_iter()
                .chain([a.psg.noise_count])
                .chain(a.rhythm.iter().map(|voice| voice.position))
            {
                std::io::stdout().write_all(&v.to_le_bytes()).unwrap();
            }
            for ch in &a.channels {
                for op in &ch.operators {
                    for v in [
                        op.phase,
                        op.phase_delta,
                        op.eg_out as u32,
                        op.eg_phase,
                        op.eg_count_delta as u32,
                        op.eg_curve_count as u32,
                        op.eg_count as u32,
                        op.tl_out as u32,
                        op.eg_next_level as u32,
                        op.ssg_phase as u32,
                        op.ssg_offset as u32,
                        op.ssg_vector as u32,
                        op.total_level_latch,
                        op.previous_out as u32,
                        op.out as u32,
                    ] {
                        std::io::stdout().write_all(&v.to_le_bytes()).unwrap();
                    }
                }
            }
        }
    }
}
