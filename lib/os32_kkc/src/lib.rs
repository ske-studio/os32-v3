// 試作 (大きさを測るための物。製品のコードではない)。確保しない・浮動小数点なし・ファイルの値は全部 LE で読む。
#![no_std]
use core::slice;

#[panic_handler]
fn panic(_: &core::panic::PanicInfo<'_>) -> ! {
    extern "C" { fn kkc_panic() -> !; }
    unsafe { kkc_panic() }
}

pub const KKC_ABI: u32 = 1;
const MAX_CHARS: usize = 42;
const MAX_WORD: usize = 12;
const MAX_NODES: usize = 2048;
const POOL: usize = 24 * 1024;
const BLOCK: usize = 1024;
const UNK_COST: i32 = 15000;
const INF: i32 = 0x3fff_ffff;
const NONE: u16 = 0xffff;
const MAX_SEG: usize = 24;
const MAX_CAND: usize = 32;
pub const KKC_OK: i32 = 0;
pub const KKC_MORE: i32 = 1;
pub const KKC_E_FORMAT: i32 = -1;
pub const KKC_E_ARG: i32 = -2;

type BlockFn = unsafe extern "C" fn(io: *mut u8, index: u32) -> *const u8;

#[repr(C)]
#[derive(Clone, Copy)]
struct Node { total: i32, prev: u16, lid: u16, rid: u16, cost: u16, surf: u16, start: u8, end: u8 }

#[repr(C)]
#[derive(Clone, Copy)]
pub struct KkcSeg { pub start: u8, pub end: u8, pub head_end: u8, pub nodes: u8, pub first: u16, pub cand: u16 }

#[repr(C)]
pub struct KkcSetup {
    pub head: *const u8, pub head_bytes: u32,
    pub conn: *const u8, pub conn_bytes: u32,
    pub block: BlockFn, pub io: *mut u8,
}

#[repr(C)]
pub struct Kkc {
    abi: u32,
    head: *const u8, head_len: u32, conn: *const u8, conn_len: u32,
    block: BlockFn, io: *mut u8,
    nblocks: u32, idx: u32, heap: u32,
    nid: u32, kl: u32, rmap: u32, lmap: u32, cells: u32, idflag: u32, unk: u16, scale: u16,
    n: u8, res_p: u8, nseg: u8, ncand: u8,
    nnodes: u16, pool_used: u16,
    codes: [u8; MAX_CHARS], ext: [u16; MAX_CHARS],
    group: [u16; MAX_CHARS + 2], pmark: [u16; MAX_CHARS + 2],
    path: [u16; MAX_CHARS], segs: [KkcSeg; MAX_SEG], cand: [(i32, u16); MAX_CAND],
    nodes: [Node; MAX_NODES], pool: [u8; POOL],
}

fn le16(b: &[u8], o: usize) -> u32 { u16::from_le_bytes([b[o], b[o + 1]]) as u32 }
fn le32(b: &[u8], o: usize) -> u32 { u32::from_le_bytes([b[o], b[o + 1], b[o + 2], b[o + 3]]) }

// かな 1 字 (UTF-8 3 byte) → 1 byte の符号。表に無い字は 0。
fn kana_code(b: &[u8]) -> u8 {
    if b.len() < 3 || b[0] != 0xe3 { return 0; }
    let cp = (((b[0] & 0x0f) as u32) << 12) | (((b[1] & 0x3f) as u32) << 6) | (b[2] & 0x3f) as u32;
    match cp { 0x3041..=0x3096 => (cp - 0x3040) as u8, 0x30fc => 0x57, _ => 0 }
}
fn code_utf8(c: u8, out: &mut [u8]) -> usize {
    let cp: u32 = if c == 0x57 { 0x30fc } else { 0x3040 + c as u32 };
    out[0] = 0xe0 | (cp >> 12) as u8; out[1] = 0x80 | ((cp >> 6) & 0x3f) as u8; out[2] = 0x80 | (cp & 0x3f) as u8;
    3
}

impl Kkc {
    fn headb(&self) -> &[u8] { unsafe { slice::from_raw_parts(self.head, self.head_len as usize) } }
    fn connb(&self) -> &[u8] { unsafe { slice::from_raw_parts(self.conn, self.conn_len as usize) } }

    fn conn_cost(&self, r: u16, l: u16) -> i32 {
        let c = self.connb();
        let a = le16(c, self.rmap as usize + 2 * r as usize);
        let b = le16(c, self.lmap as usize + 2 * l as usize);
        c[(self.cells + a * self.kl + b) as usize] as i32 * self.scale as i32
    }
    fn idflag(&self, id: u16) -> u8 { self.connb()[self.idflag as usize + id as usize] }

