//! window.rs — ウィンドウの所有型 (契約 U1 / T4)。票 C2 作業 4。
//!
//! アプリは座標を持たない。位置と大きさは WM が決め、`Configure` で返ってくる
//! (`rect` は**クライアント矩形の画面絶対座標**)。この型はそれを受けて
//! 位置は窓の表に、描画先は原点 (0,0) の本人面に保つ。
//!
//! `Drop` で `OP_WIN_DESTROY` を送り、登録表とウィジェット木を落とす。破棄後の
//! ID は WM 側で `ERR_STALE` になり、こちらの登録表からも消えるので、古い
//! イベントは generation 不一致で捨てられる (契約 U2)。

use crate::client::{self, GuiResult};
use crate::uistate::{s, GUI_NONE};
use crate::widget::{self, WidgetId};
use os32api::gui::proto::{GuiRect16, GuiWinSpec, GUI_WF_DEFAULT};
use os32api::gui::types::{Rect, SurfaceId};

/* ================================================================ */
/*  spec (契約 U1) — title は 40B 固定                               */
/* ================================================================ */

/// `create_window` の指定。
#[derive(Clone, Copy)]
pub struct WindowSpec {
    inner: GuiWinSpec,
}

impl WindowSpec {
    /// タイトルと外枠矩形 (画面座標) から作る。タイトルは 39B で UTF-8 境界切り。
    pub fn new(title: &[u8], rect: Rect) -> WindowSpec {
        let mut t = [0u8; 40];
        let n = client::utf8_truncate(title, 39);
        let mut i = 0;
        while i < n {
            t[i] = title[i];
            i += 1;
        }
        WindowSpec {
            inner: GuiWinSpec {
                title: t,
                rect: GuiRect16 { x: rect.x, y: rect.y, w: rect.w, h: rect.h },
                flags: GUI_WF_DEFAULT,
                min_w: 0,
                min_h: 0,
            },
        }
    }

    /// `GUI_WF_*` を差し替える。
    pub fn flags(mut self, flags: u16) -> WindowSpec {
        self.inner.flags = flags;
        self
    }

    /// 最小の外枠サイズ。
    pub fn min_size(mut self, w: i16, h: i16) -> WindowSpec {
        self.inner.min_w = w;
        self.inner.min_h = h;
        self
    }
}

/* ================================================================ */
/*  所有型                                                           */
/* ================================================================ */

/// ウィンドウ 1 枚。`Drop` で WM へ `DESTROY` を送る (契約 T4)。
pub struct Window {
    id: u32,
}

/* ================================================================ */
/*  非所有の下請け (ジャンプ表 E_WINDOW_* の実体。票 C3)              */
/*                                                                  */
/*  所有型 `Window` はアプリ側 (スタブ) にあり、`Drop` で             */
/*  [`drop_window`] を呼ぶ。登録表・サーフェス・ウィジェット木は      */
/*  すべてライブラリの `.data`/`.bss` にある。                        */
/* ================================================================ */

/// ウィンドウを作り、クライアント面のサーフェスを用意する。戻り値は WindowId。
pub fn create_raw(spec: &GuiWinSpec) -> GuiResult<u32> {
    let id = client::request_create(spec)?;
    let result = register(id);
    if result.is_err() {
        unregister(id);
        let _ = client::win_destroy(id);
    }
    result
}

fn register(id: u32) -> GuiResult<u32> {
    let rect = client::win_client_rect(id)?;
    let slot = s().alloc_win().ok_or(client::GuiErr::FULL)?;
    s().windows[slot].id = id;
    bind_new(slot, id, rect.w, rect.h)?;
    let st = s();
    st.windows[slot].client = rect;
    /* 新しい窓は WM が最前面に置く (`z_add_top`)。W1 の `set_focus` は
     * 既に最前面なら `Focus` を出さないので、こちら側で初期値を入れておく
     * (**PM への申し送り**: 1 枚しか窓を持たないアプリは `Focus{in}` を
     * 一度も受け取らない)。後から届く `Focus{out}` で正しく落ちる。 */
    let mut k = 0;
    while k < st.windows.len() {
        if st.windows[k].used {
            st.windows[k].focused = k == slot;
        }
        k += 1;
    }
    Ok(id)
}

