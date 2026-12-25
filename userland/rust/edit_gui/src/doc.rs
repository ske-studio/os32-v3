//! doc.rs — エディタの**本文**。GUI にも KAPI の描画にも依存しない。
//!
//! 票 TASK_EDIT_GUI §2 の切り分けの片側:
//!
//! - **本文はここが持つ**。`WK_TEXTAREA` は持たない。
//! - 折り返しも縦位置もここが決める。部品へ渡すのは
//!   「いま見えている行」だけ ([`Doc::fill_view`])。
//!   だから 1 画面に入らないファイルでも部品の側は一定で破綻しない。
//!
//! 受入 E8: この段は**ゲスト抜きで**確かめる (`test_edit_doc.py (旧版 985925016e7d)`)。
//! 桁の数え方と折り返しの位置は `libos32gui` の `textcore` を通す — 写しを
//! 作ると「3 バイトで 2 桁」がずれ、日本語で必ず露見する (§4-27)。
#![allow(dead_code)]

use libos32gui::textcore;

/* ================================================================ */
/*  上限 ([C4]: 数値をコードへ散らさない)                             */
/* ================================================================ */

/// 持てる論理行の本数。
pub const MAX_LINES: usize = 160;
/// 論理行 1 本のバイト数 (`GUI_TEXTAREA_ROW_CAP` と同じにしてある —
/// 折り返した 1 本が部品の 1 行に必ず収まるように)。
pub const LINE_CAP: usize = 192;
/// `fill_view` が返せる見える行の上限 (部品のプールと同じ)。
pub const MAX_VIEW_ROWS: usize = 32;

/* 読み込みの打ち切り理由 ([V4]: 黙って切らない)。 */
/// 行数が `MAX_LINES` を超えた。
pub const TRUNC_LINES: u8 = 0x01;
/// 1 行が `LINE_CAP` を超えた。
pub const TRUNC_COLS: u8 = 0x02;

/* ================================================================ */
/*  見える 1 行 (論理行のどこからどこまでか)                          */
/* ================================================================ */

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct VRow {
    /// 論理行の番号。
    pub line: usize,
    /// その論理行の中の [start, end) バイト。
    pub start: usize,
    pub end: usize,
}

impl VRow {
    pub const EMPTY: VRow = VRow { line: 0, start: 0, end: 0 };
}

/* ================================================================ */
/*  本文                                                            */
/* ================================================================ */

pub struct Doc {
    lines: [[u8; LINE_CAP]; MAX_LINES],
    lens: [u16; MAX_LINES],
    /// 使っている論理行の本数 (空の本文でも 1)。
    pub nlines: usize,
    /// キャレットの論理行。
    pub cy: usize,
    /// キャレットの位置 (その行の先頭からのバイト数。必ず UTF-8 境界)。
    pub cx: usize,
    /// 最後に保存してから変わったか。
    pub dirty: bool,
    /// 読み込みで落とした分 (`TRUNC_*` のビット和)。0 でなければ**言う**。
    pub truncated: u8,
}

impl Doc {
    /// **全ビット 0**。1 か所でも非 0 にすると 30KB の表がまるごと `.data` へ
    /// 移り、アプリの .bin がその分太る (`nlines: 1` にしていて実測 +31KB)。
    /// 使う前に [`Doc::reset`] を呼ぶこと。
    pub const NEW: Doc = Doc {
        lines: [[0; LINE_CAP]; MAX_LINES],
        lens: [0; MAX_LINES],
        nlines: 0,
        cy: 0,
        cx: 0,
        dirty: false,
        truncated: 0,
    };

    /* ---- 参照 ---- */

    #[inline]
    pub fn line(&self, i: usize) -> &[u8] {
        if i >= self.nlines {
            return &[];
        }
        &self.lines[i][..self.lens[i] as usize]
    }

    #[inline]
    pub fn line_len(&self, i: usize) -> usize {
        if i >= self.nlines {
            0
        } else {
            self.lens[i] as usize
        }
    }

    /// 本文全体のバイト数 (行の区切り `\n` を含む。最終行の後ろにも 1 つ)。
    pub fn byte_len(&self) -> usize {
        let mut n = 0usize;
        let mut i = 0usize;
        while i < self.nlines {
            n += self.lens[i] as usize + 1;
            i += 1;
        }
        n
    }

