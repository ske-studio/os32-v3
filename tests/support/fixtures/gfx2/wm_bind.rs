use super::*;
use crate::{handler::gshell_gui_handler as call, slot, wm};
use core::mem::{size_of, MaybeUninit};
use os32api::{gui::proto::*, KernelAPI};

static mut SHM: [u8; 65536] = [0; 65536];
static mut CALLS: u32 = 0;
static mut RC: i32 = 0;
static mut DROPS: u32 = 0;
static mut LAST: [u32; 7] = [0; 7];

extern "C" fn tick() -> u32 {
    1
}
unsafe extern "C" fn bind(id: u32, a: u32, ag: u32, sid: u32, sg: u32, w: u32, h: u32) -> i32 {
    CALLS += 1;
    LAST = [id, a, ag, sid, sg, w, h];
    RC
}
unsafe extern "C" fn drop_window(id: u32) -> i32 {
    let st = wm::g();
    if let Some(i) = st.win_by_id(id) {
        if st.slot_of_owner(st.windows[i].owner).is_some() {
            DROPS += 1;
        }
    }
    0
}

unsafe fn table<T>(t: &mut MaybeUninit<T>) -> &mut T {
    extern "C" fn unexpected() {
        loop {}
    }
    let words = t.as_mut_ptr().cast::<usize>();
    for i in 0..size_of::<T>() / 4 {
        words.add(i).write(unexpected as *const () as usize);
    }
    t.assume_init_mut()
}

