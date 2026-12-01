//! Four-operator routing from fmgen Channel4.
use crate::{
    operator::{Clock, Lfo, Modulation, ToneStep, OFF},
    state::Channel,
    tables::{FEEDBACK, FM_AM, FM_PM, KEY_FRACTION},
};

type Block = fn(&mut Channel, Clock, Modulation, &mut [i32]);

type Route = fn(&mut Channel, Clock, Modulation) -> i32;

#[derive(Clone, Copy)]
struct VoiceRoute {
    channel: usize,
    calc: Route,
    pan: usize,
    modulated: bool,
    pm: &'static [i32; 256],
    am: &'static [u32; 256],
}

fn routes<const LFO: bool, const DEFER: bool>() -> [Route; 8] {
    [
        Channel::routed::<0, LFO, DEFER>,
        Channel::routed::<1, LFO, DEFER>,
        Channel::routed::<2, LFO, DEFER>,
        Channel::routed::<3, LFO, DEFER>,
        Channel::routed::<4, LFO, DEFER>,
        Channel::routed::<5, LFO, DEFER>,
        Channel::routed::<6, LFO, DEFER>,
        Channel::routed::<7, LFO, DEFER>,
    ]
}

fn blocks<const LFO: bool>() -> [Block; 8] {
    [
        Channel::block::<0, LFO>,
        Channel::block::<1, LFO>,
        Channel::block::<2, LFO>,
        Channel::block::<3, LFO>,
        Channel::block::<4, LFO>,
        Channel::block::<5, LFO>,
        Channel::block::<6, LFO>,
        Channel::block::<7, LFO>,
    ]
}

impl Channel {
    fn active_prefix(&self, clock: Clock, frames: usize) -> usize {
        let frames = frames as i32;
        if self.operators.iter().any(|op| op.remains_active(frames)) {
            return frames as usize;
        }
        let mut longest = 0;
        for op in &self.operators {
            longest = longest.max(op.active_prefix(clock, frames));
            if longest == frames {
                break;
            }
        }
        longest as usize
    }

