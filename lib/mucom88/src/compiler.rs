// ver1.2 COMPST / FMCOMP and msub STTONE / STLIZM.
const MU_TOP: usize = 5;
const CHANNELS: usize = 11;
const HEADER: usize = MU_TOP + 1 + 4 * CHANNELS + 2;

type Location = (u32, u32);

struct Writer<'a> {
    data: &'a mut [u8],
    pos: usize,
}

impl Writer<'_> {
    fn emit(&mut self, bytes: &[u8]) -> Option<()> {
        let end = self.pos.checked_add(bytes.len())?;
        self.data.get_mut(self.pos..end)?.copy_from_slice(bytes);
        self.pos = end;
        Some(())
    }

    fn offset(&mut self, field: usize, base: usize) {
        let offset = (self.pos - base) as u16;
        self.data[field..field + 2].copy_from_slice(&offset.to_le_bytes());
    }
}

// GetMultibyteCharacter, SJIS build. The original tests only the lead byte.
fn character_size(byte: u8) -> usize {
    if matches!(byte, 0x81..=0x9f | 0xe0..=0xff) { 2 } else { 1 }
}

// Iterate over bytes stored by StoreBasicSource, retaining their source positions.
#[derive(Clone, Copy)]
struct BasicText<'a> {
    raw: &'a [u8],
    at: usize,
    header: bool,
}

impl Iterator for BasicText<'_> {
    type Item = u8;

    fn next(&mut self) -> Option<u8> {
        while let Some(&byte) = self.raw.get(self.at) {
            if self.header {
                self.at += 1;
                return Some(byte);
            }
            if byte == b';' { return None }
            let size = character_size(byte);
            self.at += size;
            if size == 1 { return Some(if byte == b'\t' { b' ' } else { byte }); }
        }
        None
    }
}

impl BasicText<'_> {
    fn peek(mut self) -> Option<u8> { self.next() }

    fn consume(&mut self, byte: u8) -> bool {
        if self.peek() != Some(byte) { return false }
        self.next();
        true
    }

    fn column(self) -> usize {
        let mut next = self;
        if next.next().is_some() { next.at } else { next.at.min(self.raw.len()) + 1 }
    }
}

// REDATA skips ASCII spaces and accumulates at most five digits in DE.
fn number<I: Iterator<Item = u8> + Copy>(input: &mut I) -> Result<Option<u16>, ()> {
    Ok(wide_number(input)?.map(|n| n as u16))
}

fn wide_number<I: Iterator<Item = u8> + Copy>(input: &mut I) -> Result<Option<i32>, ()> {
    let consume = |input: &mut I, byte| {
        if input.clone().next() != Some(byte) { return false }
        input.next();
        true
    };
    while consume(input, b' ') {}
    let hex = consume(input, b'$');
    let negative = !hex && consume(input, b'-');
    let mut digits = 0;
    let radix = if hex { 16 } else { 10 };
    let mut value = 0i32;
    for byte in (*input).take(5) {
        let Some(digit) = char::from(byte).to_digit(radix) else { break };
        value = value * radix as i32 + digit as i32;
        input.next();
        digits += 1;
    }
    // READ8 tests only decimal digits after the fifth digit, even in hex.
    if input.clone().next().is_some_and(|b| b.is_ascii_digit()) {
        return Err(());
    }
    if digits == 0 && !hex {
        return Ok(None);
    }
    Ok(Some(if negative { -value } else { value }))
}

fn length(input: &mut BasicText, clock: u8, count: u8) -> Option<u8> {
    let direct = input.consume(b'%');
    let value = number(input).ok()?;
    if direct {
        return Some(value? as u8); // STLIZM returns E.
    }
    let mut ticks = if let Some(divisor) = value {
        // STLIZM compares CLOCK with E, then divides by the full DE.
        if divisor as u8 > clock {
            return None;
        }
        u16::from(clock).checked_div(divisor).unwrap_or(0) as u8
    } else {
        count
    };
    let mut fraction = ticks;
    while input.consume(b'.') {
        fraction /= 2;
        ticks = ticks.checked_add(fraction)?;
    }
    Some(ticks)
}

fn pitch(octave: u8, shift: i8, letter: u8, input: &mut BasicText) -> Option<u8> {
    let key = match letter {
        b'c' => 0, b'd' => 2, b'e' => 4, b'f' => 5,
        b'g' => 7, b'a' => 9, b'b' => 11, _ => return None,
    };
    let mut oct = octave;
    let adjusted = match input.peek() {
        Some(b'+') if key == 11 => { oct = (oct + 1).min(7); 0 }
        Some(b'-') if key == 0 => { oct = oct.wrapping_sub(1); 11 }
        Some(b'+') => key + 1,
        Some(b'-') => key - 1,
        _ => key,
    };
    if matches!(input.peek(), Some(b'+' | b'-')) { input.next(); }
    if shift != 0 {
        let note = (u16::from(oct) * 12 + u16::from(adjusted)).wrapping_add_signed(i16::from(shift));
        return Some(((note / 12) as u8).rotate_left(4) | (note % 12) as u8);
    }
    Some(oct.rotate_left(4) | adjusted)
}

pub const VOICES: &[u8; 8192] = include_bytes!("../voice.dat");
const SSG: &[u8; 256] = include_bytes!("../ssg.dat");

#[derive(Default)]
struct Song<'a> {
    bank: &'a [u8],
    lfo: [u8; 6],
    slide_frequency: u16,
    jump_count: u16,
    jump_line: u16,
    octave_memory: u8,
    volume_memory: u8,
    tones: [u8; 9],
    previous_index: u8,
    previous_volume: u8,
    last_count: u8,
    envelopes: [u8; 16],
    voices: [u8; 32], // DEFVOICE stores the number plus one, zero marks a free slot.
}

#[derive(Clone, Copy, Default)]
struct Repeat {
    field: usize,
    escape: Option<usize>,
    before: u16,
    prefix: u16,
}

// The container compiler enforces the OS32 playback contract. The raw DATA
// entry points also serve as a byte-for-byte reference for the original compiler.
#[repr(i32)]
#[derive(Clone, Copy)]
enum Range { SsgVoice = 1, RhythmPan, FmVoice, Pitch, Reverb, Modulation, Envelope, Duration, VoiceCount, Tempo, Instruction }

struct Part {
    checked: bool,
    failure: Option<(Range, usize)>,
    has_fm_reverb: bool,
    pending_length: Option<(usize, usize)>, // DATA offset and physical source byte
    locate: Option<(usize, Range)>,
    repeats: [Repeat; 16],
    depth: usize,
    channel: usize,
    key_on: u8,
    basic_line: u16,
    total_ticks: u16,
    clock: u8,
    count: u8,
    octave: u8,
    volume_offset: u8,
    shifts: [u8; 2],
}

fn required(input: &mut BasicText) -> Option<u16> {
    number(input).ok()?
}

fn parameters(line: &mut BasicText, out: &mut Writer, count: usize) -> Option<()> {
    for _ in 0..count {
        if !line.consume(b',') { return None }
        out.emit(&[required(line)? as u8])?;
    }
    Some(())
}

impl Part {
    fn require(&mut self, valid: bool, reason: Range, text: BasicText, pos: usize) -> Result<(), usize> {
        if self.checked && !valid {
            self.failure = Some((reason, text.raw.as_ptr() as usize + pos - 1));
            return Err(pos);
        }
        Ok(())
    }

    fn error_location(&self, source: &[u8], diagnostic: &mut i32, fallback: Location) -> Location {
        if let Some((reason, address)) = self.failure {
            *diagnostic = reason as i32 * 16 + self.channel as i32;
            // A macro definition can be on another physical line than its caller.
            let mut records = Lines::new(source);
            while let Some((raw, row, column)) = records.get_text_line() {
                let start = raw.as_ptr() as usize;
                if (start..start + raw.len()).contains(&address) {
                    return (row, (column + (address - start) + 1) as u32);
                }
            }
        }
        fallback
    }

