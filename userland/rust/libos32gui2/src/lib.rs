#![no_std]
use core::ffi::c_void;
use libos32gui_stub::{client, draw::*, App, Ui, WidgetId, Window, WindowSpec};
use os32api::gui::{
    menu::{self, Item, BORDER, ITEM_H},
    stub::AppVTable,
    *,
};

core::arch::global_asm!(
    r#"
.section .shlib_hdr,"a",@progbits
.globl __os32_shlib_header
__os32_shlib_header:
.long 0x42494C53,1,3,__shlib_data_start,__shlib_data_pages,__shlib_text_pages,0,0
.long gui2_init,gui2_run,gui2_menu_open
.text
"#
);

#[no_mangle]
pub extern "C" fn gui2_init(api: *mut os32api::KernelAPI) -> i32 {
    os32api::os32_init(api);
    stub::bind_only();
    0
}

const MENU: u32 = 0x8000;
struct Popup {
    window: Window,
    items: [Item; 16],
    count: usize,
    selected: usize,
}

// 1 アプリに 1 枚。アプリへ戻る前に借用を終える。
static mut POPUP: Option<Popup> = None;
fn popup() -> &'static mut Option<Popup> {
    unsafe { &mut *core::ptr::addr_of_mut!(POPUP) }
}

#[no_mangle]
pub unsafe extern "C" fn gui2_menu_open(
    parent: u32,
    x: i32,
    y: i32,
    ptr: *const Item,
    n: usize,
) -> i32 {
    if popup().is_some() {
        return OS32_ERR_FULL;
    }
    let items = core::slice::from_raw_parts(ptr, n);
    let selected = match menu::first(items) {
        Ok(i) => i,
        Err(e) => return e,
    };
    let r = match client::win_client_rect(parent) {
        Ok(r) => r,
        Err(e) => return e.code(),
    };
    let width = items
        .iter()
        .fold(160, |w, i| w.max(measure_text(&i.label).0 + 16));
    let rect = Rect::new(
        (r.x as i32 + x) as i16,
        (r.y as i32 + y) as i16,
        width as i16,
        (n as i32 * ITEM_H + BORDER * 2) as i16,
    );
    let spec = WindowSpec::new(b"", rect).flags(GUI_WF_POPUP);
    let window = match Window::create(&spec) {
        Ok(w) => w,
        Err(e) => return e.code(),
    };
    let mut p = Popup {
        window,
        items: [Item::EMPTY; 16],
        count: n,
        selected,
    };
    p.items[..n].copy_from_slice(items);
    if let Err(e) = p.window.show(true) {
        return e.code();
    }
    *popup() = Some(p);
    MENU as i32
}

impl Popup {
    fn key(&mut self, scan: u8) -> Option<u8> {
        let enabled = |i: usize| self.items[i].enabled();
        self.selected = match scan {
            0x00 | 0x3b => return Some(0),
            0x1c | 0x34 => return Some(self.items[self.selected].id),
            0x36 | 0x3e => menu::cursor(0, 0, self.count, enabled),
            0x37 => menu::cursor(self.count, -1, self.count, enabled),
            0x3a => menu::cursor(self.selected, -1, self.count, enabled),
            0x3d => menu::cursor(self.selected, 1, self.count, enabled),
            _ => return None,
        };
        let _ = self.window.invalidate_all();
        None
    }

    fn paint(&self, s: SurfaceId) {
        let r = self.window.client_rect();
        let (w, h) = (r.w as i32, r.h as i32);
        fill_rect(s, r, Style::new(GUI_COLOR_TEXT, GUI_COLOR_FACE));
        draw_rect(s, r, Style::pen(GUI_COLOR_TEXT));
        hline(s, 1, 1, w - 2, Style::pen(GUI_COLOR_LIGHT));
        vline(s, 1, 1, h - 2, Style::pen(GUI_COLOR_LIGHT));
        hline(s, 1, h - 2, w - 2, Style::pen(GUI_COLOR_SHADOW));
        vline(s, w - 2, 1, h - 2, Style::pen(GUI_COLOR_SHADOW));
        for (row, item) in self.items[..self.count].iter().enumerate() {
            let y = BORDER + row as i32 * ITEM_H;
            if item.separator {
                hline(
                    s,
                    BORDER + 4,
                    y + ITEM_H / 2,
                    w - 2 * BORDER - 8,
                    Style::pen(GUI_COLOR_SHADOW),
                );
                continue;
            }
            let style = if row == self.selected {
                Style::new(GUI_COLOR_SEL_TEXT, GUI_COLOR_SEL_BG)
            } else {
                Style::new(
                    if item.enabled() {
                        GUI_COLOR_TEXT
                    } else {
                        GUI_COLOR_SHADOW
                    },
                    GUI_COLOR_FACE,
                )
            };
            fill_rect(
                s,
                Rect::new(
                    BORDER as i16,
                    y as i16,
                    (w - 2 * BORDER) as i16,
                    ITEM_H as i16,
                ),
                style,
            );
            text(s, BORDER + 4, y + 1, &item.label, style);
        }
    }
}

