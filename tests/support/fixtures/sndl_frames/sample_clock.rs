// Built against the candidate in its crate so the reference can examine both
// old and new timer storage and set reproducible ADPCM end positions.
extern crate std;

fn main() {
    unsafe {
        let mut ram = [0; 262144];
        let mut state: OpnaState = core::mem::zeroed();
        assert_eq!(opna_init(&mut state, size_of::<OpnaState>() as u32, &mut ram, 262144), 0);
        snapshot_changes(&mut state);
        opna_reset(&mut state);
        timers(&mut state);
        status(&mut state);
        eos(&mut state);
        csm_and_isr(&mut state);
    }
}

unsafe fn timers(s: &mut OpnaState) {
    let mut out = [0; 1024];
    let mut position = 0u64;
    let mut edge = 0;
    // B's /16 stage runs during the initial 11 samples of silence.
    assert_eq!(opna_render_span(s, out.as_mut_ptr(), 11, 1, 0, &mut edge), 11);
    position += 11;
    opna_sync_write(s, 0x26, 254);
    opna_sync_write(s, 0x27, 10);
    for period in 0..5000 {
        let target = ((period + 1) * 4608u64 * 44100).div_ceil(7987200);
        while position < target {
            // Rewriting the active LOAD must not extend the deadline.
            opna_sync_write(s, 0x27, 10);
            let used = opna_render_span(s, out.as_mut_ptr(), 23, 1, 0, &mut edge);
            position += u64::from(used);
            assert!(position <= target);
            assert_eq!(edge, if position == target { 2 } else { 0 });
        }
        opna_sync_write(s, 0x27, 42);
    }
    assert_eq!(s.clock.remainder, (position * 7987200 % 44100) as u32);
    assert_eq!(s.timer.count_b, 0);

    opna_reset(s);
    opna_sync_write(s, 0x26, 255);
    opna_sync_write(s, 0x27, 10);
    opna_sync_write(s, 0x26, 253);
    assert_eq!(opna_render_span(s, out.as_mut_ptr(), 256, 1, 0, &mut edge), 13);
    assert_eq!(edge, 2);
    opna_sync_write(s, 0x27, 42);
    assert_eq!(opna_render_span(s, out.as_mut_ptr(), 256, 1, 0, &mut edge), 38);
    assert_eq!(edge, 2);
    opna_sync_write(s, 0x2f, 0);
    opna_sync_write(s, 0x2e, 0);
    assert_eq!(s.audio.prescaler, 2);
    assert_eq!(divider(s), 48);
    opna_sync_write(s, 0x2d, 0);
    opna_sync_write(s, 0x2e, 0);
    assert_eq!(divider(s), 72);

    // CH3 CSM count is independent of status enables. At /144 one sample
    // can contain two expirations. Compare their sequence to manual CSM.
    opna_reset(s);
    opna_sync_write(s, 0x24, 255);
    opna_sync_write(s, 0x25, 3);
    opna_sync_write(s, 0x27, 129);
    let mut counts = [0; 4];
    for count in &mut counts { *count = s.clock.advance(1, 144); }
    assert_eq!(counts, [1, 1, 1, 2]);
    opna_sync_write(s, 0x27, 1);
    assert_eq!(s.clock.advance(1, 144), 0);
}

unsafe fn prepare_eos(s: &mut OpnaState, reads: u32) {
    opna_sync_write(s, 0x101, 0xc0);
    opna_sync_write(s, 0x104, 0);
    opna_sync_write(s, 0x110, 0);
    opna_sync_write(s, 0x100, 0xa0);
    let a = &mut s.audio.adpcm;
    a.address = a.stop - 8 * reads;
    a.phase = -1;
    a.phase_delta = 8192;
}

