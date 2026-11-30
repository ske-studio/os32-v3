//! Integer i386 channel kernels. Rust advances envelopes at span boundaries.
use crate::{
    operator::{wave_table, Clock, Modulation},
    state::{Channel, Operator},
    tables::SINE,
};

#[repr(C)]
struct Voice {
    phase: u32,
    delta: u32,
    wave: *const i16,
    out: i32,
    previous: i32,
}

type Kernel = unsafe extern "C" fn(*mut Voice, *mut i32, *mut i32, u32, *const u32);

macro_rules! kernels {
    ($($name:ident),+) => {{
        extern "C" {
            $(fn $name(voices: *mut Voice, mono: *mut i32, end: *mut i32, shift: u32,
                       sine: *const u32);)+
        }
        [$($name as Kernel),+]
    }}
}

const PLAIN: [Kernel; 8] =
    kernels!(opna_fm0, opna_fm1, opna_fm2, opna_fm3, opna_fm4, opna_fm5, opna_fm6, opna_fm7);
const LFO: [Kernel; 8] = kernels!(
    opna_fml0, opna_fml1, opna_fml2, opna_fml3, opna_fml4, opna_fml5, opna_fml6, opna_fml7
);

// Consume the samples strictly before this operator's next deadline.
// The step rate changes only when Rust handles the deadline itself.
#[inline(always)]
fn stable_samples(op: &mut Operator, remaining: usize) -> usize {
    let n = remaining as i32;
    let delta = op.eg_count_delta;
    let used = if op.eg_count <= delta {
        0
    } else if op.eg_count > n * delta {
        n
    } else {
        (op.eg_count - 1) / delta
    };
    op.eg_count -= used * delta;
    used as usize
}

#[inline]
pub(crate) fn render<const ALGORITHM: u32, const MODULATED: bool>(
    ch: &mut Channel,
    clock: Clock,
    value: Modulation,
    mono: &mut [i32],
) {
    let kernel = if MODULATED { LFO } else { PLAIN }[ALGORITHM as usize];
    render_channel(ch, clock, value, mono, kernel);
}

fn render_channel(
    ch: &mut Channel,
    clock: Clock,
    value: Modulation,
    mono: &mut [i32],
    kernel: Kernel,
) {
    let steps = ch.operators.each_ref().map(|op| op.tone_step(value));
    let mut voices: [Voice; 4] = core::array::from_fn(|i| Voice {
        phase: ch.operators[i].phase,
        delta: steps[i].delta,
        wave: wave_table(
            ch.operators[i]
                .wave_level
                .wrapping_add(steps[i].attenuation),
        ),
        out: ch.operators[i].out,
        previous: ch.operators[i].previous_out,
    });
    let n = mono.len();
    let mut next = ch.operators.each_mut().map(|op| stable_samples(op, n));
    let mut start = 0;
    while start < n {
        for i in 0..4 {
            if next[i] == start {
                let op = &mut ch.operators[i];
                op.step_envelope(clock);
                voices[i].wave = wave_table(op.wave_level.wrapping_add(steps[i].attenuation));
                next[i] = start + 1 + stable_samples(op, n - start - 1);
            }
        }
        let end = next[0].min(next[1]).min(next[2].min(next[3]));
        let range = mono[start..end].as_mut_ptr_range();
        // The kernel exclusively owns four voices and a nonempty mono span.
        unsafe {
            kernel(
                voices.as_mut_ptr(),
                range.start,
                range.end,
                ch.feedback,
                SINE.as_ptr(),
            );
        }
        start = end;
    }
    for (op, v) in ch.operators.iter_mut().zip(voices) {
        op.phase = v.phase;
        op.out = v.out;
        op.previous_out = v.previous;
    }
}

