use super::*;
use core::cmp::Ordering;

pub fn compare(a: &[u8], b: &[u8]) -> Ordering {
    for (x, y) in a.iter().zip(b) {
        if x != y {
            return x.cmp(y);
        }
    }
    a.len().cmp(&b.len())
}

fn first(h: &[u8], i: usize) -> &[u8] {
    let o = le32(h, 12) + le16(h, le16(h, 10) + 2 * i);
    &h[o + 1..o + 1 + h[o] as usize]
}

// 等しい先頭がある場合も直前の塊から読む。戻りはさらに長い読みの有無。
pub fn lookup(
    mut setup: KkcSetup,
    key: &[u8],
    mut hit: impl FnMut(&[u8], u16, u16, u16) -> Result<(), i32>,
) -> Result<bool, i32> {
    let h = setup.head();
    let n = le16(h, 8);
    let (mut lo, mut hi) = (0, n);
    while lo + 1 < hi {
        let mid = (lo + hi) / 2;
        if compare(first(h, mid), key).is_lt() {
            lo = mid
        } else {
            hi = mid
        }
    }
    let mut cur = [0; WORD];
    for i in lo..n {
        if i > lo {
            let next = first(setup.head(), i);
            if !compare(next, key).is_eq() {
                return Ok(next.starts_with(key));
            }
        }
        let b = setup.block(i)?;
        let mut o = 0;
        while b[o] != 255 {
            let common = b[o] as usize;
            let rest = b[o + 1] as usize;
            o += 2;
            let len = common + rest;
            cur[common..len].copy_from_slice(&b[o..o + rest]);
            o += rest;
            let ord = compare(&cur[..len], key);
            if ord.is_gt() {
                return Ok(cur[..len].starts_with(key));
            }
            let count = b[o];
            o += 1;
            for _ in 0..count {
                let end = o + 1 + b[o] as usize;
                let left = le16(b, end) as u16;
                let cost = end + if left & 0x8000 != 0 { 2 } else { 4 };
                if ord.is_eq() {
                    let right = if cost == end + 2 {
                        left & 0x7fff
                    } else {
                        le16(b, end + 2) as u16
                    };
                    hit(&b[o + 1..end], left & 0x7fff, right, le16(b, cost) as u16)?;
                }
                o = cost + 2;
            }
        }
    }
    Ok(false)
}

#[derive(Clone, Copy)]
struct Entry {
    cost: u16,
    len: u8,
    bytes: [u8; 31],
}
impl Entry {
    fn text(&self) -> &[u8] {
        &self.bytes[..self.len as usize]
    }
}
pub struct Candidates {
    items: [Entry; CANDS],
    pub count: usize,
}
impl Candidates {
    pub fn text(&self, i: usize) -> Option<&[u8]> {
        self.items[..self.count].get(i).map(Entry::text)
    }
    fn insert(&mut self, t: &[u8], cost: u16) {
        let mut pos = self.count;
        for i in 0..self.count {
            let old = &self.items[i];
            let order = compare(t, old.text());
            if order.is_eq() {
                if cost >= old.cost {
                    return;
                }
                self.count -= 1;
                for j in i..self.count {
                    self.items[j] = self.items[j + 1]
                }
                pos = pos.min(i);
                break;
            }
            if cost < old.cost || (cost == old.cost && order.is_lt()) {
                pos = pos.min(i)
            }
        }
        if pos == CANDS {
            return;
        }
        self.count = (self.count + 1).min(CANDS);
        for j in (pos + 1..self.count).rev() {
            self.items[j] = self.items[j - 1]
        }
        let e = &mut self.items[pos];
        e.cost = cost;
        e.len = t.len() as u8;
        e.bytes[..t.len()].copy_from_slice(t);
    }
    pub fn find(&mut self, s: KkcSetup, y: &[u8]) -> Result<i32, i32> {
        self.count = 0;
        let mut key = [0; WORD];
        let mut n = 0;
        for c in kana::input(y)?.chars() {
            if n == WORD || kana::code(c) == 0 {
                return Ok(0);
            }
            key[n] = kana::code(c);
            n += 1;
        }
        if n == 0 {
            return Ok(0);
        }
        lookup(s, &key[..n], |t, l, _, raw| {
            let penalty = if compare(t, y).is_eq() { 20000 } else { 0 };
            let cost = (raw as usize + le16(s.head(), 128 + 2 * l as usize) + penalty).min(60000);
            self.insert(t, cost as u16);
            Ok(())
        })?;
        Ok(self.count as i32)
    }
}