unsafe fn status(s: &mut OpnaState) {
    let mut pcm = [0; 1024];
    for (end, mask) in [(12,7), (13,7), (14,7), (13,4)] {
        opna_reset(s);
        opna_sync_write(s, 0x29, mask);
        prepare_eos(s, end);
        opna_sync_write(s, 0x26, 255);
        opna_sync_write(s, 0x27, 10);
        let mut pos = 0;
        let mut edges = std::vec::Vec::new();
        while pos < 15 {
            let mut edge = 0;
            let n = opna_render_span(s, pcm.as_mut_ptr(), 15-pos, 2, pos % 2, &mut edge);
            assert!(n > 0);
            pos += n;
            if edge != 0 {
                edges.push((pos, edge));
                if end != 13 {
                    if edge == 4 { opna_sync_write(s, 0x110, 128); }
                    if edge == 2 { opna_sync_write(s, 0x27, 42); }
                }
            }
        }
        match (end,mask) {
            (12,_) => assert_eq!(edges, [(12,4),(13,2)]),
            (14,_) => assert_eq!(edges, [(13,2),(14,4)]),
            (13,7) => assert_eq!(edges, [(13,6)]),
            _ => assert_eq!(edges, [(13,4)]),
        }
    }
    // A and B end on the same sample, with EOS. Keep the line high
    // through another expiration; unmasking a held B creates a fresh edge.
    opna_reset(s);
    prepare_eos(s, 13);
    opna_sync_write(s, 0x24, 252); // A: 16 internal ticks
    opna_sync_write(s, 0x25, 0);
    opna_sync_write(s, 0x26, 255);
    opna_sync_write(s, 0x27, 15);
    let mut edge = 0;
    assert_eq!(opna_render_span(s, pcm.as_mut_ptr(), 256, 1, 0, &mut edge), 13);
    assert_eq!(edge, 7);
    let mut data = 0;
    assert_eq!(opna_sync_read(s, 0, 1, &mut data), 0);
    assert_eq!(data, 3);
    opna_render_span(s, pcm.as_mut_ptr(), 256, 1, 0, &mut edge);
    assert_eq!(edge, 0);
    assert_eq!(opna_sync_write(s, 0x29, 0), 0);
    assert_eq!(opna_sync_write(s, 0x29, 2), 2);
    opna_sync_write(s, 0x27, 0x20);
    assert_eq!(s.clock.flags, 1);
    opna_sync_write(s, 0x29, 4);
    s.audio.status_next = 4;
    opna_sync_write(s, 0x110, 128);
    assert_eq!(opna_sync_read(s, 256, 1, &mut data), 4);
    assert_eq!(data & 0x84, 0);
    assert_eq!(opna_sync_read(s, 256, 1, &mut data), 0);
    assert_eq!(data & 0x84, 4);
    let a = &mut s.audio;
    *a.adpcm.ram.add(128) = 91;
    let wave = [1, 0, 2, 0];
    opna_rhythm(s, 0, wave.as_ptr(), 2, 44100);
    opna_reset(s);
    assert_eq!(s.clock.flags, 0);
    assert!(!s.clock.irq);
    assert_eq!(*s.audio.adpcm.ram.add(128), 91);
    assert_eq!(s.audio.rhythm[0].samples_s16le, wave.as_ptr());
}

unsafe fn eos(s: &mut OpnaState) {
    let mut pcm = [0; 1024];
    // Verify predicted EOS against the decoder, including limit wrap,
    // repeat, the final discarded half-rate sample and a mid-stream delta change.
    for delta in [1351, 8192, 12911] {
        for wrap in [false, true] {
            for repeat in [false, true] {
                opna_reset(s);
                prepare_eos(s, 8);
                let a = &mut s.audio.adpcm;
                a.phase_delta = delta;
                if repeat { a.control1 |= 0x10; }
                if wrap {
                    a.stop = 64;
                    a.limit = 128;
                    a.address = 112;
                }
                let limit = adpcm::eos_limit(a, 200);
                for n in 1..=limit {
                    let mut edge = 0;
                    opna_render_span(s, pcm.as_mut_ptr(), 1, 2, (n-1)%2, &mut edge);
                    assert_eq!(edge & 4 != 0, !repeat && n == limit);
                }
            }
        }
    }
}