core::arch::global_asm!(r#"
.text
// Keep three phases in registers. EBP addresses the four voices and
// the fourth phase is in memory so CL remains free for feedback.
.macro fm_tone i, history
    .if \i == 0
        mov edx, ebx
        add ebx, [ebp + {delta}]
    .elseif \i == 1
        mov edx, esi
        add esi, [ebp + {size} + {delta}]
    .elseif \i == 2
        mov edx, edi
        add edi, [ebp + 2*{size} + {delta}]
    .else
        mov edx, [ebp + 3*{size} + {phase}]
        mov ecx, [ebp + 3*{size} + {delta}]
        add ecx, edx
        mov [ebp + 3*{size} + {phase}], ecx
    .endif
    shr edx, 19
    add eax, edx
    and eax, 1023
    mov edx, [esp+36]
    mov eax, [edx + eax*4]
    mov edx, [ebp + \i*{size} + {wave}]
    movsx eax, word ptr [edx + eax*2]
    .if \history
        mov edx, [ebp + \i*{size} + {out}]
        mov [ebp + \i*{size} + {prev}], edx
    .endif
    mov [ebp + \i*{size} + {out}], eax
.endm

.macro fm_channel name, alg, lfo
.global \name
.hidden \name
.type \name,@function
\name:
    push ebp
    push ebx
    push esi
    push edi
    mov ebp, [esp+20]
    mov ebx, [ebp + {phase}]
    mov esi, [ebp + {size} + {phase}]
    mov edi, [ebp + 2*{size} + {phase}]
.Lsample\@:
    // C reads B from the preceding sample.
    xor eax, eax
    .if \alg == 0 || \alg == 1 || \alg == 2
        mov eax, [ebp + {size} + {out}]
    .endif
    .if \alg == 1 || \alg == 5
        add eax, [ebp + {out}]
    .endif
    sar eax, 1
    fm_tone 2, 1-\lfo
    xor eax, eax
    .if \alg == 0 || \alg == 3 || \alg == 4 || \alg == 5 || \alg == 6
        mov eax, [ebp + {out}]
        sar eax, 1
    .endif
    fm_tone 1, 1-\lfo
    xor eax, eax
    .if \alg <= 4
        mov eax, [ebp + 2*{size} + {out}]
    .endif
    .if \alg == 2 || \alg == 5
        add eax, [ebp + {out}]
    .elseif \alg == 3
        add eax, [ebp + {size} + {out}]
    .endif
    sar eax, 1
    fm_tone 3, 1-\lfo
    .if \alg >= 4
        add eax, [ebp + {size} + {out}]
    .endif
    .if \alg >= 5
        add eax, [ebp + 2*{size} + {out}]
    .endif
    .if \alg == 7 && !\lfo
        add eax, [ebp + {out}]
    .endif
    mov edx, [esp+24]
    add [edx], eax

    xor eax, eax
    mov ecx, [esp+32]
    cmp ecx, 31
    jae .Lfeedback\@
    mov eax, [ebp + {out}]
    add eax, [ebp + {prev}]
    shl eax, 17
    sar eax, cl
    sar eax, 19
.Lfeedback\@:
    fm_tone 0, 1
    .if \alg == 7 && \lfo
        mov edx, [esp+24]
    add [edx], eax
    .endif
    mov edx, [esp+24]
    add edx, 4
    mov [esp+24], edx
    cmp edx, [esp+28]
    jne .Lsample\@
    mov [ebp + {phase}], ebx
    mov [ebp + {size} + {phase}], esi
    mov [ebp + 2*{size} + {phase}], edi
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
.size \name, .-\name
.endm
.irp n,0,1,2,3,4,5,6,7
    fm_channel opna_fm\n, \n, 0
    fm_channel opna_fml\n, \n, 1
.endr
.purgem fm_tone
.purgem fm_channel
"#,
    size = const core::mem::size_of::<Voice>(),
    phase = const core::mem::offset_of!(Voice, phase),
    delta = const core::mem::offset_of!(Voice, delta),
    wave = const core::mem::offset_of!(Voice, wave),
    out = const core::mem::offset_of!(Voice, out),
    prev = const core::mem::offset_of!(Voice, previous),
);