    pub fn reset(&mut self) {
        self.nlines = 1;
        self.lens[0] = 0;
        self.cy = 0;
        self.cx = 0;
        self.dirty = false;
        self.truncated = 0;
    }

    /* ---- 読み込み ---- */

    /// バイト列を行に割る。`\r\n` と `\n` の両方を区切りとして扱う。
    ///
    /// 入り切らなかったものは [`Doc::truncated`] に立てる。**捨てたことを
    /// 黙らない** ([V4]) — 呼び手はこれを見て利用者に言う。
    pub fn load(&mut self, bytes: &[u8]) {
        self.reset();
        let mut i = 0usize;
        let mut li = 0usize;
        let mut len = 0usize;
        while i < bytes.len() {
            let b = bytes[i];
            if b == b'\n' {
                self.lens[li] = len as u16;
                len = 0;
                li += 1;
                if li >= MAX_LINES {
                    self.truncated |= TRUNC_LINES;
                    self.nlines = MAX_LINES;
                    return;
                }
                self.lens[li] = 0;
                i += 1;
                continue;
            }
            if b == b'\r' {
                i += 1;
                continue;
            }
            /* 1 文字ずつ入れる — 途中で切れたら UTF-8 が割れる。 */
            let step = textcore::seq_len(b);
            let step = if i + step > bytes.len() { 1 } else { step };
            if len + step > LINE_CAP {
                self.truncated |= TRUNC_COLS;
                /* この論理行の残りは捨てる (次の改行まで読み飛ばす)。 */
                while i < bytes.len() && bytes[i] != b'\n' {
                    i += 1;
                }
                continue;
            }
            let mut k = 0usize;
            while k < step {
                self.lines[li][len + k] = bytes[i + k];
                k += 1;
            }
            len += step;
            i += step;
        }
        self.lens[li] = len as u16;
        /* **末尾の改行は最後の行の終端**であって、空行を 1 本作るものではない。
         * 数えてしまうと `save_file` がその空行にも改行を書き、**開いて保存する
         * たびにファイルが 1 バイト伸びる** (穴 H16、2026-09-18 に実測: 270 → 271)。
         * 空行が本当に末尾にある `"a\n\n"` は 2 行のまま残る (`len == 0` でも
         * その行の終端の改行は 1 つ前で数え終えている)。 */
        self.nlines = if len == 0 && li > 0 { li } else { li + 1 };
        self.dirty = false;
    }

    /* ---- 編集 ---- */

    /// キャレットへ 1 文字以上の UTF-8 を入れる。入らなければ `false`。
    pub fn insert(&mut self, seq: &[u8]) -> bool {
        if seq.is_empty() {
            return false;
        }
        let mut any = false;
        let mut i = 0usize;
        while i < seq.len() {
            let n = textcore::seq_len(seq[i]);
            if i + n > seq.len() {
                break;
            }
            if seq[i] == b'\n' {
                if !self.newline() {
                    return any;
                }
                any = true;
                i += 1;
                continue;
            }
            let len = self.lens[self.cy] as usize;
            let cx = self.cx;
            match textcore::insert(&mut self.lines[self.cy], len, cx, &seq[i..i + n]) {
                Some(newlen) => {
                    self.lens[self.cy] = newlen as u16;
                    self.cx = cx + n;
                    any = true;
                }
                None => break, /* この行がいっぱい */
            }
            i += n;
        }
        if any {
            self.dirty = true;
        }
        any
    }

    /// キャレットで行を割る。
    pub fn newline(&mut self) -> bool {
        if self.nlines >= MAX_LINES {
            return false;
        }
        let y = self.cy;
        let len = self.lens[y] as usize;
        let cx = if self.cx > len { len } else { self.cx };
        /* 後ろの行を 1 本ずらす。 */
        let mut i = self.nlines;
        while i > y + 1 {
            self.lines[i] = self.lines[i - 1];
            self.lens[i] = self.lens[i - 1];
            i -= 1;
        }
        self.nlines += 1;
        /* 割った後ろを新しい行へ。 */
        let tail = len - cx;
        let mut k = 0usize;
        while k < tail {
            self.lines[y + 1][k] = self.lines[y][cx + k];
            k += 1;
        }
        self.lens[y + 1] = tail as u16;
        self.lens[y] = cx as u16;
        self.cy = y + 1;
        self.cx = 0;
        self.dirty = true;
        true
    }