    fn first_key(&self, b: u32) -> &[u8] {
        let h = self.headb();
        let o = (self.heap + le16(h, (self.idx + 2 * b) as usize) * 1) as usize;
        let o = if self.nblocks > 0x8000 { o } else { o };
        let n = h[o] as usize;
        &h[o + 1..o + 1 + n]
    }

    fn push(&mut self, start: usize, end: usize, lid: u16, rid: u16, cost: u16, surf: &[u8]) {
        let i = self.nnodes as usize; let p = self.pool_used as usize;
        if i >= MAX_NODES - MAX_CHARS || p + surf.len() + 1 > POOL - 4 * MAX_CHARS { return; }
        self.pool[p] = surf.len() as u8;
        self.pool[p + 1..p + 1 + surf.len()].copy_from_slice(surf);
        self.nodes[i] = Node { total: INF, prev: NONE, lid, rid, cost, surf: p as u16, start: start as u8, end: end as u8 };
        self.nnodes += 1; self.pool_used += surf.len() as u16 + 1;
    }

    // 読み codes[p..e] と同じ読みの語を足す。Ok(もっと長い読みが有るか) / Err = 塊が今は出せない。
    fn lookup(&mut self, p: usize, e: usize) -> Result<bool, ()> {
        let mut key = [0u8; MAX_WORD]; let kl = e - p;
        key[..kl].copy_from_slice(&self.codes[p..e]);
        let key = &key[..kl];
        let (mut lo, mut hi) = (0u32, self.nblocks - 1);
        while lo < hi {
            let mid = (lo + hi + 1) / 2;
            if self.first_key(mid) < key { lo = mid } else { hi = mid - 1 }
        }
        let mut cur = [0u8; 64];
        let mut b = lo;
        while b < self.nblocks {
            let ptr = unsafe { (self.block)(self.io, b) };
            if ptr.is_null() { return Err(()); }
            let blk = unsafe { slice::from_raw_parts(ptr, BLOCK) };
            let mut o = 0usize;
            while o < BLOCK && blk[o] != 0xff {
                let (common, rest) = (blk[o] as usize, blk[o + 1] as usize);
                cur[common..common + rest].copy_from_slice(&blk[o + 2..o + 2 + rest]);
                let clen = common + rest; o += 2 + rest;
                let cnt = blk[o] as usize; o += 1;
                let c = &cur[..clen];
                let hit = c == key;
                if !hit && c.len() > kl && &c[..kl] == key { return Ok(true); }
                if !hit && c > key { return Ok(false); }
                for _ in 0..cnt {
                    let sl = blk[o] as usize;
                    if hit {
                        let (lid, rid, cost) = (le16(blk, o + 1 + sl) as u16, le16(blk, o + 3 + sl) as u16, le16(blk, o + 5 + sl) as u16);
                        let mut tmp = [0u8; 64];
                        tmp[..sl].copy_from_slice(&blk[o + 1..o + 1 + sl]);
                        self.push(p, e, lid, rid, cost, &tmp[..sl]);
                    }
                    o += 7 + sl;
                }
            }
            b += 1;
        }
        Ok(false)
    }

