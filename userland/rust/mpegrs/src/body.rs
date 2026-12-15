use super::*;
use core::mem::{size_of, zeroed};
use os32api::{gfx2_mpeg::*, gfx2_video::*};

#[derive(Clone, Copy, PartialEq)]
enum Case { Level, Inter, Even, Ac, Half, Split, Dual, I420, Yv12, Nv12, Yuv422, Empty, Wide }
use Case::*;

// D6 §4: case, name, format, width, height, references, prediction, stage.
const CASES: [(Case, &str, u32, u32, u32, usize, u32, u32); 13] = [
    (Level, "level-dc",      3,16,16,0,0,0),
    (Inter, "dequant-inter", 3,16,16,1,1,1),
    (Even,  "dequant-even",  3,16,16,1,1,1),
    (Ac,    "signed-ac",     3,16,16,1,1,1),
    (Half,  "half-pel",      3,16,16,2,1,2),
    (Split, "field-split",   3,16,32,1,3,2),
    (Dual,  "dual-prime",    3,16,16,1,4,2),
    (I420,  "cb-i420",       3,17,17,0,0,0),
    (Yv12,  "cb-yv12",       4,17,17,0,0,0),
    (Nv12,  "cb-nv12",       5,17,17,0,0,0),
    (Yuv422,"yuv422",        1,16,16,0,0,0),
    (Empty, "empty",         3, 1, 1,0,1,2),
    (Wide,  "wide32",        3,32,16,1,1,2),
];

fn byte(i: usize, f: usize, p: usize, r: u32, x: u32, verify: bool) -> u8 {
    let case = CASES[i].0;
    if f != 0 {
        return match case {
            Split if p == 1 && x < 8 => (8*r+x) as u8,
            Split => 0xa5,
            _ if p != 0 || x >= CASES[i].3 => 0xa5,
            Half if f == 2 => 2,
            Half => (x == 1 && r == 1) as u8,
            Dual => 40,
            Wide => match x { 16 => 19, 17 => 83, _ => 7 },
            _ => 100,
        };
    }
    if case == Dual && p == 0 && r%2 == 0 && x < 16 { return 60+r as u8; }
    if !verify { return 0xa5; }
    match (case, p) {
        (I420,1) | (Yv12,2) if r == 8 && x == 8 => 128,
        (Nv12,1) if r == 8 && x == 16 => 128,
        (Split,1) if r%2 == 0 && x < 8 =>
            (if r < 8 { (r+1)*8+x } else { r*8+(x+1).min(7) }) as u8,
        (Dual,0) if r%2 == 1 && x < 8 => 50+(r/2) as u8,
        (_,0) if r < 8 => match case {
            Wide if x == 16 => 83,
            Wide if (17..24).contains(&x) => 7,
            Inter if x < 16 => if x < 8 { 101 } else { 99 },
            Level if x < 8 => 128,
            Ac if x < 8 => [89,90,94,98,102,106,110,111][x as usize],
            Half if x < 8 => 1,
            _ => 0xa5,
        },
        _ => 0xa5,
    }
}

type Outcome = Result<(), (i32, i32)>;

unsafe fn planes(i: usize, f: usize, frame: &GFX2_VideoFrame, verify: bool, rc: i32) -> Outcome {
    let mut at = 0;
    let mut result = Ok(());
    for (p, plane) in frame.p.iter().enumerate() {
        if plane.sid == 0 { break; }
        let mut va: *mut u8 = core::ptr::null_mut();
        let mut pitch = 0;
        // GFX2_LOCK_READONLY = 1. The generated binding erases void **.
        let lock = (api().gfx2_lock)(plane.sid, verify as u32, (&raw mut va).cast(), &mut pitch);
        if lock != 0 { return Err((if verify { rc } else { lock }, 0)); }
        let rows = if p == 0 { frame.h } else { (frame.h+1)/2 };
        for r in 0..rows {
            for x in 0..pitch {
                let value = byte(i, f, p, r, x, verify);
                if !verify { *va = value; }
                else if *va != value && result.is_ok() { result = Err((rc, at)); }
                va = va.add(1);
                at += 1;
            }
        }
        (api().gfx2_unlock)(plane.sid);
    }
    result
}