    pub fn reset(&mut self, clock: Clock) {
        for op in &mut self.operators {
            op.reset(clock);
        }
    }
    pub fn prepare(&mut self, clock: Clock) -> u32 {
        let mut active = false;
        let mut am = false;
        for op in &mut self.operators {
            if op.dirty != 0 {
                op.prepare(clock);
            }
            active |= op.eg_phase != OFF;
            am |= op.amplitude_modulation != 0;
        }
        let mask = if am { 0x37 } else { 7 };
        u32::from(active) | (u32::from(self.operators[0].sensitivity & mask != 0) << 1)
    }
    pub fn set_fnum(&mut self, f: u32) {
        for op in &mut self.operators {
            op.set_fnum(f);
        }
    }
    pub fn set_kckf(&mut self, kc: u32, kf: u32) {
        const KC: [u32; 16] = [
            5197, 5506, 5833, 6180, 6180, 6547, 6937, 7349, 7349, 7786, 8249, 8740, 8740, 9259,
            9810, 10394,
        ];
        let coarse = (KC[(kc & 15) as usize] + 2) & !3;
        let dp = (coarse * KEY_FRACTION[(kf & 63) as usize] as u32) & !0x7ffff;
        for op in &mut self.operators {
            op.set_dp_bn(dp >> (19 - ((kc >> 4) & 7)), (kc >> 2) & 31);
        }
    }
    pub fn key_control(&mut self, mask: u32, clock: Clock) {
        for (i, op) in self.operators.iter_mut().enumerate() {
            op.key(mask & (1 << i) != 0, clock);
        }
    }
    pub fn set_algorithm(&mut self, algo: u32) {
        self.algorithm = algo;
        self.operators[0].reset_feedback();
    }
    pub fn set_feedback(&mut self, fb: u32) {
        self.feedback = FEEDBACK[fb as usize] as u32;
    }
    pub fn set_ms(&mut self, ms: u32) {
        for op in &mut self.operators {
            op.set_ms(ms);
        }
    }
    pub fn mute(&mut self, mute: bool) {
        for op in &mut self.operators {
            op.set_mute(mute);
        }
    }
    pub fn refresh(&mut self) {
        for op in &mut self.operators {
            op.dirty = 1;
        }
    }
    pub fn lfo(&self, pm: u8, am: u8) -> Lfo {
        Lfo {
            pm: FM_PM[(self.operators[0].sensitivity as usize & 7) * 256 + pm as usize],
            am,
        }
    }
    pub fn calc(&mut self, clock: Clock, lfo: Option<Lfo>) -> i32 {
        let modulation = core::array::from_fn(|i| {
            self.operators[i]
                .modulation(lfo)
                .map(|v| self.operators[i].tone_step(v))
        });
        self.calc_route::<false>(self.algorithm, clock, modulation)
    }
    fn routed<const ALGORITHM: u32, const USE_LFO: bool, const DEFER: bool>(
        &mut self,
        clock: Clock,
        value: Modulation,
    ) -> i32 {
        let steps = core::array::from_fn(|i| USE_LFO.then(|| self.operators[i].tone_step(value)));
        self.calc_route::<DEFER>(ALGORITHM, clock, steps)
    }
    fn block<const ALGORITHM: u32, const LFO: bool>(
        &mut self,
        clock: Clock,
        value: Modulation,
        mono: &mut [i32],
    ) {
        if !LFO || (value.am == 0 && value.pm == 0) {
            self.block_samples::<ALGORITHM, LFO>(clock, [None; 4], mono);
        } else {
            let steps = core::array::from_fn(|i| Some(self.operators[i].tone_step(value)));
            self.block_samples::<ALGORITHM, LFO>(clock, steps, mono);
        }
    }
    #[inline(always)]
    fn block_samples<const ALGORITHM: u32, const LFO: bool>(
        &mut self,
        clock: Clock,
        steps: [Option<ToneStep>; 4],
        mono: &mut [i32],
    ) {
        let mut out = self.operators.each_ref().map(|op| op.out);
        let mut previous_a = self.operators[0].previous_out;
        // Only A feeds its two-sample history back into the loop. Capture
        // the other operators’ history once, just before the last sample.
        let Some((last, mut remaining)) = mono.split_last_mut() else {
            return;
        };
        let delta: [u32; 4] = core::array::from_fn(|i| self.operators[i].sample_delta(steps[i]));
        let mut phase = self.operators.each_ref().map(|op| op.phase);
        while !remaining.is_empty() {
            let run = self.envelope_run(clock, remaining.len());
            let rows: [_; 4] = core::array::from_fn(|i| self.operators[i].wave_row(steps[i]));
            let (samples, tail) = remaining.split_at_mut(run);
            remaining = tail;
            for sample in samples {
                let tone = |i: usize, input: i32| {
                    let v = crate::state::Operator::wave_at(phase[i], rows[i], input);
                    phase[i] = phase[i].wrapping_add(delta[i]);
                    v
                };
                *sample += Self::block_frame::<ALGORITHM, LFO>(
                    &mut out,
                    &mut previous_a,
                    self.feedback,
                    tone,
                );
            }
        }
        for (op, p) in self.operators.iter_mut().zip(phase) {
            op.phase = p;
        }
        let previous = out;
        *last += Self::block_frame::<ALGORITHM, LFO>(
            &mut out,
            &mut previous_a,
            self.feedback,
            |i, input| {
                let op = &mut self.operators[i];
                op.step_envelope(clock);
                op.sample(input, steps[i])
            },
        );
        // Only feedback retains history in LFO mode, including zero depth.
        for (i, op) in self.operators.iter_mut().enumerate() {
            op.out = out[i];
            if i == 0 || !LFO {
                op.previous_out = previous[i];
            }
        }
    }

    // Apply any deadline on the first sample. Later samples can use that
    // level while every countdown stays strictly positive after subtraction.
    fn envelope_run(&mut self, clock: Clock, frames: usize) -> usize {
        let mut run = frames as i32;
        for op in &mut self.operators {
            op.step_envelope(clock);
            if op.eg_count <= (run - 1) * op.eg_count_delta {
                run = if op.eg_count <= op.eg_count_delta {
                    1
                } else {
                    1 + (op.eg_count - 1) / op.eg_count_delta
                };
            }
        }
        for op in &mut self.operators {
            op.eg_count -= (run - 1) * op.eg_count_delta;
        }
        run as usize
    }

