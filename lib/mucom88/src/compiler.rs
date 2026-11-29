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

// REDATA skips ASCII spaces and accumulates at most five digits in DE.
fn number(input: &[u8], at: &mut usize) -> Result<Option<u16>, ()> {
    while input.get(*at) == Some(&b' ') {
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

fn length(input: &[u8], at: &mut usize) -> Option<u8> {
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
        if divisor as u8 > 128 {
            return None;
        }
        128u16.checked_div(divisor).unwrap_or(0) as u8
    } else {
        24
    };
    let mut fraction = ticks;
    while input.get(*at) == Some(&b'.') {
        fraction /= 2;
        ticks = ticks.checked_add(fraction)?;
        *at += 1;
    }
    Some(ticks)
}

fn pitch(letter: u8, input: &[u8], at: &mut usize) -> Option<u8> {
    let key = match letter {
        b'c' => 0, b'd' => 2, b'e' => 4, b'f' => 5,
        b'g' => 7, b'a' => 9, b'b' => 11, _ => return None,
    };
    let semitone: u8 = 60 + key;
    let adjusted = match input.get(*at) {
        Some(b'+') => semitone + 1,
        Some(b'-') => semitone - 1,
        _ => return Some(0x50 | key),
    };
    *at += 1;
    Some((adjusted / 12) << 4 | (adjusted % 12))
}

fn line_notes(line: &[u8], output: &mut Writer) -> Result<bool, usize> {
    let mut at = 1;
    let mut any = false;
    while let Some(&letter) = line.get(at) {
        at += 1;
        match letter {
            b' ' | b'\t' => continue,
            b';' => break,
            _ => (),
        }
        let tone = pitch(letter, line, &mut at).ok_or(at)?;
        let pos = at + 1;
        let ticks = length(line, &mut at).ok_or(pos)?;
        if ticks >= 128 {
            output.emit(&[127, tone, 0xfd, ticks - 127, tone])
        } else {
            output.emit(&[ticks, tone])
        }.ok_or(pos)?;
        any = true;
    }
    Ok(any)
}

// Stage B emits the raw DATA payload. Stage C wraps it in MUB8.
pub fn compile(source: &[u8], dest: &mut [u8]) -> Result<usize, Location> {
    let capacity = (1, 1);
    let mut out = Writer { data: dest, pos: 0 };
    out.emit(&[0; HEADER]).ok_or(capacity)?;
    let mut any = false;
    for channel in 0..CHANNELS {
        out.offset(MU_TOP + 1 + channel * 4, MU_TOP);
        for (index, raw) in source.split(|&b| b == b'\n').enumerate() {
            let line = raw.strip_suffix(b"\r").unwrap_or(raw);
            match line.first() {
                Some(ch @ b'A'..=b'K') if *ch == b'A' + channel as u8 => {
                    any |= line_notes(line, &mut out)
                        .map_err(|byte| (index as u32 + 1, byte as u32))?;
                }
                _ => (), // COMPST skips non-part lines, including CP932 tags.
            }
        }
        out.emit(&[0]).ok_or(capacity)?;
    }
    if !any {
        return Err(capacity);
    }
    out.offset(HEADER - 2, MU_TOP);
    out.offset(1, 0);
    out.emit(&[0]).ok_or(capacity)?; // Empty voice table
    out.offset(3, 0);
    out.emit(&[0]).ok_or(capacity)?;
    Ok(out.pos)
}

#[cfg(test)]
mod tests {
    use super::*;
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
    fn reference_lengths_and_tag() {
        macro_rules! compare {
            ($name:literal) => {{
                let src = include_bytes!(concat!("../../../tests/support/fixtures/mucom88/", $name, ".muc"));
                let data = include_bytes!(concat!("../../../tests/support/fixtures/mucom88/", $name, ".data"));
                let mut out = [0; 128];
                let len = compile(src, &mut out).expect(concat!($name, " capture rejected"));
                assert_eq!(&out[..len], data, concat!($name, " DATA differs"));
            }};
        }
        compare!("lengths");
        compare!("limit254");
        compare!("tag");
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
