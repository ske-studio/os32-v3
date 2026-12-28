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
    unsafe extern "C" fn mouse_state(out: *mut os32api::av::IN2_MouseState) -> i32 {
        (*out).wheel = 0;
        0
    }
    api.in2_mouse_state = mouse_state;
    extern "C" fn feed(_: i32) -> i32 {
        0
    }
    extern "C" fn inactive() -> i32 {
        0
    }
    api.ime_feed_key = feed;
    api.ime_is_active = inactive;

    static mut T: MaybeUninit<WmGfx> = MaybeUninit::uninit();
    let t = table(&mut *ptr::addr_of_mut!(T));
    t.bind_window = bind;
    t.unbind_window = drop_window;
    configure(api, t);
    os32api::os32_init(api);
    *OWNER.0.get() = Some(Gx {
        card: false,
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
    cases()
}

#[no_mangle]
static __os32_aux: usize = 0;

// Unused drawing and font services must never run in the wire cases.
macro_rules! traps {
    ($($f:ident),*) => { $(#[no_mangle] extern "C" fn $f() -> ! { loop {} })* };
}
traps!(gfx2_draw_cursor_image, gfx2_draw_cursor_move, gfx2_draw_cursor_show);
// These WM-only fixtures leave the LAN transport disabled.
traps!(lanbench_start, lanbench_step, lanbench_active, lanbench_report, lanbench_cancel);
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