struct Relay<'a> {
    v: &'a AppVTable,
    app: *mut c_void,
}

fn own(id: u32) -> bool {
    popup().as_ref().is_some_and(|p| p.window.id() == id)
}

impl Relay<'_> {
    fn finish(&self, ui: &mut Ui, result: u8) {
        let _ = popup().as_ref().unwrap().window.show(false);
        *popup() = None;
        (self.v.on_modal)(self.app, ui, MENU, result as i32);
    }
}

impl App for Relay<'_> {
    fn on_raw(&mut self, ui: &mut Ui, ev: &GuiEvent) {
        if !own(ev.window) {
            (self.v.on_raw)(self.app, ui, ev);
            return;
        }
        if ev.kind == GUI_EV_BUTTON && ev.sub != 0 {
            let b = ev.button();
            let p = popup().as_ref().unwrap();
            let result = menu::pressed(&p.items[..p.count], p.window.client_rect().w as i32,
                                       b.button, b.x as i32, b.y as i32);
            if let Some(id) = result {
                self.finish(ui, id);
            }
        }
    }
    fn on_close(&mut self, ui: &mut Ui, w: u32) {
        if own(w) {
            self.finish(ui, 0);
        } else {
            (self.v.on_close)(self.app, ui, w);
        }
    }
    fn on_focus(&mut self, ui: &mut Ui, w: u32, active: bool) {
        if !own(w) {
            (self.v.on_focus)(self.app, ui, w, active as u32);
        } else if !active {
            self.finish(ui, 0);
        }
    }
    fn on_key(&mut self, ui: &mut Ui, w: u32, scan: u8, ch: u8, mods: u8, down: bool) {
        if !own(w) {
            (self.v.on_key)(self.app, ui, w, scan as _, ch as _, mods as _, down as _);
        } else if down {
            let result = popup().as_mut().unwrap().key(scan);
            if let Some(id) = result {
                self.finish(ui, id);
            }
        }
    }
    fn on_paint(&mut self, ui: &mut Ui, w: u32, s: SurfaceId, r: Rect) {
        if own(w) {
            popup().as_ref().unwrap().paint(s);
        } else {
            (self.v.on_paint)(self.app, ui, w, s.0, r);
        }
    }
    fn on_click(&mut self, u: &mut Ui, w: WidgetId) {
        (self.v.on_click)(self.app, u, w.raw())
    }
    fn on_toggled(&mut self, u: &mut Ui, w: WidgetId, b: bool) {
        (self.v.on_toggled)(self.app, u, w.raw(), b as _)
    }
    fn on_text_changed(&mut self, u: &mut Ui, w: WidgetId) {
        (self.v.on_text_changed)(self.app, u, w.raw())
    }
    fn on_select(&mut self, u: &mut Ui, w: WidgetId, i: i32) {
        (self.v.on_select)(self.app, u, w.raw(), i)
    }
    fn on_widget_focus(&mut self, u: &mut Ui, w: WidgetId) {
        (self.v.on_widget_focus)(self.app, u, w.raw())
    }
    fn on_timer(&mut self, u: &mut Ui, w: u32, i: u8) {
        if !own(w) {
            (self.v.on_timer)(self.app, u, w, i as _)
        }
    }
    fn on_configure(&mut self, u: &mut Ui, w: u32) {
        if !own(w) {
            (self.v.on_configure)(self.app, u, w)
        }
    }
    fn on_palette(&mut self, u: &mut Ui, w: u32, b: bool) {
        if !own(w) {
            (self.v.on_palette)(self.app, u, w, b as _)
        }
    }
    fn on_modal(&mut self, u: &mut Ui, d: u16, r: i16) {
        (self.v.on_modal)(self.app, u, d as _, r as _)
    }
    fn on_quit(&mut self, u: &mut Ui, r: u8) {
        (self.v.on_quit)(self.app, u, r as _)
    }
    fn on_overflow(&mut self, u: &mut Ui, n: u16) {
        (self.v.on_overflow)(self.app, u, n as _)
    }
    fn after_commit(&mut self, u: &mut Ui) {
        (self.v.after_commit)(self.app, u)
    }
}

#[no_mangle]
pub unsafe extern "C" fn gui2_run(v: *const AppVTable, app: *mut c_void) -> i32 {
    libos32gui_stub::run(&mut Relay { v: &*v, app }).map_or_else(|e| e.code(), |_| 0)
}
