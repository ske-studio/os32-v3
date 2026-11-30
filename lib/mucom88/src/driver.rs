// ver1.2 music.asm MSTART, PL_SND, DRIVE and MSTOP.
// FMVDAT followed by the eight CRYDAT carrier masks.
const FM_VOLUME: &[u8; 28] = include_bytes!("../fm_volume.dat");

// LFOTBL has six absolute jumps and SETDEL starts at the following address.
#[derive(Clone, Copy)]
enum LfoCommand { Setup, Off, On, Delay, Counter, Vector, Peak }

impl LfoCommand {
    fn decode(sub: u8) -> Option<Self> {
        const TABLE: &[u8; 258] = include_bytes!("../lfo_jumps.dat");
        if sub == 0 { return Some(Self::Setup); }
        let offset = usize::from((sub - 1).wrapping_mul(3));
        match jump_target(TABLE, offset, 0xb60c) {
            0xb657 => Some(Self::Off), 0xb652 => Some(Self::On),
            0xb61e => Some(Self::Delay), 0xb627 => Some(Self::Counter),
            0xb641 => Some(Self::Vector), 0xb647 => Some(Self::Peak),
            _ => None,
        }
    }

    fn width(self) -> usize {
        match self {
            Self::Setup => 6, Self::Off | Self::On => 1,
            Self::Vector => 3, Self::Delay | Self::Counter | Self::Peak => 2,
        }
    }
}

// Resolve the command in the original JP table. The word is a Z80 address.
fn jump_target(table: &[u8], offset: usize, base: usize) -> usize {
    if table[offset] == 0xc3 { word(table, offset + 1) } else { base + offset }
}

#[derive(Clone, Copy)]
enum SecondCommand { PcmMode, Ignore, Reverb, ReverbMode, ReverbSwitch }

impl SecondCommand {
    fn decode(sub: u8) -> Option<Self> {
        let table = include_bytes!("../second_jumps.dat");
        match jump_target(table, 3 * usize::from(sub & 15), 0xb4de) {
            0xb532 => Some(Self::PcmMode), 0xb500 => Some(Self::Ignore),
            0xb50c => Some(Self::Reverb), 0xb523 => Some(Self::ReverbMode),
            0xb516 => Some(Self::ReverbSwitch), _ => None,
        }
    }
}

pub type Write = (u8, u8, u8);

fn word(bytes: &[u8], pos: usize) -> usize {
    u16::from_le_bytes([bytes[pos], bytes[pos + 1]]) as usize
}

#[derive(Clone, Copy, Default)]
struct Track {
    pos: usize,
    restart: usize,
    wait: u8,
    pitch: u8,
    gate: u8,
    detune: u16,
    volume: u8,
    algorithm: u8,
    loop_end: bool,
    key_off: bool,
    tied: bool,
    reverb: bool,
    reverb_mode: bool,
    reverb_level: u8,
    freq: u16,
    lfo: Lfo,
    env: crate::ssg::Envelope,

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

// Offsets in the song are 16-bit. REPSTF and REPENF write only counter
// bytes in this address space. Keep their values separate from borrowed DATA.
pub const COUNTER_BYTES: usize = 1 << 16;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct PcmVoice {
    pub start: u16,
    pub end: u16,
    pub volume: u16,
}

pub type Sink = extern "C" fn(*mut core::ffi::c_void, u8, u8, u8) -> i32;

pub struct Driver<'a> {
    needs_start: bool,
    sink: Option<Sink>,
    context: *mut core::ffi::c_void,
    pub tick: u32,
    pub cursor: u32,
    pub stopped: bool,
    pub empty: bool,
    tempo: u8,
    top: &'a [u8],
    voices: &'a [u8],
    tracks: [Track; 11],
    channel: usize,
    pub pcm: [PcmVoice; 32],
    selected: PcmVoice,
    special: Option<[u8; 4]>,
    pcm_mode: u8,
    pcm_offset: u8,
    pan: [u8; 7],
    pcm_lr: u8,
    mixer: u8,
    rhythm: u8,
    drums: [u8; 6],
    decoding: bool,
    pub invalid: bool,
    writes: [Write; 37], // MSTART (37), one decoded instruction (at most 34), or MSTOP (10)
    count: usize,
    read: usize,
}

