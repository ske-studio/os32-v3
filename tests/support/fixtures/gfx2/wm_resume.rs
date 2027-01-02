include!("wm_wire.rs");
use crate::{multiapp, ring, window_bind::after_restore};

static mut STATES: [i32; 6] = [0; 6];
static mut MINIMIZE: bool = false;
static mut HALTS: u32 = 0;

static mut STOP_ON_HALT: bool = false;
static mut ABORT_REQ: bool = false;
static mut CULPRIT: i32 = 0;
static mut FAIL_ONCE: bool = false;
static mut CHILD: i32 = 0;
static mut FREE_THREE: bool = false;
static mut KILLED: i32 = 0;

unsafe extern "C" fn yield_to_wm() -> i32 {
    // Model the switch to owner 1 and subsequent return to the waiting window.
    if ABORT_REQ {
        multiapp::drain_top_level();
    }
    0
}

unsafe extern "C" fn clear_abort() -> i32 {
    ABORT_REQ = false;
    0
}

unsafe extern "C" fn kill(id: i32) -> i32 {
    if id == 3 && FREE_THREE {
        KILLED = OS32_ERR_INVAL;
        return OS32_ERR_INVAL;
    }
    if FAIL_ONCE && id == 3 && !ABORT_REQ {
        FAIL_ONCE = false;
        return -1;
    }
    KILLED = if ABORT_REQ || KILLED != 0 { -1 } else { id };
    0
}

