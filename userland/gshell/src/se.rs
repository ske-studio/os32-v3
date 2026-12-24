//! GUI_SE_DESIGN §2–5. Only the foreground top level owns a chip.
//! Application callbacks can leave one request and never touch the device.
use os32api::av::SND2_RegW;

pub const SE_START: u8 = 1;
pub const SE_NOTICE: u8 = 2;
pub const SE_ASK: u8 = 3;
pub const SE_MENU: u8 = 4;

pub trait Chip {
    fn now(&mut self) -> u32;
    fn pick(&mut self) -> Option<(u32, bool)>;
    fn open(&mut self, dev: u32) -> Result<u32, i32>;
    fn write(&mut self, h: u32, w: &[SND2_RegW]) -> i32;
    fn run(&mut self, h: u32) -> i32;
    fn reset(&mut self, h: u32);
    fn close(&mut self, h: u32);
}

pub struct Api;
impl Chip for Api {
    fn now(&mut self) -> u32 { unsafe { (os32api::api().get_tick)() } }
    fn pick(&mut self) -> Option<(u32, bool)> {
        // os32_snd2.h
        const KIND_FM: u32 = 2;
        const SOFT_CPU: u32 = 0x10;
        const FM_MASK: u32 = 0x60;
        const FM_NONE: u32 = 0x60;
        const FM_HW: u32 = 0x20;
        let mut soft = None;
        unsafe {
            let a = os32api::api();
            for i in 0..(a.snd2_dev_count)() {
                let mut d = core::mem::zeroed();
                if (a.snd2_dev_info)(i as u32, &mut d) != 0 { continue; }
                let policy = d.flags & FM_MASK;
                if policy == FM_NONE { return None; }
                if d.kind != KIND_FM { continue; }
                if d.flags & SOFT_CPU == 0 { return Some((d.dev, false)); }
                if policy != FM_HW { soft = Some((d.dev, true)); }
            }
        }
        soft
    }
    fn open(&mut self, dev: u32) -> Result<u32, i32> {
        let mut h = 0;
        let rc = unsafe { (os32api::api().snd2_chip_open)(dev, &mut h) };
        if rc == 0 { Ok(h) } else { Err(rc) }
    }
    fn write(&mut self, h: u32, w: &[SND2_RegW]) -> i32 {
        unsafe { (os32api::api().snd2_chip_write)(h, w.as_ptr(), w.len() as u32) }
    }
    fn run(&mut self, h: u32) -> i32 { unsafe { (os32api::api().snd2_chip_run)(h) } }
    fn reset(&mut self, h: u32) { unsafe { (os32api::api().snd2_chip_reset)(h); } }
    fn close(&mut self, h: u32) { unsafe { (os32api::api().snd2_chip_close)(h); } }
}

struct Sound {
    hold: u32,
    dr: u8,
    // tick, block and F-number packed for A4/A0
    notes: &'static [(u32, u16)],
}
const C: u16 = (5 << 11) | 618;
const E: u16 = (5 << 11) | 779;
const G: u16 = (5 << 11) | 926;
const A: u16 = (5 << 11) | 1040;
const HIGH_C: u16 = (6 << 11) | 618;
const SOUNDS: [Sound; 4] = [
    Sound { hold: 150, dr: 12, notes: &[(0, C), (12, E), (24, G)] },
    Sound { hold: 35, dr: 16, notes: &[(0, A)] },
    Sound { hold: 45, dr: 16, notes: &[(0, E), (10, A)] },
    Sound { hold: 8, dr: 21, notes: &[(0, HIGH_C)] },
];

const fn reg(reg: u8, val: u8) -> SND2_RegW { SND2_RegW { bank: 0, reg, val, rsv: 0 } }

fn note(ch: u8, pitch: u16) -> [SND2_RegW; 3] {
    [reg(0xa4 + ch, (pitch >> 8) as u8), reg(0xa0 + ch, pitch as u8), reg(0x28, 0xf0 + ch)]
}

fn begin(c: &mut impl Chip, h: u32, id: u8) -> i32 {
    let sound = &SOUNDS[id as usize - 1];
    let click = id == SE_MENU;
    let dr = sound.dr;
    let rows = [
        if click { [1, 5, 2, 4] } else { [3, 7, 1, 2] },
        if click { [0x20, 0x28, 12, 24] } else { [0x28, 0x32, 12, 20] },
        [0x1f; 4],
        if click { [0x18, 0x1a, dr, dr] } else { [14, 18, dr, dr] },
        [0; 4], [if click { 0xfa } else { 0xf8 }; 4], [0; 4],
    ];
    let mut w = [reg(0x2d, 0); 1 + 30 * 3 + 3];
    let mut n = 1;
    for ch in 0..sound.notes.len() as u8 {
        for (i, row) in rows.iter().enumerate() {
            for (j, &v) in row.iter().enumerate() {
                w[n] = reg(0x30 + i as u8 * 16 + j as u8 * 4 + ch, v);
                n += 1;
            }
        }
        w[n] = reg(0xb0 + ch, if click { 4 } else { 0x1c });
        w[n + 1] = reg(0xb4 + ch, 0xc0);
        n += 2;
    }
    w[n..n + 3].copy_from_slice(&note(0, sound.notes[0].1));
    c.write(h, &w[..n + 3])
}