impl<'a> Driver<'a> {
    pub fn init(data: &'a [u8]) -> Option<Self> {
        let mut s = Self {
            needs_start: !data.is_empty(), sink: None, context: core::ptr::null_mut(),
            tick: 0, cursor: 0, stopped: false, empty: data.is_empty(), tempo: 0,
            top: &[], voices: &[], tracks: [Track::default(); 11], channel: 11, mixer: 56, rhythm: 0, drums: *include_bytes!("../drum_volume.dat"), decoding: false,
            pcm: [PcmVoice::default(); 32], selected: PcmVoice::default(), special: None, pcm_mode: 0, pcm_offset: 8, pan: [0xc0; 7], pcm_lr: 3,
            invalid: false, writes: [(0, 0, 0); 37], count: 0, read: 0,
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
            if start >= top.len() || end > top.len() || restart >= top.len() { return None; }

            s.tracks[ch] = Track { pos: start, restart, wait: 1, ..Track::default() };
        }
        Some(s)
    }

    fn write(&mut self, bank: u8, reg: u8, value: u8) {
        if let Some(sink) = self.sink {
            if !self.invalid && sink(self.context, bank, reg, value) < 0 { self.invalid = true; }
            return;
        }
        self.writes[self.count] = (bank, reg, value);
        self.count += 1;
    }

    fn silence(&mut self) {
        for ch in 0..7 { self.write(0, 0x28, ch); }
        for reg in 8..11 { self.write(0, reg, 0); }
    }

