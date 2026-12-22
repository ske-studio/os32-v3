#[test]
fn conversion() {
    use super::*;

    unsafe extern "C" fn read(io: *mut u8, i: u32) -> *const u8 {
        // fixture の辞書はデータ末尾まで一括で保持する。
        if io.is_null() {
            return core::ptr::null();
        }
        io.add(i as usize * 1024)
    }

    let root = std::path::PathBuf::from(std::env::var("KKC_FIXTURE").unwrap());
    let file = |name: &str| std::fs::read(root.join(name)).unwrap();
    let d = file("dic");
    let c = file("con");
    let cells = file("cells");
    let head = le32(&d, 20);
    let mut s = KkcSetup {
        head: d.as_ptr(),
        head_bytes: head as u32,
        conn: c.as_ptr(),
        conn_bytes: c.len() as u32,
        block: Some(read),
        io: d[head..].as_ptr().cast_mut(),
    };
    let t = s.table().unwrap();
    for (i, &v) in cells.iter().enumerate() {
        assert_eq!(
            t.cost((i / 300) as u16, (i % 300) as u16),
            v as i32 * 64,
            "connection {i}"
        );
    }
    // C と同じ入口に、専用 work と生存中の辞書・表・出力を渡す。
    unsafe {
        let mut k: Kkc = core::mem::zeroed();
        let size = kkc_work_bytes();
        let feed = |k: &mut Kkc, y: &str| kkc_feed(k, y.as_ptr(), y.len() as u32);
        let convert = |k: &mut Kkc, out: &mut [u8; 96], max| {
            kkc_convert(k, [0; 128].as_ptr(), out.as_mut_ptr().cast(), max)
        };
        assert_eq!(kkc_open(&mut k, size - 1, &s), FULL);
        assert_eq!(kkc_open(&mut k, size, &s), 0);
        assert_eq!(kkc_exact(&mut k, "あ".as_ptr(), 3), 3);
        let mut text = [77; 4];
        assert_eq!(kkc_text(&k, 0, text.as_mut_ptr(), 3), FULL);
        assert_eq!(text, [77; 4]);
        for (i, w) in ["亜", "阿", "あ"].iter().enumerate() {
            assert_eq!(kkc_text(&k, i as u32, text.as_mut_ptr(), 4), 3);
            assert_eq!(&text[..3], w.as_bytes());
            assert_eq!(text[3], 0);
        }
        assert_eq!(kkc_exact(&mut k, "あう".as_ptr(), 6), 32);
        assert_eq!(kkc_text(&k, 32, text.as_mut_ptr(), 4), ARG);
        let mut out = [77; 96];
        assert_eq!(feed(&mut k, "かき"), 2);
        assert_eq!(convert(&mut k, &mut out, 1), FULL);
        assert_eq!(out, [77; 96]);
        for y in ["かさ", "こか", "きき", "くけ", "a３"] {
            assert_eq!(feed(&mut k, y), 2);
            assert_eq!(convert(&mut k, &mut out, 24), 1, "boundary {y}");
            assert_eq!(&out[..2], &[0, 2]);
        }
        for y in ["あか", "あ", "あい", "", "あい"] {
            assert_eq!(feed(&mut k, y), y.chars().count() as i32);
            if y == "あい" {
                assert_eq!(convert(&mut k, &mut out, 24), 1);
                assert_eq!(k.path.count, 1);
                assert_eq!(k.lattice.nodes[k.path.words[0] as usize].total, 1200);
            }
        }
        // 「あ」単独の最安は右 ID 2。後続「か」への連接で右 ID 1 が勝つ。
        assert_eq!(feed(&mut k, "あか"), 2);
        assert_eq!(convert(&mut k, &mut out, 24), 2);
        assert_eq!(k.lattice.nodes[k.path.words[0] as usize].right, 1);
        // か|こ の方が安くても、全体が 1 語なら割らない。切れ目の指定は優先。
        assert_eq!(feed(&mut k, "かこ"), 2);
        assert_eq!(convert(&mut k, &mut out, 24), 1, "whole word");
        assert_eq!(&out[..2], &[0, 2]);
        let mut whole = [0; 128];
        whole[1] = 1;
        assert_eq!(
            kkc_convert(&mut k, whole.as_ptr(), out.as_mut_ptr().cast(), 24),
            2
        );
        assert_eq!(feed(&mut k, "かか"), 2);
        assert_eq!(convert(&mut k, &mut out, 24), 2);
        assert_eq!(k.lattice.nodes[k.path.words[1] as usize].total, 3400);
        assert_eq!(feed(&mut k, "３"), 1);
        assert_eq!(k.lattice.nodes[0].left, 2);
        assert_eq!(feed(&mut k, "A"), 1);
        assert_eq!(k.lattice.nodes[0].left, 1);
        let add = |k: &mut Kkc, y: &str, t: &str| {
            kkc_add_word(k, y.as_ptr(), y.len() as u32, t.as_ptr(), t.len() as u32)
        };
        let check = |k: &Kkc, i: u32, t: &str| {
            let mut buf = [77; 64];
            assert_eq!(kkc_text(k, i, buf.as_mut_ptr(), 64), t.len() as i32);
            assert_eq!(&buf[..t.len()], t.as_bytes());
            assert_eq!(buf[t.len()], 0);
        };
        let mut cut = [0; 128];
        assert_eq!(feed(&mut k, "あい"), 2);
        cut[1] = 1;
        assert_eq!(
            kkc_convert(&mut k, cut.as_ptr(), out.as_mut_ptr().cast(), 24),
            2
        );
        assert_eq!(&out[..2], &[0, 1]);
        assert_eq!(convert(&mut k, &mut out, 24), 1);
        assert_eq!(feed(&mut k, "かき"), 2);
        cut[1] = 2;
        assert_eq!(
            kkc_convert(&mut k, cut.as_ptr(), out.as_mut_ptr().cast(), 24),
            1
        );
        assert_eq!(kkc_cands(&mut k, 0), 3);
        check(&k, 2, "カキ");
        cut[1] = 3;
        assert_eq!(
            kkc_convert(&mut k, cut.as_ptr(), out.as_mut_ptr().cast(), 24),
            ARG
        );
        assert_eq!(feed(&mut k, "かさ"), 2);
        assert_eq!(add(&mut k, "さ", "差"), 1);
        assert_eq!(convert(&mut k, &mut out, 24), 1, "particle path");
        assert_eq!(kkc_cands(&mut k, 0), 4);
        check(&k, 0, "かさ");
        check(&k, 1, "か差");
        check(&k, 2, "かさ");
        check(&k, 3, "カサ");
        assert_eq!(feed(&mut k, "さ"), 1);
        assert_eq!(add(&mut k, "さ", "差"), 1);
        assert_eq!(convert(&mut k, &mut out, 24), 1);
        assert_eq!(kkc_cands(&mut k, 0), 4);
        check(&k, 0, "差");
        assert_eq!(
            k.lattice.nodes[k.path.words[0] as usize].left, 6,
            "particle path"
        );
        assert_eq!(feed(&mut k, "あさ"), 2);
        assert_eq!(add(&mut k, "あ", "阿"), 1);
        assert_eq!(add(&mut k, "あ", "亜"), 1);
        assert_eq!(convert(&mut k, &mut out, 24), 1);
        let first = k.lattice.nodes[k.path.words[0] as usize];
        assert_eq!((first.left, first.right, first.cost), (2, 1, 0));
        assert_eq!(
            k.lattice
                .ending(1)
                .filter(|&i| k.lattice.nodes[i].cost == 0)
                .count(),
            1
        );
        assert_eq!(kkc_cands(&mut k, 0), 5);
        check(&k, 0, "阿さ");
        check(&k, 1, "亜さ");
        let mut y = [77; 4];
        let mut t = [77; 4];
        assert_eq!(kkc_head(&k, 0, y.as_mut_ptr(), 4, t.as_mut_ptr(), 3), FULL);
        assert_eq!((y, t), ([77; 4], [77; 4]));
        assert_eq!(kkc_head(&k, 0, y.as_mut_ptr(), 4, t.as_mut_ptr(), 4), 0);
        assert_eq!(&y, "あ\0".as_bytes());
        assert_eq!(&t, "阿\0".as_bytes());
        assert_eq!(kkc_head(&k, 4, y.as_mut_ptr(), 4, t.as_mut_ptr(), 4), 0);
        assert_eq!((y[0], t[0]), (0, 0));
        // 途中の語を替えた候補は、替えた語を返す。
        assert_eq!(feed(&mut k, "かさ"), 2);
        assert_eq!(add(&mut k, "さ", "差"), 1);
        assert_eq!(convert(&mut k, &mut out, 24), 1);
        assert_eq!(kkc_cands(&mut k, 0), 4);
        assert_eq!(kkc_head(&k, 1, y.as_mut_ptr(), 4, t.as_mut_ptr(), 4), 0);
        assert_eq!(
            (&y, &t),
            (b"\xe3\x81\x95\0", "差\0".as_bytes().try_into().unwrap())
        );
        // コストだけなら得が 2 番目。文頭との連接込みで最後になる。
        assert_eq!(feed(&mut k, "うえ"), 2);
        assert_eq!(convert(&mut k, &mut out, 24), 1);
        assert_eq!(kkc_cands(&mut k, 0), 6);
        for (i, s) in ["上", "飢", "植", "得"].iter().enumerate() {
            check(&k, i as u32, s);
        }
        assert_eq!(feed(&mut k, "かかかか"), 4);
        assert_eq!(add(&mut k, "かか", "加"), 3);
        assert_eq!(convert(&mut k, &mut out, 24), 2);
        assert_eq!(feed(&mut k, "かかか"), 3);
        assert_eq!(convert(&mut k, &mut out, 24), 3);
        assert_eq!(feed(&mut k, "あう"), 2);
        assert_eq!(convert(&mut k, &mut out, 24), 1);
        assert_eq!(kkc_cands(&mut k, 0), 32);
        check(&k, 1, "会1");
        check(&k, 29, "会29");
        check(&k, 31, "アウ");
        assert_eq!(feed(&mut k, &"あう".repeat(30)), FULL);
        assert_eq!(feed(&mut k, &"お".repeat(44)), FULL);
        assert_eq!(feed(&mut k, &"か".repeat(127)), 127);
        assert_eq!(convert(&mut k, &mut out, 24), FULL);
        assert_eq!(feed(&mut k, &"か".repeat(128)), ARG);
        // A registered word cannot cross a required boundary.
        let twelve = "か".repeat(12);
        assert_eq!(feed(&mut k, &twelve), 12);
        assert_eq!(add(&mut k, &twelve, "登録"), 1);
        assert_eq!(convert(&mut k, &mut out, 24), 1);
        assert!(kkc_cands(&mut k, 0) > 2);
        check(&k, 0, "登録");
        cut[1] = 1;
        assert_eq!(
            kkc_convert(&mut k, cut.as_ptr(), out.as_mut_ptr().cast(), 24),
            12
        );
        assert_eq!(&out[..2], &[0, 1]);

        // FULL may leave a partial addition. The next feed must remove it too.
        let snapshot = |k: &Kkc| {
            let l = &k.lattice;
            (1..=l.n)
                .map(|e| {
                    l.ending(e)
                        .map(|i| {
                            let w = l.nodes[i];
                            (
                                w.start,
                                w.end,
                                w.left,
                                w.right,
                                w.cost,
                                w.user(),
                                l.text(i).to_vec(),
                            )
                        })
                        .collect::<std::vec::Vec<_>>()
                })
                .collect::<std::vec::Vec<_>>()
        };
        let mut fresh: Kkc = core::mem::zeroed();
        assert_eq!(kkc_open(&mut fresh, size, &s), 0);
        assert_eq!(feed(&mut fresh, "かかあい"), 4);
        assert_eq!(feed(&mut k, "かかあか"), 4);
        assert_eq!(add(&mut k, "かか", "加"), 1);
        assert_eq!(feed(&mut k, "かかあい"), 4);
        assert_eq!(snapshot(&k), snapshot(&fresh));
        for _ in 0..=lattice::NODES {
            match add(&mut k, "か", "仮") {
                FULL => break,
                n => assert_eq!(n, 2),
            }
        }
        assert_eq!(add(&mut k, "か", "仮"), FULL);
        assert!(convert(&mut k, &mut out, 24) > 0);
        assert_eq!(feed(&mut k, "かかあい"), 4);
        assert_eq!(snapshot(&k), snapshot(&fresh));
        s.io = core::ptr::null_mut();
        assert_eq!(kkc_open(&mut k, size, &s), 0);
        assert_eq!(feed(&mut k, "あ"), IO);
        s.conn = core::ptr::null();
        s.conn_bytes = 0;
        assert_eq!(kkc_open(&mut k, size, &s), 0);
        assert_eq!(feed(&mut k, "あ"), FORMAT);
        assert_eq!(convert(&mut k, &mut out, 24), FORMAT);
    }
}