    /// キャレットの手前の 1 文字を消す (行頭なら前の行と繋ぐ)。
    pub fn backspace(&mut self) -> bool {
        if self.cx > 0 {
            let len = self.lens[self.cy] as usize;
            let p = textcore::prev_boundary(&self.lines[self.cy][..len], self.cx);
            let n = self.cx - p;
            let newlen = textcore::remove(&mut self.lines[self.cy], len, p, n);
            self.lens[self.cy] = newlen as u16;
            self.cx = p;
            self.dirty = true;
            return true;
        }
        if self.cy == 0 {
            return false;
        }
        self.join_with_next(self.cy - 1)
    }

    /// キャレットの 1 文字を消す (行末なら次の行と繋ぐ)。
    pub fn delete(&mut self) -> bool {
        let len = self.lens[self.cy] as usize;
        if self.cx < len {
            let q = textcore::next_boundary(&self.lines[self.cy][..len], self.cx);
            let newlen = textcore::remove(&mut self.lines[self.cy], len, self.cx, q - self.cx);
            self.lens[self.cy] = newlen as u16;
            self.dirty = true;
            return true;
        }
        if self.cy + 1 >= self.nlines {
            return false;
        }
        let y = self.cy;
        self.join_with_next(y)
    }

    /// `y` 行と `y+1` 行を繋ぐ。キャレットは継ぎ目へ。
    fn join_with_next(&mut self, y: usize) -> bool {
        if y + 1 >= self.nlines {
            return false;
        }
        let a = self.lens[y] as usize;
        let b = self.lens[y + 1] as usize;
        if a + b > LINE_CAP {
            return false; /* 繋ぐと入らない — **黙って切らない** */
        }
        let mut k = 0usize;
        while k < b {
            self.lines[y][a + k] = self.lines[y + 1][k];
            k += 1;
        }
        self.lens[y] = (a + b) as u16;
        let mut i = y + 1;
        while i + 1 < self.nlines {
            self.lines[i] = self.lines[i + 1];
            self.lens[i] = self.lens[i + 1];
            i += 1;
        }
        self.nlines -= 1;
        self.cy = y;
        self.cx = a;
        self.dirty = true;
        true
    }

    /* ---- キャレットの移動 (必ず UTF-8 境界に留まる) ---- */

    pub fn move_left(&mut self) {
        if self.cx > 0 {
            let len = self.lens[self.cy] as usize;
            self.cx = textcore::prev_boundary(&self.lines[self.cy][..len], self.cx);
        } else if self.cy > 0 {
            self.cy -= 1;
            self.cx = self.lens[self.cy] as usize;
        }
    }

    pub fn move_right(&mut self) {
        let len = self.lens[self.cy] as usize;
        if self.cx < len {
            self.cx = textcore::next_boundary(&self.lines[self.cy][..len], self.cx);
        } else if self.cy + 1 < self.nlines {
            self.cy += 1;
            self.cx = 0;
        }
    }

    pub fn move_up(&mut self) {
        if self.cy > 0 {
            self.cy -= 1;
            self.clamp_cx();
        }
    }

    pub fn move_down(&mut self) {
        if self.cy + 1 < self.nlines {
            self.cy += 1;
            self.clamp_cx();
        }
    }

    pub fn move_home(&mut self) {
        self.cx = 0;
    }

    pub fn move_end(&mut self) {
        self.cx = self.lens[self.cy] as usize;
    }

    /// 行を移ったあとのキャレットを、その行の**長さと UTF-8 境界**に収める。
    fn clamp_cx(&mut self) {
        let len = self.lens[self.cy] as usize;
        if self.cx > len {
            self.cx = len;
            return;
        }
        /* 継続バイトの上に乗ったら手前の境界へ戻す。 */
        if self.cx < len && (self.lines[self.cy][self.cx] & 0xC0) == 0x80 {
            self.cx = textcore::prev_boundary(&self.lines[self.cy][..len], self.cx);
        }
    }

    /* ================================================================ */
    /*  折り返しと「見える範囲」 (票 §2: 部品へ渡すのはここだけ)         */
    /* ================================================================ */

