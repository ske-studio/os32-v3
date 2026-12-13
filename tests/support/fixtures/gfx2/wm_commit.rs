include!("wm_wire.rs");

traps!(gfx2_draw_copy, gfx2_draw_fill, gfx2_draw_line,
       gfx2_draw_palette, os32_resident_sbrk_stats, unicode_to_ank);

// カーソルの下地の復元 → 転送 → 退避 → 2 色の描画 → 確定。
static mut CURSOR_STEP: usize = 0;
#[no_mangle]
unsafe extern "C" fn gfx2_draw_put(_: *mut GXSurface, _: GXRect, _: *const core::ffi::c_void, _: u32) -> i32 {
    WRONG |= CURSOR_STEP != 1 || COPIES != 0;
    CURSOR_STEP += 1;
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_get(_: *mut GXSurface, _: GXRect, _: *mut core::ffi::c_void, _: u32) -> i32 {
    WRONG |= CURSOR_STEP != 2 || PRESENTS != 1;
    CURSOR_STEP += 1;
    0
}
#[no_mangle]
unsafe extern "C" fn gfx2_draw_mono(_: *mut GXSurface, _: GXRect, _: *const core::ffi::c_void,
                                   _: u32, _: os32api::gfx2::GXColor, _: *const os32api::gfx2::GXColor) -> i32 {
    CURSOR_STEP += 1;
    0
}

const WHOLE: Rect = Rect { x: 0, y: 0, w: 576, h: 384 };
const BAD: i32 = OS32_ERR_INVAL;
static mut ORIGIN_X: i32 = 12;
static mut WINDOW: u32 = 0;
static mut COPIES: usize = 0;
static mut PRESENTS: usize = 0;
static mut FLUSHES: usize = 0;
static mut AFTER_COLOR: (RectSet, RectSet) = (RectSet::EMPTY, RectSet::EMPTY);
static mut COLORS: usize = 0;
static mut FAIL_COPY: usize = 0;
static mut FAIL_PRESENT: usize = 0;
static mut FAIL_FLUSH: bool = false;
static mut SOURCE: [Rect; 16] = [Rect::EMPTY; 16];
static mut WRONG: bool = false;
static mut PIXEL: Rect = Rect::EMPTY;
static mut FRONT: u8 = 0;
static mut SURFACE: u8 = 0;

fn same(a: Rect, b: Rect) -> bool {
    (a.x, a.y, a.w, a.h) == (b.x, b.y, b.w, b.h)
}

unsafe extern "C" fn copy(id: u32, src: GXRect, x: i32, y: i32) -> i32 {
    WRONG |= id != WINDOW || (x, y) != (src.x + ORIGIN_X, src.y + 30)
        || COPIES != PRESENTS || FLUSHES != if CURSOR_STEP == 2 { 2 } else { 1 };
    SOURCE[COPIES] = Rect::new(src.x, src.y, src.w, src.h);
    COPIES += 1;
    if COPIES == FAIL_COPY { RC } else { 0 }
}

#[no_mangle]
unsafe extern "C" fn gfx2_draw_present(_: *mut GX, r: *const GXRect) -> i32 {
    if CURSOR_STEP == 5 {
        WRONG |= !same(Rect::new((*r).x, (*r).y, (*r).w, (*r).h), crate::cursor::rect(wm::g()));
        CURSOR_STEP += 1;
        return 0;
    }
    PRESENTS += 1;
    let dst = Rect::new((*r).x, (*r).y, (*r).w, (*r).h);
    WRONG |= PRESENTS != COPIES || !same(dst, SOURCE[PRESENTS-1].translate(ORIGIN_X, 30));
    if PRESENTS == FAIL_PRESENT { return BAD; }
    let pixel = PIXEL;
    if dst.intersects(&pixel) { FRONT = SURFACE; }
    0
}

#[no_mangle]
unsafe extern "C" fn gfx2_draw_flush(_: *mut GX) -> i32 {
    FLUSHES += 1;
    if FAIL_FLUSH { BAD } else { 0 }
}

fn configure(_api: &mut KernelAPI, t: &mut WmGfx) {
    unsafe extern "C" fn get(_: u32, _: u32, _: u32, _: *mut u32) -> i32 { 0 }
    unsafe extern "C" fn color(a: u32, n: u32, rgb: *const u32) -> i32 {
        COLORS += 1;
        WRONG |= a != 7 || n != 16 || (COLORS == 1 && (*rgb == 0 || FLUSHES != 1));
        let win = &wm::g().windows[0];
        AFTER_COLOR = (win.issued, win.dirty);
        0
    }
    t.palette_get = get;
    t.palette_replace = color;
    t.copy_window = copy;
}

unsafe fn reset() {
    COPIES = 0;
    PRESENTS = 0;
    FLUSHES = 0;
    FAIL_COPY = 0;
    FAIL_PRESENT = 0;
    FAIL_FLUSH = false;
    RC = BAD;
}

unsafe fn create(x: i16, y: i16, w: i16, h: i16) -> u32 {
    let mut spec: GuiWinSpec = core::mem::zeroed();
    spec.rect = GuiRect16 { x, y, w, h };
    slot::req_ptr(wm::g(), 0).cast_mut().cast::<GuiWinSpec>().write_unaligned(spec);
    call(16, 0, 2) as u32
}

unsafe fn scroll(dx: i16, dy: i16) -> i32 {
    let r = crate::reqs::GuiReqScroll {
        window: WINDOW, rect: GuiRect16 { x: 0, y: 0, w: 576, h: 384 }, dx, dy,
    };
    slot::req_ptr(wm::g(), 0).cast_mut().cast::<crate::reqs::GuiReqScroll>().write_unaligned(r);
    call(82, 0, 2)
}

unsafe fn poll() -> bool {
    let mut h = slot::read_header(wm::g(), 0);
    h.ring_head = h.ring_tail;
    slot::write_header(wm::g(), 0, &h);
    call(2, 0, 2) > 0 && events(GUI_EV_PAINT) > 0
}

unsafe fn poll_band(expected: Rect) -> bool {
    if !poll() || events(GUI_EV_PAINT) != 1 { return false; }
    let h = slot::read_header(wm::g(), 0);
    let p = slot::ring_ptr(wm::g(), 0).cast::<GuiEvent>();
    (h.ring_head..h.ring_tail).any(|i| {
        let ev = p.add(i as usize).read_unaligned();
        let r = ev.payload.as_ptr().cast::<GuiRect16>().read_unaligned();
        ev.kind == GUI_EV_PAINT && ev.window == WINDOW &&
            same(Rect::new(r.x as i32, r.y as i32, r.w as i32, r.h as i32), expected)
    })
}

fn issued(rects: &[Rect]) {
    let w = &mut wm::g().windows[0];
    w.dirty.clear();
    w.issued.clear();
    for &r in rects { w.issued.push(r); }
    wm::g().screen_dirty.clear();
}

unsafe fn cases() -> i32 {
    if call(1, 3, 2) != 0 || call(1, 3, 3) != 1 { return 30; }
    wm::g().cursor.x = 640;
    let id = create(10, 10, 580, 406);
    WINDOW = id;
    let req = slot::req_ptr(wm::g(), 0).cast_mut();
    let binding = [id, 7, 9, 11, 13, 576, 384];
    req.cast::<[u32; 7]>().write_unaligned(binding);
    if call(26, 0, 2) != 0 || !poll() { return 31; }
    let commit = || call(4, id, 2);
    if call(4, 0, 2) != BAD || call(4, id, 3) != BAD || COPIES != 0 { return 32; }
    // 初回の全面 PAINT を未読のまま、欄 29 で同世代の面を失効させる。
    RC = OS32_ERR_STALE;
    FAIL_COPY = 1;
    if commit() != RC || DROPS != 1 || events(GUI_EV_PAINT) != 1 { return 70; }
    reset();
    RC = 0;
    req.cast::<[u32; 7]>().write_unaligned([id, 7, 9, 12, 14, 576, 384]);
    if call(26, 0, 2) != 0 || !full(576,384) { return 71; }
    if !wm::g().windows[0].issued.is_empty() || commit() != 0 || COPIES != 0 { return 72; }
    if events(GUI_EV_PAINT) != 0 || !poll_band(WHOLE) { return 73; }
    reset();
    FAIL_FLUSH = true;
    if commit() != BAD || COPIES != 0 || PRESENTS != 0 { return 33; }

    // PAINT の後に前面窓を置く。上・下・左・右の順で確定。
    let top = create(140, 126, 96, 64);
    reset();
    let pieces = [Rect::new(0,0,576,96), Rect::new(0,160,576,224),
                  Rect::new(0,96,128,64), Rect::new(224,96,352,64)];
    if commit() != 0 || PRESENTS != 4 || WRONG ||
        (0..4).any(|i| !same(SOURCE[i], pieces[i])) { return 34; }
    let a = Rect::new(0,0,32,32);
    let b = Rect::new(64,0,32,32);
    let c = Rect::new(256,0,32,32);
    issued(&[Rect::new(128,96,96,64)]);
    reset();
    if commit() != 0 || COPIES != 0 || !wm::g().windows[0].issued.is_empty()
        || !wm::g().windows[0].dirty.is_empty() { return 35; }

    issued(&[a,b,c]);
    reset();
    FAIL_COPY = 2;
    let paints = events(GUI_EV_PAINT);
    if commit() != BAD || COPIES != 2 || PRESENTS != 1 || WRONG { return 36; }
    let w = &wm::g().windows[0];
    if w.issued.len != 2 || !same(w.issued.rects[0], b) || !same(w.issued.rects[1], c)
        || !w.dirty.is_empty() || !wm::g().screen_dirty.is_empty()
        || events(GUI_EV_PAINT) != paints { return 37; }
    reset();
    if commit() != 0 || PRESENTS != 2 || !same(SOURCE[0], b) || !same(SOURCE[1], c) { return 38; }

    for present in [false, true] {
        issued(&[WHOLE, c]);
        reset();
        if present { FAIL_PRESENT = 2; } else { FAIL_COPY = 2; }
        if commit() != BAD || COPIES != 2 || PRESENTS != 1 + present as usize { return 39; }
        let left = &wm::g().windows[0].issued;
        if left.len != 4 || !(0..3).all(|i| same(left.rects[i], pieces[i+1]))
            || !same(left.rects[3], c) { return 40; }
        reset();
        if commit() != 0 || PRESENTS != 4 || WRONG ||
            !(0..3).all(|i| same(SOURCE[i], pieces[i+1])) || !same(SOURCE[3], c) { return 41; }
    }

    // 1 画素だけ重なる。次の断片が失敗してもカーソルを戻す。
    for fail in [false, true] {
        issued(&[Rect::new(0,0,1,1), b][..1 + fail as usize]);
        reset();
        wm::g().cursor.x = 12;
        wm::g().cursor.y = 30;
        wm::g().cursor.shown = true;
        CURSOR_STEP = 1;
        if fail { FAIL_COPY = 2; }
        let expected = if fail { BAD } else { 0 };
        if commit() != expected || WRONG || CURSOR_STEP != 6 || !wm::g().cursor.shown { return 61; }
        CURSOR_STEP = 0;
        wm::g().cursor.shown = false;
        wm::g().cursor.x = 640;
    }

    // 先頭が 3 断片、または 2 要素目が 4 断片。後者も転送前に拒否する。
    for second in [false, true] {
        let mut list = [a; 16];
        list[second as usize] = if second { WHOLE } else { Rect::new(0,0,576,160) };
        issued(&list);
        current().lease_mask = 1;
        let rgb = [GuiRgb { r: 1 + second as u8, g: 0, b: 0 }; 16];
        req.cast::<GuiReqLease>().write_unaligned(GuiReqLease { first: 0, count: 1, rgb });
        if call(7, 0, 2) != 0 { return 41; }
        COLORS = 0;
        reset();
        if commit() != OS32_ERR_NOSPC || COPIES != 0 || PRESENTS != 0 || WRONG || COLORS != 1 { return 42; }
        let w = &wm::g().windows[0];
        let (before, dirty) = AFTER_COLOR;
        let unchanged = |x: &RectSet, y: &RectSet| x.len == y.len &&
            (0..x.len).all(|i| same(x.rects[i], y.rects[i]));
        if before.len != 16 || !unchanged(&before, &w.issued) || !unchanged(&dirty, &w.dirty) {
            return 43;
        }
    }
    reset();
    RC = 0;
    wm::g().windows[0].maximized = true;
    req.cast::<[u32; 7]>().write_unaligned(binding);
    if call(19, 0, 2) != 0 || !full(576,384) || !wm::g().windows[0].issued.is_empty()
        || !wm::g().windows[0].maximized || !same(wm::g().windows[0].outer(), Rect::new(10,10,580,406))
        || !poll() || commit() != 0 || PRESENTS != 4 { return 44; }
    req.cast::<GuiReqLease>().write_unaligned(core::mem::zeroed());
    if call(7, 0, 2) != 0 || crate::lease::reconcile(wm::g()) != 0 { return 45; }
    if call(17, top, 2) != 0 { return 45; }

    for (dx,dy,dst,band) in [
        (32,0,Rect::new(32,0,544,384),Rect::new(0,0,32,384)),
        (0,-32,Rect::new(0,0,576,352),Rect::new(0,352,576,32)),
    ] {
        issued(&[]);
        reset();
        if scroll(dx,dy) != 0 || WRONG || PRESENTS != 1 || !same(SOURCE[0], dst)
            || !poll_band(band) { return 46; }
    }
    // op18 で client の右端を 36 画素だけ画面外へ移す。
    let move_to = |x| {
        req.cast::<crate::reqs::GuiReqWinMove>().write_unaligned(crate::reqs::GuiReqWinMove { window: id, x, y: 10 });
        ORIGIN_X = x as i32 + 2;
        call(18, 0, 2)
    };
    issued(&[]);
    reset();
    if move_to(98) != 0 || !poll_band(Rect::new(0,0,540,384)) || commit() != 0
        || PRESENTS != 1 || WRONG || !same(SOURCE[0], Rect::new(0,0,540,384)) { return 59; }
    reset();
    if scroll(32,0) != 0 || PRESENTS != 1 || WRONG || !same(SOURCE[0], Rect::new(32,0,508,384))
        || !poll_band(Rect::new(0,0,32,384)) || move_to(10) != 0 { return 60; }

    issued(&[Rect::new(0,0,32,384)]);
    reset();
    if scroll(32,0) != 0 || PRESENTS != 1 || !same(SOURCE[0],Rect::new(64,0,512,384))
        || wm::g().windows[0].issued.len != 1 { return 47; }
    for present in [false,true] {
        issued(&[]);
        reset();
        if present { FAIL_PRESENT = 1; } else { FAIL_COPY = 1; }
        if scroll(32,0) != BAD || !full(576,384) { return 48; }
    }
    issued(&[]);
    for k in 0..6 { wm::g().windows[0].issued.push(Rect::new(100, 20+k*48, 32, 32)); }
    reset();
    if scroll(1,0) != 0 || COPIES != 0 || !full(576,384) || !poll() { return 49; }

    issued(&[]);
    reset();
    RC = OS32_ERR_STALE;
    FAIL_COPY = 1;
    if scroll(1,0) != OS32_ERR_STALE || DROPS != 2 || !full(576,384)
        || wm::g().windows[0].bind.bound || !wm::g().windows[0].bind.wake { return 57; }
    RC = 0;
    req.cast::<[u32; 7]>().write_unaligned(binding);
    if call(26, 0, 2) != 0 { return 58; }

    // 5 個の穴で 16 断片。メニューを出した時だけ容量を超える。
    for k in 0..5 { create(112, 60+k*50, 60, 30); }
    if wm::g().windows[0].vis_capped { return 50; }
    crate::startmenu::open_context(wm::g(), 212, 320);
    let w = &wm::g().windows[0];
    if !w.vis_capped { return 51; }
    let Some(lost) = (0..5).map(|k| Rect::new(400, 32+k*50, 1, 1))
        .find(|r| !w.vis.as_slice().iter().any(|v| v.intersects(r))) else { return 52; };
    PIXEL = lost.translate(12,30);
    issued(&[lost]);
    reset();
    if commit() != 0 || COPIES != 0 || wm::g().windows[0].dirty.is_empty() { return 53; }
    reset();
    SURFACE = 9;
    if !poll() || commit() != 0 || FRONT != 9 || WRONG { return 54; }

    issued(&[a]);
    reset();
    RC = OS32_ERR_STALE;
    FAIL_COPY = 1;
    if commit() != RC || DROPS != 3 || wm::g().windows[0].bind.bound
        || !wm::g().windows[0].bind.wake { return 55; }
    reset();
    if commit() != OS32_ERR_STALE || scroll(1,0) != OS32_ERR_STALE || COPIES != 0
        || call(5,0,2) != 0 { return 56; }
    0
}