    fn finish_length(&mut self) -> Result<(), usize> {
        if let Some((_, address)) = self.pending_length {
            self.failure = Some((Range::Duration, address));
            return Err(1);
        }
        Ok(())
    }

    fn check_output(&mut self, start: usize, end: usize, text: BasicText, pos: usize) -> Result<(), usize> {
        if let Some((offset, reason)) = self.locate {
            self.require(!(start..end).contains(&offset), reason, text, pos)?;
        }
        Ok(())
    }

    fn ssg(&self) -> bool { (3..6).contains(&self.channel) }

    fn repeat_command(&mut self, cmd: u8, line: &mut BasicText, out: &mut Writer) -> Option<()> {
        if cmd == b'[' {
            let frame = self.repeats.get_mut(self.depth)?;
            *frame = Repeat { field: out.pos + 1, before: self.total_ticks, ..Repeat::default() };
            self.total_ticks = 0;
            self.depth += 1;
            return out.emit(&[0xf5, 0, 0]);
        }
        let frame = self.repeats.get_mut(self.depth.checked_sub(1)?)?;
        if cmd == b'/' {
            if frame.escape.is_some() { return None }
            frame.escape = Some(out.pos + 1);
            frame.prefix = self.total_ticks;
            return out.emit(&[0xfe, 0, 0]);
        }
        let count = required(line)? as u8;
        let end = out.pos;
        out.emit(&[0xf6, count, count])?;
        let back = (out.pos - (frame.field + 2)) as u16;
        out.emit(&back.to_le_bytes())?;
        let patch = |data: &mut [u8], field, target: usize| {
            let delta = (target - field) as u16;
            data[field..field + 2].copy_from_slice(&delta.to_le_bytes());
        };
        patch(out.data, frame.field, end + 2);
        if let Some(field) = frame.escape { patch(out.data, field, end + 1); }
        let last = if frame.prefix == 0 { self.total_ticks } else { frame.prefix };
        self.total_ticks = frame.before.wrapping_add(last)
            .wrapping_add(self.total_ticks.wrapping_mul(u16::from(count.wrapping_sub(1))));
        self.depth -= 1;
        Some(())
    }

    // SOU1/SOD1 leave OCTAVE intact and set carry at either limit.
    fn step_octave(&mut self, direction: u8) -> Option<()> {
        self.octave = if direction == b'>' {
            self.octave.checked_add(1).filter(|&octave| octave <= 7)?
        } else {
            self.octave.checked_sub(1)?
        };
        Some(())
    }

    fn modulation(&mut self, line: &mut BasicText, out: &mut Writer, pos: usize) -> Option<()> {
        out.emit(&[0xf4])?;
        if let Some(delay) = number(line).ok()? {
            out.emit(&[0, delay as u8])?;
            parameters(line, out, 1)?;
            if !line.consume(b',') { return None }
            let vector = required(line)?;
            let vector = if self.ssg() { vector.wrapping_neg() } else { vector };
            out.emit(&vector.to_le_bytes())?;
            parameters(line, out, 1)?;
            if line.consume(b',') { required(line)?; }
            return Some(());
        }
        let sub = line.next()?;
        self.require(sub != b'T', Range::Modulation, *line, pos).ok()?;
        let value = required(line)?;
        let low = value as u8;
        match sub {
            b'F' if low <= 1 => out.emit(&[low + 1]),
            b'W' => out.emit(&[3, low]),
            b'C' => out.emit(&[4, low]),
            b'L' => { out.emit(&[5])?; out.emit(&value.to_le_bytes()) }
            b'D' => out.emit(&[6, low]),
            b'T' if !self.ssg() => {
                out.emit(&[7, low])?;
                if low != 0 { line.next()?; out.emit(&[required(line)? as u8])?; }
                Some(())
            }
            _ => None,
        }
    }

    fn register(&self, line: &mut BasicText, out: &mut Writer) -> Option<()> {
        let address = if let Some(value) = number(line).ok()? {
            let reg = value as u8;
            if reg > 0xb2 { return None }
            reg
        } else {
            let name = [line.next()?, line.next()?];
            let group = [b"DM", b"TL", b"KA", b"DR", b"SR", b"SL", b"SE"]
                .iter().position(|&&n| n == name)?;
            if !line.consume(b',') { return None }
            let operator = match required(line)? as u8 { 1 => 0, 2 => 2, 3 => 1, 4 => 3, _ => return None };
            let channel = match self.channel { 0..=2 => self.channel, 7..=9 => self.channel - 7, _ => return None };
            0x30 + 16 * group as u8 + 4 * operator + channel as u8
        };
        out.emit(&[0xfa, address])?;
        parameters(line, out, 1)
    }

    fn instrument(&self, voice: u8, song: &mut Song, out: &mut Writer) -> Option<()> {
        if self.ssg() {
            // SSGLIB at 5e00h, followed by an empty page and FMLIB at 6000h.
            let offset = usize::from(voice) * 16;
            let patch = match voice {
                0..=15 => &SSG[offset..offset + 16],
                16..=31 => &[0; 16][..],
                _ => &song.bank[offset - 512..offset - 496],
            };
            out.emit(&[0xf0, voice, 0xf7, patch[0]])?;
            if patch[8] != 1 {
                out.emit(&[0xf4])?;
                out.emit(&patch[8..14])?;
                song.lfo.copy_from_slice(&patch[8..14]);
            }
        } else if matches!(self.channel, 6 | 10) {
            out.emit(&[0xf0, voice])?;
        } else {
            let id = voice.wrapping_add(1);
            let slot = song.voices.iter().position(|&x| x == id)
                .or_else(|| song.voices.iter().position(|&x| x == 0))?;
            song.voices[slot] = id;
            out.emit(&[0xf0, slot as u8])?;
        }
        Some(())
    }

    fn volume(&self, line: &mut BasicText, song: &mut Song, out: &mut Writer) -> Option<()> {
        let value = number(line).ok()?;
        if self.channel == 10 && value.is_none() {
            if !line.consume(b'm') { return None }
            return out.emit(&[0xff, 0xf0, required(line)? as u8]);
        }
        let volume = value.map_or(song.volume_memory, |v| v as u8);
        song.volume_memory = volume;
        let bias = if self.ssg() || self.channel == 6 { 0 } else { 4 };
        out.emit(&[0xf1, volume.wrapping_add(self.volume_offset).wrapping_add(bias)])?;
        if self.channel == 6 {
            parameters(line, out, 6)?;
        }
        Some(())
    }

    fn timer(&self, cmd: u8, value: u8, out: &mut Writer) -> Option<()> {
        let timer = if cmd == b'T' {
            // STTMP2 counts the first subtraction that borrows, then MULT uses C.
            let divisor = u16::from(self.clock / 4) * u16::from(value);
            let steps = (60000u16.checked_div(divisor)? + 1) as u8;
            let scaled = 346u16.wrapping_mul(u16::from(steps));
            if scaled >= 25600 { 1 } else { ((25600 - scaled) / 100) as u8 }
        } else { value };
        out.data[MU_TOP] = timer;
        if !self.ssg() { out.emit(&[0xfa, 0x26, timer])? }
        Some(())
    }

