//! P0a: input-to-present acceptance script, excluded from product images.
use core::fmt::{self, Write};
use os32api::gui::types::Stats as GfxStats;
use crate::{gserial, ring, wm::{self, GuiState}};

const NAMES: [&str; 6] = ["move", "scroll", "menu", "desktop", "char", "list"];
const MAX: usize = 300;
const WARM: u8 = 10;
const TIMEOUT_TICKS: u32 = 1000;
const FAILED: u32 = u32::MAX;

pub struct Run {
    op: u8, warm: u8, left: u16, i: u16, t0: u64, deadline: u32,
    base: GfxStats, id: [u8; 8], lan: bool, pub active: bool,
    waiting: bool, phase: u8, last_commit: u32, valid: bool,
    origin: (i32, i32), window: u32, owner: i32,
    #[cfg(feature = "s1_measure")]
    pub clock: Clock,
    samples: [u32; MAX], count: usize,
}
impl Run {
    pub const NEW: Self = Self {
        #[cfg(feature = "s1_measure")]
        clock: Clock { initial: Initial::Unread, mode: 0, cycle: 0, fd: -1, next: None },
        op: 0, warm: 0, left: 0, i: 0, t0: 0, deadline: 0,
        base: GfxStats::ZERO, id: [0; 8], lan: false, active: false,
        waiting: false, phase: 0, last_commit: 0, valid: true,
        origin: (0, 0), window: 0, owner: 0, samples: [0; MAX], count: 0,
    };
}

#[cfg(feature = "s1_measure")]
pub struct Clock { pub initial: Initial, pub mode: i32, pub cycle: u32, fd: i32, next: Option<(u32, u32)> }

#[cfg(feature = "s1_measure")]
fn s1_call(op: u32, mut value: u32) -> i32 {
    unsafe { (os32api::api().kdebug_call)(op, (&raw mut value).cast(), 4) }
}

#[cfg(feature = "s1_measure")]
impl Clock {
    fn advance(&mut self) -> bool {
        let mut buf = [0u8; 8];
        let n = unsafe { (os32api::api().sys_read)(self.fd, buf.as_mut_ptr(), 8) };
        self.next = (n == 8).then(|| (u32::from_le_bytes(buf[..4].try_into().unwrap()),
                                      u32::from_le_bytes(buf[4..].try_into().unwrap())));
        n == 0 || n == 8
    }
    pub fn begin_cycle(&mut self) {
        self.cycle += 1;
        s1_call(0x47585332, self.cycle);
    }
    pub fn tick(&mut self) -> Option<u32> {
        let (cycle, epoch) = self.next?;
        if cycle != self.cycle { return None; }
        if !self.advance() { self.mode = -1; }
        Some(epoch)
    }
}