fn configure(api: &mut KernelAPI, t: &mut WmGfx) {
    extern "C" fn empty() -> u32 {
        0
    }
    unsafe extern "C" fn halt() {
        HALTS += 1;
        if MINIMIZE {
            MINIMIZE = false;
            wm::minimize(wm::g(), 0);
            return;
        }
        if STOP_ON_HALT {
            ABORT_REQ = true;
            wm::g().abort_seen = true;
            return;
        }
        // Give an indefinite WAIT an input only once it actually sleeps.
        let mut e: GuiEvent = core::mem::zeroed();
        e.kind = GUI_EV_KEY;
        ring::append(wm::g(), 0, &e);
    }
    extern "C" fn clock() -> u32 {
        unsafe { 1 + HALTS }
    }
    extern "C" fn parked(id: i32) -> i32 {
        if unsafe { STATES[id as usize] } != 0 { return unsafe { STATES[id as usize] }; }
        if id == 3 && unsafe { FREE_THREE } { return multiapp::APP_STATE_FREE; }
        if id == 3 && unsafe { STOP_ON_HALT } { multiapp::APP_STATE_WAIT_KEY } else { 2 }
    }
    extern "C" fn no_launch() -> i32 {
        0
    }
    unsafe extern "C" fn arm(_: u32, enable: u32) -> i32 {
        OWNER_APP = 1;
        ARMED = enable != 0;
        0
    }
    unsafe extern "C" fn fail(_: *const u8) -> i32 {
        if ARMED && !crate::fullscreen::active() {
            -8
        } else {
            -9
        }
    }
    api.exec_park = yield_to_wm;
    api.exec_abort_clear = clear_abort;
    unsafe extern "C" fn culprit() -> i32 { CULPRIT }
    api.exec_stop_culprit = culprit;
    unsafe extern "C" fn child(id: i32) -> i32 { if id == 2 { CHILD } else { 0 } }
    api.launch_child = child;
    api.exec_kill = kill;
    api.exec_start = fail;
    t.handoff_arm = arm;
    unsafe extern "C" fn session(_: u32, info: *mut GFX2_SessionInfo) -> i32 {
        (*info).owner_app = OWNER_APP;
        0
    }
    t.session_info = session;
    unsafe extern "C" fn ank(_: u8, out: *mut u8) { out.write_bytes(0, 16); }
    unsafe extern "C" fn jis(_: u32) -> u16 { 0 }
    api.kcg_read_ank = ank;
    api.unicode_to_jis = jis;
    t.copy_window = copy;
    api.exec_app_state = parked;
    api.launch_pending = no_launch;
    extern "C" fn fallback(_: *mut u32, _: *mut u32) -> i32 { -1 }
    api.sys_time_now = fallback;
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
    if call(1, 3, 3) != 1 {
        return 13;
    }
    slot::req_ptr(wm::g(), 1)
        .cast_mut()
        .cast::<GuiWinSpec>()
        .write_unaligned(spec);
    let child = call(16, 0, 3) as u32;
    if !wm::g()
        .win_by_id(child)
        .is_some_and(|i| wm::g().windows[i].owner == 3)
    {
        return 14;
    }
    let windows = wm::g().windows;
    let result = foreground(id);
    wm::g().windows = windows;
    if result != 0 { return result; }
    let issued = wm::g().windows[0].issued;
    current().ag = 10;
    call(GUI_OP_OWNER_EXIT, 0, 3);
    let w = &wm::g().windows[0];
    if wm::g().win_by_id(child).is_some()
        || wm::g().slot_of_owner(3).is_some()
        || !w.bind.bound
        || issued.len != 1
        || w.issued.len != 1
        || w.issued.rects[0] != issued.rects[0]
        || DROPS != 0
    {
        return 3;
    }

    // Discard focus changes from opening and reclaiming the child.
    consume();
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
    multiapp::on_start(2);
    multiapp::note_parked(2, None);
    if multiapp::pick(wm::g()) != 0 {
        return 15;
    }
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
    if multiapp::pick(wm::g()) != 2
        || multiapp::input_ready(wm::g(), 2)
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
    consume();
    // Leave the full PAINT unread before the proposal and queue a successor.
    if call(2, 0, 2) != 1 || events(GUI_EV_PAINT) != 1 {
        return 16;
    }
    let outer = wm::g().windows[0].outer();
    let first = wm::Rect::new(0, 0, 124, 122);
    let next = wm::Rect::new(0, 0, 144, 142);
    wm::set_outer(wm::g(), 0, first, false, outer);
    if call(2, 0, 2) != 2 || events(GUI_EV_CONFIGURE) != 1 {
        return 17;
    }
    wm::set_outer(wm::g(), 0, next, false, outer);
    current().a = 8;
    after_restore(wm::g());
    if DROPS != 2 || wm::g().windows[0].bind.bound {
        return 12;
    }
    let head = slot::read_header(wm::g(), 0).ring_head;
    let w = &wm::g().windows[0];
    if !w.issued.is_empty()
        || w.sent.map(|(p, pos)| (p.outer, pos)) != Some((first, head))
        || w.next.map(|p| p.outer) != Some(next)
        || call(2, 0, 2) != 1
        || events(GUI_EV_CONFIGURE) != 1
        || events(GUI_EV_PAINT) != 0
    {
        return 18;
    }
    consume();
    // Consume the successor without accepting the proposed resize.
    if call(2, 0, 2) != 1 {
        return 19;
    }
    consume();
    bind_req.write_unaligned([id, 8, 10, 14, 13, 100, 80]);
    if call(26, 0, 2) != 0 || call(2, 0, 2) != 1 {
        return 20;
    }
    consume();
    if call(4, id, 2) != 0 {
        return 21;
    }
    MINIMIZE = true;
    crate::timer::set(wm::g(), 2, id, 1, 1, false, 1 + HALTS);
    call(GUI_OP_WAIT, 1, 2);
    call(2, 0, 2);
    if !wm::g().windows[0].minimized || events(GUI_EV_TIMER) != 0 { return fail(b"minimized wait fired timer"); }
    wm::activate_index(wm::g(), 0);
    call(2, 0, 2);
    if events(GUI_EV_TIMER) != 1 { return fail(b"restored timer missing"); }
    consume();
    handoff(id)
}

fn consume() {
    let mut h = slot::read_header(wm::g(), 0);
    h.ring_head = h.ring_tail;
    slot::write_header(wm::g(), 0, &h);
}
traps!(
    gfx2_draw_copy,
    gfx2_draw_get,
    gfx2_draw_palette,
    gfx2_draw_put,
    bootcfg_gfx_reason,
    os32_resident_sbrk_stats
);

use crate::{damage, fullscreen};
static mut OWNER_APP: u32 = 1;
static mut ARMED: bool = false;
static mut TRANSFERS: (usize, usize, usize) = (0, 0, 0);
// Sample the first damage, exposed strip and moved destination separately.
const POINTS: [(i32, i32); 3] = [(3, 3), (66, 5), (94, 5)];
static mut SURFACE: u8 = 0;
static mut DRAW: u8 = 0;
static mut FRONT: u8 = 0;

