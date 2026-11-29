//! Four-operator routing from fmgen Channel4.
use crate::{
    operator::{Clock, Lfo, Modulation, OFF},
    state::Channel,
    tables::{FEEDBACK, FM_AM, FM_PM, KEY_FRACTION},
};

type Route = fn(&mut Channel, Clock, Modulation) -> i32;

#[derive(Clone, Copy)]
struct VoiceRoute {
    channel: usize,
    calc: Route,
    pan: usize,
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

impl Channel {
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
        let modulation = core::array::from_fn(|i| self.operators[i].modulation(lfo));
        self.calc_route::<false>(self.algorithm, clock, modulation)
    }
    fn routed<const ALGORITHM: u32, const USE_LFO: bool, const DEFER: bool>(
        &mut self,
        clock: Clock,
        value: Modulation,
    ) -> i32 {
        self.calc_route::<DEFER>(ALGORITHM, clock, [USE_LFO.then_some(value); 4])
    }
    #[inline(always)]
    fn calc_route<const DEFER: bool>(
        &mut self,
        algo: u32,
        clock: Clock,
        lfo: [Option<Modulation>; 4],
    ) -> i32 {
        let [a, b, c, d] = &mut self.operators;
        // Operator 2 reads the previous sample of operator 1.
        let c_in = match algo {
            0 | 2 => b.out,
            1 => a.out + b.out,
            5 => a.out,
            _ => 0,
        };
        let c_out = c.calc_with_envelope::<DEFER>(c_in, clock, lfo[2]);
        let b_in = if matches!(algo, 0 | 3 | 4 | 5 | 6) {
            a.out
        } else {
            0
        };
        let b_out = b.calc_with_envelope::<DEFER>(b_in, clock, lfo[1]);
        let d_in = match algo {
            0 | 1 | 4 => c_out,
            2 => a.out + c_out,
            3 => b_out + c_out,
            5 => a.out,
            _ => 0,
        };
        let d_out = d.calc_with_envelope::<DEFER>(d_in, clock, lfo[3]);
        let feedback = a.feedback_with_envelope::<DEFER>(self.feedback, clock, lfo[0]);
        match algo {
            4 => b_out + d_out,
            5 | 6 => c_out + b_out + d_out,
            7 => c_out + b_out + d_out + feedback,
            _ => d_out,
        }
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
            pm: &pm_rows[0],
            am: &am_rows[0],
        }; 6];
        let mut voices = 0;
        let mut deferred = 0u8;
        for (i, ch) in self.channels[..count].iter().enumerate() {
            if active & (1 << (2 * i)) != 0 {
                // At most 256 samples, delta <= 2047 * 483. A strictly
                // positive final count means no operator deadline is crossed.
                let stable = ch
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
                    pm: &pm_rows[sensitivity & 7],
                    am: &am_rows[(sensitivity >> 4) & 3],
                };
                voices += 1;
            }
        }
        // With stable registers ordinary envelopes update their own derived
        // state on each transition. SSG-EG can relatch TL or reshape decay.
        let ch3_ssg =
            active & (1 << 4) != 0 && self.channels[2].operators.iter().any(|op| op.ssg_type != 0);
        if ch3_ssg {
            self.channel3_pending |= crate::registers::CH3_PREPARE;
        }
        let refresh_ssg = sequential && ch3_ssg;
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
}