pub fn parse(arg: &[u8]) -> Option<(u8, u16)> {
    #[cfg(feature = "s1_measure")]
    let (arg, after) = arg.strip_prefix(b"after ").map_or((arg, false), |rest| (rest, true));
    #[cfg(feature = "s1_measure")]
    let (method, arg) = {
        const METHODS: [&[u8]; 7] = [b"union ", b"group ", b"word ", b"byte ",
                                     b"prev-group ", b"prev-word ", b"prev-byte "];
        METHODS.iter().enumerate().find_map(|(i, &prefix)|
            arg.strip_prefix(prefix).map(|rest| (i as u8 + 1, rest))).unwrap_or((0, arg))
    };
    let mut words = arg.split(|b| *b == b' ');
    let name = words.next()?;
    let op = NAMES.iter().position(|s| s.as_bytes() == name)? as u8;
    let n = match words.next() {
        None => 50,
        Some(s) => {
            if s.is_empty() { return None; }
            let mut n = 0u16;
            for b in s {
                if !b.is_ascii_digit() { return None; }
                n = n.checked_mul(10)?.checked_add(u16::from(b-b'0'))?;
            }
            n
        }
    };
    if words.next().is_some() || n == 0 || usize::from(n) > MAX { return None; }
    #[cfg(feature = "s1_measure")]
    let op = op | (method << 3) | if after { 0x80 } else { 0 };
    Some((op, n))
}
// Bracket a measured P0a input. All geometry comes from the kernel.
fn trace_boundary(index: u16, begin: bool) {
    let mut marker = u32::from(index) | if begin { 1 << 31 } else { 0 };
    unsafe { (os32api::api().kdebug_call)(0x47585442, (&raw mut marker).cast(), 4); }
}
fn now() -> Option<u64> {
    let (mut lo, mut hi) = (0, 0);
    if unsafe { (os32api::api().sys_time_now)(&mut lo, &mut hi) } != 0 { return None; }
    Some((u64::from(hi) << 32) | u64::from(lo))
}
#[cfg(feature = "s1_measure")]
pub mod phases {
    pub const WM: usize = 0;
    pub const CLIENT: usize = 1;
    pub const HALT: usize = 2;
    pub const PRESENT: usize = 3;
    struct Phases { last: u64, active: usize, totals: [u64; 4] }
    static mut SAMPLE: Option<Phases> = None;
    pub fn begin(t: Option<u64>) {
        unsafe { SAMPLE = t.map(|last| Phases { last, active: WM, totals: [0; 4] }); }
    }
    fn switch(t: Option<u64>, phase: usize) -> Option<usize> {
        let s = unsafe { &mut *(&raw mut SAMPLE) };
        let previous = s.as_mut()?;
        let Some(elapsed) = t.and_then(|v| v.checked_sub(previous.last)) else {
            *s = None;
            return None;
        };
        previous.totals[previous.active] += elapsed;
        previous.last += elapsed;
        Some(core::mem::replace(&mut previous.active, phase))
    }
    pub fn enter(phase: usize) -> usize { switch(super::now(), phase).unwrap_or(WM) }
    pub fn end(t: Option<u64>) -> Option<[u64; 4]> {
        switch(t, WM)?;
        unsafe { (&mut *(&raw mut SAMPLE)).take().map(|s| s.totals) }
    }
}