fn samples(r: Rect) -> u8 {
    let mut mask = 0;
    for (i, (x, y)) in POINTS.into_iter().enumerate() {
        if r.intersects(&Rect::new(x, y, 1, 1)) {
            mask |= 1 << i;
        }
    }
    mask
}

// Sample the stopped window, its overlap with the foreground window and the menu border.
static mut PROBE: bool = false;
static mut AT: [(i32, i32); 3] = [(0, 0); 3];
static mut COLORS: [u32; 3] = [0; 3];
static mut FIRST: [u32; 3] = [0; 3];

unsafe fn paint(r: Rect, color: u32) {
    for (i, (x, y)) in AT.into_iter().enumerate() {
        if r.contains(x, y) { COLORS[i] = color; }
    }
}

#[no_mangle]
unsafe extern "C" fn gfx2_draw_fill(_: *mut GXSurface, r: GXRect, c: GXColor) -> i32 {
    if PROBE { paint(Rect::new(r.x, r.y, r.w, r.h), c.value); }
    0
}
#[no_mangle]
extern "C" fn gfx2_draw_mono(_: *mut GXSurface, _: GXRect, _: *const core::ffi::c_void, _: u32,
                             _: GXColor, _: *const GXColor) -> i32 { 0 }
#[no_mangle]
extern "C" fn gfx2_draw_line(_: *mut GXSurface, _: i32, _: i32, _: i32, _: i32, _: GXColor) -> i32 { 0 }

unsafe extern "C" fn copy(id: u32, src: GXRect, x: i32, y: i32) -> i32 {
    if PROBE {
        let Some(i) = wm::g().win_by_id(id) else { return -1; };
        let win = &wm::g().windows[i];
        if !win.bind.bound || (x - src.x, y - src.y) != win.client_origin() { return -1; }
        paint(Rect::new(x, y, src.w, src.h), 40 + i as u32);
        return 0;
    }
    let win = &wm::g().windows[0];
    if id != win.id(0) || (x - src.x, y - src.y) != win.client_origin() {
        return -1;
    }
    TRANSFERS.0 += 1;
    let mask = samples(Rect::new(src.x, src.y, src.w, src.h));
    DRAW = (DRAW & !mask) | (SURFACE & mask);
    0
}

#[no_mangle]
unsafe extern "C" fn gfx2_draw_present(_: *mut GX, r: *const GXRect) -> i32 {
    if PROBE && TRANSFERS.1 == 0 && ((*r).x, (*r).y, (*r).w, (*r).h) == (0, 0, 640, 480) {
        FIRST = COLORS;
    }
    TRANSFERS.1 += 1;
    let (x, y) = wm::g().windows[0].client_origin();
    let mask = samples(Rect::new((*r).x - x, (*r).y - y, (*r).w, (*r).h));
    FRONT = (FRONT & !mask) | (DRAW & mask);
    0
}

#[no_mangle]
unsafe extern "C" fn gfx2_draw_flush(_: *mut GX) -> i32 {
    TRANSFERS.2 += 1;
    0
}

#[no_mangle]
extern "C" fn gx_quiesce(_: *mut GX) -> i32 {
    0
}

unsafe fn event(offset: u16) -> GuiEvent {
    let pos = slot::read_header(wm::g(), 0).ring_head.wrapping_add(offset);
    slot::ring_ptr(wm::g(), 0)
        .cast::<GuiEvent>()
        .add(pos as usize % GUI_RING_CAPACITY as usize)
        .read_unaligned()
}

unsafe fn paint_mask() -> u8 {
    let mut mask = 0;
    for i in 0..ring::pending(wm::g(), 0) {
        let e = event(i);
        if e.kind == GUI_EV_PAINT {
            let [x, y, w, h] = e.payload.as_ptr().cast::<[i16; 4]>().read_unaligned();
            mask |= samples(Rect::new(x as i32, y as i32, w as i32, h as i32));
        }
    }
    mask
}

fn clean_desktop() {
    let st = wm::g();
    st.chrome_active = st.front_id();
    st.screen_dirty.clear();
}

