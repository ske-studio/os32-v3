//! Shared rules for replacement and program listings.
use crate::OS32_Stat64;

pub const REPLACE_DIRECT: i32 = 0;
pub const REPLACE_TMP: i32 = 1;
pub const REPLACE_REFUSE: i32 = 2;

/// Prefix accepted by sys_fs_info. Zero total means unknown capacity.
#[repr(C)]
pub struct FsInfo {
    pub size: u32,
    pub block_size: u32,
    pub total_blocks: u32,
    pub free_blocks: u32,
    pub dev: [u8; 16],
    pub prefix: [u8; 256],
}

impl FsInfo {
    pub const ZERO: Self = Self {
        size: 0,
        block_size: 0,
        total_blocks: 0,
        free_blocks: 0,
        dev: [0; 16],
        prefix: [0; 256],
    };
}

const _: () = assert!(core::mem::size_of::<FsInfo>() == 288);

extern "C" {
    fn os32_fe_replace_plan(size: u64, block: u32, total: u32, free: u32,
                            dev: *const u8, ino: u32, nlink: u32, sectors: u32) -> i32;
    fn os32_fe_is_program(name: *const u8, len: u32) -> i32;
}

#[inline]
pub fn replace_plan(dst: &OS32_Stat64, fs: &FsInfo, size: u64) -> i32 {
    unsafe {
        os32_fe_replace_plan(size, fs.block_size, fs.total_blocks, fs.free_blocks,
                             fs.dev.as_ptr(), dst.st_ino, dst.st_nlink as u32, dst.st_blocks)
    }
}

#[inline]
pub fn is_program(name: &[u8]) -> bool {
    let len = name.iter().position(|&c| c == 0).unwrap_or(name.len());
    unsafe { os32_fe_is_program(name.as_ptr(), len as u32) != 0 }
}
