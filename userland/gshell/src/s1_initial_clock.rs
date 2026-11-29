//! Initial taskbar time for S1 diagnostic sessions.
#[derive(Clone, Copy)]
pub enum Initial { Unread, Record, Replay(u32), Invalid }

fn read_initial(fd: i32) -> Option<u32> {
    let mut header = [0u8; 8];
    let n = unsafe { (os32api::api().sys_read)(fd, header.as_mut_ptr(), 8) };
    if n != 8 || &header[..4] != b"S1C1" { return None; }
    let epoch = u32::from_le_bytes(header[4..].try_into().ok()?);
    (epoch < 86400 && epoch % 60 == 0).then_some(epoch)
}

impl Initial {
    pub fn matches_replay(self, fd: i32) -> bool {
        fd >= 0 && matches!(self, Self::Replay(epoch) if read_initial(fd) == Some(epoch))
    }

    // The replay file is staged before os32gui, including for timing-only after.
    pub fn initial_time(&mut self, rtc: impl FnOnce() -> u32) -> Option<u32> {
        if matches!(*self, Initial::Unread) {
            let fd = unsafe { (os32api::api().sys_open)(b"/s1clock.bin\0".as_ptr(), 0) };
            *self = if fd < 0 { Initial::Record } else {
                let epoch = read_initial(fd);
                unsafe { (os32api::api().sys_close)(fd); }
                epoch.map_or(Initial::Invalid, Initial::Replay)
            };
        }
        match *self {
            Initial::Record => Some(rtc()),
            Initial::Replay(epoch) => Some(epoch),
            _ => None,
        }
    }
}
