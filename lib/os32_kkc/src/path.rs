use super::*;
use conn::Table;
use lattice::{Lattice, NODES, NONE};

#[repr(C)]
#[derive(Clone, Copy)]
pub struct KkcSeg {
    pub start: u8,
    pub end: u8,
    cands: u8,
    flags: u8,
}
const _: () = assert!(core::mem::size_of::<KkcSeg>() == 4);

pub struct Path {
    scratch: [u16; NODES],
    pub words: [u16; CHARS],
    pub count: usize,
    pub segments: [KkcSeg; 24],
}

/// 割った経路よりこれ以上高い 1 語は選ばない。よく使う 3000 語で割れる語が 102 → 8、
/// 助詞から打つ例で最初に崩れる差は約 1650 (はまだ)。
const WHOLE: i32 = 1250;

fn boundary(a: u8, b: u8, both_unknown: bool) -> bool {
    b & 1 != 0 && a & 2 == 0 && a & b & 4 == 0 && !(a & 8 != 0 && b & 16 != 0) && !both_unknown
}

impl Path {
    pub fn convert(&mut self, g: &mut Lattice, t: Table, cut: &[u8]) -> Result<usize, i32> {
        self.count = 0;
        if g.n == 0 {
            return Ok(0);
        }
        for e in 1..=g.n.min(WORD) {
            for i in g.ending(e) {
                let nd = &mut g.nodes[i];
                if nd.start != 0 {
                    break;
                }
                nd.total = t.cost(0, nd.left) + nd.cost as i32;
                nd.prev = NONE;
            }
        }
        let mut last = NONE;
        let mut required = 0;
        for p in 1..=g.n {
            // 前半に右 ID ごとの最安語、後半に左 ID ごとの計算済みの語を置く。
            // 終わる語と始まる語は重ならないので、合わせて NODES 以内。
            let mut nr = 0;
            for i in g.ending(p) {
                let w = &g.nodes[i];
                if (w.start as usize) < required || w.cost == user::LIST_ONLY {
                    continue;
                }
                let mut k = 0;
                while k < nr && g.nodes[self.scratch[k] as usize].right != g.nodes[i].right {
                    k += 1
                }
                if k == nr || g.nodes[i].total < g.nodes[self.scratch[k] as usize].total {
                    self.scratch[k] = i as u16;
                    if k == nr {
                        nr += 1
                    }
                }
            }
            let best = |g: &Lattice, ids: &[u16], left: u16| {
                let mut min = (i32::MAX, NONE);
                for &j in ids {
                    let prev = g.nodes[j as usize];
                    // 連接は非負。同点は先着なので改善しない語は表を引かない。
                    if prev.total >= min.0 {
                        continue;
                    }
                    let v = prev.total + t.cost(prev.right, left);
                    if v < min.0 {
                        min = (v, j)
                    }
                }
                min
            };
            if cut[p] == 1 {
                required = p
            }
            if p == g.n {
                last = best(g, &self.scratch[..nr], 0).1;
                break;
            }
            let mut used = nr;
            for e in p + 1..=g.n.min(p + WORD) {
                for i in g.ending(e) {
                    let nd = g.nodes[i];
                    if nd.start as usize > p {
                        break;
                    }
                    if nd.start as usize != p {
                        continue;
                    }
                    let mut cached = None;
                    for &j in &self.scratch[nr..used] {
                        let other = g.nodes[j as usize];
                        if other.left == nd.left {
                            cached = Some((other.total - other.cost as i32, other.prev));
                            break;
                        }
                    }
                    let (base, prev) = cached.unwrap_or_else(|| {
                        self.scratch[used] = i as u16;
                        used += 1;
                        best(g, &self.scratch[..nr], nd.left)
                    });
                    g.nodes[i].prev = prev;
                    g.nodes[i].total = base + nd.cost as i32;
                }
            }
        }
        while last != NONE {
            self.words[self.count] = last;
            self.count += 1;
            last = g.nodes[last as usize].prev;
        }
        self.words[..self.count].reverse();
        let mut ns = 0;
        let mut natural = 0;
        let mut prev = 0;
        for &i in &self.words[..self.count] {
            let nd = g.nodes[i as usize];
            let p = nd.start as usize;
            let splits = p != 0
                && boundary(
                    prev,
                    t.flags(nd.left),
                    g.codes[p - 1] == 0 && g.codes[p] == 0,
                );
            natural += splits as usize;
            if p == 0 || cut[p] == 1 || (cut[p] == 0 && splits) {
                if ns == self.segments.len() {
                    return Err(FULL);
                }
                self.segments[ns] = KkcSeg {
                    start: nd.start,
                    end: nd.end,
                    cands: 0,
                    flags: 0,
                };
                ns += 1;
            } else {
                self.segments[ns - 1].end = nd.end
            }
            prev = t.flags(nd.right);
        }
        // 全体が辞書の 1 語なら文節に割らない (はし→は|し、でかい→で|書い を防ぐ)。
        // 文の途中から打った「と|なる」「は|まだ」を隣る・浜田にしない上限を置く。
        if natural > 0 && !cut[1..g.n].contains(&1) {
            let tail = g.nodes[self.words[self.count - 1] as usize];
            let mut min = (tail.total + t.cost(tail.right, 0) + WHOLE, NONE);
            for i in g.ending(g.n) {
                let nd = g.nodes[i];
                if nd.start != 0 {
                    break;
                }
                if nd.cost != user::LIST_ONLY && t.flags(nd.left) & 1 != 0 {
                    let v = nd.total + t.cost(nd.right, 0);
                    if v < min.0 {
                        min = (v, i as u16)
                    }
                }
            }
            if min.1 != NONE {
                self.words[0] = min.1;
                self.count = 1;
                self.segments[0].end = g.n as u8;
                ns = 1;
            }
        }
        Ok(ns)
    }
}
