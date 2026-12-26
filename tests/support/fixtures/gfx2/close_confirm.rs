
#[test]
fn close_confirm() {
    // Bytes after the terminator are unspecified: a short folder name stays selectable.
    let mut e: DirEntryExt = unsafe { core::mem::zeroed() };
    e.name.fill(b'x');
    e.name[..4].copy_from_slice(b"tmp\0");
    e.ftype = FILE_TYPE_DIR;
    state().nentries = 0;
    ls_cb(&e, core::ptr::null_mut());
    assert!(!state().too_long[0], "stale name tail");
    e.name[..NAME_LEN].fill(b'y');
    e.name[NAME_LEN] = 0;
    ls_cb(&e, core::ptr::null_mut());
    assert!(state().too_long[1], "long name");
    state().nentries = 0;

    crate::fullscreen::wm_gx::install_mouse_api();
    let mut st = GuiState::NEW;
    st.screen_w = 640;
    st.screen_h = 400;
    reset();
    // The WM stores a 32-bit SHM base. The host test links this slot below 4 GiB.
    static mut SLOT: [u32; os32api::gui::proto::GUI_SLOT_SIZE / 4] = [0; os32api::gui::proto::GUI_SLOT_SIZE / 4];
    let addr = core::ptr::addr_of_mut!(SLOT) as usize;
    st.shm_base = u32::try_from(addr).unwrap() - crate::wm::GUI_SHM_OFFSET;
    let slot = st.alloc_slot(7).unwrap();
    assert_eq!(open(&mut st, slot, 7, 0, 6, b"?", 1), OS32_ERR_INVAL);
    for (kind, keys, expected) in [
        (5, &[SC_RETURN][..], 1),
        (5, &[SC_TAB, SC_SPACE], 2),
        (5, &[SC_LEFT, SC_RETURN], 0),
        (5, &[SC_RIGHT, SC_ESC], 0),
        (2, &[SC_RIGHT, SC_RETURN], 0),
        (5, &[], 2),
    ] {
        let id = open(&mut st, slot, 7, 0, kind, b"?", 1);
        assert!(id > 0);
        let r = rect();
        assert!(button_rect(state(), 0).x >= r.x + PAD);
        let last = state().nbtn - 1;
        assert!(button_rect(state(), last).right() <= r.right() - PAD);
        if keys.is_empty() {
            let no = button_rect(state(), 1);
            on_button(&mut st, no.x + 1, no.y + 1);
        }
        for &key in keys {
            on_key(&mut st, key, 0, 0);
        }
        assert!(!is_open());
        let mut resp = unsafe { core::mem::zeroed() };
        fill_resp(slot, id as u16, &mut resp);
        assert_eq!(resp.result, expected, "close dialog result {keys:?}");
        consume_completed(slot, id as u16);
    }
    reset();
}