unsafe fn csm_and_isr(s: &mut OpnaState) {
    // Drive the oracle explicitly once per crystal expiration, after the
    // corresponding sample. CH3 feedback makes an early retrigger audible.
    let mut ram = [0; 262144];
    let mut oracle: OpnaState = core::mem::zeroed();
    opna_init(&mut oracle, size_of::<OpnaState>() as u32, &mut ram, 262144);
    opna_reset(s);
    for chip in [&mut *s, &mut oracle] {
        for slot in [0,4,8,12] {
            for (reg,val) in [(0x32,1),(0x42,0),(0x52,31),(0x62,8),(0x82,31)] {
                opna_sync_write(chip, reg+slot, val);
            }
        }
        for (reg,val) in [(0xb2,0x3f),(0xb6,0xc0),(0xa6,0x22),(0xa2,0x91),
                          (0x28,0xf2),(0x24,255),(0x25,3),(0x27,0x85)] {
            opna_sync_write(chip, reg, val);
        }
        prepare_eos(chip, 3);
    }
    let mut clocks = 0;
    for n in 1..=87u64 {
        let mut got = [0;4];
        let mut expected = [0;4];
        let mut edge = 0;
        assert_eq!(opna_render_span(s, got.as_mut_ptr(), 1, 1, 0, &mut edge), 1);
        opna_render(&mut oracle, expected.as_mut_ptr(), 1);
        assert_eq!(got, expected);
        let ticks = n * 7987200 / (144 * 44100);
        for _ in clocks..ticks { oracle.audio.apply_csm(); }
        clocks = ticks;
        if n == 3 {
            // An A already holds the line. EOS is visible alongside A but
            // doesn't introduce a new edge. Both chips receive the ISR write.
            assert_eq!(edge, 0);
            let mut flags = 0;
            opna_sync_read(s, 256, 1, &mut flags);
            assert_eq!(flags & 5, 5);
            opna_sync_write(s, 0xa2, 0xf0);
            opna_sync_write(&mut oracle, 0xa2, 0xf0);
        }
    }
    opna_reset(s);
    opna_sync_write(s, 0x2f, 0);
    s.clock.b_phase = 15;
    opna_sync_write(s, 0x24, 255);
    opna_sync_write(s, 0x25, 2);
    opna_sync_write(s, 0x26, 255);
    opna_sync_write(s, 0x27, 15);
    prepare_eos(s, 1);
    let mut pcm = [0;4];
    let mut edge = 0;
    opna_render_span(s, pcm.as_mut_ptr(), 1, 1, 0, &mut edge);
    assert_eq!(edge, 7);
}

unsafe fn snapshot_changes(s: &mut OpnaState) {
    let mut pcm = [0; 1024];
    let mut edge = 0;
    let mut changed = 0;
    opna_render_span_guest(s, pcm.as_mut_ptr(), 1, 1, 0, &mut edge, &mut changed);
    assert_eq!(changed, 0);
    opna_sync_write(s, 0x29, 0); // A masked expiry still changes the status port.
    opna_sync_write(s, 0x26, 255);
    opna_sync_write(s, 0x27, 10);
    opna_render_span_guest(s, pcm.as_mut_ptr(), 256, 1, 0, &mut edge, &mut changed);
    assert_eq!((edge, changed), (0, 1));
    opna_render_span_guest(s, pcm.as_mut_ptr(), 256, 1, 0, &mut edge, &mut changed);
    assert_eq!((edge, changed), (0, 0));
    opna_sync_write(s, 0x100, 0x80);
    opna_sync_write(s, 0x108, 0x35);
    s.audio.adpcm.phase = -1;
    s.audio.adpcm.phase_delta = 8192;
    opna_render_span_guest(s, pcm.as_mut_ptr(), 1, 1, 0, &mut edge, &mut changed);
    assert_eq!((edge, changed, s.audio.adpcm.fifo_count), (0, 1, 0));
    opna_sync_write(s, 0x100, 1);
    prepare_eos(s, 3);
    for _ in 0..5 {
        let before = clock_snapshot(s);
        opna_render_span_guest(s, pcm.as_mut_ptr(), 1, 2, 0, &mut edge, &mut changed);
        assert_eq!(changed, u32::from(before != clock_snapshot(s)));
        assert_eq!(edge, 0);
    }
}
