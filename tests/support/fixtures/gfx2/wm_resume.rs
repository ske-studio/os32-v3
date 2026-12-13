include!("wm_wire.rs");
use crate::{multiapp, ring, window_bind::after_restore};

static mut HALTS: u32 = 0;

fn configure(api: &mut KernelAPI, _: &mut WmGfx) {
    extern "C" fn empty() -> u32 {
        0
    }
    unsafe extern "C" fn halt() {
        HALTS += 1;
        // Give an indefinite WAIT an input only once it actually sleeps.
        let mut e: GuiEvent = core::mem::zeroed();
        e.kind = GUI_EV_KEY;
        ring::append(wm::g(), 0, &e);
    }
    extern "C" fn clock() -> u32 {
        unsafe { 1 + HALTS }
    }
    api.get_tick = clock;
    api.sys_halt = halt;
    api.kbd_inject_pending = empty;
}

unsafe fn cases() -> i32 {
    if call(1, 3, 2) != 0 {
        return 1;
    }
    let req = slot::req_ptr(wm::g(), 0).cast_mut();
    let mut spec: GuiWinSpec = core::mem::zeroed();
    spec.rect.w = 104;
    spec.rect.h = 102;
    req.cast::<GuiWinSpec>().write_unaligned(spec);
    let id = call(16, 0, 2) as u32;
    let bind_req = req.cast::<[u32; 7]>();
    bind_req.write_unaligned([id, 7, 9, 11, 13, 100, 80]);
    if call(26, 0, 2) != 0 || call(2, 0, 2) < 1 || events(GUI_EV_PAINT) != 1 {
        return 2;
    }
    consume();
    let issued = wm::g().windows[0].issued;
    current().ag = 10;
    call(GUI_OP_OWNER_EXIT, 0, 3);
    let w = &wm::g().windows[0];
    if !w.bind.bound
        || issued.len != 1
        || w.issued.len != 1
        || w.issued.rects[0] != issued.rects[0]
        || DROPS != 0
    {
        return 3;
    }

    current().ag = 9;
    after_restore(wm::g());
    let w = &wm::g().windows[0];
    if !w.bind.bound
        || !w.issued.is_empty()
        || DROPS != 0
        || !full(100, 80)
        || call(2, 0, 2) != 1
        || events(GUI_EV_PAINT) != 1
    {
        return 4;
    }
    let pos = slot::read_header(wm::g(), 0).ring_head;
    let e = slot::ring_ptr(wm::g(), 0)
        .cast::<GuiEvent>()
        .add(pos as usize % GUI_RING_CAPACITY as usize)
        .read_unaligned();
    if e.window != id || e.payload.as_ptr().cast::<[i16; 4]>().read_unaligned() != [0, 0, 100, 80] {
        return 5;
    }
    consume();
    multiapp::note_parked(2, None);
    current().ag = 10;
    after_restore(wm::g());
    let w = &wm::g().windows[0];
    if w.bind.bound
        || !w.bind.wake
        || DROPS != 1
        || !full(100, 80)
        || call(2, 0, 2) != 0
        || events(GUI_EV_PAINT) != 0
    {
        return 6;
    }
    if multiapp::input_ready(wm::g(), 2)
        || !multiapp::derived_ready(wm::g(), 2)
        || multiapp::derived_ready(wm::g(), 3)
    {
        return 7;
    }
    multiapp::mark_resumed(2);
    if call(GUI_OP_WAIT, 0, 2) != 0 || HALTS != 0 {
        return 8;
    }
    req.cast::<u32>().write_unaligned(id);
    if call(27, 0, 2) != 0
        || wm::g().windows[0].bind.wake
        || slot::resp_ptr(wm::g(), 0)
            .cast::<[u32; 6]>()
            .read_unaligned()
            != [7, 10, 1, 100, 80, 0]
        || multiapp::derived_ready(wm::g(), 2)
    {
        return 9;
    }
    if call(GUI_OP_WAIT, 0, 2) != 1 || HALTS != 1 {
        return 10;
    }
    bind_req.write_unaligned([id, 7, 10, 12, 13, 100, 80]);
    if call(26, 0, 2) != 0 || !wm::g().windows[0].bind.bound {
        return 11;
    }
    current().a = 8;
    after_restore(wm::g());
    if DROPS != 2 || wm::g().windows[0].bind.bound {
        return 12;
    }
    0
}

fn consume() {
    let mut h = slot::read_header(wm::g(), 0);
    h.ring_head = h.ring_tail;
    slot::write_header(wm::g(), 0, &h);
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
    gfx2_draw_flush,
    os32_resident_sbrk_stats,
    unicode_to_ank
);