fn stats() -> Option<GfxStats> {
    let mut s = GfxStats::ZERO;
    let rc = unsafe { (os32api::api().gfx_stats)((&raw mut s).cast()) };
    (rc == 0).then_some(s)
}
struct Line { bytes: [u8; 200], len: usize }
impl Write for Line {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        if self.len + s.len() >= self.bytes.len() { return Err(fmt::Error); }
        self.bytes[self.len..self.len+s.len()].copy_from_slice(s.as_bytes());
        self.len += s.len(); Ok(())
    }
}
fn emit(lan: bool, id: &[u8], args: fmt::Arguments<'_>) {
    if lan { gserial::reply_to(lan, id, args); return; }
    let mut line = Line { bytes: [0; 200], len: 0 };
    if write!(line, "{}\r\n", args).is_ok() {
        unsafe { (os32api::api().serial_puts)(line.bytes.as_ptr()); }
    }
}
#[cfg(feature = "s1_measure")]
pub fn clock_record(epoch: u32) {
    s1_call(0x47585333, epoch);
}
fn title(st: &GuiState) -> Option<&[u8]> {
    let w = &st.windows[st.front_index()?];
    Some(&w.title[..w.title.iter().position(|b| *b == 0).unwrap_or(w.title.len())])
}
pub fn start(st: &mut GuiState, id: &[u8], op: u8, n: u16) -> Result<(), (&'static str, u8)> {
    #[cfg(feature = "s1_measure")]
    let (op, method, after) = (op & 7, (op >> 3) & 7, op & 0x80 != 0);
    if st.ops.active || wm::gf_accept::busy() { return Err(("busy", 4)); }
    if usize::from(op) >= NAMES.len() || n == 0 || usize::from(n) > MAX || id.len() != 8 {
        return Err(("pre", 3));
    }
    if (op == 0 && st.front_index().is_none()) || crate::fullscreen::active()
        || crate::modal::is_open() || (op == 2 && crate::startmenu::is_open())
        || gserial::queued(st) || st.pending_raw_n != 0 { return Err(("pre", 3)); }
    if stats().is_none() { return Err(("stats unavailable (diagnostic image required)", 3)); }
    if op == 1 || op == 4 || op == 5 {
        let t = title(st);
        let known = matches!(t, Some(b"Edit") | Some(b"File Manager"));
        if !known {
            emit(gserial::response_lan(), id, format_args!("GOP1 {} SKIP title", NAMES[op as usize]));
            gserial::reply(id, format_args!("end 0")); return Ok(());
        }
        if t != Some(if op == 5 { b"File Manager" } else { b"Edit" }) { return Err(("pre", 3)); }
    }
    #[cfg(feature = "s1_measure")]
    let initial = st.ops.clock.initial;
    st.ops = Run::NEW;
    st.ops.lan = gserial::response_lan();
    st.ops.op = op; st.ops.left = n; st.ops.id.copy_from_slice(id); st.ops.active = true;
    #[cfg(feature = "s1_measure")]
    {
        let c = &mut st.ops.clock;
        c.initial = initial;
        c.mode = s1_call(0x47585331, 1 + u32::from(method));
        if after && c.mode == 1 { c.mode = 2; }
        if c.mode >= 2 {
            c.fd = unsafe { (os32api::api().sys_open)(b"/s1clock.bin\0".as_ptr(), 0) };
            if !initial.matches_replay(c.fd) || !c.advance() { c.mode = -1; }
        }
        if c.mode == 1 && !matches!(initial, Initial::Record) { c.mode = -1; }
        if c.mode < 1 {
            if c.fd >= 0 { unsafe { (os32api::api().sys_close)(c.fd); } }
            s1_call(0x47585331, 0);
            st.ops.active = false;
            return Err(("pre", 3));
        }
        emit(st.ops.lan, id, format_args!("S1 {}", if c.fd >= 0 { "replay" } else { "record" }));
    }
    #[cfg(feature = "s1_measure")]
    {
        emit(st.ops.lan, id, format_args!("S1 initial-clock {}", crate::taskbar::s1_display()));
        st.ops.clock.begin_cycle();
    }
    if let Some(i) = st.front_index() {
        let w = &st.windows[i];
        st.ops.origin = (w.x, w.y); st.ops.window = w.id(i); st.ops.owner = w.owner;
    }
    emit(st.ops.lan, id, format_args!("GOP1 {} timeout_ticks {}", NAMES[op as usize], TIMEOUT_TICKS));
    wm::gf_accept::pause(true);
    Ok(())
}
fn scroll_down(run: &Run) -> bool {
    (u16::from(run.warm) + run.i) % 16 < 8
}
fn inject(st: &mut GuiState) -> bool {
    match st.ops.op {
        0 => {
            let x = st.ops.origin.0 + if st.ops.phase == 0 { 64 } else { 0 };
            wm::move_window(st, st.ops.owner, st.ops.window, x, st.ops.origin.1) == 0
        }
        3 => { wm::composite_full(st); true }
        op => {
            let key: &[u8] = match op {
                1 => if scroll_down(&st.ops) { b"37" } else { b"36" },
                2 => b"00+c", // CTRL+ESC: kbdnav::StartMenu
                4 => if (u16::from(st.ops.warm) + st.ops.i) & 1 == 0 { b"1d" } else { b"0e" },
                _ => b"3d", // KEY_DOWN
            };
            gserial::enqueue(st, key, false).is_ok()
        }
    }
}
fn drained(st: &GuiState, committed: bool) -> bool {
    st.windows.iter().all(|w| !w.used ||
        (w.dirty.len == 0 && w.issued.len == 0 && !w.configure_pending))
        && !gserial::queued(st) && st.pending_raw_n == 0
        && st.slots.iter().enumerate().all(|(i, s)| !s.used || ring::pending(st, i) == 0)
        && committed
}
fn end(st: &mut GuiState, stats_available: bool) {
    let r = &mut st.ops;
    #[cfg(feature = "s1_measure")]
    {
        if r.clock.fd >= 0 { unsafe { (os32api::api().sys_close)(r.clock.fd); } }
        if r.clock.mode < 0 || r.clock.next.is_some() {
            emit(r.lan, &r.id, format_args!("S1 clock-error"));
        }
        s1_call(0x47585331, 0);
    }
    r.active = false;
    r.waiting = false;
    if !stats_available {
        emit(r.lan, &r.id, format_args!("GOP1 {} stats unavailable", NAMES[r.op as usize]));
        gserial::reply_to(r.lan, &r.id, format_args!("end 3"));
        wm::gf_accept::pause(false);
        return;
    }
    r.samples[..r.count].sort_unstable();
    if r.count != 0 {
        let p50 = r.samples[(r.count * 50).div_ceil(100)-1];
        let p95 = r.samples[(r.count * 95).div_ceil(100)-1];
        emit(r.lan, &r.id, format_args!("GOP1 {} p50 {} p95 {} valid {} failed {}",
            NAMES[r.op as usize], p50, p95, r.count, usize::from(r.i)-r.count));
    } else {
        emit(r.lan, &r.id, format_args!("GOP1 {} p50 FAILED p95 FAILED valid 0 failed {}", NAMES[r.op as usize], r.i));
    }
    #[cfg(feature = "s1_measure")]
    if r.clock.mode < 0 || r.clock.next.is_some() {
        gserial::reply_to(r.lan, &r.id, format_args!("end 3"));
        wm::gf_accept::pause(false);
        return;
    }
    gserial::reply_to(r.lan, &r.id, format_args!("end 0"));
    wm::gf_accept::pause(false);
}
/// Called only at the end of X3/standalone cycles, after flush_present.
pub fn on_cycle_end(st: &mut GuiState) {
    if !st.ops.active { return; }
    let Some(s) = stats() else {
        end(st, false);
        return;
    };
    if !st.ops.waiting {
        if st.ops.warm == WARM { trace_boundary(st.ops.i, true); }
        #[cfg(feature = "s1_measure")]
        if st.ops.warm < WARM { trace_boundary(0x4000 + u16::from(st.ops.warm), true); }
        st.ops.base = s; st.ops.last_commit = st.ops.base.commits;
        let t = now(); st.ops.valid = t.is_some(); st.ops.t0 = t.unwrap_or(0);
        #[cfg(feature = "s1_measure")]
        phases::begin(t);
        st.ops.deadline = unsafe { (os32api::api().get_tick)() }.wrapping_add(TIMEOUT_TICKS);
        st.ops.waiting = true; st.ops.phase = 0;
        if !inject(st) { st.ops.valid = false; }
        return;
    }
    let done = drained(st, s.commits != st.ops.last_commit);
    st.ops.last_commit = s.commits;
    let tick = unsafe { (os32api::api().get_tick)() };
    let expired = (tick.wrapping_sub(st.ops.deadline) as i32) >= 0;
    if !done && !expired { return; }
    if done && !expired && st.ops.phase == 0 && matches!(st.ops.op, 0 | 2) {
        st.ops.phase = 1;
        if !inject(st) { st.ops.valid = false; }
        return;
    }
    let t = now();
    #[cfg(feature = "s1_measure")]
    let phases = phases::end(t);
    let r = &mut st.ops;
    if r.warm == WARM { trace_boundary(r.i, false); }
        #[cfg(feature = "s1_measure")]
        if r.warm < WARM { trace_boundary(0x4000 + u16::from(r.warm), false); }
    let us = t.and_then(|t| t.checked_sub(r.t0)).filter(|v| *v < u64::from(FAILED));
    let us = if r.valid && !expired { us.map(|v| v as u32) } else { None };
    let pb = s.present_bytes.wrapping_sub(r.base.present_bytes);
    let cm = s.commits.wrapping_sub(r.base.commits);
    let hw = s.hw_ops.wrapping_sub(r.base.hw_ops);
    let direction = if r.op != 1 { "" } else if scroll_down(r) { " D" } else { " U" };
    // Warmups use the same completion/deadline path, but never enter percentiles.
    if r.warm < WARM {
        if us.is_none() {
            emit(r.lan, &r.id, format_args!("GOP1 {} warm {} FAILED {} {} {}{}", NAMES[r.op as usize], r.warm, pb, cm, hw, direction));
        }
        r.warm += 1;
    }
    else {
        #[cfg(feature = "s1_measure")]
        if let Some([wm, client, halt, present]) = phases {
            emit(r.lan, &r.id, format_args!("GOP-phase {} {} {} {} {}", r.i, wm, client, halt, present));
        }
        match us {
            Some(us) => {
                r.samples[r.count] = us; r.count += 1;
                emit(r.lan, &r.id, format_args!("GOP1 {} {} {} {} {} {}{}", NAMES[r.op as usize], r.i, us, pb, cm, hw, direction));
            }
            None => emit(r.lan, &r.id, format_args!("GOP1 {} {} FAILED {} {} {}{}", NAMES[r.op as usize], r.i, pb, cm, hw, direction)),
        }
        r.i += 1; r.left -= 1;
    }
    r.waiting = false;
    if r.left == 0 { end(st, true); }
}

#[cfg(feature = "s1_measure")]
#[path = "s1_initial_clock.rs"]
mod s1_initial_clock;
#[cfg(feature = "s1_measure")]
use s1_initial_clock::Initial;
