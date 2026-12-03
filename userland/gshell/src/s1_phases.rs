//! Exclusive timing for the diagnostic input breakdown.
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
pub fn enter(phase: usize) -> usize {
    if unsafe { (&*(&raw const SAMPLE)).is_none() } { return WM; }
    switch(super::now(), phase).unwrap_or(WM)
}
pub fn end(t: Option<u64>) -> Option<[u64; 4]> {
    switch(t, WM)?;
    unsafe { (&mut *(&raw mut SAMPLE)).take().map(|s| s.totals) }
}

pub fn wm<T>(work: impl FnOnce() -> T) -> T {
    let caller = enter(WM);
    let result = work();
    enter(caller);
    result
}
