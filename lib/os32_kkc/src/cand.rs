use super::*;
use lattice::Lattice;

pub struct List {
    ids: [u16; CANDS - 2],
    pub count: usize,
    head: usize,
    offsets: [u16; CHARS + 1],
    base: [u8; 31 * CHARS],
    bytes: usize,
    hira: [u8; 4 * CHARS],
    kata: [u8; 4 * CHARS],
    len: usize,
}

fn reading(g: &Lattice, start: u8, end: u8, kata: bool, out: &mut [u8]) -> usize {
    let mut n = 0;
    for &v in &g.chars[start as usize..end as usize] {
        let code = if kata && (0x3041..=0x3096).contains(&v) {
            v + 0x60
        } else {
            v
        };
        // feed が検証した Unicode スカラー値。
        let c = char::from_u32(code).unwrap();
        n += c.encode_utf8(&mut out[n..]).len();
    }
    n
}

impl List {
    // 経路の一部分だけ差し替える。前後の表記は全候補で共用。
    fn parts<'a>(&'a self, g: &'a Lattice, id: usize) -> [&'a [u8]; 3] {
        let w = g.nodes[id];
        [
            &self.base[..self.offsets[w.start as usize] as usize],
            g.text(id),
            &self.base[self.offsets[w.end as usize] as usize..self.bytes],
        ]
    }

    fn insert(&mut self, g: &Lattice, id: usize, fixed: usize) {
        let parts = self.parts(g, id);
        let mut pos = self.count;
        for j in 0..self.count {
            let old = self.ids[j] as usize;
            let w = g.nodes[id];
            let prev = g.nodes[old];
            if j >= fixed && pos == self.count && w.cost < prev.cost {
                pos = j
            }
            let same = if w.start == prev.start && w.end == prev.end {
                dict::compare(parts[1], g.text(old)).is_eq()
            } else {
                parts
                    .iter()
                    .flat_map(|s| s.iter())
                    .eq(self.parts(g, old).iter().flat_map(|s| s.iter()))
            };
            if same {
                if j < fixed || w.cost >= prev.cost {
                    return;
                }
                self.count -= 1;
                for k in j..self.count {
                    self.ids[k] = self.ids[k + 1]
                }
                break;
            }
        }
        if pos == self.ids.len() {
            return;
        }
        self.count = (self.count + 1).min(self.ids.len());
        for j in (pos + 1..self.count).rev() {
            self.ids[j] = self.ids[j - 1]
        }
        self.ids[pos] = id as u16;
    }

    fn build(&mut self, g: &Lattice, path: &path::Path, seg: KkcSeg) -> i32 {
        self.offsets.fill(u16::MAX);
        self.count = 0;
        self.bytes = 0;
        for &i in &path.words[..path.count] {
            let w = g.nodes[i as usize];
            if w.start < seg.start {
                continue;
            }
            if w.start >= seg.end {
                break;
            }
            if w.start == seg.start {
                self.head = i as usize
            }
            self.offsets[w.start as usize] = self.bytes as u16;
            let t = g.text(i as usize);
            self.base[self.bytes..self.bytes + t.len()].copy_from_slice(t);
            self.bytes += t.len();
        }
        self.offsets[seg.end as usize] = self.bytes as u16;
        let head = self.head;
        let mid = g.nodes[head].end;
        // 文節全体に一致する最新行、最小経路、残る登録語、辞書の順。
        for i in g.ending(seg.end as usize) {
            let w = g.nodes[i];
            if w.start == seg.start && w.user() {
                self.insert(g, i, 0);
                break;
            }
        }
        self.insert(g, head, self.count);
        // 助詞を含む途中の登録語も、両端が経路の語境界なら選べる。
        if g.added != 0 {
            for end in (seg.start + 1..=seg.end).rev() {
                if self.offsets[end as usize] == u16::MAX {
                    continue;
                }
                for i in g.ending(end as usize) {
                    let w = g.nodes[i];
                    if w.user() && self.offsets[w.start as usize] != u16::MAX {
                        self.insert(g, i, self.count);
                    }
                }
            }
        }
        let fixed = self.count;
        for end in [seg.end, mid] {
            for i in g.ending(end as usize) {
                let w = g.nodes[i];
                if w.start == seg.start && !w.user() {
                    self.insert(g, i, fixed)
                }
            }
            if mid == seg.end {
                break;
            }
        }
        self.len = reading(g, seg.start, seg.end, false, &mut self.hira);
        reading(g, seg.start, seg.end, true, &mut self.kata);
        (self.count + 2) as i32
    }
}

#[no_mangle]
pub unsafe extern "C" fn kkc_cands(k: *mut Kkc, seg: u32) -> i32 {
    let Some(k) = k.as_mut() else { return ARG };
    if seg as usize >= k.segments {
        return ARG;
    }
    k.list
        .build(&k.lattice, &k.path, k.path.segments[seg as usize])
}

unsafe fn write(p: *mut u8, a: &[u8], b: &[u8]) {
    p.copy_from_nonoverlapping(a.as_ptr(), a.len());
    p.add(a.len()).copy_from_nonoverlapping(b.as_ptr(), b.len());
    *p.add(a.len() + b.len()) = 0;
}

#[no_mangle]
pub unsafe extern "C" fn kkc_text(k: *const Kkc, i: u32, p: *mut u8, cap: u32) -> i32 {
    let Some(k) = k.as_ref() else { return ARG };
    let l = &k.list;
    let i = i as usize;
    let [a, b, c]: [&[u8]; 3] = if l.count == 0 {
        let Some(t) = k.exact.text(i) else { return ARG };
        [t, &[], &[]]
    } else if i < l.count {
        let id = l.ids[i] as usize;
        l.parts(&k.lattice, id)
    } else if i == l.count {
        [&l.hira[..l.len], &[], &[]]
    } else if i == l.count + 1 {
        [&l.kata[..l.len], &[], &[]]
    } else {
        return ARG;
    };
    let n = a.len() + b.len() + c.len();
    if cap as usize <= n {
        return FULL;
    }
    if p.is_null() {
        return ARG;
    }
    p.copy_from_nonoverlapping(a.as_ptr(), a.len());
    write(p.add(a.len()), b, c);
    n as i32
}

#[no_mangle]
pub unsafe extern "C" fn kkc_head(
    k: *const Kkc,
    i: u32,
    y: *mut u8,
    ycap: u32,
    s: *mut u8,
    scap: u32,
) -> i32 {
    let Some(k) = k.as_ref() else { return ARG };
    let l = &k.list;
    let i = i as usize;
    if l.count == 0 || i >= l.count + 2 || y.is_null() || s.is_null() {
        return ARG;
    }
    let mut buf = [0; 4 * WORD];
    let (n, text): (_, &[u8]) = if i < l.count {
        let id = l.ids[i] as usize;
        let id = if k.lattice.nodes[id].start == k.lattice.nodes[l.head].start {
            id
        } else {
            l.head
        };
        let w = k.lattice.nodes[id];
        (
            reading(&k.lattice, w.start, w.end, false, &mut buf),
            k.lattice.text(id),
        )
    } else {
        (0, &[])
    };
    if ycap as usize <= n || scap as usize <= text.len() {
        return FULL;
    }
    write(y, &buf[..n], &[]);
    write(s, text, &[]);
    0
}
