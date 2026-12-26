
#[test]
fn settings_ja() {
    use crate::{msg::width, settings};
    let mut st = GuiState::NEW;
    st.screen_w = 640;
    st.screen_h = 400;
    let mut modal = Modal::NEW;
    let mut cfg = settings::GuiCfg::NEW;
    cfg.status = os32api::cfg::CFG_MISSING;
    cfg.close_error = i32::MIN;
    modal.set_status_n = settings::status_lines(&cfg, &mut modal.set_status);
    layout_settings(&st, &mut modal);
    assert!(modal.rect.w <= 624);
    let room = set_row_rect(&modal, 0).w;
    let mut longest = 0;
    for line in &modal.set_status[..modal.set_status_n] {
        longest = longest.max(width(line));
        assert!(SET_TEXT_X + width(line) <= room);
    }
    for alt in [false, true] {
        for row in 0..SET_ROWS {
            let mut buf = [0; SET_ROW_CAP];
            let n = settings_row_text(15, alt, alt as u8, alt, alt, alt, row, alt, &mut buf);
            let label = &buf[..n];
            let text = std::str::from_utf8(label).unwrap();
            let cols: i32 = text.chars().map(|c| if c.is_ascii() { 1 } else { 2 }).sum();
            longest = longest.max(cols * 8);
            assert_eq!(width(label), cols * 8);
            assert!(SET_TEXT_X + cols * 8 <= room, "{text}");
            if row == 0 && !alt {
                assert!(text.ends_with("色 : 15"));
                assert!(swatch_x(label) > SET_TEXT_X + cols * 8, "swatch overlaps color");
                assert!(swatch_x(label) + SET_SWATCH <= room);
            }
            if row == 4 {
                assert!(text.contains(if alt { "日本語" } else { "English" }));
                assert!(text.ends_with("反映)"));
            }
        }
    }
    assert_eq!(modal.rect.w, SET_MIN_W.max(longest + SET_TEXT_X + 2 * PAD + 4));

    // Boot の固定幅でも、復旧コマンドや注意書きが最後まで読める。
    boot::layout(&st, &mut modal);
    for msg in [m::RECOVER_0, m::RECOVER_1, m::RECOVER_2, m::RECOVER_3,
                m::BOOT_NEXT, m::GFX_GEFORCE, m::GFX_UNUSED, m::BOOT_UNUSABLE] {
        assert!(SET_TEXT_X + width(tr0(msg)) <= set_row_rect(&modal, 0).w);
    }

    // Screen uses the same width as Boot. Include the longest valid mode and errors.
    use crate::msg::{self, Arg};
    let room = set_row_rect(&modal, 0).w - SET_TEXT_X;
    for id in [m::SCREEN_FIXED, m::SCREEN_ABSENT, m::SCREEN_NEXT, m::SCREEN_MISSING,
               m::SCREEN_CANCEL, m::SCREEN_TIMEOUT, m::SCREEN_SAVED, m::SCREEN_HINT] {
        assert!(width(tr0(id)) <= room);
    }
    for id in [m::SCREEN_SIZE,m::SCREEN_COLORS,m::SCREEN_REFRESH] {
        assert!(width(tr0(id)) + width(b"*= 1600x1200") <= room);
    }
    for id in [m::SCREEN_TEST,m::SCREEN_KEEP,m::SCREEN_RETRY,m::BACK] {
        assert!(width(tr0(id)) + 16 <= 72);
    }
    let mut buf = [0; SET_ROW_CAP];
    for (id,args) in [
        (m::SCREEN_CONFIRM, vec![Arg::Str(b"1600x1200 32bit 200Hz")]),
        (m::SCREEN_SAVE_FAILED, vec![Arg::Int(i32::MIN)]),
        (m::SCREEN_FAILED, vec![Arg::Int(3),Arg::Int(i32::MIN)]),
    ] {
        let mut n = 0;
        msg::format(&mut buf,&mut n,id,&args);
        assert!(width(&buf[..n]) <= room);
    }
}