    fn feed(&mut self, kana: &[u8]) -> i32 {
        let mut codes = [0u8; MAX_CHARS]; let mut n = 0usize; let mut i = 0usize;
        while i + 3 <= kana.len() && n < MAX_CHARS { codes[n] = kana_code(&kana[i..]); n += 1; i += 3; }
        if i != kana.len() { return KKC_E_ARG; }
        let mut m = 0usize;
        while m < n && m < self.n as usize && codes[m] == self.codes[m] { m += 1; }
        if m < self.n as usize {
            self.nnodes = self.group[m + 1]; self.pool_used = self.pmark[m + 1]; self.n = m as u8; self.res_p = 0xff;
            for p in 0..m { self.ext[p] &= (1u16 << (m - p)) - 1; }
        }
        self.codes = codes;
        while (self.n as usize) < n {
            let e = self.n as usize + 1;
            let first = if e > MAX_WORD { e - MAX_WORD } else { 0 };
            let mut p = if self.res_p == 0xff { first } else { self.res_p as usize };
            if self.res_p == 0xff { self.group[e] = self.nnodes; self.pmark[e] = self.pool_used; self.ext[e - 1] = 0; }
            while p < e {
                let l = e - p;
                if self.codes[e - 1] != 0 && (l == 1 || self.ext[p] & (1 << (l - 1)) != 0) {
                    let (sn, sp) = (self.nnodes, self.pool_used);
                    match self.lookup(p, e) {
                        Ok(true) => self.ext[p] |= 1 << l,
                        Ok(false) => {}
                        Err(()) => { self.nnodes = sn; self.pool_used = sp; self.res_p = p as u8; return KKC_MORE; }
                    }
                }
                p += 1;
            }
            let mut u = [0u8; 3];
            let ul = if self.codes[e - 1] != 0 { code_utf8(self.codes[e - 1], &mut u) } else { u.copy_from_slice(&kana[3 * (e - 1)..3 * e]); 3 };
            let i = self.nnodes as usize; let pp = self.pool_used as usize;
            self.pool[pp] = ul as u8; self.pool[pp + 1..pp + 1 + ul].copy_from_slice(&u[..ul]);
            self.nodes[i] = Node { total: INF, prev: NONE, lid: self.unk, rid: self.unk, cost: UNK_COST as u16, surf: pp as u16, start: (e - 1) as u8, end: e as u8 };
            self.nnodes += 1; self.pool_used += ul as u16 + 1;
            self.n = e as u8; self.res_p = 0xff;
            self.group[e + 1] = self.nnodes; self.pmark[e + 1] = self.pool_used;
        }
        KKC_OK
    }

    // cut[p]: 0 = 自由、1 = ここで必ず切る、2 = ここでは文節を切らない。
    fn convert(&mut self, cut: &[u8]) -> i32 {
        let n = self.n as usize;
        if n == 0 { self.nseg = 0; return 0; }
        for e in 1..=n {
            for i in self.group[e] as usize..self.group[e + 1] as usize {
                let nd = self.nodes[i]; let s = nd.start as usize;
                let mut best = INF; let mut prev = NONE;
                let crossing = (s + 1..e).any(|q| cut[q] == 1);
                if !crossing {
                    if s == 0 { best = self.conn_cost(0, nd.lid); }
                    else {
                        for j in self.group[s] as usize..self.group[s + 1] as usize {
                            let pn = self.nodes[j];
                            if pn.total >= INF { continue; }
                            let t = pn.total + self.conn_cost(pn.rid, nd.lid);
                            if t < best { best = t; prev = j as u16; }
                        }
                    }
                }
                self.nodes[i].total = if best >= INF { INF } else { best + nd.cost as i32 };
                self.nodes[i].prev = prev;
            }
        }
        let mut best = INF; let mut at = NONE;
        for i in self.group[n] as usize..self.group[n + 1] as usize {
            let nd = self.nodes[i];
            if nd.total >= INF { continue; }
            let t = nd.total + self.conn_cost(nd.rid, 0);
            if t < best { best = t; at = i as u16; }
        }
        let mut np = 0usize;
        while at != NONE && np < MAX_CHARS { self.path[np] = at; np += 1; at = self.nodes[at as usize].prev; }
        self.path[..np].reverse();
        let mut ns = 0usize;
        for k in 0..np {
            let nd = self.nodes[self.path[k] as usize];
            let s = nd.start as usize;
            let newseg = k == 0 || cut[s] == 1 || (cut[s] != 2 && {
                let pv = self.nodes[self.path[k - 1] as usize];
                self.idflag(nd.lid) & 1 != 0 && self.idflag(pv.rid) & 2 == 0
            });
            if newseg && ns < MAX_SEG {
                self.segs[ns] = KkcSeg { start: nd.start, end: nd.end, head_end: nd.end, nodes: 1, first: k as u16, cand: 0 };
                ns += 1;
            } else { self.segs[ns - 1].end = nd.end; self.segs[ns - 1].nodes += 1; }
        }
        self.nseg = ns as u8;
        ns as i32
    }

    fn surf(&self, node: u16) -> &[u8] {
        let o = self.nodes[node as usize].surf as usize;
        &self.pool[o + 1..o + 1 + self.pool[o] as usize]
    }