/// クライアント面のサーフェス (C1 の G API に渡す)。
pub fn surface_of(id: u32) -> SurfaceId {
    match s().win_slot(id) {
        Some(i) => s().windows[i].surface,
        None => SurfaceId::NULL,
    }
}

/// クライアント面の大きさ (ローカル原点 0,0)。
pub fn client_size_of(id: u32) -> (i16, i16) {
    match s().win_slot(id) {
        Some(i) => (s().windows[i].client.w, s().windows[i].client.h),
        None => (0, 0),
    }
}

/// ウィジェット木の根を差し替える (`row` / `column`)。既存の木は捨てる。
pub fn set_root_of(id: u32, root: WidgetId) -> GuiResult<()> {
    let slot = match s().win_slot(id) {
        Some(i) => i,
        None => return Err(client::GuiErr::STALE),
    };
    let old = s().windows[slot].root;
    if old != GUI_NONE {
        widget::free_tree(old as usize - 1);
    }
    let idx = match widget::resolve(root) {
        Some(i) => i,
        None => return Err(client::GuiErr::STALE),
    };
    s().windows[slot].root = (idx as u16) + 1;
    widget::assign_window(idx, id);
    s().windows[slot].focus = widget::first_focusable((idx as u16) + 1);
    relayout_of(id);
    Ok(())
}

/// 根から箱レイアウトを引き直し、全面を `invalidate` する (契約 U7)。
pub fn relayout_of(id: u32) {
    let slot = match s().win_slot(id) {
        Some(i) => i,
        None => return,
    };
    let root = s().windows[slot].root;
    let client = s().windows[slot].client;
    crate::layout::layout_window(root, client);
    let (w, h) = client_size_of(id);
    s().damage.push(id, Rect::new(0, 0, w, h));
}

/// 損傷を申告する (クライアントローカル)。描くのは次の `Paint`。
pub fn invalidate_of(id: u32, rect: Rect) {
    s().damage.push(id, rect);
}

/// WM からフォーカスを持っているか (`Focus{in}` の記録)。
pub fn is_focused_of(id: u32) -> bool {
    match s().win_slot(id) {
        Some(i) => s().windows[i].focused,
        None => false,
    }
}

/// 登録している全窓のクライアント面を申告する (T7b-b3: font の失効後の描き直し)。
pub fn invalidate_all_windows() {
    let st = s();
    let mut i = 0;
    while i < st.windows.len() {
        if st.windows[i].used {
            let id = st.windows[i].id;
            let c = st.windows[i].client;
            st.damage.push(id, Rect::new(0, 0, c.w, c.h));
        }
        i += 1;
    }
}

/// WM の DESTROY が成功してから本人面と登録を落とす。
pub fn drop_window(id: u32) {
    let _ = client::win_destroy(id);
}

impl Window {
    /// ウィンドウを作り、クライアント面のサーフェスを用意する。
    pub fn create(spec: &WindowSpec) -> GuiResult<Window> {
        Ok(Window { id: create_raw(&spec.inner)? })
    }

    /// WindowId (index:16 | generation:16)。
    #[inline]
    pub fn id(&self) -> u32 {
        self.id
    }

    /// クライアント面のサーフェス (C1 の G API に渡す)。
    pub fn surface(&self) -> SurfaceId {
        surface_of(self.id)
    }

    /// クライアント面の大きさ (ローカル原点 0,0)。
    pub fn client_size(&self) -> (i16, i16) {
        client_size_of(self.id)
    }

    /// クライアント面のローカル矩形。
    pub fn client_rect(&self) -> Rect {
        let (w, h) = self.client_size();
        Rect::new(0, 0, w, h)
    }

    /// ウィジェット木の根を差し替える (`row` / `column`)。既存の木は捨てる。
    pub fn set_root(&self, root: WidgetId) -> GuiResult<()> {
        set_root_of(self.id, root)
    }

    /// 根から箱レイアウトを引き直し、全面を `invalidate` する (契約 U7)。
    pub fn relayout(&self) {
        relayout_of(self.id)
    }

