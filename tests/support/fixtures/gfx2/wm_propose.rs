include!("wm_wire.rs");
use crate::{multiapp, ring};
use wm::Rect;

fn configure(api: &mut KernelAPI, _: &mut WmGfx) {
    extern "C" fn empty() -> u32 {
        0
    }
    api.kbd_inject_pending = empty;
}

unsafe fn create(x: i16) -> u32 {
    let mut spec: GuiWinSpec = core::mem::zeroed();
    spec.rect.x = x;
    spec.rect.w = 104;
    spec.rect.h = 102;
    slot::req_ptr(wm::g(), 0)
        .cast_mut()
        .cast::<GuiWinSpec>()
        .write_unaligned(spec);
    call(16, 0, 2) as u32
}

unsafe fn send(op: u32, id: u32, r: Rect) -> i32 {
    let words = [
        id,
        7,
        9,
        r.w as u32,
        13,
        (r.w - 4) as u32,
        (r.h - 22) as u32,
    ];
    slot::req_ptr(wm::g(), 0)
        .cast_mut()
        .cast::<[u32; 7]>()
        .write_unaligned(words);
    call(op, 0, 2)
}

fn advance(n: u16) {
    let mut h = slot::read_header(wm::g(), 0);
    h.ring_head = h.ring_head.wrapping_add(n);
    slot::write_header(wm::g(), 0, &h);
}

unsafe fn event(n: u16) -> GuiEvent {
    let pos = slot::read_header(wm::g(), 0).ring_head.wrapping_add(n);
    slot::ring_ptr(wm::g(), 0)
        .cast::<GuiEvent>()
        .add(pos as usize % GUI_RING_CAPACITY as usize)
        .read_unaligned()
}

unsafe fn check(n: u16, id: u32, kind: u8, sub: u8, r: Rect) -> bool {
    let e = event(n);
    let p = e.payload.as_ptr().cast::<[i16; 4]>().read_unaligned();
    let (x, y) = if kind == GUI_EV_PAINT {
        (0, 0)
    } else {
        (r.x + 2, r.y + 20)
    };
    (e.window, e.kind, e.sub) == (id, kind, sub)
        && p == [x as i16, y as i16, (r.w - 4) as i16, (r.h - 22) as i16]
}

fn poll() -> i32 {
    call(2, 0, 2)
}
fn ready() -> bool {
    multiapp::derived_ready(wm::g(), 2) && call(GUI_OP_WAIT, 0, 2) == 0
}

