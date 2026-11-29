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

fn number(input: &[u8], at: &mut usize) -> Option<u8> {
    let start = *at;
    let mut value = 0u8;
    while let Some(&digit @ b'0'..=b'9') = input.get(*at) {
        value = value.checked_mul(10)?.checked_add(digit - b'0')?;
        *at += 1;
    }
    (*at > start).then_some(value)
}

fn length(input: &[u8], at: &mut usize) -> Option<u8> {
    if input.get(*at) == Some(&b'%') {
        *at += 1;
        return number(input, at);
    }
    let mut ticks = if input.get(*at).is_some_and(u8::is_ascii_digit) {
        let divisor = number(input, at)?;
        if divisor > 128 {
            return None;
        }
        128u8.checked_div(divisor)?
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
                Some(b'A'..=b'K' | b';') | None => (),
                _ if line.iter().all(u8::is_ascii_whitespace) => (),
                _ => return Err((index as u32 + 1, 1)),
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
    fn diagnostic_byte() {
        let mut out = [0; 128];
        assert_eq!(compile(b";\x82\xa0\r\nB c!\n", &mut out), Err((2, 4)));
        assert_eq!(compile(b"A c0", &mut out), Err((1, 4)));
    }
}