    #[inline(always)]
    fn block_frame<const ALGORITHM: u32, const LFO: bool>(
        out: &mut [i32; 4],
        previous_a: &mut i32,
        shift: u32,
        mut tone: impl FnMut(usize, i32) -> i32,
    ) -> i32 {
        let [b, c, d] = Self::modulators(ALGORITHM, out[0], out[1], |i, v| tone(i, v >> 1));
        let input = crate::state::Operator::feedback_phase(out[0], *previous_a, shift);
        *previous_a = out[0];
        let a = tone(0, input);
        *out = [a, b, c, d];
        Self::carriers(ALGORITHM, b, c, d, if LFO { a } else { *previous_a })
    }

    #[inline(always)]
    fn modulators(
        algo: u32,
        a: i32,
        previous_b: i32,
        mut calc: impl FnMut(usize, i32) -> i32,
    ) -> [i32; 3] {
        // Operator C reads the previous sample of B before B advances.
        let c_in = match algo {
            0 | 2 => previous_b,
            1 => a + previous_b,
            5 => a,
            _ => 0,
        };
        let c = calc(2, c_in);
        let b_in = if matches!(algo, 0 | 3 | 4 | 5 | 6) {
            a
        } else {
            0
        };
        let b = calc(1, b_in);
        let d_in = match algo {
            0 | 1 | 4 => c,
            2 => a + c,
            3 => b + c,
            5 => a,
            _ => 0,
        };
        [b, c, calc(3, d_in)]
    }

    #[inline(always)]
    fn carriers(algo: u32, b: i32, c: i32, d: i32, feedback: i32) -> i32 {
        match algo {
            4 => b + d,
            5 | 6 => c + b + d,
            7 => c + b + d + feedback,
            _ => d,
        }
    }

    #[inline(always)]
    fn calc_route<const DEFER: bool>(
        &mut self,
        algo: u32,
        clock: Clock,
        lfo: [Option<ToneStep>; 4],
    ) -> i32 {
        let [b, c, d] = Self::modulators(
            algo,
            self.operators[0].out,
            self.operators[1].out,
            |i, input| self.operators[i].calc_with_envelope::<DEFER>(input, clock, lfo[i]),
        );
        let feedback =
            self.operators[0].feedback_with_envelope::<DEFER>(self.feedback, clock, lfo[0]);
        Self::carriers(algo, b, c, d, feedback)
    }
    pub fn calc_noise(&mut self, noise: u32, clock: Clock, lfo: Option<Lfo>) -> i32 {
        const ROUTE: [[usize; 5]; 8] = [
            [0, 1, 1, 2, 3],
            [1, 0, 0, 1, 2],
            [1, 1, 1, 0, 2],
            [0, 1, 2, 1, 2],
            [0, 1, 2, 2, 1],
            [0, 1, 0, 1, 1],
            [0, 1, 2, 1, 1],
            [1, 0, 1, 0, 0],
        ];
        let [bi, bo, ci, co, out] = ROUTE[self.algorithm as usize];
        let [a, b, c, d] = &mut self.operators;
        self.buffer = [a.out, 0, 0, 0];
        a.feedback(self.feedback, clock, lfo);
        self.buffer[bo] += b.calc(self.buffer[bi], clock, lfo);
        self.buffer[co] += c.calc(self.buffer[ci], clock, lfo);
        let delayed = d.out;
        d.noise(noise, clock);
        self.buffer[out] + delayed
    }
}

impl crate::state::AudioState {
    /// Add FM to the interleaved mix accumulator for this render block.
    pub fn fm_mix(&mut self, stereo_scratch: &mut [i32]) {
        self.fm_span(stereo_scratch, false);
    }