unsafe fn test(g: *mut GX, screen: *mut GXSurface, i: usize, a: u32, ag: u32) -> Outcome {
    let (case, _, fmt, w, h, refs, pred, stage) = CASES[i];
    let mut frames: [GFX2_VideoAllocation; 3] = zeroed();
    let mut n = 0;
    let result = (|| {
        for frame in &mut frames[..=refs] {
            let rc = gfx2_video_create(a, ag, fmt, w, h, frame);
            if rc != 0 { return Err((rc, 0)); }
            n += 1;
        }
        let mut c: GFX2_MpegBlock = zeroed();
        c.h = GFX2_ExtHeader { code: GFX2_EXT_MPEG_BLOCK, bytes: size_of::<GFX2_MpegBlock>() as u32 };
        c.pred = pred;
        c.stage = stage;
        for (f, alloc) in frames[..n].iter().enumerate() {
            planes(i, f, &alloc.frame, false, 0)?;
            // VideoFrame contains only integer descriptors. Allocation owns the planes.
            let frame = core::ptr::read(&alloc.frame);
            if f == 0 { c.dst = frame; } else { c.src[f-1] = frame; }
        }
        if refs > 0 { c.tap[0][0].r#ref = 1; }
        if stage == 0 { c.scale = 2; c.matrix.fill(16); c.coeff[0] = 1024; }
        match case {
            Inter => c.coeff[0] = 9,
            Even => c.coeff[0] = 8,
            Ac => c.coeff[1] = -65,
            Half => { c.tap[0][0].dx = 1; c.tap[0][0].dy = 1; c.tap[0][1].r#ref = 2; }
            Split | Dual => {
                c.dct = 1;
                c.tap[0][0].parity = 1;
                if case == Split {
                    c.picture = 1;
                    c.component = 1;
                    c.tap[1][0] = GFX2_MpegTap { r#ref: 1, parity: 0, dx: 2, dy: 0 };
                } else {
                    c.picture = 2;
                    c.tap[0][1].r#ref = 2;
                    c.src[1] = core::ptr::read(&c.dst);
                }
            }
            I420 | Yv12 | Nv12 => { c.component = 1; c.mbx = 1; c.mby = 1; }
            Empty => c.block = 3,
            Wide => { c.mbx = 1; c.tap[0][0].dx = 2; }
            _ => {}
        }
        // OS32_ERR_INVAL = -9, OS32_ERR_NOSYS = -10.
        let expected = match case { Even => (-9,-9), Yuv422 => (0,-10), _ => (1,0) };
        let mut rc = 0;
        for round in 0..=(case == Inter) as u32 {
            if round == 1 { c.block = 1; c.coeff[0] = -9; }
            c.check = 1;
            let query = gfx2_mpeg_block(g, &c);
            c.check = 0;
            rc = gfx2_mpeg_block(g, &c);
            if (query, rc) != expected { return Err((rc, 0)); }
        }
        planes(i, 0, &c.dst, true, rc)?;
        if case == Wide {
            let mut b: GFX2_VideoBlitArgs = zeroed();
            b.f = c.dst;
            b.op = GFX2_VIDEO_OP_CONVERT;
            b.src = GXRect { x:0, y:0, w:17, h:16 };
            b.target = GXRect { x:8, y:8, w:17, h:16 };
            if gfx2_video_blit(g, screen, &b) < 0 { return Err((rc,-1)); }
            if gfx2_draw_present(g, &b.target) < 0 { return Err((rc,-2)); }
        }
        Ok(())
    })();
    for frame in frames[..n].iter_mut().rev() { gfx2_video_free(a, ag, frame); }
    result
}

pub unsafe fn run(g: *mut GX, screen: *mut GXSurface) -> i32 {
    let mut results = [Err((0,0)); CASES.len()];
    for index in 0..(api().gfx2_adapter_count)() {
        let a = index as u32;
        // os32_gfx2.h: 128-byte AdapterInfo, flags at byte 123, AF_ACTIVE = 1.
        let mut info = [0u32; 32];
        let bytes = info.as_mut_ptr().cast::<u8>();
        if (api().gfx2_adapter_info)(a, bytes) != 0 || *bytes.add(123) & 1 == 0 { continue; }
        let mut ag = 0;
        if (api().gfx2_adapter_gen)(a, &mut ag) != 0 ||
            gfx2_draw_fill(screen, GXRect { x:0, y:0, w:8, h:8 },
                           GXColor { kind:GX_COLOR_INDEX, value:1 }) != 0 { break; }
        for (i, result) in results.iter_mut().enumerate() { *result = test(g, screen, i, a, ag); }
        break;
    }
    let passed = results.iter().filter(|r| r.is_ok()).count();
    let ok = passed == results.len();
    if ok { (api().kbd_getkey)(); }
    gfx2_draw_close(g);
    for (i, result) in results.iter().enumerate() {
        let name = CASES[i].1;
        let _ = match result {
            Ok(()) => writeln!(Console, "mpeg {name}: PASS"),
            Err((rc, at)) => writeln!(Console, "mpeg {name}: FAIL rc={rc} at={at}"),
        };
    }
    let _ = writeln!(Console, "mpegdiag: {} {passed}/{}", if ok { "PASS" } else { "FAIL" }, results.len());
    (!ok) as i32
}