#[derive(Clone, Copy)]
struct Playing {
    h: u32,
    soft: bool,
    id: u8,
    start: u32,
    early: u32,
    next: usize,
}

// Single foreground, no yield between reading and updating these fields.
static mut ON: bool = false;
static mut REQUEST: u8 = 0;
static mut PLAYING: Option<Playing> = None;

pub fn is_on() -> bool { unsafe { ON } }

pub fn set_on(c: &mut impl Chip, on: bool) {
    unsafe { ON = on; }
    if !on { stop(c); }
}

pub fn request(id: u8) {
    unsafe {
        if ON && matches!(id, SE_START | SE_NOTICE | SE_ASK | SE_MENU) && REQUEST != SE_START
            && !PLAYING.is_some_and(|p| p.id == SE_START) {
            REQUEST = id;
        }
    }
}

pub fn pending() -> bool { unsafe { REQUEST != 0 || matches!(PLAYING, Some(_)) } }

fn release(c: &mut impl Chip, p: Playing) {
    unsafe { PLAYING = None; }
    if p.soft { c.reset(p.h); }
    c.close(p.h);
}

pub fn stop(c: &mut impl Chip) {
    unsafe { REQUEST = 0; }
    if let Some(p) = unsafe { PLAYING } { release(c, p); }
}