    pub(crate) fn fm_span(&mut self, stereo_scratch: &mut [i32], sequential: bool) -> usize {
        let frames = stereo_scratch.len() / 2;
        if frames == 0 {
            return 0;
        }
        let clock = Clock::new(self.prescaler);
        use crate::registers::{CH3_FREQUENCY, CH3_PREPARE};
        let pending = self.channel3_pending;
        self.channel3_pending = 0;
        if pending & CH3_FREQUENCY != 0 {
            if self.timer_control_shadow & 0xc0 == 0 {
                self.channels[2].set_fnum(self.fnum[2]);
            } else {
                let [f0, f1, f2] = self.channel3_fnum;
                for (op, f) in self.channels[2]
                    .operators
                    .iter_mut()
                    .zip([f1, f2, f0, self.fnum[2]])
                {
                    op.set_fnum(f);
                }
            }
        } else if pending & CH3_PREPARE != 0 {
            self.channels[2].refresh();
        }
        let count = if self.reg29 & 0x80 != 0 { 6 } else { 3 };
        let mut active = 0;
        for (i, ch) in self.channels[..count].iter_mut().enumerate() {
            active |= ch.prepare(clock) << (2 * i);
        }
        if active & 0x555 == 0 {
            if sequential {
                stereo_scratch.fill(0);
            }
            return frames;
        }
        let use_lfo = self.reg22 & 8 != 0 && active & 0xaaa != 0;
        if use_lfo {
            self.mix_active::<true>(stereo_scratch, sequential, clock, count, active)
        } else {
            self.mix_active::<false>(stereo_scratch, sequential, clock, count, active)
        }
    }

    fn mix_active<const LFO: bool>(
        &mut self,
        stereo_scratch: &mut [i32],
        sequential: bool,
        clock: Clock,
        count: usize,
        active: u32,
    ) -> usize {
        use crate::tables::{FM_GAIN, OPNA_AM, OPNA_PM};
        let frames = stereo_scratch.len() / 2;
        let algorithms = routes::<LFO, false>();
        let sustained = routes::<LFO, true>();
        let pm_rows = FM_PM.as_chunks::<256>().0;
        let am_rows = FM_AM.as_chunks::<256>().0;
        let mut routes = [VoiceRoute {
            channel: 0,
            calc: algorithms[0],
            pan: 0,
            modulated: false,
            pm: &pm_rows[0],
            am: &am_rows[0],
        }; 6];
        // With stable registers ordinary envelopes update their own derived
        // state on each transition. SSG-EG can relatch TL or reshape decay.
        let ch3_ssg =
            active & (1 << 4) != 0 && self.channels[2].operators.iter().any(|op| op.ssg_type != 0);
        let block_render = sequential && !ch3_ssg && frames >= 8;
        let mut voices = 0;
        let mut deferred = 0u8;
        for (i, ch) in self.channels[..count].iter().enumerate() {
            if active & (1 << (2 * i)) != 0 {
                // At most 256 samples, delta <= 2047 * 483. A strictly
                // positive final count means no operator deadline is crossed.
                let stable = !block_render
                    && ch
                        .operators
                        .iter()
                        .all(|op| op.eg_count > op.eg_count_delta * frames as i32);
                let route = if stable {
                    deferred |= 1 << i;
                    sustained[ch.algorithm as usize]
                } else {
                    algorithms[ch.algorithm as usize]
                };
                let sensitivity = ch.operators[0].sensitivity as usize;
                routes[voices] = VoiceRoute {
                    channel: i,
                    calc: route,
                    pan: usize::from(self.pan[i] & 3),
                    modulated: LFO && active & (2 << (2 * i)) != 0,
                    pm: &pm_rows[sensitivity & 7],
                    am: &am_rows[(sensitivity >> 4) & 3],
                };
                voices += 1;
            }
        }
        if ch3_ssg {
            self.channel3_pending |= crate::registers::CH3_PREPARE;
        }
        let refresh_ssg = sequential && ch3_ssg;
        // Channel-first rendering is valid until the first voice stops or
        // channel 3 needs its next per-sample SSG refresh.
        if block_render {
            return self.mix_blocks::<LFO>(stereo_scratch, clock, &routes[..voices]);
        }
        let mut used = frames;
        for (frame, stereo) in stereo_scratch.chunks_exact_mut(2).enumerate() {
            let mut stopped = false;
            if LFO {
                let index = ((self.lfo_count >> 15) & 255) as usize;
                self.pm_level = OPNA_PM[index] as u32;
                self.am_level = OPNA_AM[index] as u32;
                self.lfo_count = self.lfo_count.wrapping_add(self.lfo_step);
            }
            let mut bus = [0; 4];
            for route in &routes[..voices] {
                let ch = &mut self.channels[route.channel];
                let lfo = if LFO {
                    let value = Modulation {
                        pm: route.pm[self.pm_level as u8 as usize],
                        am: route.am[self.am_level as u8 as usize],
                    };
                    self.pm_value = value.pm;
                    value
                } else {
                    Modulation { pm: 0, am: 0 }
                };
                bus[route.pan] += (route.calc)(ch, clock, lfo);
                if sequential && ch.operators.iter().all(|op| op.eg_phase == OFF) {
                    stopped = true;
                }
            }
            for (sample, sum) in stereo.iter_mut().zip([bus[2] + bus[3], bus[1] + bus[3]]) {
                let scaled = (sum.clamp(-32768, 32767) * FM_GAIN[0]) >> 14;
                if sequential {
                    *sample = scaled;
                } else {
                    *sample += scaled;
                }
            }
            if stopped {
                used = frame + 1;
                break;
            }
            // Channel 3 refreshes its envelope parameters at each legacy sample boundary.
            if refresh_ssg && frame + 1 < frames {
                self.channels[2].refresh();
                self.channels[2].prepare(clock);
            }
        }
        for route in &routes[..voices] {
            let i = route.channel;
            if deferred & (1 << i) != 0 {
                for op in &mut self.channels[i].operators {
                    op.eg_count -= op.eg_count_delta * used as i32;
                }
            }
        }
        used
    }

