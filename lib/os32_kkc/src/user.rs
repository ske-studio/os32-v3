use super::*;
use lattice::Lattice;

// 表記の位置は 24 KiB 未満。上位ビットで登録語を区別する。
const USER: u16 = 0x8000;
pub const LIST_ONLY: u16 = u16::MAX;
impl lattice::Node {
    pub fn user(self) -> bool {
        self.surface & USER != 0
    }
}

impl Lattice {
    pub fn clear_users(&mut self) {
        if self.added == 0 {
            return;
        }
        let mut next = 0;
        let mut old = 0;
        for e in 1..=self.n {
            let end = self.marks[e].nodes as usize;
            for i in old..end {
                if !self.nodes[i].user() {
                    self.nodes[next] = self.nodes[i];
                    next += 1;
                }
            }
            old = end;
            self.marks[e].nodes = next as u16;
        }
        self.marks[self.n].bytes -= self.added as u16;
        self.added = 0;
    }

    fn add(&mut self, t: conn::Table, y: &str, text: &[u8]) -> Result<i32, i32> {
        let len = y.chars().count();
        if len > WORD {
            return Err(ARG);
        }
        let mut count = 0;
        for e in len..=self.n {
            let p = e - len;
            if !y
                .chars()
                .map(|c| c as u32)
                .eq(self.chars[p..e].iter().copied())
            {
                continue;
            }
            let mut best = u16::MAX;
            let mut independent = true;
            let mut latest = true;
            let mut ids = (t.noun, t.noun);
            let mut same = u16::MAX;
            let mut at = self.ending(e).start;
            // 辞書の後の一字補完は品詞・ID の根拠にしない。
            let fallback = self.ending(e).rev().find(|&i| !self.nodes[i].user());
            for i in self.ending(e) {
                let w = self.nodes[i];
                if w.start as usize > p {
                    break;
                }
                at = i + 1;
                if w.start as usize != p || Some(i) == fallback {
                    continue;
                }
                if w.user() {
                    latest = false;
                    continue;
                }
                if w.cost < best {
                    best = w.cost;
                    independent = t.flags(w.left) & 1 != 0;
                }
                if w.cost < same && dict::compare(text, self.text(i)).is_eq() {
                    same = w.cost;
                    ids = (w.left, w.right);
                }
            }
            let cost = if independent && latest { 0 } else { LIST_ONLY };
            // 表記は末尾に追記し、節だけを終点・始点順に挿入する。
            let last = self.marks[self.n].nodes as usize;
            self.push(p, self.n, text, ids.0, ids.1, cost)?;
            let mut w = self.nodes[last];
            w.surface |= USER;
            w.end = e as u8;
            for i in (at..last).rev() {
                self.nodes[i + 1] = self.nodes[i]
            }
            self.nodes[at] = w;
            for i in e..self.n {
                self.marks[i].nodes += 1
            }
            self.added += text.len() + 1;
            count += 1;
        }
        Ok(count)
    }
}

#[no_mangle]
pub unsafe extern "C" fn kkc_add_word(
    k: *mut Kkc,
    y: *const u8,
    yb: u32,
    s: *const u8,
    sb: u32,
) -> i32 {
    let Some(k) = k.as_mut() else { return ARG };
    if y.is_null() || s.is_null() || yb == 0 || yb > 36 || sb == 0 || sb > 31 {
        return ARG;
    }
    k.invalidate();
    let text = slice::from_raw_parts(s, sb as usize);
    kana::input(text)
        .and_then(|_| kana::input(slice::from_raw_parts(y, yb as usize)))
        .and_then(|y| k.lattice.add(k.setup.table()?, y, text))
        .unwrap_or_else(|e| e)
}