    /// 論理行 `i` が `cols` 桁で何本の見える行になるか (空行も 1 本)。
    pub fn wrap_count(&self, i: usize, cols: usize) -> usize {
        textcore::wrap_count(self.line(i), cols)
    }

    /// 本文全体の見える行の本数。
    pub fn vrow_total(&self, cols: usize) -> usize {
        let mut n = 0usize;
        let mut i = 0usize;
        while i < self.nlines {
            n += self.wrap_count(i, cols);
            i += 1;
        }
        n
    }

    /// 通し番号 `index` の見える行。範囲外は `None`。
    pub fn vrow_at(&self, cols: usize, index: usize) -> Option<VRow> {
        let mut seen = 0usize;
        let mut i = 0usize;
        while i < self.nlines {
            let k = self.wrap_count(i, cols);
            if index < seen + k {
                return Some(self.vrow_in_line(i, cols, index - seen));
            }
            seen += k;
            i += 1;
        }
        None
    }

    /// 論理行 `i` の中の `nth` 本目の見える行。
    fn vrow_in_line(&self, i: usize, cols: usize, nth: usize) -> VRow {
        let s = self.line(i);
        let cols = if cols == 0 { 1 } else { cols };
        let mut at = 0usize;
        let mut n = 0usize;
        loop {
            let e = at + textcore::wrap_end(&s[at..], cols);
            let e = if e == at && at < s.len() {
                textcore::next_boundary(s, at)
            } else {
                e
            };
            if n == nth {
                return VRow { line: i, start: at, end: e };
            }
            n += 1;
            at = e;
            if at >= s.len() {
                return VRow { line: i, start: s.len(), end: s.len() };
            }
        }
    }

    /// キャレットが乗っている見える行の通し番号。
    pub fn caret_vrow(&self, cols: usize) -> usize {
        let mut seen = 0usize;
        let mut i = 0usize;
        while i < self.cy && i < self.nlines {
            seen += self.wrap_count(i, cols);
            i += 1;
        }
        let s = self.line(self.cy);
        let cols = if cols == 0 { 1 } else { cols };
        let mut at = 0usize;
        let mut n = 0usize;
        loop {
            let e = at + textcore::wrap_end(&s[at..], cols);
            let e = if e == at && at < s.len() {
                textcore::next_boundary(s, at)
            } else {
                e
            };
            /* 行末のキャレットは**その行**に置く (次の行の頭ではない)。 */
            if self.cx < e || e >= s.len() {
                return seen + n;
            }
            n += 1;
            at = e;
            if at >= s.len() {
                return seen + n;
            }
        }
    }

    /// `top` から最大 `out.len()` 本の見える行を切り出す。戻りは本数。
    ///
    /// **これが部品へ渡すもの**。本文の大きさに関係なく `out.len()` 本で
    /// 止まるので、部品の側の使用量は一定 (票 §2)。
    pub fn fill_view(&self, cols: usize, top: usize, out: &mut [VRow]) -> usize {
        let cols = if cols == 0 { 1 } else { cols };
        /* `top` の論理行と行内位置を 1 回の走査で見つける。 */
        let mut seen = 0usize;
        let mut i = 0usize;
        let mut nth = 0usize;
        let mut found = false;
        while i < self.nlines {
            let k = self.wrap_count(i, cols);
            if top < seen + k {
                nth = top - seen;
                found = true;
                break;
            }
            seen += k;
            i += 1;
        }
        if !found {
            return 0;
        }
        let mut n = 0usize;
        while n < out.len() && i < self.nlines {
            let s = self.line(i);
            /* 論理行 i の nth 本目から順に取る。 */
            let mut at = 0usize;
            let mut cur = 0usize;
            loop {
                let e = at + textcore::wrap_end(&s[at..], cols);
                let e = if e == at && at < s.len() {
                    textcore::next_boundary(s, at)
                } else {
                    e
                };
                if cur >= nth {
                    if n >= out.len() {
                        return n;
                    }
                    out[n] = VRow { line: i, start: at, end: e };
                    n += 1;
                }
                cur += 1;
                at = e;
                if at >= s.len() {
                    break;
                }
            }
            nth = 0;
            i += 1;
        }
        n
    }