    fn mix_blocks<const LFO: bool>(
        &mut self,
        stereo_scratch: &mut [i32],
        clock: Clock,
        routes: &[VoiceRoute],
    ) -> usize {
        use crate::tables::{FM_GAIN, OPNA_AM, OPNA_PM};
        let mut frames = stereo_scratch.len() / 2;
        for route in routes {
            frames = self.channels[route.channel].active_prefix(clock, frames);
        }
        let stereo_scratch = &mut stereo_scratch[..2 * frames];
        let kernels = blocks::<LFO>();
        let pan = routes[0].pan;
        let same_pan = routes.iter().all(|route| route.pan == pan);
        // Each voice produces mono samples. Voices with common pan can
        // share an accumulator and clip once before writing both channels.
        let mut storage = [core::mem::MaybeUninit::uninit(); 256];
        let mono = storage[..frames].write_copy_of_slice(&[0; 256][..frames]);
        if !same_pan {
            stereo_scratch.fill(0);
        }
        for (i, route) in routes.iter().enumerate() {
            if !same_pan && i != 0 {
                mono.fill(0);
            }
            let ch = &mut self.channels[route.channel];
            let kernel = kernels[ch.algorithm as usize];
            if !route.modulated {
                kernel(ch, clock, Modulation { pm: 0, am: 0 }, mono);
            } else {
                let mut count = self.lfo_count;
                let mut first = 0;
                while first < frames {
                    let index = ((count >> 15) & 255) as usize;
                    let value = Modulation {
                        pm: route.pm[OPNA_PM[index] as usize],
                        am: route.am[OPNA_AM[index] as usize],
                    };
                    let mut end = first + 1;
                    count = count.wrapping_add(self.lfo_step);
                    while end < frames && ((count >> 15) & 255) as usize == index {
                        count = count.wrapping_add(self.lfo_step);
                        end += 1;
                    }
                    kernel(ch, clock, value, &mut mono[first..end]);
                    first = end;
                }
            }
            if !same_pan && route.pan != 0 {
                for (pair, &v) in stereo_scratch.chunks_exact_mut(2).zip(mono.iter()) {
                    if route.pan & 2 != 0 {
                        pair[0] += v;
                    }
                    if route.pan & 1 != 0 {
                        pair[1] += v;
                    }
                }
            }
        }
        if LFO {
            let last = self
                .lfo_count
                .wrapping_add(self.lfo_step * (frames as u32 - 1));
            let index = ((last >> 15) & 255) as usize;
            self.pm_level = OPNA_PM[index] as u32;
            self.am_level = OPNA_AM[index] as u32;
            self.pm_value = routes[routes.len() - 1].pm[self.pm_level as u8 as usize];
            self.lfo_count = last.wrapping_add(self.lfo_step);
        }
        if same_pan {
            for (pair, &v) in stereo_scratch.chunks_exact_mut(2).zip(mono.iter()) {
                let v = (v.clamp(-32768, 32767) * FM_GAIN[0]) >> 14;
                pair[0] = if pan & 2 != 0 { v } else { 0 };
                pair[1] = if pan & 1 != 0 { v } else { 0 };
            }
            return frames;
        }
        for sample in stereo_scratch {
            *sample = ((*sample).clamp(-32768, 32767) * FM_GAIN[0]) >> 14;
        }
        frames
    }
}
