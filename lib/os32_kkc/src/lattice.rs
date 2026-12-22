use super::*;
pub const NODES: usize = 3072;
pub const NONE: u16 = u16::MAX;

#[derive(Clone, Copy)]
pub struct Node {
    pub total: i32,
    pub prev: u16,
    pub left: u16,
    pub right: u16,
    pub cost: u16,
    pub surface: u16,
    pub start: u8,
    pub end: u8,
}
#[derive(Clone, Copy)]
pub(super) struct Mark {
    pub nodes: u16,
    pub bytes: u16,
}

pub struct Lattice {
    pub nodes: [Node; NODES],
    pool: [u8; 24 * 1024],
    pub n: usize,
    pub codes: [u8; CHARS],
    pub chars: [u32; CHARS],
    // marks[e] は e 字目までの格子の末尾。ext[p] の bit L は p から L 字の続きあり。
    pub(super) marks: [Mark; CHARS + 1],
    ext: [u16; CHARS],
    pub added: usize,
}

impl Lattice {
    pub fn ending(&self, e: usize) -> core::ops::Range<usize> {
        self.marks[e - 1].nodes as usize..self.marks[e].nodes as usize
    }
    pub(super) fn push(
        &mut self,
        start: usize,
        end: usize,
        text: &[u8],
        left: u16,
        right: u16,
        cost: u16,
    ) -> Result<(), i32> {
        let mark = &mut self.marks[end];
        let i = mark.nodes as usize;
        let p = mark.bytes as usize;
        let limit = p + 1 + text.len();
        if i >= NODES || limit > self.pool.len() {
            return Err(FULL);
        }
        self.pool[p] = text.len() as u8;
        self.pool[p + 1..limit].copy_from_slice(text);
        self.nodes[i] = Node {
            total: 0,
            prev: NONE,
            left,
            right,
            cost,
            surface: mark.bytes,
            start: start as u8,
            end: end as u8,
        };
        mark.nodes += 1;
        mark.bytes = limit as u16;
        Ok(())
    }
    pub fn feed(&mut self, s: KkcSetup, input: &str) -> Result<i32, i32> {
        let table = s.table()?;
        self.clear_users();
        let mut chars = input.chars().peekable();
        let mut m = 0;
        while m < self.n && chars.peek().map(|&c| c as u32) == Some(self.chars[m]) {
            m += 1;
            chars.next();
        }
        self.n = m;
        for c in chars {
            let e = self.n + 1;
            self.marks[e] = self.marks[e - 1];
            self.chars[e - 1] = c as u32;
            self.codes[e - 1] = kana::code(c);
            self.ext[e - 1] = 0;
            for p in e.saturating_sub(WORD)..e {
                let len = e - p;
                // 書き直す長さ以上の印だけを捨てる。失敗時も次回この字からやり直す。
                self.ext[p] &= (1 << len) - 1;
                if self.codes[e - 1] == 0 || (len > 1 && self.ext[p] & (1 << (len - 1)) == 0) {
                    continue;
                }
                let mut key = [0; WORD];
                key[..len].copy_from_slice(&self.codes[p..e]);
                if dict::lookup(s, &key[..len], |text, l, r, cost| {
                    self.push(p, e, text, l, r, cost)
                })? {
                    self.ext[p] |= 1 << len;
                }
            }
            let number = matches!(c,'0'..='9'|'０'..='９');
            let id = if number { table.number } else { table.noun };
            // 辞書の符号にない字と、かなの経路を必ず残すための高価な一字語を区別する。
            let cost = if self.codes[e - 1] == 0 {
                table.unknown
            } else {
                15000
            };
            self.push(
                e - 1,
                e,
                c.encode_utf8(&mut [0; 4]).as_bytes(),
                id,
                id,
                cost,
            )?;
            self.n = e;
        }
        Ok(self.n as i32)
    }
}

impl Lattice {
    pub fn text(&self, i: usize) -> &[u8] {
        let p = (self.nodes[i].surface & 0x7fff) as usize;
        &self.pool[p + 1..p + 1 + self.pool[p] as usize]
    }
}