pub fn step(c: &mut impl Chip) {
    if !pending() { return; }
    let mut elapsed = 0;
    if let Some(p) = unsafe { PLAYING } {
        elapsed = c.now().wrapping_sub(p.start);
        let hold = SOUNDS[p.id as usize - 1].hold + if p.soft { 10 } else { 0 };
        if elapsed >= hold { release(c, p); }
    }
    let id = unsafe { let id = REQUEST; REQUEST = 0; id };
    let current = unsafe { PLAYING };
    if id != 0 {
        let (h, soft) = if let Some(p) = current {
            if c.write(p.h, &[reg(0x28, 0), reg(0x28, 1), reg(0x28, 2)]) < 0 {
                stop(c);
                return;
            }
            (p.h, p.soft)
        } else {
            let Some((dev, soft)) = c.pick() else { return; };
            let h = match c.open(dev) { Ok(h) => h, Err(_) => return };
            (h, soft)
        };
        // On replacement the first note also follows the buffered audio.
        let early = if soft && current.is_none() { 9 } else { 0 };
        let mut p = Playing { h, soft, id, start: 0, early, next: 1 };
        if begin(c, h, id) < 0 || (soft && c.run(h) < 0) {
            release(c, p);
            return;
        }
        p.start = c.now();
        unsafe { PLAYING = Some(p); }
    } else if let Some(mut p) = current {
        let notes = SOUNDS[p.id as usize - 1].notes;
        let mut next = p.next;
        while next < notes.len() && notes[next].0 <= elapsed + p.early { next += 1; }
        if next > p.next {
            if c.write(p.h, &note((next - 1) as u8, notes[next - 1].1)) < 0 {
                stop(c);
                return;
            }
            p.next = next;
            unsafe { PLAYING = Some(p); }
        }
        if p.soft && c.run(p.h) < 0 { stop(c); }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[derive(Default)]
    struct Fake {
        tick: u32,
        soft: bool,
        missing: bool,
        busy: bool,
        write_error: bool,
        run_error: bool,
        calls: Vec<&'static str>,
        writes: Vec<Vec<SND2_RegW>>,
    }
    impl Chip for Fake {
        fn now(&mut self) -> u32 { self.calls.push("now"); self.tick }
        fn pick(&mut self) -> Option<(u32, bool)> {
            self.calls.push("pick");
            (!self.missing).then_some((2, self.soft))
        }
        fn open(&mut self, dev: u32) -> Result<u32, i32> {
            assert_eq!(dev, 2);
            self.calls.push("open");
            if self.busy { Err(-1) } else { Ok(7) }
        }
        fn write(&mut self, h: u32, w: &[SND2_RegW]) -> i32 {
            assert!(!self.busy, "write while busy");
            assert_eq!(h, 7);
            self.calls.push("write");
            self.writes.push(w.to_vec());
            if self.write_error { -1 } else { w.len() as i32 }
        }
        fn run(&mut self, h: u32) -> i32 {
            assert!(self.soft && h == 7);
            self.calls.push("run");
            if self.run_error { -1 } else { 0 }
        }
        fn reset(&mut self, h: u32) { assert!(self.soft && h == 7); self.calls.push("reset"); }
        fn close(&mut self, h: u32) { assert_eq!(h, 7); self.calls.push("close"); }
    }
    impl Fake {
        fn at(&mut self, tick: u32) {
            self.calls.clear();
            self.tick = tick;
            step(self);
        }
    }

    // GUI_SE_DESIGN §5. Derive pitch and carrier attenuation from the bus writes.
    fn score(id: u8, hold: u32, notes: &[(u32, f64, u8)]) {
        let mut c = Fake::default();
        request(id);
        for (i, &(tick, hz, block)) in notes.iter().enumerate() {
            let ch = i as u8;
            if tick > 0 {
                c.at(tick - 1);
                assert_eq!(c.writes.len(), i);
            }
            c.at(tick);
            let w = &c.writes[i];
            assert!(w.iter().all(|r| r.bank == 0));
            let pitch = ((hz * 1048576.0 * 144.0 / 7987200.0 / (1 << (block - 1)) as f64).round() as u16)
                | ((block as u16) << 11);
            let tail = &w[w.len() - 3..];
            assert_eq!(tail[0].reg, 0xa4 + ch);
            assert_eq!(tail[1].reg, 0xa0 + ch);
            assert_eq!(u16::from_be_bytes([tail[0].val, tail[1].val]), pitch);
            assert_eq!((tail[2].reg, tail[2].val), (0x28, 0xf0 + ch));
            let value = |addr| c.writes[0].iter().find(|r| r.reg == addr).unwrap().val;
            assert_eq!(value(0xb0 + ch) & 7, 4);
            for op in [8 + ch, 12 + ch] {
                assert_eq!(value(0x50 + op), 0x1f);
                assert_eq!(value(0x80 + op) >> 4, 15);
                let r = 2 * (value(0x60 + op) & 31) + block / 2;
                let slope = 1_733_300 * (4 + u32::from(r % 4)) / 8 >> (11 - r / 4);
                assert!(slope * (hold - tick) >= 48_000 * 100, "carrier decay");
            }
        }
        c.at(hold - 1);
        assert!(pending());
        c.at(hold);
        assert_eq!(c.calls, ["now", "close"], "hold expired");
        assert!(!pending());
    }

    #[test]
    fn playback() {
        let mut c = Fake::default();
        request(SE_START);
        step(&mut c);
        assert!(c.calls.is_empty() && !pending());
        set_on(&mut c, true);
        c.busy = true;
        request(SE_NOTICE);
        step(&mut c);
        step(&mut c);
        assert_eq!(c.calls, ["pick", "open"]);
        c.busy = false;
        c.missing = true;
        request(SE_START);
        c.at(0);
        assert_eq!(c.calls, ["pick"]);
        assert!(!pending());

        score(SE_START, 150, &[(0, 523.251, 5), (12, 659.255, 5), (24, 783.991, 5)]);
        score(SE_NOTICE, 35, &[(0, 880., 5)]);
        score(SE_ASK, 45, &[(0, 659.255, 5), (10, 880., 5)]);
        score(SE_MENU, 8, &[(0, 1046.502, 6)]);

        c.missing = false;
        request(SE_START);
        request(SE_MENU);
        c.at(1);
        request(SE_ASK);
        c.at(26);
        assert_eq!(c.writes.len(), 2);
        assert_eq!(c.writes[1].len(), 3);
        assert_eq!(c.writes[1][2].val, 0xf2);
        stop(&mut c);

        c.soft = true;
        request(SE_MENU);
        c.at(0);
        assert_eq!(c.calls, ["pick", "open", "write", "run", "now"], "soft menu opens");
        c.at(100);
        request(SE_START);
        c.at(100);
        assert_eq!(c.calls, ["pick", "open", "write", "run", "now"]);
        c.at(102);
        assert_eq!(c.calls, ["now", "run"]);
        c.at(103);
        assert_eq!(c.calls, ["now", "write", "run"]);
        c.at(259);
        assert_eq!(c.calls, ["now", "write", "run"]);
        c.at(260);
        assert_eq!(c.calls, ["now", "reset", "close"]);

        request(SE_NOTICE);
        c.at(300);
        request(SE_NOTICE);
        request(SE_ASK);
        c.at(301);
        assert_eq!(c.calls, ["now", "write", "write", "run", "now"]);
        let off = &c.writes[c.writes.len() - 2];
        assert!(off.len() == 3 && off.iter().enumerate().all(|(i, w)| (w.reg, w.val) == (0x28, i as u8)));
        c.at(310);
        assert_eq!(c.calls, ["now", "run"]);
        c.at(311);
        assert_eq!(c.calls, ["now", "write", "run"]);
        request(SE_MENU);
        c.at(312);
        assert_eq!(c.calls, ["now", "write", "write", "run", "now"], "soft menu replaces");
        c.run_error = true;
        c.at(313);
        assert_eq!(c.calls, ["now", "run", "reset", "close"]);
        c.run_error = false;
        c.write_error = true;
        request(SE_NOTICE);
        c.at(320);
        assert_eq!(c.calls, ["pick", "open", "write", "reset", "close"]);
        c.write_error = false;
        request(SE_NOTICE);
        c.at(330);
        request(SE_ASK);
        set_on(&mut c, false);
        assert!(c.calls.ends_with(&["reset", "close"]) && !pending());
    }
}
