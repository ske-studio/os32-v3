#![cfg_attr(not(test), no_std)]
use core::slice;
mod conn;
mod dict;
mod kana;
mod lattice;
mod path;
use path::KkcSeg;

#[cfg(not(test))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! {
    extern "C" {
        fn kkc_panic() -> !;
    }
    // C は表示して停止する。
    unsafe { kkc_panic() }
}
const ARG: i32 = -2;
const FORMAT: i32 = -1;
const FULL: i32 = -3;
const IO: i32 = -4;
const CHARS: usize = 127;
const WORD: usize = 12;
const CANDS: usize = 32;

type BlockFn = unsafe extern "C" fn(*mut u8, u32) -> *const u8;
#[repr(C)]
#[derive(Clone, Copy)]
pub struct KkcSetup {
    head: *const u8,
    head_bytes: u32,
    conn: *const u8,
    conn_bytes: u32,
    block: Option<BlockFn>,
    io: *mut u8,
}
#[cfg(target_pointer_width = "32")]
const _: () = assert!(core::mem::size_of::<KkcSetup>() == 24);

pub struct Kkc {
    setup: KkcSetup,
    exact: dict::Candidates,
    lattice: lattice::Lattice,
    path: path::Path,
}

#[inline(always)]
fn le16(b: &[u8], o: usize) -> usize {
    u16::from_le_bytes([b[o], b[o + 1]]) as usize
}
#[inline(always)]
fn le32(b: &[u8], o: usize) -> usize {
    u32::from_le_bytes([b[o], b[o + 1], b[o + 2], b[o + 3]]) as usize
}

impl KkcSetup {
    fn head(&self) -> &[u8] {
        // 宿主が open から破棄まで読み取り専用で保持する。
        unsafe { slice::from_raw_parts(self.head, self.head_bytes as usize) }
    }
    fn block(&mut self, i: usize) -> Result<&[u8], i32> {
        // 返した塊は次の呼び出しまで有効。排他借用で再入を防ぐ。
        unsafe {
            let p = self.block.ok_or(ARG)?(self.io, i as u32);
            if p.is_null() {
                return Err(IO);
            }
            Ok(slice::from_raw_parts(p, 1024))
        }
    }
}

// C は整列した専用の work と重ならない各入出力領域を渡す。
// open 成功後だけ他の入口を呼ぶ。全欄 (Option の NULL を含む) はゼロ初期化可能。
#[no_mangle]
pub unsafe extern "C" fn kkc_open(k: *mut Kkc, bytes: u32, s: *const KkcSetup) -> i32 {
    if k.is_null() || s.is_null() {
        return ARG;
    }
    if bytes < kkc_work_bytes() {
        return FULL;
    }
    let s = *s;
    if s.head.is_null() || s.block.is_none() || s.conn.is_null() != (s.conn_bytes == 0) {
        return ARG;
    }
    let h = s.head();
    if h.len() < 128
        || &h[..4] != b"KKD1"
        || le16(h, 4) != 1
        || le16(h, 6) > 1
        || le16(h, 8) == 0
        || le16(h, 10) <= 128
        || le32(h, 12) + le32(h, 16) > h.len()
    {
        return FORMAT;
    }
    if !s.conn.is_null() && s.table().is_err() {
        return FORMAT;
    }
    k.write_bytes(0, 1);
    (*k).setup = s;
    0
}

#[no_mangle]
pub extern "C" fn kkc_work_bytes() -> u32 {
    core::mem::size_of::<Kkc>() as u32
}

#[no_mangle]
pub unsafe extern "C" fn kkc_exact(k: *mut Kkc, p: *const u8, n: u32) -> i32 {
    let Some(k) = k.as_mut() else { return ARG };
    if p.is_null() || n > 4 * CHARS as u32 {
        return ARG;
    }
    k.exact
        .find(k.setup, slice::from_raw_parts(p, n as usize))
        .unwrap_or_else(|e| e)
}

#[no_mangle]
pub unsafe extern "C" fn kkc_text(k: *const Kkc, i: u32, p: *mut u8, cap: u32) -> i32 {
    let Some(k) = k.as_ref() else { return ARG };
    let Some(t) = k.exact.text(i as usize) else {
        return ARG;
    };
    if cap as usize <= t.len() {
        return FULL;
    }
    if p.is_null() {
        return ARG;
    }
    p.copy_from_nonoverlapping(t.as_ptr(), t.len());
    *p.add(t.len()) = 0;
    t.len() as i32
}

#[no_mangle]
pub unsafe extern "C" fn kkc_feed(k: *mut Kkc, p: *const u8, n: u32) -> i32 {
    let Some(k) = k.as_mut() else { return ARG };
    if p.is_null() || n > 4 * CHARS as u32 {
        return ARG;
    }
    kana::input(slice::from_raw_parts(p, n as usize))
        .and_then(|s| k.lattice.feed(k.setup, s))
        .unwrap_or_else(|e| e)
}

#[no_mangle]
pub unsafe extern "C" fn kkc_convert(
    k: *mut Kkc,
    cut: *const u8,
    out: *mut KkcSeg,
    max: u32,
) -> i32 {
    let Some(k) = k.as_mut() else { return ARG };
    if cut.is_null()
        || slice::from_raw_parts(cut, k.lattice.n + 1)
            .iter()
            .any(|&v| v != 0)
    {
        return ARG;
    }
    match k
        .setup
        .table()
        .and_then(|t| k.path.convert(&mut k.lattice, t))
    {
        Err(e) => e,
        Ok(n) if n > max as usize => FULL,
        Ok(_) if out.is_null() => ARG,
        Ok(n) => {
            out.copy_from_nonoverlapping(k.path.segments.as_ptr(), n);
            n as i32
        }
    }
}

#[cfg(test)]
mod tests;