    /// キャレットが見える範囲に入るように `top` を寄せる。新しい `top`。
    pub fn scroll_to_caret(&self, cols: usize, height: usize, top: usize) -> usize {
        let h = if height == 0 { 1 } else { height };
        let c = self.caret_vrow(cols);
        if c < top {
            return c;
        }
        if c >= top + h {
            return c + 1 - h;
        }
        top
    }
}

/* ================================================================ */
/*  ファイル (KAPI。ホスト試験は sys_* を差し替えて踏む)              */
/* ================================================================ */

/* sys_open の mode (os32_kapi_shared.h KAPI_O_*)。数値を散らさない。 */
pub const O_RDONLY: i32 = 0x00;
pub const O_WRONLY: i32 = 0x01;
pub const O_CREAT: i32 = 0x0100;
pub const O_TRUNC: i32 = 0x0200;

/// 書けなかった理由を呼び手へそのまま返す (`OS32_ERR_*` / 負)。
pub const ERR_IO: i32 = -1;

/// `path` (NUL 終端) を読んで本文にする。戻りは読んだバイト数か負のエラー。
///
/// **読めなかったら負を返す。** 0 バイト読めた (= 空ファイル) と
/// 「開けなかった」を混ぜない。
pub fn load_file(doc: &mut Doc, path: &[u8], scratch: &mut [u8]) -> i32 {
    let fd = unsafe { (os32api::api().sys_open)(path.as_ptr(), O_RDONLY) };
    if fd < 0 {
        return fd;
    }
    let mut total = 0usize;
    loop {
        if total >= scratch.len() {
            break;
        }
        let n = unsafe {
            (os32api::api().sys_read)(
                fd,
                scratch[total..].as_mut_ptr(),
                (scratch.len() - total) as u32,
            )
        };
        if n < 0 {
            unsafe { (os32api::api().sys_close)(fd) };
            return n;
        }
        if n == 0 {
            break;
        }
        total += n as usize;
    }
    unsafe { (os32api::api().sys_close)(fd) };
    doc.load(&scratch[..total]);
    total as i32
}

const MAX_PATH: usize = 256;
const S_IFMT: u16 = 0xf000;
const OS32_ERR_NOTFOUND: i32 = -2;

#[repr(C)]
#[derive(Default)]
pub(super) struct Stat {
    size: u32,
    dev: u32,
    ino: u32,
    st_mode: u16,
    st_nlink: u16,
    uid: u16,
    gid: u16,
    st_size_lo: u32,
    st_size_hi: u32,
    blocks: u32,
    times: [u32; 3],
}

pub(super) fn stat(path: &[u8], out: &mut Stat) -> i32 {
    const OS32_ERR_INVAL: i32 = -9;
    const OS32_ERR_OVERFLOW: i32 = -20;
    let len = core::mem::size_of::<Stat>() as u32;
    let rc = unsafe { (os32api::api().sys_stat64)(path.as_ptr(), (out as *mut Stat).cast(), len) };
    if rc != 0 { return rc; }
    if out.size < len { return OS32_ERR_INVAL; }
    if out.st_size_hi != 0 { return OS32_ERR_OVERFLOW; }
    0
}

const S_IFREG: u16 = 0x8000;
const OS32_ERR_NOSPC: i32 = -4;

#[repr(C)]
struct FsInfo {
    size: u32,
    block_size: u32,
    total_blocks: u32,
    free_blocks: u32,
    dev: [u8; 16],
    prefix: [u8; MAX_PATH],
}

