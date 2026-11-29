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
        u16::try_from(end).ok()?;
        self.data.get_mut(self.pos..end)?.copy_from_slice(bytes);
        self.pos = end;
        Some(())
    }

    fn offset(&mut self, field: usize, base: usize) {
        let offset = (self.pos - base) as u16;
        self.data[field..field + 2].copy_from_slice(&offset.to_le_bytes());
    }
}

// GetTextLine converts each input tab to one ASCII space before compilation.
fn text_byte(byte: u8) -> u8 {
    if byte == b'\t' { b' ' } else { byte }
}

// REDATA skips ASCII spaces and accumulates at most five digits in DE.
fn number(input: &[u8], at: &mut usize) -> Result<Option<u16>, ()> {
    while input.get(*at).copied().map(text_byte) == Some(b' ') {
        *at += 1;
    }
    let hex = input.get(*at) == Some(&b'$');
    let negative = input.get(*at) == Some(&b'-');
    if hex || negative {
        *at += 1;
    }
    let start = *at;
    let radix = if hex { 16 } else { 10 };
    let mut value = 0u16;
    for &byte in input[start..].iter().take(5) {
        let Some(digit) = char::from(byte).to_digit(radix) else { break };
        value = value.wrapping_mul(radix as u16).wrapping_add(digit as u16);
        *at += 1;
    }
    // READ8 tests only decimal digits after the fifth digit, even in hex.
    if input.get(*at).is_some_and(u8::is_ascii_digit) {
        return Err(());
    }
    if *at == start && !hex {
        return Ok(None);
    }
    Ok(Some(if negative { value.wrapping_neg() } else { value }))
}

fn length(input: &[u8], at: &mut usize, clock: u8, count: u8) -> Option<u8> {
    let direct = input.get(*at) == Some(&b'%');
    if direct {
        *at += 1;
    }
    let value = number(input, at).ok()?;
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
    while input.get(*at) == Some(&b'.') {
        fraction /= 2;
        ticks = ticks.checked_add(fraction)?;
        *at += 1;
    }
    Some(ticks)
}

fn pitch(octave: u8, shift: i8, letter: u8, input: &[u8], at: &mut usize) -> Option<u8> {
    let key = match letter {
        b'c' => 0, b'd' => 2, b'e' => 4, b'f' => 5,
        b'g' => 7, b'a' => 9, b'b' => 11, _ => return None,
    };
    let mut oct = octave;
    let adjusted = match input.get(*at) {
        Some(b'+') if key == 11 => { oct = (oct + 1).min(7); 0 }
        Some(b'-') if key == 0 => { oct = oct.wrapping_sub(1); 11 }
        Some(b'+') => key + 1,
        Some(b'-') => key - 1,
        _ => key,
    };
    if matches!(input.get(*at), Some(b'+' | b'-')) { *at += 1 }
    if shift != 0 {
        let note = (u16::from(oct) * 12 + u16::from(adjusted)).wrapping_add_signed(i16::from(shift));
        return Some(((note / 12) as u8).rotate_left(4) | (note % 12) as u8);
    }
    Some(oct.rotate_left(4) | adjusted)
}

const VOICES: &[u8; 8192] = include_bytes!("../voice.dat");
const SSG: &[u8; 256] = include_bytes!("../ssg.dat");

#[derive(Default)]
struct Song {
    octave_memory: u8,
    volume_memory: u8,
    last_tone: u8,
    last_count: u8,
    envelopes: [u8; 16],
    voices: [u8; 32], // DEFVOICE stores the number plus one, zero marks a free slot.
}

struct Part {
    channel: usize,
    total_ticks: u16,
    clock: u8,
    count: u8,
    octave: u8,
    volume_offset: u8,
    shifts: [u8; 2],
}

fn required(input: &[u8], at: &mut usize) -> Option<u16> {
    number(input, at).ok()?
}