    /// 損傷を申告する (クライアントローカル)。描くのは次の `Paint`。
    /// 実際の `OP_INVALIDATE` は 1 周分をまとめて送る (契約 P。[`crate::app::run_vt`])。
    pub fn invalidate(&self, rect: Rect) -> GuiResult<()> {
        invalidate_of(self.id, rect);
        Ok(())
    }

    /// クライアント面の全面を申告する。
    pub fn invalidate_all(&self) -> GuiResult<()> {
        let (w, h) = self.client_size();
        self.invalidate(Rect::new(0, 0, w, h))
    }

    pub fn move_to(&self, x: i16, y: i16) -> GuiResult<()> {
        client::win_move(self.id, x, y)
    }

    pub fn resize(&self, w: i16, h: i16) -> GuiResult<()> {
        client::win_resize(self.id, w, h)
    }

    pub fn show(&self, visible: bool) -> GuiResult<()> {
        client::win_show(self.id, visible)
    }

    pub fn set_title(&self, title: &[u8]) -> GuiResult<()> {
        client::win_set_title(self.id, title)
    }

    pub fn raise(&self) -> GuiResult<()> {
        client::win_raise(self.id)
    }

    pub fn set_focus(&self) -> GuiResult<()> {
        client::win_set_focus(self.id)
    }

    /// FEP の候補窓の位置 (契約 U2a)。テキストボックスのフォーカス時に送る。
    pub fn set_text_cursor(&self, x: i16, y: i16, visible: bool) -> GuiResult<()> {
        client::win_set_text_cursor(self.id, x, y, visible)
    }

    /// WM からフォーカスを持っているか (`Focus{in}` の記録)。
    pub fn is_focused(&self) -> bool {
        is_focused_of(self.id)
    }
}

impl Drop for Window {
    fn drop(&mut self) {
        drop_window(self.id);
    }
}

/* ================================================================ */
/*  登録表の後始末 (Drop と `Quit` の両方から)                        */
/* ================================================================ */

/// 登録表から 1 枚落とす (サーフェスとウィジェット木も解放)。
pub fn unregister(id: u32) {
    let slot = match s().win_slot(id) {
        Some(i) => i,
        None => return,
    };
    let root = s().windows[slot].root;
    if root != GUI_NONE {
        widget::free_tree(root as usize - 1);
    }
    let surf = s().windows[slot].surface;
    if !surf.is_null() {
        crate::surface::destroy_surface(surf);
    }
    s().windows[slot] = crate::uistate::WinEnt::EMPTY;
}

use os32api::gfx2::{GXSurface, gfx2_draw_free};
use os32api::gui::proto::{GuiReqWinBind, GUI_OP_WIN_RESIZE};

pub(crate) fn bound_surface(id: u32) -> GuiResult<(usize, crate::gstate::SurfaceEnt)> {
    let surface = surface_of(id);
    let g = crate::gstate::st();
    let i = g.resolve(surface).ok_or(client::GuiErr::STALE)?;
    Ok((i, g.surfaces[i]))
}

fn bind(op: u32, window: u32, surf: *mut GXSurface, w: i16, h: i16) -> GuiResult<()> {
    let mut req = GuiReqWinBind { window, a: 0, ag: 0, sid: 0, sg: 0, w: w as u32, h: h as u32 };
    let rc = unsafe { crate::ffi::gx_bound_identity(surf, &mut req.a, &mut req.ag,
                                                     &mut req.sid, &mut req.sg) };
    if rc < 0 { return Err(client::GuiErr(rc)); }
    client::write_req(&req);
    client::call(op, 0).map(|_| ())
}

pub(crate) fn resubmit(id: u32) -> GuiResult<()> {
    let (_, ent) = bound_surface(id)?;
    bind(GUI_OP_WIN_RESIZE, id, ent.surf, ent.w, ent.h)
}

pub(crate) fn resize(id: u32, w: i16, h: i16) -> GuiResult<()> {
    exchange(id, w, h)?;
    let slot = s().win_slot(id).ok_or(client::GuiErr::STALE)?;
    let rect = s().windows[slot].client;
    on_configure(id, Rect::new(rect.x, rect.y, w, h));
    Ok(())
}

