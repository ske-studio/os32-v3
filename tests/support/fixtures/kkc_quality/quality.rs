use super::*;
use std::{fs, io::Write};

unsafe extern "C" fn block(data: *mut u8, index: u32) -> *const u8 {
    data.add(index as usize * 1024)
}

#[test]
fn quality() {
    let dic = fs::read("dic").unwrap();
    let con = fs::read("con").unwrap();
    let head = le32(&dic, 20);
    let s = KkcSetup {
        head: dic.as_ptr(),
        head_bytes: head as u32,
        conn: con.as_ptr(),
        conn_bytes: con.len() as u32,
        block: Some(block),
        io: dic[head..].as_ptr().cast_mut(),
    };
    let table = s.table().expect("connection header");
    let source = fs::read_to_string("costs").unwrap();
    let mut costs = source.split_whitespace().map(|x| x.parse::<i32>().unwrap());
    let n = costs.next().unwrap();
    assert_eq!(n, 2672);
    for r in 0..n {
        for l in 0..n {
            let cost = costs.next().unwrap();
            let rounded = ((cost + 32) / 64).clamp(0, 255) * 64;
            assert_eq!(
                table.cost(r as u16, l as u16),
                rounded,
                "connection {r} {l}"
            );
        }
    }
    assert!(costs.next().is_none());
    let mut file = fs::File::create("actual").unwrap();
    for y in fs::read_to_string("readings").unwrap().lines() {
        // 文ごとに空の格子。辞書・表は全変換が終わるまで保持する。
        unsafe {
            let mut k: Kkc = core::mem::zeroed();
            assert_eq!(kkc_open(&mut k, kkc_work_bytes(), &s), 0);
            assert_eq!(
                kkc_feed(&mut k, y.as_ptr(), y.len() as u32),
                y.chars().count() as i32
            );
            let mut seg: [KkcSeg; 24] = core::mem::zeroed();
            let count = kkc_convert(&mut k, [0; 128].as_ptr(), seg.as_mut_ptr(), 24);
            assert!(count > 0, "{y}: {count}");
            write!(file, "{y}").unwrap();
            for i in 0..count as usize {
                assert!(kkc_cands(&mut k, i as u32) > 0);
                let mut text = [0; 512];
                let bytes = kkc_text(&k, 0, text.as_mut_ptr(), 512);
                assert!(bytes > 0);
                let word = std::str::from_utf8(&text[..bytes as usize]).unwrap();
                write!(file, "\t{}:{word}", seg[i].end).unwrap();
            }
            writeln!(file).unwrap();
        }
    }
}