fn take(input: &[u8], at: &mut usize, byte: u8) -> bool {
    if input.get(*at) == Some(&byte) {
        *at += 1;
        true
    } else {
        false
    }
}

fn parameters(line: &[u8], at: &mut usize, out: &mut Writer, count: usize) -> Option<()> {
    for _ in 0..count {
        if !take(line, at, b',') { return None }
        out.emit(&[required(line, at)? as u8])?;
    }
    Some(())
}

impl Part {
    fn ssg(&self) -> bool { (3..6).contains(&self.channel) }

    fn instrument(&self, voice: u8, song: &mut Song, out: &mut Writer) -> Option<()> {
        if self.ssg() {
            // SSGLIB at 5e00h, followed by an empty page and FMLIB at 6000h.
            let offset = usize::from(voice) * 16;
            let patch = match voice {
                0..=15 => &SSG[offset..offset + 16],
                16..=31 => &[0; 16][..],
                _ => &VOICES[offset - 512..offset - 496],
            };
            out.emit(&[0xf0, voice, 0xf7, patch[0]])?;
            if patch[8] != 1 {
                out.emit(&[0xf4])?;
                out.emit(&patch[8..14])?;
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

    fn volume(&self, line: &[u8], at: &mut usize, song: &mut Song, out: &mut Writer) -> Option<()> {
        let value = number(line, at).ok()?;
        if self.channel == 10 && value.is_none() {
            if !take(line, at, b'm') { return None }
            return out.emit(&[0xff, 0xf0, required(line, at)? as u8]);
        }
        let volume = value.map_or(song.volume_memory, |v| v as u8);
        song.volume_memory = volume;
        let bias = if self.ssg() || self.channel == 6 { 0 } else { 4 };
        out.emit(&[0xf1, volume.wrapping_add(self.volume_offset).wrapping_add(bias)])?;
        if self.channel == 6 {
            parameters(line, at, out, 6)?;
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

    fn rest(&mut self, line: &[u8], at: &mut usize, previous: &mut u8, out: &mut Writer) -> Option<()> {
        let direct = take(line, at, b'%');
        let value = number(line, at).ok()?;
        let mut ticks = match value {
            Some(n) if direct => n as u8,
            Some(n) => u16::from(self.clock).checked_div(n).unwrap_or(0) as u8,
            None => self.count,
        };
        if !(direct && value.is_some()) && take(line, at, b'.') {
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

fn line_notes(line: &[u8], output: &mut Writer, part: &mut Part, song: &mut Song) -> Result<bool, usize> {
    let mut at = line.iter().position(|&b| text_byte(b) == b' ').unwrap_or(line.len());
    let mut any = false;
    let mut last_rest = 0;
    let mut tied = false;
    while let Some(&letter) = line.get(at) {
        at += 1;
        let pos = at;
        match text_byte(letter) {
            b' ' => continue,
            b';' => break,
            b'l' | b'%' => {
                if letter == b'%' {
                    part.count = required(line, &mut at).ok_or(pos)? as u8;
                } else {
                    let n = required(line, &mut at).ok_or(pos)?;
                    if n as u8 > part.clock { return Err(pos) }
                    let mut fraction = u16::from(part.clock).checked_div(n).unwrap_or(0) as u8;
                    part.count = fraction;
                    while take(line, &mut at, b'.') {
                        fraction >>= 1;
                        part.count = part.count.wrapping_add(fraction);
                    }
                }
                any = true;
                continue;
            }
            b'o' => {
                let value = number(line, &mut at).map_err(|_| pos)?;
                part.octave = value.map_or(song.octave_memory, |v| (v as u8).wrapping_sub(1));
                if part.octave > 7 { return Err(pos) }
                song.octave_memory = part.octave;
            }
            b'>' if part.octave < 7 => part.octave += 1,
            b'<' if part.octave > 0 => part.octave -= 1,
            b'@' => {
                let envelope = line.get(at + 1) == Some(&b'=');
                let voice = if take(line, &mut at, b'"') {
                    if part.ssg() || matches!(part.channel, 6 | 10) { return Err(pos) }
                    let len = line[at..].iter().position(|&b| b == b'"').ok_or(pos)?;
                    let name = &line[at..at + len];
                    at += len + 1;
                    VOICES.chunks_exact(32).enumerate().skip(1).find(|(_, patch)| {
                        (1..=6).contains(&len) && name.iter().copied().map(text_byte).eq(patch[26..26 + len].iter().copied())
                    }).filter(|(_, patch)| len == 6 || patch[26 + len] == b' ')
                        .ok_or(pos)?.0 as u8
                } else { required(line, &mut at).ok_or(pos)? as u8 };
                if envelope && take(line, &mut at, b'=') {
                    if !part.ssg() || voice >= 16 { return Err(pos) }
                    let id = voice + 1;
                    let slot = song.envelopes.iter().position(|&n| n == id)
                        .or_else(|| song.envelopes.iter().position(|&n| n == 0)).ok_or(pos)?;
                    song.envelopes[slot] = id;
                    output.emit(&[0xfc, slot as u8, required(line, &mut at).ok_or(pos)? as u8]).ok_or(pos)?;
                    parameters(line, &mut at, output, 5).ok_or(pos)?;
                } else {
                    part.instrument(voice, song, output).ok_or(pos)?;
                }
            }
            b'L' => output.offset(MU_TOP + 3 + part.channel * 4, MU_TOP),
            b'K' | b'k' => part.shifts[usize::from(letter == b'k')] = required(line, &mut at).ok_or(pos)? as u8,
            b'P' if part.ssg() => {
                let index = required(line, &mut at).ok_or(pos)? as u8;
                let mix = [9, 8, 1, 0].get(usize::from(index)).ok_or(pos)?;
                output.emit(&[0xf7, *mix]).ok_or(pos)?;
            }
            b'E' if part.ssg() => {
                output.emit(&[0xfa, required(line, &mut at).ok_or(pos)? as u8]).ok_or(pos)?;
                parameters(line, &mut at, output, 5).ok_or(pos)?;
            }
            b'w' | b'p' => {
                if letter == b'w' && !part.ssg() { return Err(pos) }
                output.emit(&[0xf8, required(line, &mut at).ok_or(pos)? as u8]).ok_or(pos)?;
            }
            b'D' => {
                let value = required(line, &mut at).ok_or(pos)?;
                let [lo, hi] = if part.ssg() { value.wrapping_neg() } else { value }.to_le_bytes();
                let plus = if take(line, &mut at, b'+') { b'+' } else { 0 };
                output.emit(&[0xf2, lo, hi, plus]).ok_or(pos)?;
            }
            b'v' => part.volume(line, &mut at, song, output).ok_or(pos)?,
            b'V' => part.volume_offset = required(line, &mut at).ok_or(pos)? as u8,
            b'(' | b')' => {
                let step = number(line, &mut at).map_err(|_| pos)?.unwrap_or(1) as u8;
                output.emit(&[0xfb, if letter == b'(' { step.wrapping_neg() } else { step }]).ok_or(pos)?;
            }
            b't' | b'T' => part.timer(letter, required(line, &mut at).ok_or(pos)? as u8, output).ok_or(pos)?,
            b'C' => part.clock = required(line, &mut at).ok_or(pos)? as u8,
            b'q' => output.emit(&[0xf3, required(line, &mut at).ok_or(pos)? as u8]).ok_or(pos)?,
            b'r' => {
                part.rest(line, &mut at, &mut last_rest, output).ok_or(pos)?;
                any = true;
                continue;
            }
            b'&' => {
                output.emit(&[0xfd]).ok_or(pos)?;
                tied = true;
                any = true;
                continue;
            }
            _ => {
                let tone = if letter == b'^' {
                    output.emit(&[0xfd]).ok_or(pos)?;
                    tied = true;
                    song.last_tone
                } else {
                    pitch(part.octave, part.shifts[0].wrapping_add(part.shifts[1]) as i8, letter, line, &mut at).ok_or(pos)?
                };
                let pos = at + 1;
                let mut ticks = length(line, &mut at, part.clock, part.count).ok_or(pos)?;
                part.total_ticks = part.total_ticks.wrapping_add(u16::from(ticks));
                if tied && tone == song.last_tone {
                    output.pos -= 3;
                    let (sum, carry) = ticks.overflowing_add(song.last_count);
                    ticks = sum;
                    if carry {
                        output.emit(&[127, tone, 0xfd]).ok_or(pos)?;
                        ticks = sum.wrapping_sub(127);
                    }
                }
                song.last_tone = tone;
                song.last_count = if ticks >= 128 { ticks - 127 } else { ticks };
                if ticks >= 128 {
                    output.emit(&[127, tone, 0xfd, ticks - 127, tone])
                } else {
                    output.emit(&[ticks, tone])
                }.ok_or(pos)?;
            }
        }
        any = true;
        tied = false;
        last_rest = 0;
    }
    Ok(any)
}

// Stage B emits the raw DATA payload. Stage C wraps it in MUB8.
pub fn compile(source: &[u8], dest: &mut [u8], used_voice_zero: &mut bool) -> Result<usize, Location> {
    let source = source.split(|&b| b == 0).next().unwrap_or_default();
    let capacity = (1, 1);
    let mut out = Writer { data: dest, pos: 0 };
    out.emit(&[0; HEADER]).ok_or(capacity)?;
    let mut any = false;
    let mut song = Song::default();
    for channel in 0..CHANNELS {
        let mut part = Part {
            channel, total_ticks: 0, clock: 128, count: 24, octave: 5, volume_offset: 0, shifts: [0; 2],
        };
        out.offset(MU_TOP + 1 + channel * 4, MU_TOP);
        for (index, raw) in source.split(|&b| b == b'\n').enumerate() {
            let line = raw.strip_suffix(b"\r").unwrap_or(raw);
            match line.first() {
                Some(ch @ b'A'..=b'K') if *ch == b'A' + channel as u8 => {
                    any |= line_notes(line, &mut out, &mut part, &mut song)
                        .map_err(|byte| (index as u32 + 1, byte as u32))?;
                }
                _ => (), // COMPST skips non-part lines, including CP932 tags.
            }
        }
        if part.total_ticks == 0 {
            let field = MU_TOP + 3 + channel * 4;
            out.data[field..field + 2].fill(0);
        }
        out.emit(&[0]).ok_or(capacity)?;
    }
    if !any {
        return Err(capacity);
    }
    out.offset(HEADER - 2, MU_TOP);
    out.offset(1, 0);
    let used = song.voices.iter().position(|&v| v == 0).unwrap_or(32);
    out.emit(&[used as u8]).ok_or(capacity)?;
    *used_voice_zero = song.voices[..used].contains(&1);
    for &id in &song.voices[..used] {
        let start = usize::from(id - 1) * 32 + 1;
        let patch = &VOICES[start..start + 25];
        out.emit(&patch[..12]).ok_or(capacity)?;
        for &v in &patch[12..16] { out.emit(&[v | 0x80]).ok_or(capacity)? }
        out.emit(&patch[16..]).ok_or(capacity)?;
    }
    out.offset(3, 0);
    out.emit(&[0]).ok_or(capacity)?;
    Ok(out.pos)
}

#[cfg(test)]
mod tests {
    fn compile(src: &[u8], out: &mut [u8]) -> Result<usize, super::Location> {
        super::compile(src, out, &mut false)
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
        compare!("shift");
        compare!("loop_zero");
        compare!("loop_wrap");
        compare!("line_end");
        compare!("env_bounds");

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
        assert_eq!(compile(b";\x82\xa0\r\nB c!\n", &mut out), Err((2, 4)));
    }
}