unsafe fn park(take: bool) -> bool {
    clean_desktop();
    if fullscreen::reserve(wm::g()).is_err() || !ARMED {
        return false;
    }
    fullscreen::launch_returned(3);
    CHILD = 3;
    multiapp::refresh(wm::g());
    if !multiapp::in_family(wm::g(), 2) || !multiapp::in_family(wm::g(), 3) { return false; }
    CHILD = 0;
    multiapp::refresh(wm::g());
    if !multiapp::in_family(wm::g(), 2) || !multiapp::in_family(wm::g(), 3) { return false; }
    TRANSFERS = (0, 0, 0);
    if !take { return !fullscreen::active(); }
    OWNER_APP = 3;
    fullscreen::notice();
    multiapp::refresh(wm::g());
    if multiapp::in_family(wm::g(), 2) || !multiapp::in_family(wm::g(), 3) { return false; }
    fullscreen::active()
}

unsafe fn scroll(id: u32) -> i32 {
    let req = crate::reqs::GuiReqScroll {
        window: id,
        rect: GuiRect16 {
            x: 64,
            y: 0,
            w: 36,
            h: 32,
        },
        dx: 8,
        dy: 0,
    };
    slot::req_ptr(wm::g(), 0)
        .cast_mut()
        .cast::<crate::reqs::GuiReqScroll>()
        .write_unaligned(req);
    call(GUI_OP_SCROLL, 0, 2)
}

