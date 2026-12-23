// Run the editor callbacks with the real document and a recording UI.
extern crate self as libos32gui;
mod textcore;
mod doc;
use os32api::gui::proto::*;
static mut DOC: doc::Doc = doc::Doc::NEW;
fn doc() -> &'static mut doc::Doc { unsafe { &mut *core::ptr::addr_of_mut!(DOC) } }
struct Ui(bool);
impl Ui { fn quit(&mut self) { self.0 = true; } }
mod m { pub const SAVE_CHANGES: () = (); }
fn tr(_: ()) -> &'static [u8] { b"?" }
mod modal {
    pub const MODAL_VALUE_MAX: usize = 255;
    pub struct Response { pub result: i16, pub copied: usize }
    pub fn modal_open(_: u32, kind: u16, _: &[u8]) -> Result<u16, ()> {
        assert_eq!(kind, 5);
        Ok(7)
    }
    pub fn modal_result(id: u16, _: &mut [u8]) -> Result<Response, ()> {
        assert_eq!(id, 7);
        Ok(Response { result: 0, copied: 0 })
    }
}
struct Editor { pending: u8, dialog: u16, closing: bool }
impl Editor {
    fn win_id(&self) -> u32 { 1 }
    fn repaint_all(&self) {}
    fn save_now(&self) { panic!("unexpected save") }
    fn set_path(&self, _: &[u8]) { unreachable!() }
    fn open_path(&self, _: &[u8]) { unreachable!() }
    fn refresh(&self) { unreachable!() }
}
#[test]
fn cancel_close() {
    let mut ui = Ui(false);
    let mut editor = Editor { pending: PEND_NONE, dialog: 0, closing: true };
    doc().reset();
    let text = "書きかけ".as_bytes();
    doc().insert(text);
    editor.request_close(&mut ui);
    assert_eq!(editor.dialog, 7);
    editor.on_modal(&mut ui, 7, 0);
    assert!(!ui.0 && !editor.closing, "cancel keeps editor open");
    assert_eq!(editor.pending, PEND_NONE);
    assert!(doc().dirty);
    assert_eq!(doc().line(0), text);
}