    fn rest(&mut self, line: &mut BasicText, previous: &mut u8, out: &mut Writer) -> Option<()> {
        let direct = line.consume(b'%');
        let value = number(line).ok()?;
        let mut ticks = match value {
            Some(n) if direct => n as u8,
            Some(n) => u16::from(self.clock).checked_div(n).unwrap_or(0) as u8,
            None => self.count,
        };
        if !(direct && value.is_some()) && line.consume(b'.') {
            ticks = ticks.wrapping_add(ticks / 2);
        }
        self.total_ticks = self.total_ticks.wrapping_add(u16::from(ticks));
        if *previous != 0 {
            out.pos -= 1;
            ticks = ticks.wrapping_add(*previous);
        }
        while ticks > 111 {
            out.emit(&[0xef])?;
            ticks -= 111;
        }
        *previous = ticks;
        out.emit(&[0x80 | ticks])
    }
}

// Physical source locations stay separate from the original BASIC record offsets.
#[derive(Clone, Copy)]
struct Lines<'a> {
    rest: Option<&'a [u8]>,
    physical: u32,
    column: usize,
    address: usize,
    number: u16,
}

#[derive(Clone, Copy)]
struct Line<'a> {
    text: BasicText<'a>,
    physical: u32,
    column: usize,
    address: usize,
    header: [u8; 7],
}

fn end_of_line(input: &[u8]) -> (usize, usize) {
    let mut end = 0;
    while let Some(&byte) = input.get(end) {
        if byte == 0 { break }
        if matches!(byte, b'\r' | b'\n') { break }
        end = (end + character_size(byte)).min(input.len());
    }
    let size = if input[end..].starts_with(b"\r\n") { 2 } else { usize::from(input.get(end).is_some_and(|&b| b != 0)) };
    (end, size)
}

impl<'a> Lines<'a> {
    fn new(source: &'a [u8]) -> Self {
        Self { rest: Some(source), physical: 1, column: 0, address: 1, number: 1 }
    }

    fn get_text_line(&mut self) -> Option<(&'a [u8], u32, usize)> {
        let mut input = self.rest.take()?;
        // GetTextLine scans from an initial digit to the next apostrophe or EOF,
        // even across physical line endings.
        if input.first().is_some_and(u8::is_ascii_digit) {
            let mut prefix = 0;
            while let Some(&byte) = input.get(prefix) {
                if byte == 0 { break }
                prefix = (prefix + character_size(byte)).min(input.len());
                if byte == b'\'' { break }
            }
            let mut skipped = &input[..prefix];
            while !skipped.is_empty() {
                let (end, size) = end_of_line(skipped);
                self.column += end;
                if size != 0 { self.physical += 1; self.column = 0; }
                skipped = &skipped[end + size..];
            }
            input = &input[prefix..];
        }
        let (end, size) = end_of_line(input);
        let result = (&input[..end], self.physical, self.column);
        if size != 0 {
            self.rest = Some(&input[end + size..]);
            self.physical += 1;
            self.column = 0;
        }
        Some(result)
    }

    fn next(&mut self) -> Option<Line<'a>> {
        let (raw, physical, column) = self.get_text_line()?;
        let text = BasicText { raw, at: 0, header: false };
        let next = self.address + 8 + text.count();
        let [lo, hi] = (next as u16).to_le_bytes();
        let [nl, nh] = self.number.to_le_bytes();
        let line = Line { text, physical, column, address: self.address,
                          header: [lo, hi, nl, nh, 0x3a, 0x8f, 0xe9] };
        self.address = next;
        self.number = self.number.wrapping_add(1);
        Some(line)
    }

    // A separator inside a BASIC link or line number can leave COMPST in the
    // middle of a record. RECOM follows its little-endian link to the next one.
    fn resume(&mut self, source: &'a [u8], mut address: usize) {
        let mut records = Self::new(source);
        let limit = source.len().saturating_mul(8).saturating_add(16);
        for _ in 0..limit {
            if address < records.address { records = Self::new(source); }
            let before = records;
            let Some(line) = records.next() else { break };
            if address == before.address { *self = before; return }
            if address < before.address { break }
            if address < records.address {
                let byte = |offset: usize| {
                    if offset == records.address - line.address {
                        let mut following = records;
                        return following.next().map_or(0, |next| next.header[0]);
                    }
                    line.header.get(offset).copied().or_else(|| {
                        line.text.into_iter().nth(offset.checked_sub(7)?)
                    }).unwrap_or(0)
                };
                let offset = address - line.address;
                address = usize::from(u16::from_le_bytes([byte(offset), byte(offset + 1)]));
                if address == 0 { break }
            }
        }
        self.rest = None;
    }
}

// CULPTM divides the frequency range by BEFCO. ExecuteCLUC multiplies
// once per semitone, rounding the 24-bit significand after each step.
fn slide_vector(from: u8, to: u8, count: u8, ssg: bool, previous: &mut u16) -> u16 {
    const FM: [u16; 12] = [618,655,694,735,779,825,874,926,981,1040,1102,1167];
    const SSG_PERIOD: [u16; 12] = [3816,3602,3400,3209,3029,2859,2698,2547,2404,2269,2142,2022];
    let key = usize::from(from & 15);
    // A wrapped key can index past either table into adjacent version 1.7 data.
    let start = match (ssg, key) {
        (false, 0..12) => FM[key],
        (false, _) => SSG_PERIOD[key - 12],
        (true, 0..12) => SSG_PERIOD[key],
        (true, 12) => *previous, // FRQBEF follows SNUMB
        (true, 15) => 0x5fc3,    // first word of the compiler VM's player at B000h
        _ => 0,
    };
    *previous = start;
    let semitone = |tone: u8| i16::from(tone >> 4) * 12 + i16::from(tone & 15);
    let steps = semitone(to) - semitone(from);
    let rising = (steps > 0) != ssg;
    let range = if steps == 0 {
        // CULP2 returns HL pointing into FNUMB or SNUMB for equal notes.
        (if ssg { 0xafe3 } else { 0xafcb }) + 2 * key as u16
    } else if start == 0 {
        0
    } else {
        let shift = start.leading_zeros() + 8;
        let mut mantissa = u64::from(start) << shift;
        let mut exponent = -(shift as i32);
        for _ in 0..steps.unsigned_abs() {
            let product = mantissa * if rising { 0x879c7c } else { 0xf1a1ba };
            let trim = 40 - product.leading_zeros();
            let half = 1u64 << (trim - 1);
            mantissa = (product + half - 1 + ((product >> trim) & 1)) >> trim;
            exponent += trim as i32 - if rising { 23 } else { 24 };
            if mantissa == 1 << 24 { mantissa >>= 1; exponent += 1; }
        }
        let end = if exponent >= 0 { mantissa << exponent } else { mantissa >> -exponent } as u16;
        if rising { end.wrapping_sub(start) } else { start.wrapping_sub(end) }
    };
    let amount = range.checked_div(u16::from(count)).unwrap_or(0);
    if !rising && steps != 0 { amount.wrapping_neg() } else { amount }
}

// FV6 follows LINKPT between rows. HL advances independently across text
// terminators and record headers while FV7 reads the fields within a row.
#[derive(Clone, Copy)]
struct VoiceCursor<'a> {
    source: &'a [u8],
    remaining: Lines<'a>,
    record: Option<Line<'a>>,
    address: u16,
}

impl VoiceCursor<'_> {
    fn seek(&mut self, address: u16) {
        self.address = address;
        if self.record.map_or(self.remaining.address, |r| r.address) > usize::from(address) {
            self.remaining = Lines::new(self.source);
            self.record = None;
        }
        while self.remaining.address <= usize::from(address) {
            self.record = self.remaining.next();
            if self.record.is_none() { break }
        }
    }

    fn row(&mut self, link: &mut u16, fields: &mut [u8]) {
        self.seek(*link);
        let low = self.next().unwrap();
        let high = self.next().unwrap();
        self.seek(link.wrapping_add(9));
        *link = u16::from_le_bytes([low, high]);
        for field in fields {
            *field = voice_number(self);
            self.next(); // FV7 skips one byte regardless of REDATA's flags.
        }
    }
}