unsafe fn handoff(id: u32) -> i32 {
    let left = Rect::new(0, 0, 32, 32);
    let right = Rect::new(64, 0, 36, 32);
    damage::add_dirty(&mut wm::g().windows[0], left);
    clean_desktop();
    if crate::run_program(wm::g(), &[0; 256], crate::LaunchVia::Table) != -8
        || ARMED
        || fullscreen::active()
    {
        return 22;
    }
    if call(2, 0, 2) != 1 || paint_mask() != 1 {
        return 23;
    }
    consume();
    if call(4, id, 2) != 0 {
        return 24;
    }

    damage::add_dirty(&mut wm::g().windows[0], left);
    if call(2, 0, 2) != 1 || !park(true) {
        return 25;
    }
    consume();
    damage::add_dirty(&mut wm::g().windows[0], Rect::new(0, 64, 32, 16));
    if multiapp::derived_ready(wm::g(), 2) {
        return 26;
    }
    let before = HALTS;
    if call(GUI_OP_WAIT, 0, 2) != 1 || HALTS != before + 1 {
        return 27;
    }
    if call(2, 0, 2) != 1 || event(0).kind != GUI_EV_KEY || events(GUI_EV_PAINT) != 0 {
        return 28;
    }
    consume();
    if call(4, id, 2) != 0 || TRANSFERS != (0, 0, 0) || !wm::g().windows[0].issued.is_empty() {
        return 29;
    }
    let dirty = wm::g().windows[0].dirty;
    if call(4, id, 2) != 0 || dirty.as_slice() != wm::g().windows[0].dirty.as_slice() {
        return 30;
    }
    if scroll(id) != 0 || TRANSFERS != (0, 0, 0) {
        return 31;
    }
    ARMED = false;
    if call(GUI_OP_OWNER_EXIT, 0, 3) != 0
        || !fullscreen::active()
        || call(2, 0, 2) != 0
        || TRANSFERS != (0, 0, 0)
        || crate::after_exec(wm::g())
    {
        return 32;
    }
    if !multiapp::derived_ready(wm::g(), 2)
        || call(GUI_OP_WAIT, 0, 2) != 0
        || HALTS != before + 1
        || call(2, 0, 2) < 1
    {
        return 33;
    }
    SURFACE = paint_mask();
    if SURFACE & 1 == 0 {
        return 34;
    }
    if SURFACE != 7 {
        return 35;
    }
    consume();
    if call(4, id, 2) != 0 || FRONT != 7 || TRANSFERS.0 == 0 || TRANSFERS.1 == 0 {
        return 36;
    }

    // Short POLL followed by deferred COMMIT, same-generation and stale restore.
    for mode in 0..4 {
        damage::add_dirty(&mut wm::g().windows[0], left);
        damage::add_dirty(&mut wm::g().windows[0], right);
        if call(2, 0, 2) != 2 || events(GUI_EV_PAINT) != 2 {
            return 37;
        }
        let mut h = slot::read_header(wm::g(), 0);
        h.ring_head += 1;
        slot::write_header(wm::g(), 0, &h);
        let mut key: GuiEvent = core::mem::zeroed();
        key.kind = GUI_EV_KEY;
        ring::append(wm::g(), 0, &key);
        let outer = wm::g().windows[0].outer();
        wm::set_outer(wm::g(), 0, Rect::new(0, 0, 124, 122), false, outer);
        if call(2, 0, 2) != 3 || event(2).kind != GUI_EV_CONFIGURE || !park(mode != 0) {
            return 38;
        }
        if mode == 0 {
            if call(4, id, 2) != 0 || TRANSFERS.0 == 0 || TRANSFERS.1 == 0 { return 39; }
            let before = TRANSFERS;
            if scroll(id) != 0 || TRANSFERS.0 <= before.0 || TRANSFERS.1 <= before.1 { return 50; }
            ARMED = false;
            if call(GUI_OP_OWNER_EXIT, 0, 3) != 0 || crate::after_exec(wm::g()) { return 40; }
            consume();
            // The exposed strip at x=64 rounds to 32 pixels, covering both right samples.
            if call(2, 0, 2) != 1 || paint_mask() != 6 { return 47; }
            consume();
            if call(4, id, 2) != 0 || FRONT != SURFACE { return 49; }
            continue;
        }
        ARMED = false;
        if call(GUI_OP_OWNER_EXIT, 1 << 31, 3) != 0
            || !fullscreen::restore_pending()
            || !fullscreen::active()
            || call(2, 0, 2) < 0
            || events(GUI_EV_PAINT) != 1
            || TRANSFERS != (0, 0, 0)
        {
            return 40;
        }
        // Probe the interval between notification and observe with real damage.
        // Mode 3 keeps the issued damage until after OWNER_EXIT.
        if mode == 3
            && (wm::g().windows[0].issued.is_empty()
                || call(4, id, 2) != 0
                || TRANSFERS != (0, 0, 0)
                || !wm::g().windows[0].issued.is_empty())
        {
            return 53;
        }
        if mode == 3 && events(GUI_EV_PAINT) != 0 { return 51; }
        if scroll(id) != 0
            || call(2, 0, 2) != if mode == 3 { 2 } else { 3 }
            || TRANSFERS != (0, 0, 0)
        {
            return 50;
        }
        if mode == 2 {
            current().ag += 1;
        }
        let change = fullscreen::observe(false);
        if fullscreen::active() {
            return 41;
        }
        if change != fullscreen::Change::Restored {
            return 42;
        }
        crate::restore_screen(wm::g());
        if fullscreen::active() || !full(100, 80) {
            return 43;
        }
        if ring::pending(wm::g(), 0) != 2
            || event(0).kind != GUI_EV_KEY
            || event(1).kind != GUI_EV_CONFIGURE
            || wm::g().windows[0].sent.map(|(_, p)| p) != Some(h.ring_head + 1)
        {
            return 44;
        }
        if mode == 2 {
            if wm::g().windows[0].bind.bound {
                return 45;
            }
            slot::req_ptr(wm::g(), 0)
                .cast_mut()
                .cast::<[u32; 7]>()
                .write_unaligned([id, 8, 11, 15, 13, 100, 80]);
            if call(26, 0, 2) != 0 {
                return 46;
            }
        }
        if ring::pending(wm::g(), 0) != 2 || events(GUI_EV_PAINT) != 0 {
            return 52;
        }
        consume();
        if call(2, 0, 2) < 1 || paint_mask() != 7 {
            return 47;
        }
        if events(GUI_EV_PAINT) != 1
            || event(0)
                .payload
                .as_ptr()
                .cast::<[i16; 4]>()
                .read_unaligned()
                != [0, 0, 100, 80]
        {
            return 48;
        }
        consume();
        SURFACE ^= 7;
        if call(4, id, 2) != 0 || FRONT != SURFACE {
            return 49;
        }
    }
    // STOP arrives on the exact tick that expires the window's WAIT(1).
    if !park(true) {
        return 53;
    }
    multiapp::on_start(3);
    multiapp::note_parked(3, None);
    multiapp::mark_resumed(2);
    CHILD = 3;
    multiapp::refresh(wm::g());
    CHILD = 0;
    STOP_ON_HALT = true;
    let before = HALTS;
    call(GUI_OP_WAIT, 1, 2);
    // A pending abort at syscall exit would also terminate the window.
    if HALTS != before + 1 || ABORT_REQ || KILLED != 3
        || !multiapp::is_tracked(2) || multiapp::is_tracked(3)
        || wm::g().win_by_id(id).is_none()
    {
        return 54;
    }
    // A STOP outside op_wait parks the window while the fullscreen child waits for a key.
    multiapp::on_start(3);
    multiapp::note_parked(3, None);
    multiapp::note_parked(2, None);
    KILLED = 0;
    ABORT_REQ = true;
    CULPRIT = 2;
    FAIL_ONCE = true;
    wm::g().abort_seen = true;
    if multiapp::abort_target(wm::g()) != 3 {
        return 55;
    }
    multiapp::top_level_abort(wm::g());
    if !multiapp::drain_top_level() || ABORT_REQ || CULPRIT != 2 || FAIL_ONCE
        || KILLED != 0 || !multiapp::is_tracked(3)
    {
        return 56;
    }
    if !multiapp::drain_top_level() || CULPRIT != 2 || KILLED != 3 || multiapp::is_tracked(3)
        || !multiapp::is_tracked(2) || wm::g().win_by_id(id).is_none()
    {
        return 57;
    }
    ARMED = false;
    STOP_ON_HALT = false;
    if call(GUI_OP_OWNER_EXIT, 0, 3) != 0 || crate::after_exec(wm::g()) || fullscreen::active() {
        return 58;
    }
    multiapp::mark_resumed(2);
    CULPRIT = 0;
    let mut key: GuiEvent = core::mem::zeroed();
    key.kind = GUI_EV_KEY;
    ring::append(wm::g(), 0, &key);
    if call(2, 0, 2) < 1 || events(GUI_EV_KEY) != 1 {
        return 59;
    }
    // The focused window's child exits between reservation and drain.
    consume();
    multiapp::on_start(3);
    CHILD = 3;
    ABORT_REQ = true;
    multiapp::redirect_abort(wm::g(), 2);
    CHILD = 0;
    FREE_THREE = true;
    KILLED = 0;
    multiapp::note_parked(2, None);
    ring::append(wm::g(), 0, &key);
    if !multiapp::drain_top_level() || ABORT_REQ || KILLED != OS32_ERR_INVAL
        || multiapp::is_tracked(3)
    {
        return 60;
    }
    if multiapp::drain_top_level() || multiapp::pick(wm::g()) != 2 {
        return 61;
    }
    multiapp::mark_resumed(2);
    if call(2, 0, 2) < 1 || events(GUI_EV_KEY) != 1 {
        return 62;
    }
    let st = wm::g();
    st.windows[1] = st.windows[0];
    st.windows[1].x += 40;
    st.windows[1].owner = 4;
    st.zorder[1] = 1;
    st.z_count = 2;
    let (x, y) = st.windows[0].client_origin();
    crate::startmenu::open_context(st, x + 80, y + 20);
    AT = [(x + 3, y + 3), (x + 50, y + 3), (x + 80, y + 20)];
    if fullscreen::reserve(st).is_err() { return fail(b"park before resume"); }
    fullscreen::launch_returned(3);
    COLORS = [99; 3];
    fullscreen::parent_restored(3, 1 << 31);
    if fullscreen::observe(false) != fullscreen::Change::Restored {
        return fail(b"resume reservation");
    }
    current().ag += 1;
    TRANSFERS = (0, 0, 0);
    PROBE = true;
    crate::restore_screen(st);
    PROBE = false;
    if FIRST != [40, 41, GUI_COLOR_TEXT as u32] || TRANSFERS.1 != 1 {
        return fail(b"first resume frame");
    }
    0
}

