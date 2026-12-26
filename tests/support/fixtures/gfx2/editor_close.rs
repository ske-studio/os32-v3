// Exercise the editor's actual click/modal and file callbacks with a recording UI.
extern crate self as libos32gui;
mod textcore;
mod doc;
use os32api::{gui::proto::*, KernelAPI};
static mut DOC: doc::Doc = doc::Doc::NEW;
static mut LOAD: [u8; LOAD_CAP] = [0; LOAD_CAP];
fn doc() -> &'static mut doc::Doc { unsafe { &mut *core::ptr::addr_of_mut!(DOC) } }
fn load_buf() -> &'static mut [u8] { unsafe { &mut *core::ptr::addr_of_mut!(LOAD) } }
type WidgetId = u32;
struct Ui(bool);
impl Ui { fn quit(&mut self) { self.0 = true; } }
mod m {
    pub const SAVE_BEFORE_OPEN: () = (); pub const CONFIRM_OVERWRITE: () = ();
    pub const SAVE_CHANGES: () = (); pub const OPEN_FAILED: () = ();
    pub const TOO_LARGE: () = (); pub const SAVE_FAILED: () = ();
    pub const SAVE_ERROR: () = (); pub const SAVED: () = ();
    pub const SAVE_AS: () = (); pub const OPEN_FILE: () = ();
}
fn tr(_: ()) -> &'static [u8] { b"?" }
mod widget {
    pub static mut FOCUS: u32 = 0;
    pub fn set_focus(w: u32) -> Result<(), ()> { unsafe { FOCUS = w; } Ok(()) }
}
mod cfg { pub fn set_text(_: &[u8], _: &[u8], _: &[u8]) -> Result<(), ()> { Ok(()) } }
mod modal {
    use super::*;
    pub const MODAL_VALUE_MAX: usize = 255;
    pub struct Response { pub result: i16, pub copied: usize }
    pub static mut KIND: u16 = 0;
    pub static mut RESULT: i16 = 0;
    pub static mut VALUE: &[u8] = b"";
    pub fn modal_open(_: u32, kind: u16, _: &[u8]) -> Result<u16, ()> {
        unsafe { KIND = kind; } Ok(7)
    }
    pub fn input_open(w: u32, p: &[u8]) -> Result<u16, ()> { modal_open(w, GUI_MODAL_INPUT, p) }
    pub fn file_open(w: u32, p: &[u8]) -> Result<u16, ()> { modal_open(w, GUI_MODAL_FILE_OPEN, p) }
    pub fn modal_result(id: u16, out: &mut [u8]) -> Result<Response, ()> {
        assert_eq!(id, 7);
        unsafe {
            if RESULT < 0 { return Err(()); }
            out[..VALUE.len()].copy_from_slice(VALUE);
            Ok(Response { result: RESULT, copied: VALUE.len() })
        }
    }
}
struct Editor {
    overwrite: ([u8; PATH_CAP], usize),
    b_save_as: WidgetId,
    pending: u8, dialog: u16, after_save: AfterSave,
    path: [u8; PATH_CAP], path_len: usize, top: usize, win: Option<u32>,
    area: WidgetId, b_open: WidgetId, b_save: WidgetId, b_copy: WidgetId,
    b_paste: WidgetId, b_print: WidgetId, b_quit: WidgetId,
}
impl Editor {
    fn win_id(&self) -> u32 { 1 }
    fn repaint_all(&self) {}
    fn refresh(&mut self, _top: Option<usize>) {}
    fn set_status(&self, _: &[u8], _: &[u8]) {}
    fn clip_copy(&self) { unreachable!() }
    fn clip_paste(&self) { unreachable!() }
    fn print_now(&self) { unreachable!() }
    fn answer(&mut self, ui: &mut Ui, result: i16, value: &'static [u8]) {
        unsafe { modal::RESULT = result; modal::VALUE = value; }
        self.on_modal(ui, 7, result);
    }
    fn dialog_is(&self, kind: u16) { assert_eq!(self.dialog, 7); assert_eq!(unsafe { modal::KIND }, kind); }
    fn name(&self) -> &[u8] { &self.path[..self.path_len] }
}
static mut FAIL_WRITE: bool = false;
static mut READS: usize = 0;
static mut WRITTEN: Vec<u8> = Vec::new();
static mut WRITES: usize = 0;
static mut FREE: u32 = 8;
static mut SAVED: Vec<u8> = Vec::new();
const TEMP: &[u8] = b"~RABCDEF.TMP";
unsafe extern "C" fn tick() -> u32 { 0x12abcdef }
unsafe extern "C" fn fs_info(_: *const u8, _: u32, out: *mut u8, _: u32) -> i32 {
    let fields = [288u32, 1024, 16, FREE];
    out.copy_from_nonoverlapping(fields.as_ptr().cast(), 16);
    0
}
unsafe extern "C" fn stat(path: *const u8, out: *mut u8, len: u32) -> i32 {
    let name = std::ffi::CStr::from_ptr(path.cast()).to_bytes();
    let size = if name == b"existing" { SAVED.len() }
        else if name == TEMP && DEST == TEMP { WRITTEN.len() }
        else if name == b"old" && DEST == b"old" { 0 }
        else { return OS32_ERR_NOTFOUND; };
    assert_eq!(len, 44);
    out.write_bytes(0, len as usize);
    out.cast::<u32>().write_unaligned(len);
    out.add(12).cast::<u16>().write_unaligned(0x8000);
    out.add(28).cast::<u32>().write_unaligned(2 * (size as u32).div_ceil(1024));
    out.add(20).cast::<u32>().write_unaligned(size as u32);
    0
}
unsafe extern "C" fn rename(src: *const u8, dst: *const u8) -> i32 {
    assert_eq!(std::ffi::CStr::from_ptr(src.cast()).to_bytes(), TEMP);
    DEST = std::ffi::CStr::from_ptr(dst.cast()).to_bytes().to_vec();
    if DEST == b"existing" { SAVED = WRITTEN.clone(); }
    0
}
unsafe extern "C" fn unlink(path: *const u8) -> i32 {
    assert_eq!(std::ffi::CStr::from_ptr(path.cast()).to_bytes(), TEMP);
    DEST.clear();
    0
}
static mut DEST: Vec<u8> = Vec::new();
unsafe extern "C" fn open(path: *const u8, mode: i32) -> i32 {
    let name = std::ffi::CStr::from_ptr(path.cast()).to_bytes();
    if name == b"missing" { return -1; }
    if mode == doc::O_RDONLY { READS = 0; if name == b"read-error" { 2 } else if name == b"big" { 4 } else { 1 } }
    else {
        if name == b"existing" && mode & doc::O_TRUNC != 0 { SAVED.clear(); }
        DEST = name.to_vec(); WRITTEN.clear(); 3
    }
}
const BIG_LINES: usize = 150;
const BIG_COLS: usize = 120;
unsafe extern "C" fn read(fd: i32, buf: *mut u8, room: u32) -> i32 {
    if fd == 4 {
        let data = [[b'a'; BIG_COLS].as_slice(), b"\n"].concat().repeat(BIG_LINES);
        let n = (data.len() - READS).min(room as usize);
        buf.copy_from_nonoverlapping(data.as_ptr().add(READS), n);
        READS += n;
        return n as i32;
    }
    READS += 1;
    if READS == 1 { buf.copy_from_nonoverlapping(b"new".as_ptr(), 3); 3 }
    else if fd == 2 { -1 } else { 0 }
}
unsafe extern "C" fn write(_: i32, buf: *const u8, n: u32) -> i32 {
    if FAIL_WRITE { return -1; }
    WRITES += 1;
    WRITTEN.extend_from_slice(std::slice::from_raw_parts(buf, n as usize));
    if DEST == b"existing" { SAVED = WRITTEN.clone(); }
    n as i32
}
unsafe extern "C" fn close(_: i32) {}
fn install_api() {
    extern "C" fn unexpected() { panic!("unexpected service call"); }
    unsafe {
        let mut t = Box::<KernelAPI>::new_uninit();
        let words = t.as_mut_ptr().cast::<*const ()>();
        for i in 0..std::mem::size_of::<KernelAPI>() / std::mem::size_of::<usize>() {
            words.add(i).write(unexpected as *const ());
        }
        let mut api = t.assume_init();
        api.sys_stat64 = stat;
        api.sys_fs_info = fs_info; api.get_tick = tick;
        api.sys_rename = rename; api.sys_unlink = unlink;
        api.sys_open = open; api.sys_read = read; api.sys_write = write; api.sys_close = close;
        os32api::os32_init(Box::leak(api));
    }
}
#[test]
fn editor_actions() {
    install_api();
    let mut ui = Ui(false);
    let mut e = Editor { pending: PEND_NONE, dialog: 0, after_save: AfterSave::None,
        path: [0; PATH_CAP], path_len: 0, top: 0, win: Some(1), area: 1,
        overwrite: ([0; PATH_CAP], 0), b_save_as: 8,
        b_open: 2, b_save: 3, b_copy: 4, b_paste: 5, b_print: 6, b_quit: 7 };
    doc().reset();
    let text = "書きかけ".as_bytes();
    doc().insert(text);
    unsafe { widget::FOCUS = e.b_quit; }
    e.on_click(&mut ui, e.b_quit);
    e.dialog_is(GUI_MODAL_YES_NO_CANCEL);
    e.answer(&mut ui, GUI_MODAL_RESULT_CANCEL, b"");
    assert!(!ui.0 && e.win.is_some(), "cancel keeps editor open");
    assert_eq!(unsafe { widget::FOCUS }, e.area, "quit cancel restores focus");
    assert!(doc().dirty && doc().line(0) == text);

    e.on_click(&mut ui, e.b_quit);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    e.dialog_is(GUI_MODAL_INPUT);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"missing");
    e.dialog_is(GUI_MODAL_OK);
    assert!(e.name().is_empty() && doc().dirty && doc().line(0) == text, "failed name discarded");
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    e.on_click(&mut ui, e.b_save);
    e.dialog_is(GUI_MODAL_INPUT);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"old");
    assert!(e.win.is_some() && !ui.0 && !doc().dirty, "failed save clears continuation");
    assert_eq!(e.name(), b"old");

    doc().insert(b"!");
    let edited = doc().line(0).to_vec();
    for overwrite in [false, true] {
        e.on_click(&mut ui, e.b_save_as);
        e.dialog_is(GUI_MODAL_INPUT);
        if overwrite {
            e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"existing");
            e.dialog_is(GUI_MODAL_YES_NO);
        }
        // A two-button No returns CANCEL, as does ESC.
        e.answer(&mut ui, GUI_MODAL_RESULT_CANCEL, b"");
        assert_eq!(unsafe { DEST.clone() }, b"old", "declined overwrite must not write");
        assert!(e.pending == PEND_NONE && doc().dirty && doc().line(0) == edited && e.name() == b"old");
    }
    e.on_click(&mut ui, e.b_save_as);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"missing");
    assert!(doc().dirty && doc().line(0) == edited && e.name() == b"old");
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    for result in [GUI_MODAL_RESULT_CANCEL, -1] {
        e.on_click(&mut ui, e.b_open);
        e.dialog_is(GUI_MODAL_YES_NO_CANCEL);
        e.answer(&mut ui, result, b"");
        assert_eq!(e.pending, PEND_NONE);
        assert!(doc().dirty && doc().line(0) == edited && e.name() == b"old");
    }
    for (result, path) in [(GUI_MODAL_RESULT_CANCEL, b"".as_slice()),
                           (GUI_MODAL_RESULT_OK, b"missing"), (GUI_MODAL_RESULT_OK, b"read-error")] {
        e.on_click(&mut ui, e.b_open);
        e.answer(&mut ui, GUI_MODAL_RESULT_NO, b"");
        e.dialog_is(GUI_MODAL_FILE_OPEN);
        e.answer(&mut ui, result, path);
        assert!(doc().dirty && doc().line(0) == edited && e.name() == b"old", "failed open preserves document");
    }
    unsafe { FAIL_WRITE = true; }
    e.on_click(&mut ui, e.b_open);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    e.dialog_is(GUI_MODAL_OK);
    assert!(doc().dirty && e.name() == b"old" && doc().line(0) == edited);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    unsafe { FAIL_WRITE = false; }
    e.on_click(&mut ui, e.b_save);
    assert_eq!(e.pending, PEND_NONE, "failed save clears continuation");
    assert!(!doc().dirty && e.win.is_some());
    // Yes with an existing name writes the old document before the chooser.
    doc().insert(b"?");
    let edited = doc().line(0).to_vec();
    e.on_click(&mut ui, e.b_open);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    e.dialog_is(GUI_MODAL_FILE_OPEN);
    assert_eq!(unsafe { WRITTEN.clone() }, [edited.as_slice(), b"\n"].concat());
    e.answer(&mut ui, GUI_MODAL_RESULT_CANCEL, b"");
    assert!(!doc().dirty && doc().line(0) == edited && e.name() == b"old");
    // Yes without a name needs a successful Save As before the chooser.
    e.path_len = 0; e.path[0] = 0; doc().insert(b"!");
    for (result, path) in [(GUI_MODAL_RESULT_CANCEL, b"".as_slice()), (GUI_MODAL_RESULT_OK, b"missing")] {
        e.on_click(&mut ui, e.b_open);
        e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
        e.dialog_is(GUI_MODAL_INPUT);
        e.answer(&mut ui, result, path);
        if result == GUI_MODAL_RESULT_OK { e.dialog_is(GUI_MODAL_OK); e.answer(&mut ui, GUI_MODAL_RESULT_OK, b""); }
        assert!(doc().dirty && e.name().is_empty() && e.pending == PEND_NONE);
    }
    e.on_click(&mut ui, e.b_open);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"existing");
    e.dialog_is(GUI_MODAL_YES_NO);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    assert_eq!(unsafe { DEST.clone() }, b"existing");
    assert!(!doc().dirty && e.name() == b"existing");
    e.dialog_is(GUI_MODAL_FILE_OPEN);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"new");
    assert!(!doc().dirty && e.name() == b"new" && doc().line(0) == b"new");
    doc().insert(b"!");
    e.on_click(&mut ui, e.b_open);
    e.answer(&mut ui, GUI_MODAL_RESULT_NO, b"");
    e.dialog_is(GUI_MODAL_FILE_OPEN);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"new");
    assert!(!doc().dirty && doc().line(0) == b"new");
    doc().insert(b"!");
    e.on_click(&mut ui, e.b_save_as);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"existing");
    e.dialog_is(GUI_MODAL_YES_NO);
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    assert!(!doc().dirty && e.name() == b"existing");
    assert_eq!(unsafe { WRITTEN.clone() }, [doc().line(0), b"\n"].concat());
    // SAFE_REPLACE_DESIGN §6 F3. Even reclaiming the old block cannot fit this edit.
    assert_eq!(unsafe { SAVED.clone() }, [doc().line(0), b"\n"].concat());
    // A failed write must leave the old file alone and drop the temporary one.
    let before = unsafe { SAVED.clone() };
    doc().insert(b"#");
    unsafe { FAIL_WRITE = true; }
    e.on_click(&mut ui, e.b_save);
    e.dialog_is(GUI_MODAL_OK);
    assert_eq!(unsafe { SAVED.clone() }, before, "failed save preserves original");
    assert!(unsafe { DEST.is_empty() }, "failed save drops temporary");
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    unsafe { FAIL_WRITE = false; }
    assert!(doc().backspace());
    unsafe { FREE = 0; }
    // A same-size edit can reuse the old block by writing directly.
    assert!(doc().backspace());
    doc().insert(b"?");
    e.on_click(&mut ui, e.b_save);
    let before = unsafe { SAVED.clone() };
    assert!(!doc().dirty && before == [doc().line(0), b"\n"].concat());

    doc().insert(&[b"\n".as_slice(), &[b'0'; 120]].concat().repeat(9));
    let edited = doc().line(0).to_vec();
    e.on_click(&mut ui, e.b_save);
    e.dialog_is(GUI_MODAL_OK);
    assert!(doc().dirty && doc().line(0) == edited && doc().nlines == 10, "no space keeps edited text");
    assert_eq!(unsafe { SAVED.clone() }, before, "no space preserves original");
    e.answer(&mut ui, GUI_MODAL_RESULT_OK, b"");
    // A document that fits must not lose its tail when reopened.
    assert!(e.open_path(b"big"));
    assert_eq!(doc().nlines, BIG_LINES, "large document keeps every line");
    assert!(doc().line(BIG_LINES - 1).len() == BIG_COLS && doc().truncated == 0);
    // Each write on a floppy also rewrites its directory, so lines are batched.
    unsafe { WRITES = 0; FREE = 100_000; }
    e.on_click(&mut ui, e.b_save);
    let big = [[b'a'; BIG_COLS].as_slice(), b"\n"].concat().repeat(BIG_LINES);
    assert!(unsafe { WRITTEN == big }, "large save content");
    assert_eq!(unsafe { WRITES }, big.len().div_ceil(4096), "save batches lines");
}
