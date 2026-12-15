/*
 * hello_gfx — GFX "Hello World!" テストプログラム (Rust)
 *
 * OS32外部プログラムとしてRustで記述した最初のGFXデモ。
 * os32api クレート経由で KernelAPI と libos32gfx2 (C) を利用する。
 */
#![no_std]
#![no_main]

extern crate os32api;

use os32api::gfx2::*;
use os32api::KernelAPI;

extern "C" {
    fn gfx2_draw_kcg_utf8(d: *mut GXSurface, x: i32, y: i32, text: *const u8,
                          scale: i32, fg: GXColor, bg: *const GXColor) -> i32;
}

fn index(value: u32) -> GXColor {
    GXColor { kind: GX_COLOR_INDEX, value }
}

/* ================================================================ */
/*  メイン関数                                                       */
/*                                                                  */
/*  crt0_c.c から main(argc, argv, api) として呼ばれる。            */
/*  GFXモードで "Hello World!" を描画し、キー待ちで終了。           */
/* ================================================================ */
#[no_mangle]
pub extern "C" fn main(
    _argc: i32,
    _argv: *const *const u8,
    api: *mut KernelAPI,
) -> i32 {
    /* os32api の初期化 (グローバルAPIポインタ + アロケータ) */
    os32api::os32_init(api);

    unsafe {
        let mut g = core::ptr::null_mut();
        if gfx2_draw_enter(0, &mut g) != 0 { return 1; }
        let mut d = core::ptr::null_mut();
        let ok = gfx2_draw_screen(g, &mut d) == 0 && paint(d)
            && gfx2_draw_present(g, core::ptr::null()) == 0;
        if ok { (os32api::api().kbd_getchar)(); }
        let rc = gfx2_draw_close(g);
        (os32api::api().tvram_clear)();
        i32::from(!ok || rc != 0)
    }
}

unsafe fn paint(d: *mut GXSurface) -> bool {
    for (x, y, w, h, color) in [
        (0, 0, 640, 60, 8), (0, 60, 640, 60, 10), (0, 120, 640, 60, 11),
        (0, 180, 640, 60, 12), (0, 240, 640, 60, 13), (0, 300, 640, 100, 1),
        (120, 130, 400, 140, 0),
    ] {
        if gfx2_draw_fill(d, GXRect { x, y, w, h }, index(color)) != 0 { return false; }
    }
    for (x, y, color) in [(118, 128, 7), (116, 126, 6)] {
        let right = 639 - x;
        let bottom = 399 - y;
        for (a, b, u, v) in [(x,y,right,y), (x,bottom,right,bottom),
                             (x,y,x,bottom), (right,y,right,bottom)] {
            if gfx2_draw_line(d, a, b, u, v, index(color)) != 0 { return false; }
        }
    }
    gfx2_draw_kcg_utf8(d, 172, 160, b"Hello World!\0".as_ptr(), 2, index(7), &index(0)) >= 0
        && gfx2_draw_kcg_utf8(d, 208, 220, b"Rust on OS32 / PC-9801\0".as_ptr(),
                              1, index(6), &index(0)) >= 0
}
