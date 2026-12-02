#[path = "../../../../lib/os32_opna/src/state.rs"]
mod state;
#[path = "../../../../lib/os32_opna/src/tables.rs"]
mod tables;
#[path = "../../../../lib/os32_opna/src/rhythm.rs"]
mod rhythm;

use state::AudioState;

fn state() -> AudioState {
    unsafe { core::mem::zeroed() }
}

fn pack(data: &[u8], n: u32, hz: u32) -> Vec<u8> {
    let mut bytes = b"RPAK\x01\0\x06\0".to_vec();
    for ch in 0..6 {
        bytes.extend(((80 + ch * data.len()) as u32).to_le_bytes());
        bytes.extend(n.to_le_bytes());
        bytes.extend(hz.to_le_bytes());
    }
    for _ in 0..6 {
        bytes.extend(data);
    }
    bytes
}

fn install(s: &mut AudioState, bytes: &[u8]) -> bool {
    rhythm::install_pack(s, bytes, Vec::leak(vec![0; 4 * bytes.len()]))
}

fn render(s: &mut AudioState, frames: usize) -> Vec<i32> {
    let mut result = vec![0; frames * 2];
    unsafe { rhythm::mix(s, &mut result); }
    result
}

#[test]
fn validation_is_atomic() {
    let good = pack(&[0x70], 1, 4000);
    for hz in [4000,96000] {
        assert!(install(&mut state(), &pack(&[0x70], 1, hz)));
    }
    let mut errors = vec![good[..85].to_vec(), [good.as_slice(), &[0]].concat(),
                          pack(&[0], 0, 44100), pack(&[0], 2, 3999),
                          pack(&[0], 2, 96001), vec![0;262145]];
    for (offset,value) in [(0,0),(4,2),(6,7),(20,80),(72,255)] {
        let mut bad = good.clone();
        bad[offset] = value;
        errors.push(bad);
    }
    for bad in errors {
        let mut s = state();
        assert!(!install(&mut s, &bad));
        assert_eq!(s.rhythm_ready,0);
        assert!(install(&mut s, &good));
        let previous = s.rhythm[0].samples_s16le;
        assert!(!install(&mut s,&bad));
        assert_eq!(s.rhythm[0].samples_s16le,previous);
        assert_eq!(s.rhythm_ready,1);
    }
}

#[test]
fn each_voice_sounds() {
    let bytes = std::fs::read(std::env::var_os("RHYTHM_PACK").unwrap()).unwrap();
    let mut s = state();
    assert!(install(&mut s, &bytes));
    rhythm::write(&mut s, 0x11, 63);
    for voice in 0..6 {
        rhythm::reset(&mut s);
        rhythm::write(&mut s, 0x18 + voice, 0xdf);
        rhythm::write(&mut s, 0x10, 1 << voice);
        assert!(render(&mut s, 2048).iter().any(|&sample| sample != 0), "silent voice");
    }
}
