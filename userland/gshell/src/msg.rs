// Every entry includes a trailing NUL for the C lookup interface.
pub struct Msg(u32, &'static [u8]);

pub mod m {
    use super::Msg;
    include!(concat!(env!("OUT_DIR"), "/msg_gshell.rs"));
}

#[cfg(target_os = "none")]
extern "C" {
    fn malloc(size: usize) -> *mut u8;
    fn os32_msg_bind(scope: *const u8, alloc: unsafe extern "C" fn(usize) -> *mut u8, cap: usize);
    fn os32_msg_load() -> i32;
    fn os32_msg(id: u32, en: *const u8) -> *const u8;
}

pub fn init() {
    #[cfg(target_os = "none")]
    unsafe {
        os32_msg_bind(b"app:gshell\0".as_ptr(), malloc, m::BUF_BYTES);
        os32_msg_load();
    }
}

pub fn tr0(msg: Msg) -> &'static [u8] {
    #[cfg(target_os = "none")]
    unsafe {
        // Both the original and the loaded table live until gshell exits.
        let p = os32_msg(msg.0, msg.1.as_ptr());
        core::ffi::CStr::from_ptr(p.cast()).to_bytes_with_nul()
    }
    #[cfg(not(target_os = "none"))]
    msg.1
}

pub fn width(label: &[u8]) -> i32 {
    let mut i = 0;
    let mut pixels = 0;
    while i < label.len() && label[i] != 0 {
        let (len, cp) = crate::chrome::utf8_next(label, i);
        pixels += if (0x20..=0x7e).contains(&cp) {
            crate::text::ANK_W
        } else {
            crate::text::advance(cp)
        };
        i += len;
    }
    pixels
}

#[allow(dead_code)]
pub enum Arg<'a> {
    Str(&'a [u8]),
    Int(i32),
    Uint(u32),
}

struct Output<'a> {
    buf: &'a mut [u8],
    n: usize,
    args: &'a [Arg<'a>],
}

impl Output<'_> {
    fn put(&mut self, s: &[u8]) {
        let len = s.len().min(self.buf.len().saturating_sub(self.n + 1));
        self.buf[self.n..self.n + len].copy_from_slice(&s[..len]);
        self.n += len;
    }

    fn number(&mut self, mut v: u32) {
        let mut digits = [0; 10];
        let mut i = digits.len();
        loop {
            i -= 1;
            digits[i] = b'0' + (v % 10) as u8;
            v /= 10;
            if v == 0 { break; }
        }
        self.put(&digits[i..]);
    }
}

// The walker copies OS32_MsgArg unchanged. Pass indices so strings stay slices.
#[repr(C)]
union Value {
    index: core::ffi::c_long,
    ptr: *const u8,
}

#[repr(C)]
struct Sink {
    text: unsafe extern "C" fn(*mut Output, *const u8, u32),
    arg: unsafe extern "C" fn(*mut Output, *const u8, u8, Value),
}

extern "C" {
    fn os32_msg_walk(fmt: *const u8, args: *const Value, n: i32,
                     sink: *const Sink, ctx: *mut core::ffi::c_void);
}

unsafe extern "C" fn text(ctx: *mut Output, p: *const u8, len: u32) {
    (*ctx).put(core::slice::from_raw_parts(p, len as usize));
}

unsafe extern "C" fn arg(ctx: *mut Output, _: *const u8, conv: u8, a: Value) {
    let out = &mut *ctx;
    match (&out.args[a.index as usize], conv) {
        (Arg::Str(s), b's') => out.put(s),
        (Arg::Int(v), b'd') => {
            if *v < 0 { out.put(b"-"); }
            out.number(v.unsigned_abs());
        }
        (Arg::Uint(v), b'u') => out.number(*v),
        _ => {}
    }
}

pub fn format(buf: &mut [u8], n: &mut usize, msg: Msg, args: &[Arg]) {
    let mut out = Output { buf, n: *n, args };
    let indices: [Value; 9] = core::array::from_fn(|i| Value { index: i as _ });
    unsafe {
        os32_msg_walk(tr0(msg).as_ptr(), indices.as_ptr(), args.len().min(9) as i32,
                      &Sink { text, arg }, core::ptr::addr_of_mut!(out).cast());
    }
    *n = out.n;
}

#[test]
fn format_limits() {
    let mut buf = [0; 32];
    let mut n = 0;
    format(&mut buf, &mut n, Msg(0, b"%2$u%% %1$d %3$s\0"),
           &[Arg::Int(i32::MIN), Arg::Uint(u32::MAX), Arg::Str(b"ok")]);
    assert_eq!(&buf[..n], b"4294967295% -2147483648 ok");
}