/// SAFE_REPLACE_DESIGN §1-4。Ok(None) は従来の直接上書き。
fn replace_open(path: &[u8], dst: &Stat, size: u32, tmp: &mut [u8]) -> Result<Option<i32>, i32> {
    if dst.st_mode & S_IFMT != S_IFREG {
        return Ok(None);
    }
    let mut info: FsInfo = unsafe { core::mem::zeroed() };
    let api = unsafe { os32api::api() };
    let rc = unsafe {
        (api.sys_fs_info)(path.as_ptr(), 0, (&mut info as *mut FsInfo).cast(),
                          core::mem::size_of::<FsInfo>() as u32)
    };
    if rc >= 0 && info.total_blocks != 0 {
        let need = size.div_ceil(info.block_size);
        let old = dst.st_size_lo.div_ceil(info.block_size);
        let cost = need + need / 256 + 2;
        if cost > info.free_blocks {
            if need <= old || cost - info.free_blocks <= old {
                return Ok(None);
            }
            return Err(OS32_ERR_NOSPC);
        }
    }
    if dst.st_nlink >= 2 {
        return Ok(None);
    }

    let len = path.iter().position(|&c| c == 0).unwrap_or(path.len());
    let dir = path[..len].iter().rposition(|&c| c == b'/').map_or(0, |i| i + 1);
    if dir + 13 > tmp.len() {
        return Ok(None);
    }
    tmp[..dir].copy_from_slice(&path[..dir]);
    tmp[dir..dir + 13].copy_from_slice(b"~R000000.TMP\0");
    let tick = unsafe { (api.get_tick)() };
    let mut probe = Stat::default();
    for i in 0..4 {
        let mut number = tick.wrapping_add(i) & 0xffffff;
        for digit in tmp[dir + 2..dir + 8].iter_mut().rev() {
            *digit = b"0123456789ABCDEF"[(number & 15) as usize];
            number >>= 4;
        }
        if stat(tmp, &mut probe) == OS32_ERR_NOTFOUND {
            let fd = unsafe { (api.sys_open)(tmp.as_ptr(), O_WRONLY | O_CREAT) };
            return Ok((fd >= 0).then_some(fd));
        }
    }
    Ok(None)
}

/// 本文を `path` (NUL 終端) へ書く。戻りは書いたバイト数か負のエラー。
///
/// **書けなかったのに成功と答えない** ([V4] / 受入 E7)。open の失敗、
/// 短い write、write の負、どれでも負を返す。
pub fn save_file(doc: &Doc, path: &[u8]) -> i32 {
    let mut dst = Stat::default();
    let rc = stat(path, &mut dst);
    if rc < 0 && rc != OS32_ERR_NOTFOUND {
        return rc;
    }
    let size = doc.byte_len() as u32;
    let mut tmp = [0u8; MAX_PATH];
    let api = unsafe { os32api::api() };
    let temporary = match replace_open(path, &dst, size, &mut tmp) {
        Ok(fd) => fd,
        Err(e) => return e,
    };
    let fd = temporary.unwrap_or_else(|| unsafe {
        (api.sys_open)(path.as_ptr(), O_WRONLY | O_CREAT | O_TRUNC)
    });
    if fd < 0 {
        return fd;
    }
    let mut result = write_lines(doc, fd);
    unsafe { (api.sys_close)(fd) };
    if temporary.is_some() {
        if result >= 0 {
            result = if stat(&tmp, &mut dst) < 0 || dst.st_size_lo != size || result as u32 != size {
                ERR_IO
            } else {
                let r = unsafe { (api.sys_rename)(tmp.as_ptr(), path.as_ptr()) };
                if r < 0 { r } else { result }
            };
        }
        if result < 0 {
            unsafe { (api.sys_unlink)(tmp.as_ptr()) };
        }
    } else if result < 0 && rc == OS32_ERR_NOTFOUND {
        unsafe { (api.sys_unlink)(path.as_ptr()) };
    }
    result
}

/// 行ごとに書くと、FD では 1 行ごとに目録まで書き直す。まとめて書く。
fn write_lines(doc: &Doc, fd: i32) -> i32 {
    let mut buf = [0u8; 4096];
    let mut used = 0usize;
    let mut total = 0usize;
    for i in 0..doc.nlines {
        for mut part in [doc.line(i), b"\n".as_slice()] {
            total += part.len();
            while !part.is_empty() {
                let n = part.len().min(buf.len() - used);
                buf[used..used + n].copy_from_slice(&part[..n]);
                used += n;
                part = &part[n..];
                if used == buf.len() {
                    let rc = write_all(fd, &buf);
                    if rc < 0 {
                        return rc;
                    }
                    used = 0;
                }
            }
        }
    }
    let rc = write_all(fd, &buf[..used]);
    if rc < 0 { rc } else { total as i32 }
}

/// 短い write は失敗。
fn write_all(fd: i32, data: &[u8]) -> i32 {
    if data.is_empty() {
        return 0;
    }
    let n = unsafe { (os32api::api().sys_write)(fd, data.as_ptr(), data.len() as u32) };
    if n >= 0 && n as usize != data.len() { ERR_IO } else { n }
}