impl Iterator for VoiceCursor<'_> {
    type Item = u8;

    fn next(&mut self) -> Option<u8> {
        self.seek(self.address);
        let byte = self.record.and_then(|record| {
            let offset = usize::from(self.address).checked_sub(record.address)?;
            record.header.get(offset).copied().or_else(|| record.text.into_iter().nth(offset - 7))
        }).unwrap_or(0);
        self.address = self.address.wrapping_add(1);
        Some(byte)
    }
}

// REDATA's initial LDIR leaves E at low(SCORE + 6) on READE.
// The digit-shift LDIR leaves low(SCORE + 5) on READ8.
fn voice_number<I: Iterator<Item = u8> + Copy>(input: &mut I) -> u8 {
    match number(input) {
        Ok(Some(value)) => value as u8,
        Ok(None) => 0x90,
        Err(()) => 0x8f,
    }
}

// FVTEXT searches BASIC records at the time the used voice table is saved.
fn source_voice(source: &[u8], id: u8) -> Option<[u8; 25]> {
    let mut lines = Lines::new(source);
    let mut packed = false;
    while let Some(record) = lines.next() {
        let mut text = record.text;
        if !text.consume(b' ') || text.next().is_none() || !text.consume(b'@') { continue }
        packed |= text.consume(b'%');
        if voice_number(&mut text) != id { continue }
        let mut values = [0u8; 25];
        let mut link = lines.address as u16;
        let mut cursor = VoiceCursor { source, remaining: lines, record: Some(record), address: link };
        if packed {
            for group in values[..24].chunks_exact_mut(4) { cursor.row(&mut link, group); }
            cursor.seek(link.wrapping_add(9));
            values[24] = voice_number(&mut cursor);
        } else {
            let mut feedback_algorithm = [0; 2];
            cursor.row(&mut link, &mut feedback_algorithm);
            for op in [0, 2, 1, 3] {
                let mut fields = [0; 9];
                cursor.row(&mut link, &mut fields);
                let [ar, dr, sr, rr, sl, tl, ks, mul, dt] = fields;
                values[op] = ((dt & 7) << 4) | (mul & 15);
                values[4 + op] = tl & 127;
                values[8 + op] = (ks << 6) | (ar & 31);
                values[12 + op] = dr & 31;
                values[16 + op] = sr & 31;
                values[20 + op] = (sl << 4) | (rr & 15);
            }
            values[24] = ((feedback_algorithm[0] & 7) << 3) | (feedback_algorithm[1] & 7);
        }
        return Some(values);
    }
    None
}

type MacroTable<'a> = [Option<(BasicText<'a>, Lines<'a>)>; 256];

// MACPRC scans every record before the channel passes, including unused definitions.
fn macro_table(source: &[u8]) -> Result<MacroTable<'_>, Location> {
    let mut table = [None; 256];
    let mut records = Lines::new(source);
    while let Some(record) = records.next() {
        let mut body = record.text;
        if !body.consume(b'#') { continue }
        while body.consume(b' ') {}
        if !body.consume(b'*') { continue }
        let location = (record.physical, (record.column + body.column()) as u32);
        let id = required(&mut body).ok_or(location)? as u8;
        if !body.consume(b'{') { return Err(location) }
        table[usize::from(id)] = Some((body, records));
    }
    Ok(table)
}

#[derive(PartialEq)]
enum LineEnd { Next, Part }