unsafe fn cases() -> i32 {
    if call(1, 3, 2) != 0 {
        return 1;
    }
    let id = create(0);
    let old = wm::g().windows[0].outer();
    if send(26, id, old) != 0 || poll() < 2 || events(GUI_EV_PAINT) != 1 {
        return 2;
    }
    advance(ring::pending(wm::g(), 0));
    let area = wm::work_area(wm::g());
    for maximizing in [true, false] {
        let (before, after) = if maximizing { (old, area) } else { (area, old) };
        let action = if maximizing {
            wm::maximize
        } else {
            wm::restore_size
        };
        let issued = wm::g().windows[0].issued.len;
        action(wm::g(), 0);
        let w = &wm::g().windows[0];
        if w.outer() != before
            || w.maximized == maximizing
            || w.issued.len != issued
            || !ready()
            || poll() != 1
            || !check(0, id, GUI_EV_CONFIGURE, 1, after)
        {
            return 3;
        }
        advance(1);
        RC = OS32_ERR_NOSPC;
        if send(19, id, after) != RC
            || wm::g().windows[0].sent.is_none()
            || wm::g().windows[0].outer() != before
            || wm::g().windows[0].issued.len != issued
            || wm::g().windows[0].maximized == maximizing
            || poll() != 0
        {
            return 4;
        }
        RC = 0;
        for _ in 0..GUI_RING_CAPACITY {
            ring::append(wm::g(), 0, &ring::ev_simple(GUI_EV_KEY, 0, id));
        }
        action(wm::g(), 0);
        if poll() != GUI_RING_CAPACITY as i32 || wm::g().windows[0].sent.is_some() {
            return 5;
        }
        advance(GUI_RING_CAPACITY as u16);
        if !ready() || poll() != 1 || !check(0, id, GUI_EV_CONFIGURE, 1, after) {
            return 6;
        }
        advance(1);
        if send(19, id, after) != 0
            || wm::g().windows[0].outer() != after
            || wm::g().windows[0].maximized != maximizing
            || !full(after.w - 4, after.h - 22)
            || LAST[3] != after.w as u32
        {
            return 7;
        }
        if poll() != 2
            || !check(0, id, GUI_EV_CONFIGURE, 0, after)
            || !check(1, id, GUI_EV_PAINT, 0, after)
        {
            return 8;
        }
        advance(2);
        if maximizing {
            if send(19, id, area) != 0
                || !wm::g().windows[0].maximized
                || wm::g().windows[0].restore != old
                || poll() != 1
                || event(0).kind != GUI_EV_PAINT
            {
                return 9;
            }
            advance(1);
        }
    }
    let moved = Rect::new(10, 10, 104, 102);
    wm::set_outer(wm::g(), 0, moved, false, old);
    if wm::g().windows[0].outer() != moved
        || poll() != 2
        || !check(0, id, GUI_EV_CONFIGURE, 0, moved)
        || !check(1, id, GUI_EV_PAINT, 0, moved)
    {
        return 10;
    }
    advance(2);
    let a = Rect::new(20, 20, 124, 122);
    let b = Rect::new(40, 40, 124, 122);
    wm::set_outer(wm::g(), 0, a, true, moved);
    crate::input::emit_configure(wm::g(), 0);
    wm::set_outer(wm::g(), 0, b, false, old);
    crate::input::emit_configure(wm::g(), 0);
    if poll() != 1 || !check(0, id, GUI_EV_CONFIGURE, 1, a) || poll() != 1 {
        return 11;
    }
    if send(19, id, moved) != 0
        || ring::pending(wm::g(), 0) != 1
        || !check(0, id, GUI_EV_CONFIGURE, 1, a)
    {
        return 12;
    }
    advance(1);
    if send(19, id, moved) != 0
        || wm::g().windows[0].sent.is_none()
        || send(19, id, a) != 0
        || wm::g().windows[0].outer() != a
        || !wm::g().windows[0].maximized
        || wm::g().windows[0].restore != moved
    {
        return 13;
    }
    if poll() != 3
        || !check(0, id, GUI_EV_CONFIGURE, 0, a)
        || !check(1, id, GUI_EV_CONFIGURE, 0, b)
        || !check(2, id, GUI_EV_PAINT, 0, b)
        || wm::g().windows[0].outer() != b
        || wm::g().windows[0].maximized
        || wm::g().windows[0].restore != old
    {
        return 14;
    }
    advance(3);
    if poll() != 0 || send(19, id, moved) != 0 || poll() != 2 {
        return 15;
    }
    advance(2);
    wm::set_outer(wm::g(), 0, a, true, moved);
    if poll() != 1 {
        return 16;
    }
    wm::set_outer(wm::g(), 0, b, false, old);
    if poll() != 1 || !check(0, id, GUI_EV_CONFIGURE, 1, a) {
        return 17;
    }
    advance(1);
    if !ready() || poll() != 1 || !check(0, id, GUI_EV_CONFIGURE, 1, b) {
        return 18;
    }
    advance(1);
    if send(19, id, b) != 0
        || wm::g().windows[0].outer() != b
        || wm::g().windows[0].maximized
        || wm::g().windows[0].restore != old
        || poll() != 2
    {
        return 19;
    }
    advance(2);

    let other = create(300);
    let second = wm::g().windows[1].outer();
    if send(26, other, second) != 0 || poll() < 2 {
        return 20;
    }
    advance(ring::pending(wm::g(), 0));
    // Cross the u16 boundary with a short read ending at the first proposal.
    let mut h = slot::read_header(wm::g(), 0);
    h.ring_head = 65534;
    h.ring_tail = 65534;
    slot::write_header(wm::g(), 0, &h);
    wm::set_outer(wm::g(), 0, moved, false, b);
    if send(19, id, b) != 0
        || poll() != 2
        || !check(0, id, GUI_EV_CONFIGURE, 1, moved)
        || !check(1, id, GUI_EV_PAINT, 0, b)
    {
        return 21;
    }
    let c = Rect::new(320, 20, 134, 122);
    wm::set_outer(wm::g(), 1, c, true, second);
    crate::input::emit_configure(wm::g(), 1);
    advance(1);
    if send(19, id, moved) != 0
        || poll() != 3
        || !check(0, other, GUI_EV_CONFIGURE, 1, c)
        || !check(1, id, GUI_EV_CONFIGURE, 0, moved)
        || !check(2, id, GUI_EV_PAINT, 0, moved)
    {
        return 22;
    }
    advance(3);
    if send(19, other, c) != 0
        || wm::g().windows[1].outer() != c
        || !wm::g().windows[1].maximized
        || poll() != 2
    {
        return 23;
    }
    advance(2);
    wm::set_outer(wm::g(), 0, b, false, moved);
    if poll() != 1 {
        return 24;
    }
    advance(1);
    // A move committed after delivery leaves an old Configure behind the read head.
    let shift = Rect::new(12, 12, 104, 102);
    wm::set_outer(wm::g(), 0, shift, false, moved);
    ring::append(wm::g(), 0, &ring::ev_simple(GUI_EV_KEY, 0, other));
    if send(19, id, b) != 0
        || poll() != 3
        || event(0).window != other
        || event(0).kind != GUI_EV_KEY
        || !check(1, id, GUI_EV_CONFIGURE, 0, b)
        || !check(2, id, GUI_EV_PAINT, 0, b)
    {
        return 25;
    }
    advance(3);
    let same = Rect::new(42, 42, 124, 122);
    wm::set_outer(wm::g(), 0, same, false, moved);
    wm::set_outer(wm::g(), 0, moved, false, b);
    crate::input::emit_configure(wm::g(), 0);
    // The gfx2_poll_old_* mutations cover removing an unread old Configure.
    // Queue the old full paint and another window's key before the first POLL.
    let paint = GuiRect16 { x: 0, y: 0, w: 120, h: 100 };
    ring::append(wm::g(), 0, &ring::ev_rect(GUI_EV_PAINT, id, paint));
    wm::g().windows[0].dirty.clear();
    ring::append(wm::g(), 0, &ring::ev_simple(GUI_EV_KEY, 0, other));
    if poll() != 4
        || !check(0, id, GUI_EV_CONFIGURE, 0, same)
        || !check(1, id, GUI_EV_CONFIGURE, 1, moved)
        || !check(2, id, GUI_EV_PAINT, 0, same)
        || event(3).window != other
        || event(3).kind != GUI_EV_KEY
    {
        return 26;
    }
    advance(2);
    if send(19, id, moved) != 0
        || poll() != 3
        || event(0).window != other
        || event(0).kind != GUI_EV_KEY
        || !check(1, id, GUI_EV_CONFIGURE, 0, moved)
        || !check(2, id, GUI_EV_PAINT, 0, moved)
    {
        return 27;
    }
    advance(3);
    // An unsolicited resize discards unread A. A later resize to A's size
    // must not accept its maximization, and the queued next proposal survives.
    wm::set_outer(wm::g(), 0, a, true, moved);
    if poll() != 1 || !check(0, id, GUI_EV_CONFIGURE, 1, a) {
        return 28;
    }
    wm::set_outer(wm::g(), 0, c, false, moved);
    if send(19, id, c) != 0
        || send(19, id, a) != 0
        || wm::g().windows[0].maximized
        || wm::g().windows[0].outer() != Rect::new(moved.x, moved.y, a.w, a.h)
        || poll() != 3
        || !check(1, id, GUI_EV_CONFIGURE, 1, c)
    {
        return 29;
    }
    0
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
