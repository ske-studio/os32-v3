// ver1.2 music.asm MSTART, PL_SND, DRIVE and MSTOP.
pub type Write = (u8, u8, u8);
const FNUM: [u16; 12] = [
    0x26a, 0x28f, 0x2b6, 0x2df, 0x30b, 0x339, 0x36a, 0x39e, 0x3d5, 0x410, 0x44e, 0x48f,
];

fn word(bytes: &[u8], pos: usize) -> usize {
    u16::from_le_bytes([bytes[pos], bytes[pos + 1]]) as usize
}

#[derive(Clone, Copy, Default)]
struct Track {
    pos: usize,
    restart: usize,
    length: usize,
    wait: u8,
    pitch: u8,
    gate: u8,
    detune: u16,
    volume: u8,
    algorithm: u8,
    tied: bool,
    pan: u8,
    freq: u16,
    lfo: Lfo,
    depth: usize,
    repeats: [u8; 16], // ver1.2 muc88.asm SETLPS rejects level 17
}

#[derive(Clone, Copy, Default)]
struct Lfo {
    enabled: bool, running: bool,
    delay: u8, period: u8, step: u16, peak: u8,
    wait: u8, count: u8, delta: u16, left: u8,
}

impl Lfo {
    fn advance(&mut self, freq: &mut u16) -> bool {
        if !self.enabled { return false; }
        if !self.running {
            self.wait = self.delay;
            self.count = self.period;
            self.delta = self.step;
            self.left = self.peak / 2;
            self.running = true;
        }
        if self.wait != 0 { self.wait -= 1; return false; }
        self.count = self.count.wrapping_sub(1);
        if self.count != 0 { return false; }
        self.count = self.period;
        if self.left == 0 {
            self.delta = self.delta.wrapping_neg();
            self.left = self.peak;
        }
        self.left = self.left.wrapping_sub(1);
        *freq = freq.wrapping_add(self.delta);
        true
    }
}

// STENV0 adds the 8-bit product in A to the full HL product.
fn voice_offset(id: u8) -> usize {
    1 + usize::from(id) * 16 + usize::from(id.wrapping_mul(9))
}

// Validate branch destinations against instruction boundaries before playback.
fn validate(top: &[u8], start: usize, end: usize, restart: usize, voices: &[u8]) -> Option<()> {
    let bytes = top.get(..end)?;
    let mut pos = start;
    let mut loops = [(0, 0); 16]; // body, F6
    let mut depth = 0;
    let mut seen_restart = false;
    loop {
        if pos == restart && depth == 0 { seen_restart = true; }
        let op = *bytes.get(pos)?;
        let n = match op {
            0 => return (depth == 0 && (restart == 0 || seen_restart)).then_some(()),
            1..=0x7f => {
                let pitch = *bytes.get(pos + 1)?;
                if pitch >= 128 || pitch & 15 >= 12 { return None; }
                2
            }
            0x80..=0xef => 1,
            0xf0 => {
                let id = *bytes.get(pos + 1)?;
                let offset = voice_offset(id);
                if id >= *voices.first()? || voices.get(offset..offset + 25).is_none() { return None; }
                2
            }
            0xf1 | 0xf3 | 0xf8 | 0xfb => 2,
            0xf2 | 0xfc => 4,
            0xf4 if *bytes.get(pos + 1)? == 0 => 7,
            0xf5 => {
                bytes.get(pos + 2)?;
                let close = (pos + word(bytes, pos + 1)).checked_sub(1)?;
                *loops.get_mut(depth)? = (pos + 3, close);
                depth += 1;
                3
            }
            0xf6 => {
                depth = depth.checked_sub(1)?;
                let (body, close) = loops[depth];
                bytes.get(pos + 4)?;
                if close != pos || pos + 3 - body != word(bytes, pos + 3) { return None; }
                5
            }
            0xfa => 3,
            0xfd => {
                if !matches!(*bytes.get(pos + 1)?, 1..=0x7f) { return None; }
                1
            }
            0xfe => {
                let (_, close) = loops[depth.checked_sub(1)?];
                bytes.get(pos + 2)?;
                if pos + word(bytes, pos + 1) != close { return None; }
                3
            }
            _ => return None,
        };
        pos += n;
    }
}