#[no_mangle]
pub unsafe extern "C" fn probe() -> i32 {
    extern "C" {
        fn wire_gate() -> i32;
    }
    if wire_gate() != 1 {
        return 28;
    }
    let mut k = MaybeUninit::<KernelAPI>::uninit();
    let api = table(&mut k);
    api.get_tick = tick;
    extern "C" fn feed(_: i32) -> i32 {
        0
    }
    extern "C" fn inactive() -> i32 {
        0
    }
    api.ime_feed_key = feed;
    api.ime_is_active = inactive;
    os32api::os32_init(api);
    static mut T: MaybeUninit<WmGfx> = MaybeUninit::uninit();
    let t = table(&mut *ptr::addr_of_mut!(T));
    t.bind_window = bind;
    t.unbind_window = drop_window;
    *OWNER.0.get() = Some(Gx {
        g: ptr::null_mut(),
        screen: ptr::null_mut(),
        table: t,
        a: 7,
        ag: 9,
        fmt: 1,
        w: 640,
        h: 480,
        colors: 16,
        lease_mask: 0,
        lease_first: 0,
        lease_count: 0,
        pending: RectSet::EMPTY,
        empty: true,
    });
    let st = wm::g();
    st.shm_base = ptr::addr_of_mut!(SHM) as u32 - wm::GUI_SHM_OFFSET;
    st.screen_w = 640;
    st.screen_h = 480;
    st.inited = true;
    if call(1, 0, 2) != OS32_ERR_VERSION
        || call(1, 2, 2) != OS32_ERR_VERSION
        || wm::g().slot_of_owner(2).is_some()
    {
        return 1;
    }
    if call(1, 3, 2) != 0 {
        return 2;
    }
    let out = slot::resp_ptr(wm::g(), 0);
    if out.cast::<[u32; 3]>().read_unaligned() != [7, 9, 1] {
        return 3;
    }
    for op in [6, 32, 33, 99] {
        if call(op, 0, 2) != OS32_ERR_NOSYS || out.cast::<u32>().read_unaligned() != 7 {
            return 4;
        }
    }
    if call(26, 0, 3) != OS32_ERR_INVAL || out.cast::<u32>().read_unaligned() != 7 {
        return 5;
    }
    let req = slot::req_ptr(wm::g(), 0).cast_mut();
    let mut spec: GuiWinSpec = core::mem::zeroed();
    spec.rect.w = 104;
    spec.rect.h = 102;
    req.cast::<GuiWinSpec>().write_unaligned(spec);
    let id = call(16, 0, 2) as u32;
    if id as i32 <= 0 || call(2, 0, 2) <= 0 {
        return 6;
    }
    if events(GUI_EV_PAINT) != 0
        || events(GUI_EV_CONFIGURE) != 1
        || crate::damage::has_deliverable_paint(&wm::g().windows[0])
    {
        return 8;
    }
    let mut r = [id, 7, 9, 11, 13, 100, 80];
    let send = |op, words: [u32; 7], rc| {
        req.cast::<[u32; 7]>().write_unaligned(words);
        out.cast::<i32>().write_unaligned(42);
        call(op, 0, 2) == rc && out.cast::<i32>().read_unaligned() == rc
    };
    if !send(19, r, OS32_ERR_STALE) {
        return 9;
    }
    r[0] = 0;
    if !send(26, r, OS32_ERR_STALE) {
        return 10;
    }
    r[0] = id;
    r[5] = 99;
    if !send(26, r, OS32_ERR_INVAL) {
        return 11;
    }
    r[5] = 100;
    if call(1, 3, 3) != 1 {
        return 12;
    }
    slot::req_ptr(wm::g(), 1)
        .cast_mut()
        .cast::<[u32; 7]>()
        .write_unaligned(r);
    let other = slot::resp_ptr(wm::g(), 1).cast::<[u32; 6]>();
    other.write_unaligned([99; 6]);
    if call(27, 0, 3) != OS32_ERR_INVAL
        || other.read_unaligned() != [99; 6]
        || call(26, 0, 3) != OS32_ERR_INVAL
        || CALLS != 0
    {
        return 13;
    }
    for e in [OS32_ERR_INVAL, OS32_ERR_STALE] {
        RC = e;
        if !send(26, r, e) || wm::g().windows[0].bind.bound {
            return 14;
        }
    }
    RC = 0;
    wm::g().windows[0].dirty.clear();
    if !send(26, r, 0) || LAST != r || CALLS != 3 || !full(100, 80) {
        return 7;
    }
    if !send(26, r, ffi::OS32_ERR_BUSY) || CALLS != 3 {
        return 15;
    }
    if call(27, 0, 2) != 0 || out.cast::<[u32; 6]>().read_unaligned() != [7, 9, 1, 100, 80, 1] {
        return 16;
    }
    if call(2, 0, 2) <= 0 || events(GUI_EV_PAINT) != 1 {
        return 17;
    }
    r[5] = 20;
    if !send(19, r, OS32_ERR_INVAL) || CALLS != 3 || wm::g().windows[0].w != 104 {
        return 18;
    }
    r[5] = 120;
    RC = OS32_ERR_STALE;
    if !send(19, r, RC)
        || CALLS != 4
        || wm::g().windows[0].w != 104
        || wm::g().windows[0].issued.is_empty()
    {
        return 19;
    }
    RC = 0;
    if !send(19, r, 0)
        || !full(120, 80)
        || !wm::g().windows[0].issued.is_empty()
        || !wm::g().windows[0].configure_pending
        || wm::g().windows[0].w != 124
    {
        return 20;
    }
    call(2, 0, 2);
    if events(GUI_EV_CONFIGURE) != 2 || events(GUI_EV_PAINT) != 2 {
        return 21;
    }
    wm::g().windows[0].maximized = true;
    let before = slot::read_header(wm::g(), 0);
    r[3] += 1;
    if !send(19, r, 0) || LAST != r || CALLS != 6 || !full(120, 80) {
        return 22;
    }
    let w = &wm::g().windows[0];
    let after = slot::read_header(wm::g(), 0);
    if !w.maximized
        || w.w != 124
        || w.configure_pending
        || !w.issued.is_empty()
        || before.ring_head != after.ring_head
        || before.ring_tail != after.ring_tail
    {
        return 23;
    }
    if call(17, id, 2) != 0 || DROPS != 1 {
        return 24;
    }
    req.cast::<GuiWinSpec>().write_unaligned(spec);
    let unbound = call(16, 0, 2) as u32;
    if call(17, unbound, 2) != 0 || DROPS != 1 {
        return 25;
    }
    for _ in 0..2 {
        req.cast::<GuiWinSpec>().write_unaligned(spec);
        r[0] = call(16, 0, 2) as u32;
        r[5] = 100;
        if !send(26, r, 0) {
            return 26;
        }
    }
    if call(80, 0, 2) != 0
        || DROPS != 3
        || wm::g().slot_of_owner(2).is_some()
        || wm::g().windows.iter().any(|w| w.used && w.owner == 2)
    {
        return 27;
    }
    0
}

#[no_mangle]
static __os32_aux: usize = 0;

// Unused drawing and font services must never run in the wire cases.
macro_rules! traps {
    ($($f:ident),*) => { $(#[no_mangle] extern "C" fn $f() -> ! { loop {} })* };
}
traps!(
    gfx2_draw_copy,
    gfx2_draw_fill,
    gfx2_draw_get,
    gfx2_draw_line,
    gfx2_draw_mono,
    gfx2_draw_palette,
    gfx2_draw_present,
    gfx2_draw_put,
    gfx_copy_rect,
    gfx_flush,
    os32_resident_sbrk_stats,
    unicode_to_ank
);

fn full(width: i32, height: i32) -> bool {
    let dirty = &wm::g().windows[0].dirty;
    let r = dirty.rects[0];
    dirty.len == 1 && (r.x, r.y, r.w, r.h) == (0, 0, width, height)
}

unsafe fn events(kind: u8) -> usize {
    let h = slot::read_header(wm::g(), 0);
    let p = slot::ring_ptr(wm::g(), 0).cast::<GuiEvent>();
    (h.ring_head..h.ring_tail)
        .filter(|&i| p.add(i as usize).read_unaligned().kind == kind)
        .count()
}