// The fixture entry point writes four bytes per call on either CPU.
unsafe fn fail(message: &[u8]) -> i32 {
    extern "C" { fn write_gui_raw(bytes: *const u8); }
    for part in message.chunks(4) {
        let mut word = [b'\n'; 4];
        word[..part.len()].copy_from_slice(part);
        write_gui_raw(word.as_ptr());
    }
    1
}

unsafe fn foreground(id: u32) -> i32 {
    consume();
    multiapp::on_start(2);
    STATES[2] = 4;
    multiapp::refresh(wm::g());
    if multiapp::pick(wm::g()) != 0 { return fail(b"background poll resumed"); }
    STATES[2] = 7;
    if multiapp::pick(wm::g()) != 2 { return fail(b"held app stalled in background"); }
    STATES[2] = 4;
    wm::g().quit = true;
    if multiapp::pick(wm::g()) != 2 { return fail(b"shutdown poll stalled"); }
    wm::g().quit = false;
    let mut key: GuiEvent = core::mem::zeroed();
    key.kind = GUI_EV_KEY;
    for k in [10, 11] {
        key.payload[0] = k;
        ring::append(wm::g(), 0, &key);
    }
    if multiapp::pick(wm::g()) != 0 { return fail(b"background consumed input"); }
    wm::g().bring_to_front(0);
    multiapp::refresh(wm::g());
    if multiapp::pick(wm::g()) != 2 || call(2, 0, 2) != 2
        || event(0).payload[0] != 10 || event(1).payload[0] != 11 { return fail(b"input order changed"); }
    consume();
    if multiapp::pick(wm::g()) != 2 { return fail(b"foreground poll stalled"); }
    CHILD = 4;
    STATES[4] = 7;
    multiapp::refresh(wm::g());
    wm::activate_index(wm::g(), 1);
    if wm::g().front_owner() != 2 || !crate::modal::is_open() { return fail(b"held child allowed switch"); }
    crate::modal::reset();
    // Keep the terminal ready across successive WM cycles.
    multiapp::on_start(4);
    STATES[2] = 2;
    ring::append(wm::g(), 0, &key);
    if multiapp::pick(wm::g()) != 2 { return fail(b"held repeated after start"); }
    multiapp::mark_resumed(2);
    multiapp::note_parked(2, None);
    let before = HALTS;
    for _ in 0..4 {
        if multiapp::pick(wm::g()) != 4 { return fail(b"held child starved"); }
        multiapp::mark_resumed(4);
        multiapp::note_parked(4, None);
        HALTS += 1;
        if multiapp::pick(wm::g()) != 2 { return fail(b"terminal starved"); }
        multiapp::mark_resumed(2);
        multiapp::note_parked(2, None);
    }
    CHILD = 0;
    multiapp::refresh(wm::g());
    if multiapp::pick(wm::g()) != 2 { return fail(b"background held jumped queue"); }
    CHILD = 4;
    multiapp::refresh(wm::g());
    STATES[4] = 4;
    if multiapp::pick(wm::g()) != 2 { return fail(b"ordinary poll jumped queue"); }
    HALTS = before;
    consume();
    if !wm::may_leave(wm::g(), 3) { return fail(b"released child blocked switch"); }
    CHILD = 0;
    wm::g().bring_to_front(1);
    multiapp::refresh(wm::g());
    STATES[2] = 2;
    crate::timer::set(wm::g(), 2, id, 1, 1, false, 0);
    call(2, 0, 2);
    if events(GUI_EV_TIMER) != 0 { return fail(b"background timer fired"); }
    wm::g().bring_to_front(0);
    call(2, 0, 2);
    if events(GUI_EV_TIMER) != 1 { return fail(b"foreground timer missing"); }
    consume();
    wm::g().bring_to_front(1);
    multiapp::reset();
    multiapp::on_start(4);
    if multiapp::pick(wm::g()) != 4 { return fail(b"windowless app stalled"); }
    if !multiapp::resume_one(wm::g()) || KILLED != 4 || multiapp::is_tracked(4)
        || !crate::modal::is_open() { return fail(b"slotless poll not ended"); }
    crate::modal::reset();
    KILLED = 0;
    STATES = [0; 6];
    multiapp::reset();
    0
}

#[no_mangle]
extern "C" fn unicode_to_ank(cp: u32) -> u8 {
    if cp < 128 { cp as u8 } else { 0 }
}