    fn start(&mut self) {
        self.needs_start = false;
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

    fn pcm_stop(&mut self) {
        self.write(1, 11, 0);
        self.write(1, 1, 0);
        self.write(1, 0, 0x21);
    }

    fn pcm_word(&mut self, reg: u8, value: u16) {
        self.write(1, reg, value as u8);
        self.write(1, reg + 1, (value >> 8) as u8);
    }

    fn pcm_play(&mut self, t: &Track) {
        self.pcm_stop();
        self.write(1, 16, 8);
        self.write(1, 16, 128);
        self.pcm_word(2, self.selected.start);
        self.pcm_word(4, self.selected.end);
        self.pcm_word(9, t.freq);
        self.write(1, 0, 0xa0);
        let base = if t.volume < 250 { t.volume } else { 0 };
        let offset = if self.pcm_mode == 0 { 0 } else { self.pcm_offset };
        self.write(1, 11, base.wrapping_add(offset));
        self.write(1, 1, (self.pcm_lr & 3) << 6);
    }

    fn beat(&mut self) {
        self.tick += 1;
        self.read = 0;
        self.count = 0;
        let mode = if self.special.is_some() { 0x78 } else { 0x38 };
        self.write(0, 0x27, mode);
        self.write(0, 0x27, mode + 2);
        self.channel = 0;
    }

    fn set_volume(&mut self, track: &Track, bank: u8, voice: u8) {
        let mask = FM_VOLUME[20 + usize::from(track.algorithm)];
        let index = if track.volume < 20 { usize::from(track.volume) } else { 0 };
        self.volume_ops(bank, voice, mask, FM_VOLUME[index]);
    }

    fn echo_volume(&mut self, t: &Track, bank: u8, voice: u8) -> Option<()> {
        let mask = FM_VOLUME[20 + usize::from(t.algorithm)];
        let index = usize::from(t.volume.wrapping_add(t.reverb_level) >> 1);
        self.volume_ops(bank, voice, mask, *FM_VOLUME.get(index)?);
        Some(())
    }

    fn volume_ops(&mut self, bank: u8, voice: u8, mask: u8, volume: u8) {
        for op in 0..4 {
            if mask & (1 << op) != 0 {
                self.write(bank, 0x40 + 4 * op + voice, volume);
            }
        }
    }

    fn ssg_frequency(&mut self, track: &Track, ch: u8) {
        let period = track.freq >> (track.pitch >> 4);
        self.write(0, 2 * ch, period as u8);
        self.write(0, 2 * ch + 1, (period >> 8) as u8);
    }

    fn ssg_volume(t: &Track) -> u8 {
        let value = t.env.output(t.volume);
        if t.reverb && t.tied { value.wrapping_add(t.env.release_rate()) >> 1 } else { value }
    }

    fn ssg_release(&mut self, track: &mut Track, ch: u8) {
        if track.reverb {
            track.tied = true;
            if track.env.flags != 0 {
                track.env.step();
                self.write(0, 8 + ch, Self::ssg_volume(track));
            }
            return;
        }
        track.env.release();
        let value = if track.env.flags != 0 {
            track.env.step();
            track.env.output(track.volume)
        } else { 0 };
        self.write(0, 8 + ch, value);
    }

    fn special_freq(&mut self, bank: u8, freq: u16, offsets: [u8; 4], key_on: Option<&Track>) {
        let regs = [0xa6, 0xac, 0xad, 0xae];
        for (reg, offset) in regs.into_iter().zip(offsets) {
            let value = freq.wrapping_add(u16::from(offset));
            self.write(if reg < 0x30 { 0 } else { bank }, reg, (value >> 8) as u8);
            let low = reg.wrapping_sub(4);
            self.write(if low < 0x30 { 0 } else { bank }, low, value as u8);
            if let Some(t) = key_on {
                self.write(0, 0x28, 0xf2);
                if t.reverb { self.set_volume(t, bank, 2); }
            }
        }
    }

    fn finish_part(&mut self, mut t: Track, bank: u8, voice: u8) {
        if t.pos.checked_sub(1).and_then(|p| self.top.get(p)) != Some(&0xf0) && t.lfo.advance(&mut t.freq) {
            if (3..=5).contains(&self.channel) {
                self.ssg_frequency(&t, self.channel as u8 - 3);
            } else if let Some(offsets) = self.special.filter(|_| voice == 2) {
                self.special_freq(bank, t.freq, offsets, None);
            } else if self.channel == 10 {
                self.pcm_word(9, t.freq);
            } else {
                self.write(bank, 0xa4 + voice, (t.freq >> 8) as u8);
                self.write(bank, 0xa0 + voice, t.freq as u8);
            }
        }
        self.tracks[self.channel] = t;
        self.channel += 1;
    }

    fn operands(data: &[u8], pos: usize, op: u8, ch: usize, terminal: bool) -> Option<usize> {
        let ssg = (3..=5).contains(&ch);
        Some(match op {
            0xf1 if ch == 6 => 7,
            0xfa if ssg => 6,
            0xf7 if ssg => 1,
            0xf7 => 4,
            0xf9 => 1,
            0xff => match SecondCommand::decode(*data.get(pos)?)? {
                SecondCommand::Ignore => 1, _ => 2,
            },
            0xfc if ssg => 0,
            0 if terminal => 0,
            0..=0x7f | 0xf0 | 0xf1 | 0xf3 | 0xf8 | 0xfb => 1,
            0xf5 | 0xfa | 0xfe => 2,
            0xf2 | 0xfc => 3,
            0xf6 => 4,
            0xf4 => LfoCommand::decode(*data.get(pos)?)?.width(),
            _ => 0,
        })
    }

    pub fn direct_rhythm(&self) -> Option<bool> {
        if self.empty { return Some(false); }
        for ch in 0..11 {
            if (3..=5).contains(&ch) { continue; }
            let mut pos = self.tracks[ch].pos;
            let end = word(self.top, 5 + 4 * ch);
            let data = self.top.get(..end)?;
            while pos < end {
                let op = data[pos];
                pos += 1;
                if op == 0 && pos == end { break; }
                let width = Self::operands(data, pos, op, ch, false)?;
                let args = data.get(pos..pos + width)?;
                if op == 0xfa && args[0] == 0x10 && args[1] & 0x80 == 0 && args[1] & 63 != 0 {
                    return Some(true);
                }
                pos += width;
            }
        }
        Some(false)
    }

    fn part(&mut self, counters: &mut [u8; COUNTER_BYTES]) -> Option<()> {
        let ch = self.channel;
        let mut t = self.tracks[ch];
        let ssg = (3..=5).contains(&ch);
        let bank = u8::from(ch >= 7);
        let voice = if ch >= 7 { ch - 7 } else if ch == 6 { 0 } else { ch } as u8;
        let key = bank * 4 + voice;
        let data = self.top;
        let first = !self.decoding;
        if first {
            t.wait = t.wait.wrapping_sub(1);
            if t.wait != 0 {
                if ssg {
                    if t.wait == t.gate && *data.get(t.pos)? != 0xfd {
                        self.ssg_release(&mut t, ch as u8 - 3);
                    } else if t.env.flags != 0 {
                        if t.wait == t.gate { t.tied = true; }
                        t.env.step();
                        self.write(0, 5 + ch as u8, Self::ssg_volume(&t));
                    }
                } else if t.wait <= t.gate && *data.get(t.pos)? != 0xfd {
                    if t.reverb { self.echo_volume(&t, bank, voice)?; t.key_off = true; }
                    else if ch == 6 { self.write(0, 0x10, self.rhythm | 0x80); }
                    else if ch == 10 { self.pcm_stop(); }
                    else { self.write(0, 0x28, key); }
                }
                self.finish_part(t, bank, voice);
                return Some(());
            }
            t.tied = false;
            t.key_off = true;
        }
        // FMSUB1 consumes an initial tie. FMSUBC tests for end once;
        // FMSUB2 decodes the restart byte directly, including length zero.
        if first && *data.get(t.pos)? == 0xfd {
            t.tied = true;
            t.key_off = false;
            t.pos += 1;
        }
        let end = *data.get(t.pos)? == 0;
        if end { t.loop_end = true; }
        if end && t.restart != 0 { t.pos = t.restart; }
        let pos = t.pos;
        let op = *data.get(pos)?;
        self.decoding = true;
        t.pos += 1;
        let operands = Self::operands(data, t.pos, op, ch, end && t.restart == 0)?;
        data.get(t.pos..t.pos + operands)?;
        if op < 0x80 && operands == 1 && data[t.pos] & 15 >= 12 { return None; }
        match op {
            0 if end && t.restart == 0 => {
                t.pos = pos;
                match ch {
                    3..=5 => {
                        t.env.flags = 0;
                        t.volume = 0;
                        t.lfo.enabled = false;
                        self.write(0, 5 + ch as u8, 0);
                    }
                    6 => self.write(0, 0x10, self.rhythm | 0x80),
                    10 => self.pcm_stop(),
                    _ => self.write(0, 0x28, key), // FMEND
                }
                self.decoding = false;
            }
            0..=0xef if ch == 10 => {
                t.wait = op & 127;
                if !t.tied || op >= 128 { self.pcm_stop(); }
                if op < 128 {
                    let pitch = data[t.pos];
                    t.pos += 1;
                    if !t.tied || pitch != t.pitch {
                        let rates = include_bytes!("../pcm_pitch.dat");
                        t.freq = (word(rates, 2 * usize::from(pitch & 15)) as u16).wrapping_add(t.detune) >> (pitch >> 4);
                        if t.tied { t.lfo.running = false; }
                        t.lfo.delta = t.lfo.step;
                        t.lfo.left = t.lfo.peak / 2;
                        self.pcm_play(&t);
                    }
                    t.pitch = pitch;
                }
                self.decoding = false;
            }
            0xf0 if ch == 10 => {
                self.selected = self.pcm[usize::from(data[t.pos].wrapping_sub(1) & 31)];
                if self.pcm_mode != 0 { t.volume = self.selected.volume as u8; }
                t.pos += 1;
            }
            0xf1 | 0xfb if ch == 10 => {
                let value = data[t.pos];
                if op == 0xfb { t.volume = t.volume.wrapping_add(value); }
                else if self.pcm_mode == 0 { t.volume = value; }
                else { self.pcm_offset = value; }
                t.pos += 1;
            }
            0xf8 if ch == 10 => { self.pcm_lr = data[t.pos]; t.pos += 1; }
            0xff => {
                match SecondCommand::decode(data[t.pos])? {
                    SecondCommand::PcmMode => self.pcm_mode = data[t.pos + 1],
                    SecondCommand::Reverb => {
                        t.reverb = true;
                        t.reverb_level = data[t.pos + 1];
                        if ssg { t.env.set_release(t.reverb_level); }
                    }
                    SecondCommand::ReverbMode => t.reverb_mode = data[t.pos + 1] != 0,
                    SecondCommand::ReverbSwitch => {
                        t.reverb = data[t.pos + 1] != 0;
                        if !t.reverb {
                            if ssg {
                                // STVOL indexes CRYDAT with IX+7 (8..10): PALDAT[0..2].
                                let mask = self.pan[ch - 3];
                                let volume = t.volume | t.env.flags;
                                self.volume_ops(0, 2 * (ch as u8 - 3), mask,
                                    FM_VOLUME[if volume < 20 { usize::from(volume) } else { 0 }]);
                            } else { self.set_volume(&t, bank, voice); }
                        }
                    }
                    SecondCommand::Ignore => {}
                }
                t.pos += operands;
            }
            0..=0xef if ch == 6 => {
                t.wait = op & 127;
                if !t.tied || op >= 128 { self.write(0, 0x10, self.rhythm | 0x80); }
                if op < 128 {
                    t.pitch = data[t.pos];
                    t.pos += 1;
                    if !t.tied { self.write(0, 0x10, self.rhythm); }
                }
                self.decoding = false;
            }
            0xf0 if ch == 6 => { self.rhythm = data[t.pos] & 63; t.pos += 1; }
            0xf1 | 0xfb if ch == 6 => {
                t.volume = if op == 0xfb { t.volume.wrapping_add(data[t.pos]) } else { data[t.pos] };
                t.pos += 1;
                self.write(0, 0x11, t.volume & 63);
                if op == 0xf1 {
                    for i in 0..6 {
                        self.drums[i] = (self.drums[i] & 0xc0) | data[t.pos];
                        self.write(0, 0x18 + i as u8, self.drums[i]);
                        t.pos += 1;
                    }
                }
            }
            0xf8 if ch == 6 => {
                let arg = data[t.pos];
                let i = arg & 15;
                let drum = self.drums.get_mut(usize::from(i))?;
                *drum = (*drum & 31) | (arg.rotate_left(2) & 0xc0);
                let value = *drum;
                self.write(0, 0x18 + i, value);
                t.pos += 1;
            }
            0..=0xef if ssg => {
                t.wait = op & 127;
                if op >= 128 {
                    self.ssg_release(&mut t, ch as u8 - 3);
                } else {
                    let pitch = data[t.pos];
                    t.pos += 1;
                    if !t.tied || pitch != t.pitch {
                        t.pitch = pitch;
                        t.freq = crate::ssg::period(pitch, t.detune);
                        self.ssg_frequency(&t, ch as u8 - 3);
                        if t.tied {
                            t.env.step();
                        } else {
                            t.env.start();
                            t.lfo.running = false;
                        }
                        self.write(0, 5 + ch as u8, Self::ssg_volume(&t));
                    }
                }
                self.decoding = false;
            }
            0xf0 if ssg => {
                if data[t.pos] >= 16 { return None; }
                t.env.preset(data[t.pos]);
                t.pos += 1;
            }
            0xf1 | 0xfb if ssg => {
                let value = data[t.pos];
                if op == 0xf1 {
                    t.volume = if value < 16 { value } else { 0 };
                } else {
                    let sum = t.volume.wrapping_add(value);
                    if sum < 16 { t.volume = sum; }
                }
                t.pos += 1;
            }
            0xf7 if ssg => {
                let shift = (ch - 3) as u32;
                self.mixer = (self.mixer & !(9 << shift)) | data[t.pos].rotate_left(shift);
                self.write(0, 7, self.mixer);
                t.pos += 1;
            }
            0xf8 if ssg => { self.write(0, 6, data[t.pos]); t.pos += 1; }
            0xf9 => t.pos += 1, // FLGADR, no register write
            0xfa if ssg => { t.env.set(&data[t.pos..t.pos + 6]); t.pos += 6; }
            0xfc if ssg => {} // NTMEAN
            0..=0xef => {
                t.wait = op & 127;
                if op >= 128 && t.reverb && !t.reverb_mode {
                    self.echo_volume(&t, bank, voice)?;
                    t.key_off = true;
                } else if !t.tied || op >= 128 { self.write(0, 0x28, key); }
                if op < 128 {
                    let pitch = data[t.pos];
                    t.pos += 1;
                    if !t.tied || pitch != t.pitch {
                        let freq = (word(include_bytes!("../fm_pitch.dat"), 2 * usize::from(pitch & 15)) as u16 | ((pitch as u16 & 0x70) << 7)).wrapping_add(t.detune);
                        t.freq = freq;
                        if !t.tied { t.lfo.running = false; t.lfo.wait = t.lfo.delay; }
                        t.lfo.delta = t.lfo.step;
                        t.lfo.left = t.lfo.peak / 2;
                        if let Some(offsets) = self.special.filter(|_| ch == 2) {
                            self.special_freq(bank, freq, offsets, Some(&t));
                        } else {
                            self.write(bank, 0xa4 + voice, (freq >> 8) as u8);
                            self.write(bank, 0xa0 + voice, freq as u8);
                            self.write(0, 0x28, 0xf0 + key);
                            if t.reverb { self.set_volume(&t, bank, voice); }
                        }
                    }
                    t.pitch = pitch;
                }
                self.decoding = false;
            }
            0xf0 => {
                let id = data[t.pos];
                if id >= *self.voices.first()? { return None; }
                // Verify the logical slot even when STENV0's byte product wraps.
                self.voices.get((usize::from(id) + 1) * 25)?;
                let offset = voice_offset(id);
                let instrument = self.voices.get(offset..offset + 25)?;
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
                if ch == 10 { self.pcm_word(9, t.freq.wrapping_add(t.detune)); }
                t.pitch = 0;
                t.pos += 3;
            }
            0xf3 => { t.gate = data[t.pos]; t.pos += 1; }
            0xf4 => {
                let lfo = &mut t.lfo;
                match LfoCommand::decode(data[t.pos])? {
                    LfoCommand::Setup => {
                        let args = &data[t.pos + 1..t.pos + 6];
                        lfo.enabled = true;
                        lfo.delay = args[0]; lfo.wait = lfo.delay;
                        lfo.period = args[1]; lfo.count = lfo.period;
                        lfo.step = word(args, 2) as u16; lfo.delta = lfo.step;
                        lfo.peak = args[4]; lfo.left = lfo.peak / 2;
                    }
                    LfoCommand::Off => lfo.enabled = false,
                    LfoCommand::On => lfo.enabled = true,
                    LfoCommand::Delay => { lfo.delay = data[t.pos + 1]; lfo.wait = lfo.delay; }
                    LfoCommand::Counter => { lfo.period = data[t.pos + 1]; lfo.count = lfo.period; }
                    LfoCommand::Vector => {
                        lfo.step = word(data, t.pos + 1) as u16;
                        lfo.delta = lfo.step;
                        lfo.running = false;
                        lfo.wait = lfo.delay;
                    }
                    LfoCommand::Peak => { lfo.peak = data[t.pos + 1]; lfo.left = lfo.peak / 2; }
                }
                t.pos += operands;
            }
            0xf5 => {
                let initial = t.pos + word(data, t.pos);
                *counters.get_mut(initial.checked_sub(1)?)? = *data.get(initial)?;
                t.pos += 2;
            }
            0xf6 => {
                let count = counters.get_mut(t.pos)?;
                *count = count.wrapping_sub(1);
                if *count == 0 {
                    *count = data[t.pos + 1];
                    t.pos += 4;
                } else {
                    t.pos = (pos + 3).checked_sub(word(data, pos + 3))?;
                }
            }
            0xf7 => {
                self.special = Some(data[t.pos..t.pos+4].try_into().ok()?);
                self.write(0, 0x27, 0x7a);
                t.pos += 4;
            }
            0xf8 => {
                let pan = (self.pan[usize::from(key)] & 63) | data[t.pos].rotate_right(2);
                self.pan[usize::from(key)] = pan;
                self.write(bank, 0xb4 + voice, pan);
                t.pos += 1;
            }
            0xfc => {
                self.write(0, 0x22, data[t.pos] | 8);
                // K uses IX+8 = 0 in the original work record.
                let port = if ch == 10 { 0 } else { voice };
                let i = usize::from(bank * 4 + port);
                let pan = (self.pan[i] & 0xc0) | data[t.pos + 1] | data[t.pos + 2].rotate_left(4);
                self.pan[i] = pan;
                self.write(bank, 0xb4 + port, pan);
                t.pos += 3;
            }
            0xfa => {
                let reg = data[t.pos];
                self.write(if reg < 0x30 { 0 } else { bank }, reg, data[t.pos + 1]);
                t.pos += 2;
            }
            0xfd => { t.tied = true; t.key_off = false; }
            0xfe => {
                let counter = t.pos + word(data, t.pos);
                data.get(counter)?;
                if *counters.get(counter)? == 1 {
                    t.pos = counter + 4;
                } else { t.pos += 2; }
            }
        }
        if self.decoding { self.tracks[ch] = t; } else { self.finish_part(t, bank, voice); }
        Some(())
    }

    pub fn play(&mut self, action: u32, sink: Sink, context: *mut core::ffi::c_void,
                counters: &mut [u8; COUNTER_BYTES]) -> bool {
        if action == 0 && !self.empty && !self.needs_start { return false; }
        self.sink = Some(sink);
        self.context = context;
        if !self.empty {
            match action {
                0 => {
                    self.start();
                }
                1 => {
                    self.beat();
                    while !self.invalid && self.channel < 11 {
                        if self.part(counters).is_none() { self.invalid = true; }
                    }
                }
                2 => self.stop(),
                _ => self.invalid = true,
            }
        }
        self.sink = None;
        self.context = core::ptr::null_mut();
        !self.invalid
    }

    pub fn finished(&self) -> bool {
        self.empty || self.tracks.iter().all(|t| t.loop_end && t.restart == 0)
    }

    pub fn stop(&mut self) {
        if self.stopped { return; }
        self.needs_start = false;
        self.stopped = true;
        self.read = 0;
        self.count = 0;
        if !self.empty { self.silence(); }
    }

    pub fn has_pending(&mut self, limit: u32, counters: &mut [u8; COUNTER_BYTES]) -> bool {
        if self.tick > limit { return false; }
        if self.needs_start { self.start(); }
        while !self.invalid && !self.stopped && self.read == self.count && self.channel < 11 {
            self.read = 0;
            self.count = 0;
            self.invalid = self.part(counters).is_none();
        }
        !self.invalid && !self.empty &&
            (self.read < self.count || (!self.stopped && self.tick < limit))
    }

    pub fn pending(&mut self, limit: u32, counters: &mut [u8; COUNTER_BYTES]) -> Option<Write> {
        if !self.has_pending(limit, counters) { return None; }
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