fn line_notes<'a>(macros: &MacroTable<'a>, return_line: u16, mut line: BasicText<'a>, output: &mut Writer, part: &mut Part, song: &mut Song) -> Result<LineEnd, usize> {
    let mut last_rest = 0;
    let mut tied = false;
    let mut calls = [None; 256];
    let mut active = [false; 256];
    let mut depth = 0;
    let mut continuation: Option<Lines> = None;
    loop {
        let Some(letter) = line.next() else {
            let Some(records) = &mut continuation else { return Ok(LineEnd::Next) };
            let Some(record) = records.next() else { return Ok(LineEnd::Part) };
            part.basic_line = u16::from_le_bytes([record.header[2], record.header[3]]);
            line = record.text;
            line.next();
            if !line.any(|byte| byte == b' ') { return Err(line.column()) }
            tied = false;
            last_rest = 0;
            continue;
        };
        let pos = line.at;
        let command_start = output.pos;
        match letter {
            b' ' => continue,
            b'*' => {
                let id = required(&mut line).ok_or(pos)? as u8;
                if active[usize::from(id)] { return Err(pos) }
                calls[depth] = Some((line, continuation, id));
                depth += 1;
                active[usize::from(id)] = true;
                let (body, records) = macros[usize::from(id)].ok_or(pos)?;
                line = body;
                continuation = Some(records);
            }
            b'}' => {
                depth = depth.checked_sub(1).ok_or(pos)?;
                let (caller, records, id) = calls[depth].take().ok_or(pos)?;
                active[usize::from(id)] = false;
                line = caller;
                continuation = records;
                // ENDMAC reloads LINE from address zero in the 1.7 image.
                part.basic_line = return_line;
            }
            b'!' => return Ok(LineEnd::Part),
            b'l' | b'%' => {
                if letter == b'%' {
                    part.count = required(&mut line).ok_or(pos)? as u8;
                } else {
                    let n = required(&mut line).ok_or(pos)?;
                    if n as u8 > part.clock { return Err(pos) }
                    let mut fraction = u16::from(part.clock).checked_div(n).unwrap_or(0) as u8;
                    part.count = fraction;
                    while line.consume(b'.') {
                        fraction >>= 1;
                        part.count = part.count.wrapping_add(fraction);
                    }
                }
                continue;
            }
            b'o' => {
                let value = number(&mut line).map_err(|_| pos)?;
                part.octave = value.map_or(song.octave_memory, |v| (v as u8).wrapping_sub(1));
                if part.octave > 7 { return Err(pos) }
                song.octave_memory = part.octave;
            }
            b'>' | b'<' => { part.step_octave(letter).ok_or(pos)?; }
            b'@' => {
                let envelope = line.into_iter().nth(1) == Some(b'=');
                let voice = if line.consume(b'"') {
                    if part.ssg() || matches!(part.channel, 6 | 10) { return Err(pos) }
                    let mut name = [0; 6];
                    let mut len = 0;
                    while !line.consume(b'"') {
                        part.require(len < name.len(), Range::FmVoice, line, pos)?;
                        *name.get_mut(len).ok_or(pos)? = line.next().ok_or(pos)?;
                        len += 1;
                    }
                    let named = song.bank.chunks_exact(32).enumerate().skip(1).find(|(_, patch)| {
                        len != 0 && name[..len] == patch[26..26 + len]
                    }).filter(|(_, patch)| len == 6 || patch[26 + len] == b' ');
                    part.require(named.is_some(), Range::FmVoice, line, pos)?;
                    named.ok_or(pos)?.0 as i32
                } else { wide_number(&mut line).map_err(|_| pos)?.ok_or(pos)? };
                if part.ssg() {
                    part.require((0..=15).contains(&voice), Range::SsgVoice, line, pos)?;
                    part.require(line.peek() != Some(b'='), Range::Envelope, line, pos)?;
                } else if !matches!(part.channel, 6 | 10) {
                    part.require((1..=254).contains(&voice), Range::FmVoice, line, pos)?;
                }
                let voice = voice as u8;
                if envelope && line.consume(b'=') {
                    if !part.ssg() || voice >= 16 { return Err(pos) }
                    let id = voice + 1;
                    let slot = song.envelopes.iter().position(|&n| n == id)
                        .or_else(|| song.envelopes.iter().position(|&n| n == 0)).ok_or(pos)?;
                    song.envelopes[slot] = id;
                    output.emit(&[0xfc, slot as u8, required(&mut line).ok_or(pos)? as u8]).ok_or(pos)?;
                    parameters(&mut line, output, 5).ok_or(pos)?;
                } else {
                    if !part.ssg() && !matches!(part.channel, 6 | 10) {
                        let id = voice.wrapping_add(1);
                        part.require(song.voices.contains(&id) || song.voices.contains(&0),
                                     Range::VoiceCount, line, pos)?;
                    }
                    part.instrument(voice, song, output).ok_or(pos)?;
                }
            }
            b'[' | b']' | b'/' => part.repeat_command(letter, &mut line, output).ok_or(pos)?,
            b'M' => {
                let start = output.pos;
                part.modulation(&mut line, output, pos).ok_or(pos)?;
                let command = &output.data[start + 1..output.pos];
                match command[0] {
                    0 => song.lfo.copy_from_slice(command),
                    1..=2 => song.lfo[0] = command[0],
                    6 => song.lfo[0] = 6, // MD writes beyond the five restore parameters
                    3 | 4 => {
                        song.lfo[0] = command[0];
                        let index = usize::from(command[0] - 2);
                        song.lfo[index] = command[1];
                    }
                    5 => { song.lfo[0] = 5; song.lfo[3..].copy_from_slice(&[command[1], command[2], 0]); }
                    _ => {}
                }
            }
            b'y' => part.register(&mut line, output).ok_or(pos)?,
            b'S' if part.channel == 2 => {
                output.emit(&[0xf7, required(&mut line).ok_or(pos)? as u8]).ok_or(pos)?;
                parameters(&mut line, output, 3).ok_or(pos)?;
            }
            b'H' if matches!(part.channel, 0..=2 | 7..=9) => {
                output.emit(&[0xfc, required(&mut line).ok_or(pos)? as u8]).ok_or(pos)?;
                for _ in 0..2 {
                    line.next().ok_or(pos)?;
                    output.emit(&[required(&mut line).ok_or(pos)? as u8]).ok_or(pos)?;
                }
            }
            b'R' if !matches!(part.channel, 6 | 10) => {
                let sub = if line.consume(b'm') { 0xf4 } else if line.consume(b'F') { 0xf5 } else { 0xf3 };
                let value = required(&mut line).ok_or(pos)? as u8;
                if !part.ssg() && sub != 0xf4 { part.has_fm_reverb = true; }
                output.emit(&[0xff, sub, value]).ok_or(pos)?;
            }
            b'#' => output.emit(&[0xf9, number(&mut line).map_err(|_| pos)?.unwrap_or(255) as u8]).ok_or(pos)?,
            b's' => part.key_on = required(&mut line).ok_or(pos)? as u8,
            b'\\' if line.consume(b'=') => {
                let n = required(&mut line).ok_or(pos)? as u8;
                if n >= 10 { return Err(pos) }
                song.previous_index = n.saturating_sub(1);
                if line.consume(b',') { song.previous_volume = required(&mut line).ok_or(pos)? as u8; }
            }
            b'\\' => {
                part.require((1..=127).contains(&song.last_count), Range::Duration, line, pos)?;
                let volume = song.previous_volume;
                let tone = song.tones[usize::from(song.previous_index)];
                output.emit(&[0xfb, volume.wrapping_neg(), song.last_count, tone, 0xfb, volume]).ok_or(pos)?;
                part.total_ticks = part.total_ticks.wrapping_add(u16::from(song.last_count));
            }
            b'J' => {
                song.jump_count = part.total_ticks;
                song.jump_line = part.basic_line;
            }
            b'|' => {}
            b':' => return Ok(LineEnd::Next),
            b'L' => output.offset(MU_TOP + 3 + part.channel * 4, MU_TOP),
            b'K' | b'k' => part.shifts[usize::from(letter == b'k')] = required(&mut line).ok_or(pos)? as u8,
            b'P' if part.ssg() => {
                let index = required(&mut line).ok_or(pos)? as u8;
                let mix = [9, 8, 1, 0].get(usize::from(index)).ok_or(pos)?;
                output.emit(&[0xf7, *mix]).ok_or(pos)?;
            }
            b'E' if part.ssg() => {
                output.emit(&[0xfa, required(&mut line).ok_or(pos)? as u8]).ok_or(pos)?;
                parameters(&mut line, output, 5).ok_or(pos)?;
            }
            b'w' | b'p' => {
                if letter == b'w' && !part.ssg() { return Err(pos) }
                let value = required(&mut line).ok_or(pos)? as u8;
                part.require(part.channel != 6 || value & 15 <= 5, Range::RhythmPan, line, pos)?;
                output.emit(&[0xf8, value]).ok_or(pos)?;
            }
            b'D' => {
                let value = required(&mut line).ok_or(pos)?;
                let [lo, hi] = if part.ssg() { value.wrapping_neg() } else { value }.to_le_bytes();
                let plus = if line.consume(b'+') { b'+' } else { 0 };
                output.emit(&[0xf2, lo, hi, plus]).ok_or(pos)?;
            }
            b'v' => part.volume(&mut line, song, output).ok_or(pos)?,
            b'V' => part.volume_offset = required(&mut line).ok_or(pos)? as u8,
            b'(' | b')' => {
                let step = number(&mut line).map_err(|_| pos)?.unwrap_or(1) as u8;
                let change = if letter == b'(' { step.wrapping_neg() } else { step };
                output.emit(&[0xfb, change]).ok_or(pos)?;
            }
            b't' | b'T' => {
                let value = required(&mut line).ok_or(pos)? as u8;
                part.require(letter != b'T' || (value != 0 && part.clock >= 4), Range::Tempo, line, pos)?;
                part.timer(letter, value, output).ok_or(pos)?;
            }
            b'C' => part.clock = required(&mut line).ok_or(pos)? as u8,
            b'q' => output.emit(&[0xf3, required(&mut line).ok_or(pos)? as u8]).ok_or(pos)?,
            b'r' => {
                part.rest(&mut line, &mut last_rest, output).ok_or(pos)?;
                part.check_output(command_start, output.pos, line, pos)?;
                continue;
            }
            b'&' => {
                output.emit(&[0xfd]).ok_or(pos)?;
                part.check_output(command_start, output.pos, line, pos)?;
                tied = true;
                continue;
            }
            _ => {
                let slide = letter == b'{';
                let field = output.pos + 4;
                let mut tone_pos = pos;
                let letter = if slide {
                    tied = false;
                    output.emit(&[0xf4, 0, 1, 1, 0, 0, 255]).ok_or(pos)?;
                    tone_pos = line.column();
                    line.next().ok_or(pos)?
                } else { letter };
                let tone = if letter == b'^' {
                    output.emit(&[0xfd]).ok_or(pos)?;
                    tied = true;
                    song.tones[0]
                } else {
                    pitch(part.octave, part.shifts[0].wrapping_add(part.shifts[1]) as i8, letter, &mut line).ok_or(pos)?
                };
                part.require(tone & 15 <= 11, Range::Pitch, line, tone_pos)?;
                let note_pos = pos;
                let pos = line.column();
                let mut ticks = length(&mut line, part.clock, part.count).ok_or(pos)?;
                ticks = ticks.wrapping_add(part.key_on);
                part.require(ticks != 0, Range::Duration, line, note_pos)?;
                part.key_on = part.key_on.wrapping_neg();
                part.total_ticks = part.total_ticks.wrapping_add(u16::from(ticks));
                if tied && tone == song.tones[0] {
                    output.pos -= 3;
                    if part.pending_length.is_some_and(|(offset, _)| offset >= output.pos) {
                        part.pending_length = None;
                    }
                    let (sum, carry) = ticks.overflowing_add(song.last_count);
                    ticks = sum;
                    if carry {
                        output.emit(&[127, tone, 0xfd]).ok_or(pos)?;
                        ticks = sum.wrapping_sub(127);
                    }
                }
                // 255 would split into 127 + 128. In the second length byte
                // 0x80 starts a rest, leaving its pitch as a new instruction.
                // A following tie can replace this last segment. Diagnose it
                // once the next distinct note or the end of the part commits it.
                part.finish_length()?;
                if part.checked && (ticks == 0 || ticks == 255) {
                    let offset = output.pos + if ticks == 255 { 3 } else { 0 };
                    part.pending_length = Some((offset, line.raw.as_ptr() as usize + note_pos - 1));
                }
                song.tones.copy_within(..8, 1);
                song.tones[0] = tone;
                song.last_count = if ticks >= 128 { ticks - 127 } else { ticks };
                if ticks >= 128 {
                    output.emit(&[127, tone, 0xfd, ticks - 127, tone])
                } else {
                    output.emit(&[ticks, tone])
                }.ok_or(pos)?;
                if slide {
                    if let Some(direction @ (b'>' | b'<')) = line.peek() {
                        line.next();
                        let _ = part.step_octave(direction); // SETPTM ignores carry.
                    }
                    let target_pos = line.column();
                    let target = pitch(part.octave, part.shifts[0].wrapping_add(part.shifts[1]) as i8,
                                       line.next().ok_or(pos)?, &mut line).ok_or(pos)?;
                    part.require(target & 15 <= 11, Range::Pitch, line, target_pos)?;
                    if !line.consume(b'}') { return Err(pos) }
                    let delta = slide_vector(tone, target, ticks, part.ssg(), &mut song.slide_frequency);
                    output.data[field..field + 2].copy_from_slice(&delta.to_le_bytes());
                    output.emit(&[0xf4]).ok_or(pos)?;
                    if song.lfo[0] == 1 { output.emit(&[1]) } else {
                        output.emit(&[0]).and_then(|_| output.emit(&song.lfo[1..]))
                    }.ok_or(pos)?;
                }
            }
        }
        part.check_output(command_start, output.pos, line, pos)?;
        tied = false;
        last_rest = 0;
    }
}

