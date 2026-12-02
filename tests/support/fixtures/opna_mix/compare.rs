extern crate candidate;
extern crate scalar;

const LENGTHS: [usize; 25] = [
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 31, 32, 33, 63, 64, 65, 255, 256,
];

struct Pair {
    new: candidate::state::Psg,
    old: scalar::state::Psg,
}

impl Pair {
    fn new() -> Self {
        // The chip init entry point expects zeroed storage.
        let mut pair: Self = unsafe { std::mem::zeroed() };
        pair.new.init(0);
        pair.old.init(0);
        pair
    }

    fn reg(&mut self, reg: usize, value: u8, prescaler: u8) {
        self.new.set_reg(reg, value, prescaler);
        self.old.set_reg(reg, value, prescaler);
    }

    fn clock(&mut self, prescaler: u8) {
        self.new.set_clock(prescaler);
        self.old.set_clock(prescaler);
    }

    fn compare(&mut self, frames: usize) {
        let mut new = [17; 512];
        let mut old = new;
        self.new.mix(&mut new[..2 * frames]);
        self.old.mix(&mut old[..2 * frames]);
        assert_eq!(
            new, old,
            "PSG PCM reg7={} frames={frames}",
            self.new.registers[7]
        );
    }
}

fn gates() {
    let mut p = Pair::new();
    for mixer in 0..64 {
        for voices in 0..27 {
            let case = mixer as usize * 27 + voices;
            for ch in 0..3 {
                p.reg(2 * ch, 6 + ch as u8, 0);
                p.reg(8 + ch, [0, 15, 16][voices / 3usize.pow(ch as u32) % 3], 0);
            }
            p.reg(11, [1, 7, 255][case % 3], 0);
            p.reg(13, (case % 16) as u8, 0);
            p.reg(7, mixer, 0);
            p.compare(LENGTHS[case % LENGTHS.len()]);
            p.reg(7, 0x37, 0);
            p.reg(8, 15, 0);
            p.compare(65);
        }
    }
    println!("PSG mixer/voice states 1728, audible noise follow-ups 1728, lengths 25");
}

fn periods() {
    let mut p = Pair::new();
    p.reg(7, 0x37, 0);
    p.reg(8, 15, 0);
    let mut counts = [0; 2];
    for prescaler in 0..3 {
        for period in 0..32 {
            for clock_last in [false, true] {
                if !clock_last {
                    p.clock(prescaler);
                }
                p.reg(6, period, prescaler);
                if clock_last {
                    p.clock(prescaler);
                }
                let step = p.old.noise_period;
                counts[usize::from(step >= 16384)] += 1;
                // Cross a full u32 noise cycle for every setting, without resetting.
                let mut left = (1u64 << 32).div_ceil(4 * u64::from(step)) as usize + 1;
                for frames in LENGTHS.into_iter().cycle() {
                    let n = frames.min(left);
                    p.compare(n);
                    left -= n;
                    if left == 0 {
                        break;
                    }
                }
            }
        }
    }
    assert!(counts.iter().all(|&n| n > 0));
    println!("PSG noise slow={} fast={}", counts[0], counts[1]);
}

fn noise_boundaries() {
    let mut pair = Pair::new();
    pair.reg(7, 0x37, 0);
    pair.reg(8, 15, 0);
    let width = 1u32 << 17;
    for step in [width / 8 - 1, width / 8, width - 1, width, 2 * width + 1] {
        for boundary in [0u32, width, 32 * width, 1023 * 32 * width] {
            for phase in [boundary.wrapping_sub(1), boundary, boundary + 1] {
                for frames in 1..=8 {
                    pair.old.noise_period = step;
                    pair.new.noise_period = step;
                    pair.old.noise_count = phase;
                    pair.new.noise_count = phase;
                    pair.compare(frames);
                    assert_eq!(pair.old.noise_count, pair.new.noise_count);
                }
            }
        }
    }
}

fn playback() {
    let mut ram = [0; 0x40000];
    // Two successive maximum-magnitude nibbles reach each signed rail.
    for (i, byte) in ram.iter_mut().enumerate() {
        *byte = if i % 2 == 0 { 0x77 } else { 0xff };
    }
    for level in [0, 255] {
        for delta in [2048, 8191, 8192, 8193, 16384] {
            for repeat in [false, true] {
                let mut new = unsafe { std::mem::zeroed() };
                let mut old = unsafe { std::mem::zeroed() };
                macro_rules! setup {
                    ($chip:ident, $state:ident) => {{
                        $chip::adpcm::init(&mut $state);
                        for (reg, value) in [
                            (0x101, 0xc0),
                            (0x104, 7),
                            (0x10b, level),
                            (0x100, if repeat { 0xb0 } else { 0xa0 }),
                        ] {
                            $chip::adpcm::write(&mut $state, &mut ram, reg, value);
                        }
                        $state.adpcm.phase_delta = delta;
                    }};
                }
                setup!(candidate, new);
                setup!(scalar, old);
                let mut audible = false;
                for frames in LENGTHS {
                    let mut a = vec![0; 2 * frames];
                    let mut b = a.clone();
                    candidate::adpcm::mix(&mut new, &ram, &mut a);
                    scalar::adpcm::mix(&mut old, &ram, &mut b);
                    assert_eq!(a, b, "ADPCM level={level} delta={delta} repeat={repeat}");
                    audible |= a.iter().any(|&v| v != 0);
                }
                assert_eq!(new.adpcm.playing != 0, repeat);
                assert_eq!(audible, level != 0);
            }
        }
    }
    println!("ADPCM playback cases 20");
}

fn main() {
    candidate::check_work();
    let edges = [i32::MIN, i32::MIN + 1, -1, 0, 1, i32::MAX - 1, i32::MAX];
    for phase in -8192i32..=8192 {
        for prev in edges {
            for cur in edges {
                let old = phase
                    .wrapping_mul(prev)
                    .wrapping_add((8192 - phase).wrapping_mul(cur));
                assert_eq!(candidate::adpcm::interpolation_sum(phase, prev, cur), old);
            }
        }
    }
    println!("ADPCM interpolation bit comparisons {}", 16385 * 49);
    gates();
    noise_boundaries();
    periods();
    playback();
}