    // 文節 seg の候補: 先頭の語を同じ範囲の別の語に替えた物を、コストの小さい順に。
    fn cands(&mut self, seg: usize) -> i32 {
        let sg = self.segs[seg]; let head = self.path[sg.first as usize]; let h = self.nodes[head as usize];
        let (s, e) = (h.start as usize, h.end as usize);
        let prev_rid = if sg.first == 0 { 0 } else { self.nodes[self.path[sg.first as usize - 1] as usize].rid };
        let next_lid = if (sg.first as usize + 1) < MAX_CHARS && self.nodes[head as usize].end < self.n { self.nodes[self.path[sg.first as usize + 1] as usize].lid } else { 0 };
        let mut nc = 0usize;
        for i in self.group[e] as usize..self.group[e + 1] as usize {
            let nd = self.nodes[i];
            if nd.start as usize != s { continue; }
            let c = self.conn_cost(prev_rid, nd.lid) + nd.cost as i32 + self.conn_cost(nd.rid, next_lid) - if i as u16 == head { INF } else { 0 };
            let mut k = nc.min(MAX_CAND - 1);
            if nc == MAX_CAND && self.cand[k].0 <= c { continue; }
            while k > 0 && self.cand[k - 1].0 > c { self.cand[k] = self.cand[k - 1]; k -= 1; }
            self.cand[k] = (c, i as u16);
            if nc < MAX_CAND { nc += 1; }
        }
        self.ncand = nc as u8;
        nc as i32
    }

    fn text(&self, seg: usize, cand: usize, out: &mut [u8]) -> i32 {
        let sg = self.segs[seg]; let mut o = 0usize;
        for k in 0..sg.nodes as usize {
            let node = if k == 0 && cand > 0 { self.cand[cand].1 } else { self.path[sg.first as usize + k] };
            let t = self.surf(node);
            if o + t.len() >= out.len() { break; }
            out[o..o + t.len()].copy_from_slice(t); o += t.len();
        }
        out[o] = 0;
        o as i32
    }
}

#[no_mangle]
pub unsafe extern "C" fn kkc_open(k: *mut Kkc, bytes: u32, s: *const KkcSetup) -> i32 {
    if (bytes as usize) < core::mem::size_of::<Kkc>() { return KKC_E_ARG; }
    core::ptr::write_bytes(k as *mut u8, 0, core::mem::size_of::<Kkc>());
    let k = &mut *k; let s = &*s;
    let h = slice::from_raw_parts(s.head, s.head_bytes as usize);
    let c = slice::from_raw_parts(s.conn, s.conn_bytes as usize);
    if h.len() < 64 || &h[0..4] != b"KKD1" || c.len() < 64 || &c[0..4] != b"KKC1" { return KKC_E_FORMAT; }
    k.abi = KKC_ABI; k.head = s.head; k.head_len = s.head_bytes; k.conn = s.conn; k.conn_len = s.conn_bytes;
    k.block = s.block; k.io = s.io;
    k.nblocks = le32(h, 8); k.idx = le32(h, 12); k.heap = le32(h, 16);
    k.nid = le32(c, 8); let kr = le32(c, 12); k.kl = le32(c, 16); k.scale = le16(c, 20) as u16; k.unk = le16(c, 22) as u16;
    k.rmap = 64; k.lmap = k.rmap + 2 * k.nid; k.idflag = k.lmap + 2 * k.nid; k.cells = k.idflag + k.nid;
    if k.nblocks == 0 || (k.cells + kr * k.kl) as usize > c.len() || (k.heap as usize) > h.len() { return KKC_E_FORMAT; }
    k.res_p = 0xff;
    KKC_OK
}
#[no_mangle]
pub unsafe extern "C" fn kkc_feed(k: *mut Kkc, kana: *const u8, bytes: u32) -> i32 {
    (*k).feed(slice::from_raw_parts(kana, bytes as usize))
}
#[no_mangle]
pub unsafe extern "C" fn kkc_convert(k: *mut Kkc, cut: *const u8, out: *mut KkcSeg, max: u32) -> i32 {
    let k = &mut *k;
    let n = k.convert(slice::from_raw_parts(cut, MAX_CHARS + 1));
    let m = (n as usize).min(max as usize);
    slice::from_raw_parts_mut(out, m).copy_from_slice(&k.segs[..m]);
    n
}
#[no_mangle]
pub unsafe extern "C" fn kkc_cands(k: *mut Kkc, seg: u32) -> i32 {
    let k = &mut *k;
    if seg >= k.nseg as u32 { return KKC_E_ARG; }
    k.cands(seg as usize)
}
#[no_mangle]
pub unsafe extern "C" fn kkc_text(k: *const Kkc, seg: u32, cand: u32, out: *mut u8, cap: u32) -> i32 {
    let k = &*k;
    if seg >= k.nseg as u32 || cand >= MAX_CAND as u32 || cap == 0 { return KKC_E_ARG; }
    k.text(seg as usize, cand as usize, slice::from_raw_parts_mut(out, cap as usize))
}
#[no_mangle]
pub extern "C" fn kkc_work_bytes() -> u32 { core::mem::size_of::<Kkc>() as u32 }
