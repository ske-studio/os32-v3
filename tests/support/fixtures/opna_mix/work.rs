// Count operations in the host probe. Scalar PCM alone cannot distinguish
// a redundant calculation from its strength-reduced equivalent.
use std::cell::Cell;
thread_local! {
    static MULTIPLIES: Cell<u32> = const { Cell::new(0) };
    static WEIGHTS: Cell<u32> = const { Cell::new(0) };
    static NOISE: Cell<u32> = const { Cell::new(0) };
}
trait CountMultiply {
    fn counted_mul(self, rhs: Self) -> Self;
}
impl CountMultiply for u32 {
    fn counted_mul(self, rhs: Self) -> Self {
        MULTIPLIES.set(MULTIPLIES.get() + 1);
        self.wrapping_mul(rhs)
    }
}
struct WeightReads([i32; 16]);
impl std::ops::Index<usize> for WeightReads {
    type Output = i32;
    fn index(&self, index: usize) -> &i32 {
        WEIGHTS.set(WEIGHTS.get() + 1);
        &self.0[index]
    }
}

pub fn check_work() {
    let mut p: state::Psg = unsafe { std::mem::zeroed() };
    p.init(0);
    p.set_reg(7, 0x37, 0); // noise on A
    p.set_reg(8, 15, 0);
    p.set_reg(9, 16, 0); // envelope on B
    p.set_reg(11, 255, 0);
    p.set_reg(13, 0, 0); // initial envelope level is nonzero
    p.mix(&mut [0; 16]);
    assert_eq!(NOISE.get(), 1);
    assert_eq!(WEIGHTS.get(), 0, "full gate weights");
    assert_eq!(MULTIPLIES.get(), 0, "32-tick phase advance");
    p.set_reg(8, 0, 0);
    p.mix(&mut [0; 16]);
    assert_eq!(NOISE.get(), 1, "inaudible noise");
    p.set_reg(7, 0x38, 0);
    p.set_reg(9, 15, 0);
    MULTIPLIES.set(0);
    p.mix(&mut [0; 128]);
    assert_eq!(MULTIPLIES.get(), 1, "256-tick phase advance plus idle envelope");
}

struct VoiceRow([i32; 16]);
impl std::ops::Index<usize> for VoiceRow {
    type Output = i32;
    fn index(&self, index: usize) -> &i32 {
        assert_ne!(self.0[15], 0, "silent voice in four-tick sum");
        &self.0[index]
    }
}