// ProcessHeader checks for a macro before PutStr copies the line as a C string.
fn tag_bytes(raw: &[u8]) -> Option<impl Iterator<Item = u8> + '_> {
    if raw.first() != Some(&b'#') { return None }
    let mut at = 0;
    while at < raw.len() {
        if raw[at] == b'*' {
            if raw.get(at + 1).is_some_and(u8::is_ascii_digit) { return None }
            break;
        }
        at += character_size(raw[at]);
    }
    // PutCR adds two bytes. Even if a lead byte consumes CR, LF still
    // terminates the second GetTextLine, so each copied tag is independent.
    let mut trail = false;
    let normalized = raw.iter().copied().take_while(|&b| b != 0).map(move |byte| {
        let single_tab = !trail && byte == b'\t';
        trail = !trail && character_size(byte) == 2;
        if single_tab { b' ' } else { byte }
    });
    Some(normalized.chain(*b"\r\n"))
}

pub fn voice_filename(source: &[u8], dest: &mut [u8]) -> usize {
    filename(source, dest, b"#voice").unwrap_or(0)
}

fn filename(source: &[u8], dest: &mut [u8], tag: &[u8]) -> Option<usize> {
    let mut lines = Lines::new(source);
    while let Some((raw, _, _)) = lines.get_text_line() {
        let Some(mut bytes) = tag_bytes(raw) else { continue };
        if !tag.iter().all(|expected| bytes.next().is_some_and(|b| b.eq_ignore_ascii_case(expected)))
            || !matches!(bytes.next(), Some(b' ' | b'\t')) { continue }
        let mut used = 0;
        while let Some(byte) = bytes.next() {
            if matches!(byte, b'\r' | b'\n') { break }
            let Some(slot) = dest.get_mut(used) else { return None };
            *slot = byte;
            used += 1;
            if character_size(byte) == 2 {
                let (Some(slot), Some(trail)) = (dest.get_mut(used), bytes.next()) else { return None };
                *slot = trail;
                used += 1;
            }
        }
        let Some(end) = dest.get_mut(used) else { return None };
        *end = 0;
        return Some(used);
    }
    Some(0)
}

pub fn pcm_filename(source: &[u8], dest: &mut [u8]) -> Option<usize> {
    filename(source, dest, b"#pcm")
}

// AddExtraInfo hashes the original C string, before preprocessing the lines.
fn mml_md5(source: &[u8]) -> [u8; 16] {
    const K: [u32; 64] = [
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
    ];
    const SHIFT: [[u32; 4]; 4] = [[7,12,17,22], [5,9,14,20], [4,11,16,23], [6,10,15,21]];
    let mut hash = [0x67452301u32, 0xefcdab89, 0x98badcfe, 0x10325476];
    let mut block = |bytes: &[u8]| {
        let words: [u32; 16] = core::array::from_fn(|i| u32::from_le_bytes(bytes[4*i..4*i+4].try_into().unwrap()));
        let [mut a, mut b, mut c, mut d] = hash;
        for i in 0..64 {
            let (f, g) = match i / 16 {
                0 => ((b & c) | (!b & d), i),
                1 => ((d & b) | (!d & c), (5*i+1) % 16),
                2 => (b ^ c ^ d, (3*i+5) % 16),
                _ => (c ^ (b | !d), (7*i) % 16),
            };
            let step = a.wrapping_add(f).wrapping_add(K[i]).wrapping_add(words[g]);
            (a,b,c,d) = (d, b.wrapping_add(step.rotate_left(SHIFT[i/16][i%4])), b, c);
        }
        for (slot, value) in hash.iter_mut().zip([a,b,c,d]) { *slot = slot.wrapping_add(value); }
    };
    let mut chunks = source.chunks_exact(64);
    for bytes in &mut chunks { block(bytes); }
    let rest = chunks.remainder();
    let mut tail = [0u8; 128];
    tail[..rest.len()].copy_from_slice(rest);
    tail[rest.len()] = 0x80;
    let end = if rest.len() < 56 { 64 } else { 128 };
    tail[end-8..end].copy_from_slice(&((source.len() as u64) * 8).to_le_bytes());
    for bytes in tail[..end].chunks_exact(64) { block(bytes); }
    core::array::from_fn(|i| hash[i/4].to_le_bytes()[i%4])
}

// ProcessHeader terminates its own list. SaveMusic appends a four-byte zero.
pub fn write_tags(source: &[u8], dest: &mut [u8]) -> Option<usize> {
    let mut lines = Lines::new(source);
    let mut out = Writer { data: dest, pos: 0 };
    while let Some((raw, _, _)) = lines.get_text_line() {
        if let Some(bytes) = tag_bytes(raw) {
            for byte in bytes { out.emit(&[byte])?; }
        }
    }
    out.emit(b"\0#mucver 1.7d\r\n#mmlhash ")?;
    let end = source.iter().position(|&b| b == 0).unwrap_or(source.len());
    let digits = b"0123456789abcdef";
    for byte in mml_md5(&source[..end]) {
        out.emit(&[digits[usize::from(byte >> 4)], digits[usize::from(byte & 15)]])?;
    }
    out.emit(b"\r\n\0\0\0\0")?;
    Some(out.pos)
}

#[repr(C)]
pub struct CompileInfo {
    pub size: u32,
    pub version: u32,
    pub jump_count: u16,
    pub jump_line: u16,
    pub channels: u16,
    pub voice_count: u16,
    pub voices: [u8; 32],
    pub tag_size: u32,
    pub pcm_name: [u8; 512],
}

impl Default for CompileInfo {
    fn default() -> Self {
        Self { size: 0, version: 0, jump_count: 0, jump_line: 0, channels: 0, voice_count: 0,
               voices: [0; 32], tag_size: 0, pcm_name: [0; 512] }
    }
}

