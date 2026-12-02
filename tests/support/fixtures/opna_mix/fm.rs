// Compiled into both chips. Compare the interleaved mix and the state that
// the next call inherits, including channels with different pan and PM depth.
extern crate std;
use std::io::Write;

fn main() {
    let mut out = std::io::BufWriter::new(std::io::stdout());
    // Every algorithm at every feedback level.
    for tone in 0..64u8 {
        let mut chip: OpnaState = unsafe { core::mem::zeroed() };
        let mut ram = [0; 262144];
        unsafe {
            assert_eq!(
                opna_init(&mut chip, size_of::<OpnaState>() as u32, &mut ram, 262144),
                0
            );
        }
        let write = |chip: &mut OpnaState, reg, value: u8| unsafe {
            assert_eq!(opna_write(chip, reg, value.into()), 0);
        };
        for ch in [0, 2, 0x101] {
            let bank = ch & 0x100;
            let index = ch & 3;
            for slot in [0, 4, 8, 12] {
                for (reg, value) in [
                    (0x30, 1 + slot),
                    (0x40, slot),
                    (0x50, 31),
                    (0x60, 0x9e),
                    (0x70, 27),
                    (0x80, 0x2f),
                ] {
                    write(&mut chip, reg + ch + slot, value as u8);
                }
            }
            write(&mut chip, 0xa4 + ch, 0x29);
            write(&mut chip, 0xa0 + ch, 0x91);
            write(&mut chip, 0xb0 + ch, tone);
            write(&mut chip, 0xb4 + ch, if bank != 0 { 0x80 } else { 0x77 });
            write(&mut chip, 0x28, (0xf0 | index | (bank >> 6)) as u8);
        }
        write(&mut chip, 0x29, 0x80);
        for mode in 0..=8 {
            write(&mut chip, 0x92, if mode == 0 { 0 } else { 7 + mode });
            write(&mut chip, 0x27, if mode & 1 == 0 { 0 } else { 0x40 });
            write(&mut chip, 0xad, 0x34);
            write(&mut chip, 0xa9, 0x55 + mode);
            write(&mut chip, 0x2d + u32::from(mode % 3), 0);
            write(&mut chip, 0x22, 8 + mode % 8);
            write(&mut chip, 0x28, 2);
            write(&mut chip, 0x28, 0xf2);
            let a = &mut chip.audio;
            for run in 0..6 {
                for frames in 1..=17 {
                    let mut pcm = [if run % 2 == 0 { 0 } else { 137 }; 34];
                    let mut dst = &mut pcm[..2 * frames];
                    if run % 2 != 0 {
                        a.fm_mix(dst);
                    } else {
                        while !dst.is_empty() {
                            #[cfg(candidate)]
                            let used = a.fm_span(dst, true);
                            #[cfg(not(candidate))]
                            let used = {
                                a.fm_mix(&mut dst[..2]);
                                1
                            };
                            assert!(used > 0);
                            dst = &mut dst[2 * used..];
                        }
                    }
                    for value in &pcm[..2 * frames] {
                        out.write_all(&value.to_le_bytes()).unwrap();
                    }
                    for ch in &a.channels {
                        for op in &ch.operators {
                            for value in [
                                op.previous_out as u32,
                                op.phase,
                                op.eg_count as u32,
                                op.eg_out as u32,
                                op.out as u32,
                            ] {
                                out.write_all(&value.to_le_bytes()).unwrap();
                            }
                        }
                    }
                }
            }
        }
    }
}
