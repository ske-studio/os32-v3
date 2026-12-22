use super::*;
pub fn code(c: char) -> u8 {
    match c {
        'ぁ'..='ゖ' => (c as u32 - 0x3040) as u8,
        'ー' => 87,
        _ => 0,
    }
}
pub fn input(bytes: &[u8]) -> Result<&str, i32> {
    let s = core::str::from_utf8(bytes).map_err(|_| ARG)?;
    if s.chars().count() > CHARS || s.contains('\0') {
        return Err(ARG);
    }
    Ok(s)
}