fn place(op: u32, id: u32, w: i16, h: i16) -> GuiResult<*mut GXSurface> {
    use os32api::gfx2::{gfx2_draw_fill, GXColor, GXRect, GX_COLOR_INDEX, GX_USAGE_CPU, GX_USAGE_REUSE};
    let attempt = |usage| {
        let surf = crate::surface::create(w, h, true, usage)?;
        let rect = GXRect { x: 0, y: 0, w: w.into(), h: h.into() };
        let black = GXColor { kind: GX_COLOR_INDEX, value: 0 };
        let rc = unsafe { gfx2_draw_fill(surf, rect, black) };
        let result = if rc < 0 { Err(client::GuiErr(rc)) } else { client::flush() };
        if let Err(err) = result.and_then(|_| bind(op, id, surf, w, h)) {
            unsafe { gfx2_draw_free(surf) };
            return Err(err);
        }
        Ok(surf)
    };
    match attempt(GX_USAGE_REUSE) {
        Err(client::GuiErr::INVAL | client::GuiErr::NOSYS) => attempt(GX_USAGE_CPU),
        result => result,
    }
}

fn exchange(id: u32, w: i16, h: i16) -> GuiResult<()> {
    let (i, old) = bound_surface(id)?;
    let surf = place(GUI_OP_WIN_RESIZE, id, w, h)?;
    crate::gstate::st().surfaces[i] = crate::gstate::SurfaceEnt { surf, w, h, ..old };
    unsafe { gfx2_draw_free(old.surf) };
    Ok(())
}

fn bind_new(slot: usize, id: u32, w: i16, h: i16) -> GuiResult<()> {
    use os32api::gui::proto::GUI_OP_WIN_BIND;
    let surf = place(GUI_OP_WIN_BIND, id, w, h)?;
    s().windows[slot].surface = crate::surface::add(surf, w, h, true)?;
    Ok(())
}

pub(crate) fn rebind(id: u32) -> GuiResult<()> {
    use os32api::gfx2::gfx2_draw_close;
    use os32api::gui::proto::{GuiReqWindow, GuiRespBindInfo, GUI_OP_WIN_BIND_INFO};
    client::write_req(&GuiReqWindow { window: id });
    client::call(GUI_OP_WIN_BIND_INFO, 0)?;
    let info = client::read_resp::<GuiRespBindInfo>();
    let g = crate::gstate::st();
    if (g.a, g.ag) != (info.a, info.ag) {
        if !g.gx.is_null() {
            // close が旧 GX の面を全部返す。古いポインタは再利用しない。
            unsafe { gfx2_draw_close(g.gx) };
            g.gx = core::ptr::null_mut();
            for i in 0..g.surfaces.len() {
                if g.surfaces[i].used { g.free(i); }
            }
            for win in &mut s().windows {
                if win.used { win.surface = SurfaceId::NULL; }
            }
            g.screen_valid = false;
        }
        g.gx = client::attach(info.a, info.fmt)?;
        g.a = info.a;
        g.ag = info.ag;
        g.fmt = info.fmt;
    }
    if info.bound != 0 { return Ok(()); }
    let (w, h) = (info.w as i16, info.h as i16);
    let slot = s().win_slot(id).ok_or(client::GuiErr::STALE)?;
    let old = s().windows[slot].surface;
    if !old.is_null() { crate::surface::destroy_surface(old); }
    bind_new(slot, id, w, h)?;
    client::invalidate(id, Rect::new(0, 0, w, h))
}

/// Configure の位置更新で BIND 済みの面を捨てない。
pub(crate) fn on_configure(id: u32, screen_rect: Rect) {
    let slot = match s().win_slot(id) {
        Some(i) => i,
        None => return,
    };
    let old = s().windows[slot].client;
    let same_size = old.w == screen_rect.w && old.h == screen_rect.h;
    s().windows[slot].client = screen_rect;
    if !same_size {
        s().windows[slot].size_changed = true;
        let root = s().windows[slot].root;
        crate::layout::layout_window(root, screen_rect);
    }
}

/// 登録済みのウィンドウ枚数。0 になったらアプリは終われる。
pub fn count() -> usize {
    let st = s();
    let mut n = 0;
    let mut i = 0;
    while i < st.windows.len() {
        if st.windows[i].used {
            n += 1;
        }
        i += 1;
    }
    n
}