pub struct Driver<'a> {
    pub tick: u32,
    pub cursor: u32,
    pub stopped: bool,
    pub empty: bool,
    tempo: u8,
    top: &'a [u8],
    voices: &'a [u8],
    tracks: [Track; 11],
    channel: usize,
    decoding: bool,
    pub invalid: bool,
    steps_left: usize,
    repeat_steps: [usize; 16],
    writes: [Write; 47], // MSTART (47), one decoded instruction (at most 34), or MSTOP (10)
    count: usize,
    read: usize,
}

impl<'a> Driver<'a> {
    pub fn init(data: &'a [u8]) -> Option<Self> {
        let mut s = Self {
            tick: 0, cursor: 0, stopped: false, empty: data.is_empty(), tempo: 0,
            top: &[], voices: &[], tracks: [Track::default(); 11], channel: 11, decoding: false,
            invalid: false, steps_left: 0, repeat_steps: [0; 16], writes: [(0, 0, 0); 47], count: 0, read: 0,
        };
        if s.empty { return Some(s); }
        if data[0] != 0 { return None; }
        let top = data.get(5..)?;
        s.tempo = *top.first()?;
        top.get(..47)?;
        s.top = top;
        s.voices = data.get(word(data, 1)..)?;
        for ch in 0..11 {
            let header = 1 + 4 * ch;
            let start = word(top, header);
            let restart = word(top, header + 2);
            let end = word(top, header + 4);
            if start < 47 || start >= end { return None; }
            if !matches!(ch, 0..=2 | 7..=9) && (*top.get(start)? != 0 || restart != 0) { return None; }
            validate(top, start, end, restart, s.voices)?;
            s.tracks[ch] = Track { pos: start, restart, length: end - start, wait: 1, pan: 0xc0, ..Track::default() };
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
        self.channel = 0;
    }

    fn set_volume(&mut self, track: &Track, bank: u8, voice: u8) {
        const LEVEL: [u8; 20] = [54,51,48,45,42,40,37,34,32,29,26,24,21,18,16,13,10,8,5,2];
        let mask = [8,8,8,8,12,14,14,15][track.algorithm as usize];
        for op in 0..4 {
            if mask & (1 << op) != 0 {
                self.write(bank, 0x40 + 4 * op + voice, *LEVEL.get(track.volume as usize).unwrap_or(&54));
            }
        }
    }

    fn finish_part(&mut self, mut t: Track, bank: u8, voice: u8) {
        if self.top[t.pos - 1] != 0xf0 && t.lfo.advance(&mut t.freq) {
            self.write(bank, 0xa4 + voice, (t.freq >> 8) as u8);
            self.write(bank, 0xa0 + voice, t.freq as u8);
        }
        self.tracks[self.channel] = t;
        self.channel += 1;
    }

    fn part(&mut self) {
        let ch = self.channel;
        let mut t = self.tracks[ch];
        let bank = u8::from(ch >= 7);
        let voice = if ch >= 7 { ch - 7 } else { ch } as u8;
        let key = bank * 4 + voice;
        let data = self.top;
        if !self.decoding {
            t.wait = t.wait.wrapping_sub(1);
            if t.wait != 0 {
                if t.wait <= t.gate && data[t.pos] != 0xfd { self.write(0, 0x28, key); }
                self.finish_part(t, bank, voice);
                return;
            }
            // A tick may traverse a suffix, restart at L, then reach a note.
            // Only counted F6 backedges can revisit instructions on either pass.
            self.steps_left = 2 * t.length;
            self.repeat_steps[..t.depth].fill(self.steps_left);
            t.tied = false;
        }
        if self.steps_left == 0 {
            self.invalid = true;
            return;
        }
        self.steps_left -= 1;
        let pos = t.pos;
        let op = data[pos];
        self.decoding = true;
        t.pos += 1;
        match op {
            0 if t.restart != 0 => t.pos = t.restart,
            0 => {
                t.pos = pos;
                match ch {
                    3..=5 => self.write(0, 8 + ch as u8 - 3, 0),
                    6 => self.write(0, 0x10, 0x80),
                    10 => {
                        self.write(1, 11, 0);
                        self.write(1, 1, 0);
                        self.write(1, 0, 0x21);
                    }
                    _ => self.write(0, 0x28, key), // FMEND
                }
                self.decoding = false;
            }
            1..=0xef => {
                t.wait = op & 127;
                if !t.tied || op >= 128 { self.write(0, 0x28, key); }
                if op < 128 {
                    let pitch = data[t.pos];
                    t.pos += 1;
                    if !t.tied || pitch != t.pitch {
                        let freq = (FNUM[(pitch & 15) as usize] | ((pitch as u16 & 0x70) << 7)).wrapping_add(t.detune);
                        t.freq = freq;
                        if !t.tied { t.lfo.running = false; }
                        t.lfo.delta = t.lfo.step;
                        t.lfo.left = t.lfo.peak / 2;
                        self.write(bank, 0xa4 + voice, (freq >> 8) as u8);
                        self.write(bank, 0xa0 + voice, freq as u8);
                        self.write(0, 0x28, 0xf0 + key);
                    }
                    t.pitch = pitch;
                }
                self.decoding = false;
            }
            0xf0 => {
                let offset = voice_offset(data[t.pos]);
                let instrument = &self.voices[offset..offset + 25];
                self.write(0, 0x28, key);
                for i in 0..4 { self.write(bank, 0x80 + voice + 4 * i, 15); }
                for (i, &v) in instrument[..24].iter().enumerate() {
                    self.write(bank, 0x30 + voice + 4 * i as u8, v);
                }
                self.write(bank, 0xb0 + voice, instrument[24]);
                t.algorithm = instrument[24] & 7;
                self.set_volume(&t, bank, voice);
                t.pos += 1;
            }
            0xf1 | 0xfb => {
                t.volume = if op == 0xfb { t.volume.wrapping_add(data[t.pos]) } else { data[t.pos] };
                self.set_volume(&t, bank, voice);
                t.pos += 1;
            }
            0xf2 => {
                let v = word(data, t.pos) as u16;
                t.detune = if data[t.pos + 2] == 0 { v } else { t.detune.wrapping_add(v) };
                t.pitch = 0;
                t.pos += 3;
            }
            0xf3 => { t.gate = data[t.pos]; t.pos += 1; }
            0xf4 => {
                let args = &data[t.pos + 1..t.pos + 6];
                let l = &mut t.lfo;
                l.enabled = true;
                l.delay = args[0]; l.wait = l.delay;
                l.period = args[1]; l.count = l.period;
                l.step = word(args, 2) as u16; l.delta = l.step;
                l.peak = args[4]; l.left = l.peak / 2;
                t.pos += 6;
            }
            0xf5 => {
                self.repeat_steps[t.depth] = self.steps_left;
                t.repeats[t.depth] = data[t.pos + word(data, t.pos)];
                t.depth += 1;
                t.pos += 2;
            }
            0xf6 => {
                let count = &mut t.repeats[t.depth - 1];
                *count = count.wrapping_sub(1);
                if *count == 0 { t.depth -= 1; t.pos += 4; }
                else {
                    // The repeat counter decreased. Give the next finite pass
                    // the same budget, without crediting its enclosing loop.
                    self.steps_left = self.repeat_steps[t.depth - 1];
                    t.pos = pos + 3 - word(data, pos + 3);
                }
            }
            0xf8 => {
                t.pan = (t.pan & 63) | data[t.pos].rotate_right(2);
                self.write(bank, 0xb4 + voice, t.pan);
                t.pos += 1;
            }
            0xfc => {
                self.write(0, 0x22, data[t.pos] | 8);
                t.pan = (t.pan & 0xc0) | data[t.pos + 1] | data[t.pos + 2].rotate_left(4);
                self.write(bank, 0xb4 + voice, t.pan);
                t.pos += 3;
            }
            0xfa => {
                let reg = data[t.pos];
                self.write(if reg < 0x30 { 0 } else { bank }, reg, data[t.pos + 1]);
                t.pos += 2;
            }
            0xfd => t.tied = true,
            0xfe => {
                if t.repeats[t.depth - 1] == 1 {
                    t.depth -= 1;
                    t.pos += word(data, t.pos) + 4;
                } else { t.pos += 2; }
            }
            _ => unreachable!(),
        }
        if self.decoding { self.tracks[ch] = t; } else { self.finish_part(t, bank, voice); }
    }

    pub fn stop(&mut self) {
        if self.stopped { return; }
        self.stopped = true;
        self.read = 0;
        self.count = 0;
        if !self.empty { self.silence(); }
    }

    pub fn has_pending(&mut self, limit: u32) -> bool {
        if self.tick > limit { return false; }
        while !self.invalid && !self.stopped && self.read == self.count && self.channel < 11 {
            self.read = 0;
            self.count = 0;
            self.part();
        }
        !self.invalid && !self.empty &&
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
