//! ホイールは焦点を変えず、ポインタの下へ配る。
use crate::{excl, input, kbdnav, modal, ring, startmenu, taskbar, wm::GuiState};

pub const GUI_WHEEL_LINES: i32 = 3;

#[derive(Debug, PartialEq)]
pub enum Dest { Drop, Hold, Modal, Menu, App(usize) }

#[derive(Default)]
pub struct Scene {
    pub gated: bool,
    pub busy: bool,
    pub wm_ui: bool,
    pub modal: Option<bool>,
    pub menu: Option<bool>,
    pub taskbar: bool,
    pub hit: Option<(usize, bool)>,
}

pub fn route(s: &Scene) -> Dest {
    if s.gated || s.busy {
        return Dest::Drop;
    }
    if let Some(over) = s.modal {
        return if !s.wm_ui { Dest::Hold } else if over { Dest::Modal } else { Dest::Drop };
    }
    if let Some(over) = s.menu {
        return if !s.wm_ui { Dest::Hold } else if over { Dest::Menu } else { Dest::Drop };
    }
    match s.hit {
        Some((i, true)) if !s.taskbar => Dest::App(i),
        _ => Dest::Drop,
    }
}

pub fn read(st: &mut GuiState) {
    let mut mouse = os32api::av::IN2_MouseState { dx: 0, dy: 0, buttons: 0, wheel: 0 };
    if unsafe { (os32api::api().in2_mouse_state)(&mut mouse) } == 0 {
        st.wheel_acc += mouse.wheel;
    }
}

pub fn discard(st: &mut GuiState) {
    read(st);
    st.wheel_acc = 0;
}

pub fn dispatch(st: &mut GuiState, ctx: input::Ctx, mx: i32, my: i32, gated: bool) {
    if st.wheel_acc == 0 {
        return;
    }
    if !gated && !modal::is_open() {
        if let Some(i) = st.front_popup() {
            kbdnav::request_close(st, i);
            st.wheel_acc = 0;
            return;
        }
    }
    let dest = route(&Scene {
        gated,
        busy: st.drag_index >= 0 || kbdnav::kmove_busy(st),
        wm_ui: ctx.wm_ui(),
        modal: modal::is_open().then(|| modal::over_list(mx, my)),
        menu: startmenu::is_open().then(|| startmenu::rect().contains(mx, my)),
        taskbar: taskbar::hit(st, mx, my),
        hit: st.hit_window(mx, my).map(|i| (i, st.windows[i].client_rect_screen().contains(mx, my))),
    });
    let lines = st.wheel_acc * GUI_WHEEL_LINES;
    match dest {
        Dest::Hold => return,
        Dest::Drop => {}
        Dest::Modal => modal::on_wheel(st, mx, my, lines),
        Dest::Menu => startmenu::on_wheel(st, lines),
        Dest::App(i) => {
            // 押下の台帳には載せず、離しの再送を追い越さない。
            if !excl::retry_pending(st, i) {
                if let Some(t) = input::target_of(st, st.windows[i].id(i)) {
                    let serial = input::next_serial(st, t.slot);
                    let ev = ring::ev_wheel(t.win_id, (mx - t.cox) as i16, (my - t.coy) as i16,
                                            lines as i16, serial);
                    excl::append_delivery(st, t.slot, &ev);
                }
            }
        }
    }
    st.wheel_acc = 0;
}