#[cfg(test)]
pub fn compile(source: &[u8], dest: &mut [u8], used_voice_zero: &mut bool, bank: &[u8; 8192]) -> Result<usize, Location> {
    compile_info(source, dest, used_voice_zero, bank, &mut CompileInfo::default(), false, &mut -1)
}

pub fn compile_info(source: &[u8], dest: &mut [u8], used_voice_zero: &mut bool, bank: &[u8; 8192],
                    info: &mut CompileInfo, checked: bool, diagnostic: &mut i32) -> Result<usize, Location> {
    let mut locate = None;
    let result = compile_pass(source, dest, used_voice_zero, bank, info, checked, diagnostic, &mut locate);
    if locate.is_some() {
        // Resolve the failing DATA instruction back to its macro/source position
        // only on failure; successful songs need no per-byte location table.
        return compile_pass(source, dest, used_voice_zero, bank, info, checked, diagnostic, &mut locate);
    }
    result
}

fn compile_pass(source: &[u8], dest: &mut [u8], used_voice_zero: &mut bool, bank: &[u8; 8192],
                info: &mut CompileInfo, checked: bool, diagnostic: &mut i32, locate: &mut Option<(usize, Range)>) -> Result<usize, Location> {
    if source.is_empty() { return Err((1, 1)) }
    let capacity = (1, 1);
    let capacity_bytes = dest.len().min(u16::MAX as usize);
    let mut out = Writer { data: &mut dest[..capacity_bytes], pos: 0 };
    out.emit(&[0; HEADER]).ok_or(capacity)?;
    let macros = macro_table(source)?;
    let return_line = u16::from(Lines::new(source).next().ok_or(capacity)?.header[0]) << 8;
    let mut song = Song { bank, previous_index: 1, ..Song::default() };
    for channel in 0..CHANNELS {
        song.lfo[0] = 1;
        let mut part = Part {
            checked, failure: None, has_fm_reverb: false, pending_length: None, locate: *locate,
            repeats: [Repeat::default(); 16], depth: 0,
            channel, key_on: 0, basic_line: 0, total_ticks: 0, clock: 128, count: 24, octave: 5, volume_offset: 0, shifts: [0; 2],
        };
        let start = out.pos;
        out.offset(MU_TOP + 1 + channel * 4, MU_TOP);
        let mut lines = Lines::new(source);
        while let Some(mut line) = lines.next() {
            if line.text.next() != Some(b'A' + channel as u8) || line.text.peek().is_none() {
                continue;
            }
            // FMCOMP starts at the second byte and scans for 20h, even past
            // the record terminator. Continue this channel after the consumed line.
            let part_address = line.address;
            part.basic_line = u16::from_le_bytes([line.header[2], line.header[3]]);
            let end = loop {
                if line.text.any(|byte| byte == b' ') {
                    break line_notes(&macros, return_line, line.text, &mut out, &mut part, &mut song)
                        .map_err(|byte| part.error_location(source, diagnostic,
                                  (line.physical, (line.column + byte) as u32)))?;
                }
                let location = (line.physical, (line.column + line.text.at.min(line.text.raw.len())) as u32);
                line = lines.next().ok_or(location)?;
                if let Some(at) = line.header.iter().position(|&b| b == b' ') {
                    let rest = &line.header[at + 1..];
                    let len = rest.iter().position(|&b| b == 0).unwrap_or(rest.len());
                    let end = line_notes(&macros, return_line, BasicText { raw: &rest[..len], at: 0, header: true }, &mut out, &mut part, &mut song)
                        .map_err(|_| part.error_location(source, diagnostic, location))?;
                    lines.resume(source, line.address + at + 2 + len);
                    if lines.rest.is_some() && lines.address <= part_address { return Err(location) }
                    break end;
                }
            };
            if end == LineEnd::Part { break }
        }
        part.finish_length().map_err(|_| part.error_location(source, diagnostic, (lines.physical, 1)))?;
        if part.depth != 0 { return Err((lines.physical, 1)) }
        if part.total_ticks == 0 {
            let field = MU_TOP + 3 + channel * 4;
            out.data[field..field + 2].fill(0);
        }
        if part.checked && part.has_fm_reverb {
            let field = MU_TOP + 3 + channel * 4;
            let offset = u16::from_le_bytes([out.data[field], out.data[field + 1]]);
            let restart = (offset != 0).then(|| usize::from(offset) + MU_TOP - start);
            if let Some(bad) = super::reverb::invalid(&out.data[start..out.pos], restart) {
                *locate = Some(match bad {
                    super::reverb::Error::Index(byte) => (start + byte, Range::Reverb),
                    super::reverb::Error::Instruction(byte) => (start + byte, Range::Instruction),
                });
                return Err((lines.physical, 1));
            }
        }
        out.emit(&[0]).ok_or(capacity)?;
    }
    out.offset(HEADER - 2, MU_TOP);
    out.offset(1, 0);
    let used = song.voices.iter().position(|&v| v == 0).unwrap_or(32);
    out.emit(&[used as u8]).ok_or(capacity)?;
    *used_voice_zero = song.voices[..used].contains(&1);
    for &id in &song.voices[..used] {
        let start = usize::from(id - 1) * 32 + 1;
        let local = source_voice(source, id - 1);
        let patch = local.as_ref().map(|p| p.as_slice()).unwrap_or(&song.bank[start..start + 25]);
        out.emit(&patch[..12]).ok_or(capacity)?;
        for &v in &patch[12..16] { out.emit(&[v | 0x80]).ok_or(capacity)? }
        out.emit(&patch[16..]).ok_or(capacity)?;
    }
    out.offset(3, 0);
    out.emit(&[0]).ok_or(capacity)?;
    info.channels = CHANNELS as u16;
    info.voice_count = used as u16;
    info.voices = song.voices;
    info.jump_count = song.jump_count;
    info.jump_line = song.jump_line;
    Ok(out.pos)
}

#[cfg(test)]
mod tests {
    fn compile(src: &[u8], out: &mut [u8]) -> Result<usize, super::Location> {
        super::compile(src, out, &mut false, super::VOICES)
    }
    const NOTE: &[u8] = include_bytes!("../../../tests/support/fixtures/mucom88/reference/note.muc");
    const DATA: &[u8] = include_bytes!("../../../tests/support/fixtures/mucom88/reference/note.data");

    #[test]
    fn single_note_capture() {
        let mut out = [0xaa; 67];
        assert_eq!(compile(NOTE, &mut out), Ok(DATA.len()));
        assert_eq!(out, DATA, "single note DATA differs");
        assert!(compile(NOTE, &mut out[..66]).is_err());
    }

    #[test]
    fn multichannel_capture() {
        let src = include_bytes!("../../../tests/support/fixtures/mucom88/pitches.muc");
        let expected = include_bytes!("../../../tests/support/fixtures/mucom88/pitches.data");
        let mut out = [0xaa; 80];
        assert_eq!(compile(src, &mut out), Ok(expected.len()));
        assert_eq!(&out, expected, "multichannel DATA differs");
    }

    #[test]
    fn reference_lengths_tags_and_commands() {
        macro_rules! compare {
            ($name:literal) => {{
                let src = include_bytes!(concat!("../../../tests/support/fixtures/mucom88/", $name, ".muc"));
                let data = include_bytes!(concat!("../../../tests/support/fixtures/mucom88/", $name, ".data"));
                let mut out = [0; 2048];
                let len = compile(src, &mut out).expect(concat!($name, " capture rejected"));
                assert_eq!(&out[..len], data, concat!($name, " DATA differs"));
            }};
        }
        compare!("lengths");
        compare!("limit254");
        compare!("tag");
        compare!("counts");
        compare!("volume");
        compare!("octave");
        compare!("envelopes");
        compare!("instruments");
        compare!("detune");
        compare!("timer");
        compare!("rests");
        compare!("ties");
        compare!("gate");
        compare!("modulation");
        compare!("effects");
        compare!("shift");
        compare!("repetitions");
        compare!("loop_zero");
        compare!("loop_wrap");
        compare!("line_end");
        compare!("env_bounds");
        compare!("expansion");
        compare!("slide_edges");
        compare!("voice_order");

    }

