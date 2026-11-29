// ver1.2 music.asm SNUMB (the driver loads the words high byte first).
const PERIOD: [u16; 12] = [
    0xee8, 0xe12, 0xd48, 0xc89, 0xbd5, 0xb2b, 0xa8a, 0x9f3, 0x964, 0x8dd, 0x85e, 0x7e6,
];

pub fn period(pitch: u8, detune: u16) -> Option<u16> {
    Some(PERIOD.get(usize::from(pitch & 15))?.wrapping_add(detune))
}

// IX+6 shares its high nibble between the enable bit and the three phase flags.
// ENVPST can set attack while decay or sustain is already set.
#[derive(Clone, Copy, Default)]
pub struct Envelope {
    pub flags: u8,
    level: u8,
    params: [u8; 6],
}

impl Envelope {
    pub fn set(&mut self, params: &[u8]) {
        self.params.copy_from_slice(params);
        self.flags |= 0x90;
    }

    pub fn preset(&mut self, id: u8) {
        let offset = usize::from(id & 15) * 16 + 2;
        self.set(&include_bytes!("../ssg.dat")[offset..offset + 6]);
    }

    pub fn start(&mut self) {
        self.flags = 0x90;
        self.level = self.params[0];
    }

    pub fn release_rate(&self) -> u8 { self.params[5] }
    pub fn set_release(&mut self, rate: u8) { self.params[5] = rate; }

    pub fn release(&mut self) {
        self.flags &= 0x80;
    }

    pub fn step(&mut self) {
        let [_, attack, decay, sustain, slope, release] = self.params;
        if self.flags & 0x10 != 0 {
            self.level = self.level.saturating_add(attack);
            if self.level == 255 { self.flags ^= 0x30; }
        } else if self.flags & 0x20 != 0 {
            self.level = self.level.saturating_sub(decay).max(sustain);
            if self.level == sustain { self.flags ^= 0x60; }
        } else if self.flags & 0x40 != 0 {
            self.level = self.level.saturating_sub(slope);
            if self.level == 0 { self.release(); }
        } else {
            self.level = self.level.saturating_sub(release);
        }
    }

    pub fn output(&self, volume: u8) -> u8 {
        ((u16::from(volume + 1) * u16::from(self.level)) >> 8) as u8
    }
}
