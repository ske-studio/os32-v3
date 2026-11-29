// ver1.2 music.asm MSTART, PL_SND, DRIVE and MSTOP.
pub type Write = (u8, u8, u8);
const FNUM: [u16; 12] = [
    0x26a, 0x28f, 0x2b6, 0x2df, 0x30b, 0x339, 0x36a, 0x39e, 0x3d5, 0x410, 0x44e, 0x48f,
];

pub struct Driver {
    pub tick: u32,
    pub cursor: u32,
    pub stopped: bool,
    pub empty: bool,
    tempo: u8,
    pitch: [u8; 11],
    length: [u8; 11],
    writes: [Write; 47], // MSTART (47), DRIVE (at most 33), MSTOP (10)
    count: usize,
    read: usize,
}

impl Driver {
    pub fn init(data: &[u8]) -> Option<Self> {
        let mut s = Self {
            tick: 0, cursor: 0, stopped: false, empty: data.is_empty(), tempo: 0,
            pitch: [0; 11], length: [0; 11], writes: [(0, 0, 0); 47], count: 0, read: 0,
        };
        if s.empty { return Some(s); }
        if data[0] != 0 { return None; }
        let top = data.get(5..)?;
        s.tempo = *top.first()?;
        for ch in 0..11 {
            let header = top.get(1 + 4 * ch..5 + 4 * ch)?;
            let offset = u16::from_le_bytes([header[0], header[1]]) as usize;
            if offset < 47 || header[2..] != [0, 0] { return None; }
            let track = top.get(offset..)?;
            let len = *track.first()?;
            if len == 0 { continue; }
            if !matches!(ch, 0..=2 | 7..=9) || len >= 128 { return None; }
            let pitch = *track.get(1)?;
            if pitch >= 128 || pitch & 15 >= 12 || track.get(2) != Some(&0) { return None; }
            s.pitch[ch] = pitch;
            s.length[ch] = len;
        }
        s.start();
        Some(s)
    }

    fn write(&mut self, bank: u8, reg: u8, value: u8) {
        self.writes[self.count] = (bank, reg, value);
        self.count += 1;
    }

    fn silence(&mut self) {
        for ch in 0..7 { self.write(0, 0x28, ch); }
        for reg in 8..11 { self.write(0, reg, 0); }
    }

    fn start(&mut self) {
        self.silence();
        self.write(0, 0x27, 0x3a);
        for reg in 0xb4..=0xb6 { self.write(0, reg, 0xc0); }
        for reg in 0x18..=0x1d { self.write(0, reg, 0xc0); }
        for reg in 0xb4..=0xb6 { self.write(1, reg, 0xc0); }
        self.write(0, 0x22, 0);
        self.write(0, 0x12, 0);
        self.silence();
        self.write(0, 0x29, 0x83);
        for reg in 0..6 { self.write(0, reg, 0); }
        self.write(0, 7, 56);
        self.write(0, 0x26, self.tempo);
        for mode in [0x78, 0x7a, 0x3a] { self.write(0, 0x27, mode); }
    }

    fn beat(&mut self) {
        self.tick += 1;
        self.read = 0;
        self.count = 0;
        self.write(0, 0x27, 0x38);
        self.write(0, 0x27, 0x3a);
        for ch in 0..11 {
            let onset = self.tick == 1 && self.length[ch] != 0;
            // FMSUB/SSGSUB decrement the byte wait even after reading END.
            let end = self.tick - 1;
            if !onset && (end < self.length[ch] as u32 || end as u8 != self.length[ch]) {
                continue;
            }
            match ch {
                3..=5 => self.write(0, 8 + ch as u8 - 3, 0),
                6 => self.write(0, 0x10, 0x80),
                10 => {
                    self.write(1, 11, 0);
                    self.write(1, 1, 0);
                    self.write(1, 0, 0x21);
                }
                _ => {
                    let bank = u8::from(ch >= 7);
                    let voice = if bank == 1 { ch - 7 } else { ch } as u8;
                    let key = bank * 4 + voice;
                    self.write(0, 0x28, key);
                    if onset {
                        let pitch = self.pitch[ch];
                        let freq = FNUM[(pitch & 15) as usize] | ((pitch as u16 & 0x70) << 7);
                        self.write(bank, 0xa4 + voice, (freq >> 8) as u8);
                        self.write(bank, 0xa0 + voice, freq as u8);
                        self.write(0, 0x28, 0xf0 + key);
                    }
                }
            }
        }
    }

    pub fn stop(&mut self) {
        if self.stopped { return; }
        self.stopped = true;
        self.read = 0;
        self.count = 0;
        if !self.empty { self.silence(); }
    }

    pub fn has_pending(&self, limit: u32) -> bool {
        !self.empty && self.tick <= limit &&
            (self.read < self.count || (!self.stopped && self.tick < limit))
    }

    pub fn pending(&mut self, limit: u32) -> Option<Write> {
        if !self.has_pending(limit) { return None; }
        if self.read == self.count {
            self.beat();
        }
        Some(self.writes[self.read])
    }

    pub fn advance(&mut self) {
        self.read += 1;
        self.cursor = self.cursor.wrapping_add(1);
    }
}
