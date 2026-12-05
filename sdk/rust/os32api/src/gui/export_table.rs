//! GUI shlib header and jump table, shared with the independent ABI probe.
pub const OS32_SHLIB_MAGIC: u32 = 0x4249_4C53;
pub const OS32_SHLIB_HDR_SIZE: usize = 4096;
pub const OS32_SHLIB_ENTRY_OFF: usize = 32;
pub const OS32_SHLIB_MAX_FUNC: usize = (OS32_SHLIB_HDR_SIZE - OS32_SHLIB_ENTRY_OFF) / 4;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct ShlibHeader {
    pub magic: u32,
    pub version: u32,
    pub nfunc: u32,
    pub data_vaddr: u32,
    pub data_pages: u32,
    pub text_pages: u32,
    pub _rsvd: [u32; 2],
}

const _: () = assert!(core::mem::size_of::<ShlibHeader>() == OS32_SHLIB_ENTRY_OFF);

/// The kernel has already mapped and range-checked the export page.
pub unsafe fn resolve(base: u32, version: u32, required: usize, protocol: u32)
    -> Result<*const u32, (&'static [u8], i32, i32)>
{
    let h = core::ptr::read_volatile(base as *const ShlibHeader);
    if h._rsvd[0] != protocol || h.magic != OS32_SHLIB_MAGIC {
        return Err((b"bad magic at MEM_SHLIB_BASE", h.magic as i32, OS32_SHLIB_MAGIC as i32));
    }
    if h.version != version {
        return Err((b"version mismatch", h.version as i32, version as i32));
    }
    if (h.nfunc as usize) < required {
        return Err((b"jump table too short", h.nfunc as i32, required as i32));
    }
    Ok((base as usize + OS32_SHLIB_ENTRY_OFF) as *const u32)
}

/// F must be the C function pointer declared for this entry.
pub unsafe fn function<F: Copy>(table: *const u32, index: usize) -> F {
    debug_assert!(core::mem::size_of::<F>() == 4);
    core::mem::transmute_copy(&(*table.add(index) as usize))
}