    #[test]
    fn reference_part_separators() {
        macro_rules! compare {
            ($capture:literal, $($source:literal),+) => {{
                let expected = include_bytes!(concat!("../../../tests/support/fixtures/mucom88/", $capture, ".data"));
                for source in [$($source.as_slice()),+] {
                    let mut out = [0; 128];
                    let len = compile(source, &mut out).expect(concat!($capture, " capture rejected"));
                    assert_eq!(&out[..len], expected, concat!($capture, " DATA differs"));
                }
            }};
        }
        compare!("part_two", b"A\tc d\r\n", b"A c d\r\n", b"AA\tc d\r\n", b"AA c d\r\n");
        compare!("part_one", b"A\tc\r\n", b"A c\r\n");
        compare!("tab_context", b"\tA f\r\n A g\r\nA o\t4c\tv\t9d@\"kuchi\t\"e\r\n",
                                b" A f\r\n A g\r\nA o 4c v 9d@\"kuchi \"e\r\n");
    }

    #[test]
    fn reference_line_reader() {
        macro_rules! compare {
            ($case:literal, $capture:literal, $($source:literal),+) => {{
                let expected = include_bytes!(concat!("../../../tests/support/fixtures/mucom88/", $capture, ".data"));
                for input in [$($source.as_slice()),+] {
                    let mut out = [0xaa; 128];
                    let len = compile(input, &mut out).expect(concat!($case, " capture rejected"));
                    assert_eq!(&out[..len], expected, concat!($case, " DATA differs"));
                }
            }};
        }
        compare!("comment_part", "empty_parts",
                 b"A\t;comment\r\n", b"A ;comment\r\n", b"A\t\r\n", b"A \t \r\n", b"A ;\x82\xa0");
        compare!("ignored_line", "empty_parts",
                 b"\r\n", b"A", b"A;", b"A; c", b";hi", b"#title hi", b" A c", b"L c", b"a c", b"\tA c");
        compare!("numbered", "part_one",
                 b"10 'A c", b"123\r\n20 'A c", b"10\r\n20'A c");
        compare!("number_scan", "empty_parts",
                 b"123\r\nA c", b"123", b"123\0'A c");
        compare!("line_break", "part_two",
                 b"A c\rA d", b"A c\nA d", b"A c\r\nA d", b"A c\r\n\n\rA d", b"A c;\rA d", b"10 'A c\r20 'A d");
        compare!("source_nul", "part_one",
                 b"A c;!\0A d", b"A c\0\rA d", b"A c\0?");
        compare!("initial_nul", "empty_parts",
                 b"\0", b"\0A c");
        compare!("comment_cut", "part_one",
                 b"A c\t ;  !?", b"A c;\x82\xa0\n", b"A c\nA; d", b"#title \x82\xa0\rA c");
        compare!("first_part", "part_one",
                 b"AB c", b"AB\tc; d", b" A c\nA c");
        compare!("last_part", "last_part",
                 b"K c");
        compare!("single_header", "part_d",
                 b"A\rA d", b"A; c\nA d");
        compare!("scan_record", "scan_record",
                 b"Ac\r\nB d", b"Ac\nB\td");
        compare!("consume_record", "part_d",
                 b"AA\r\nA d", b"Ac\n d", b"Ac\n\nA d");
        compare!("resume_after_record", "part_dc",
                 b"AA\nA d\nA c");
        compare!("basic_separator", "empty_parts",
                 b"Ac\nxxxxxxxxxxx d\nA c", b"Ac\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n d\nA c");
        compare!("end_part", "end_part",
                 b"A c!\nA ?\nB c", b"A c!\rA d\rB c");
        compare!("other_part", "other_part",
                 b"A; c\r\nB d", b"A\n\nB d");
        compare!("sjis_link", "empty_parts", b"Ac\nxxxxxxxxxxx\x81\x40 d\nA c");
        compare!("sjis_tag", "part_dc", b"Ac\nxxxxxxxxx\x81\x40 d\nA c", b"Ac\n#title \x82\xa0 d\nA c");
        compare!("sjis_notes", "part_two", b"A c\x81\x40d\r\n");
        compare!("nul_trail", "part_two", b"A c\x81\0d\n", b"10\x81\0'A cd\n");
        compare!("nul_lead", "part_one", b"A c\0d\n");
        compare!("nul_prefix", "empty_parts", b"10\0'A cd\n");
        compare!("sjis_part", "part_one", b"\x82\xa0A c\r\n");
        assert_eq!(compile(b"10\r\n20 '\x82\xa0A c\x81\x40?", &mut [0; 128]), Err((2, 12)),
                   "sjis source position");
        for input in [b"".as_slice(), b"AA", b"Ac", b"Ac\n", b"Ac\n; c"] {
            assert!(compile(input, &mut [0; 128]).is_err(), "missing input or separator accepted");
        }
        // An embedded link can return to the same malformed record indefinitely.
        assert!(compile(b"A c\nBdd\nB\nA c", &mut [0; 128]).is_err());
        assert_eq!(compile(b"10\r\n20 'B c?", &mut [0; 128]), Err((2, 8)));
    }

    #[test]
    fn boundary_lengths() {
        macro_rules! compare {
            ($name:literal, $($equivalent:expr),+) => {{
                let captured = include_bytes!(concat!("../../../tests/support/fixtures/mucom88/", $name, ".muc"));
                let data = include_bytes!(concat!("../../../tests/support/fixtures/mucom88/", $name, ".data"));
                for src in [captured.as_slice(), $($equivalent),+] {
                    let mut out = [0xaa; 128];
                    let len = compile(src, &mut out).expect(concat!($name, " capture rejected"));
                    assert_eq!(&out[..len], data, concat!($name, " DATA differs"));
                }
            }};
        }
        compare!("limit0", b"A c256d", b"A c0d");
        compare!("limit255", b"A c%255d", b"A c1.......d");
    }

    #[test]
    fn rejected_voice_syntax() {
        macro_rules! rejected {
            ($name:literal) => {{
                let src = include_bytes!(concat!("../../../tests/support/fixtures/mucom88/", $name, ".muc"));
                assert!(compile(src, &mut [0; 128]).is_err(), concat!($name, " accepted"));
            }};
        }
        rejected!("bad_env_0");
        rejected!("bad_env_1");
        rejected!("bad_env_2");
        rejected!("bad_name_harp");
        rejected!("bad_name_d_gtr");
    }

    #[test]
    fn raw_voice_zero() {
        let expected = include_bytes!("../../../tests/support/fixtures/mucom88/voice_zero.data");
        for src in [include_bytes!("../../../tests/support/fixtures/mucom88/bad_voice_0.muc").as_slice(),
                    include_bytes!("../../../tests/support/fixtures/mucom88/bad_voice_256.muc")] {
            let mut out = [0; 128];
            let size = compile(src, &mut out).expect("raw voice zero rejected");
            assert_eq!(&out[..size], expected, "raw voice zero DATA differs");
        }
    }

    #[test]
    fn invalid_numbers() {
        for src in [&b"A c%100001"[..], b"A c%$000001", b"A c%", b"A c%-"] {
            assert_eq!(compile(src, &mut [0; 128]), Err((1, 4)), "invalid number accepted");
        }
    }

    #[test]
    fn diagnostic_byte() {
        let mut out = [0; 128];
        assert_eq!(compile(b";\x82\xa0\r\nB c?\n", &mut out), Err((2, 4)));
    }
}
