// FMVDAT and CRYDAT contain 28 entries. A sequence of volume commands either
// adds a constant to the incoming volume or replaces it. The R level is either
// retained or replaced. Thus every index check restricts one of three incoming
// bytes: volume, R level, or their wrapping sum. This lets us check ]0 and
// nested repeats without expanding the song.
#[derive(Clone, Copy)]
struct Arc { first: u8, width: u8 }

impl Arc {
    const ALL: Self = Self { first: 0, width: 255 };

    fn contains(self, n: u8) -> bool { n.wrapping_sub(self.first) <= self.width }

    // Apart from ALL, each arc has at most 56 adjacent values on the byte ring.
    fn intersect(self, other: Self) -> Option<Self> {
        if self.width == 255 { return Some(other) }
        if other.width == 255 { return Some(self) }
        let (a, b) = if self.contains(other.first) { (self, other) } else { (other, self) };
        let distance = b.first.wrapping_sub(a.first);
        Some(Self { first: b.first, width: b.width.min(a.width.checked_sub(distance)?) })
    }
}

#[derive(Clone, Copy, Default, PartialEq)]
struct State { volume: u8, level: u8, on: bool }

#[derive(Clone, Copy)]
struct Path {
    possible: bool,
    allowed: [Arc; 3],
    // Bits 0 and 1 select the components retained from the input.
    retained: u8,
    end: State,
}

impl Path {
    fn identity(on: bool) -> Self {
        Self { possible: true, allowed: [Arc::ALL; 3], retained: 3,
               end: State { on, ..State::default() } }
    }

    fn constrain(&mut self, components: u8, arc: Arc) {
        if arc.width == 255 { return }
        let mut bias = 0u8;
        if components & 1 != 0 { bias = self.end.volume; }
        if components & 2 != 0 { bias = bias.wrapping_add(self.end.level); }
        let input = components & self.retained;
        if input == 0 { self.possible &= arc.contains(bias); return }
        let slot = &mut self.allowed[usize::from(input - 1)];
        let shifted = Arc { first: arc.first.wrapping_sub(bias), ..arc };
        if let Some(common) = slot.intersect(shifted) { *slot = common; }
        else { self.possible = false; }
    }

    fn output(self, input: State) -> State {
        let mut end = self.end;
        if self.retained & 1 != 0 { end.volume = end.volume.wrapping_add(input.volume); }
        if self.retained & 2 != 0 { end.level = end.level.wrapping_add(input.level); }
        end
    }

    fn then(mut self, next: Self) -> Self {
        self.possible &= next.possible;
        for (i, arc) in next.allowed.into_iter().enumerate() {
            self.constrain(i as u8 + 1, arc);
        }
        self.end = next.output(self.end);
        self.retained &= next.retained;
        self
    }

    fn apply(self, state: State) -> Option<State> {
        (self.possible && self.allowed[0].contains(state.volume)
            && self.allowed[1].contains(state.level)
            && self.allowed[2].contains(state.volume.wrapping_add(state.level)))
            .then(|| self.output(state))
    }
}

// An escape leaves the repeat counter at one. A normal repeat end restores
// its initial count. Only counters enclosing L can be read before the next [.
#[derive(Clone, Copy)]
struct Effect { path: [Path; 2], written: u16, ones: u16 }

impl Effect {
    fn identity() -> Self {
        Self { path: [Path::identity(false), Path::identity(true)], written: 0, ones: 0 }
    }

    fn then(self, next: Self) -> Self {
        Self { path: self.path.map(|p| p.then(next.path[usize::from(p.end.on)])),
               written: self.written | next.written,
               ones: (self.ones & !next.written) | next.ones }
    }

    fn times(mut self, mut n: u16) -> Self {
        let mut result = Self::identity();
        while n != 0 {
            if n & 1 != 0 { result = result.then(self); }
            n >>= 1;
            if n != 0 { self = self.then(self); }
        }
        result
    }

    fn counters(self, previous: u16) -> u16 { (previous & !self.written) | self.ones }

    fn exit(mut self, bit: u16, escaped: bool) -> Self {
        self.written |= bit;
        if escaped { self.ones |= bit; } else { self.ones &= !bit; }
        self
    }
}

struct Program<'a> {
    data: &'a [u8],
    // Byte offset of ] for each active repeat at the part restart.
    enclosing: [usize; 16],
}

impl Program<'_> {
    fn word(&self, at: usize) -> usize {
        usize::from(u16::from_le_bytes([self.data[at], self.data[at + 1]]))
    }

    fn bit(&self, close: usize) -> u16 {
        self.enclosing.iter().position(|&p| p == close).map_or(0, |i| 1 << i)
    }

    fn count(&self, close: usize) -> u16 {
        u16::from(self.data[close + 1].wrapping_sub(1)) + 1
    }

    // Compiler-emitted FM instructions only. The caller checks the part
    // boundary before inspecting operands, including tied/split notes.
    fn size(&self, at: usize) -> Option<usize> {
        Some(match *self.data.get(at)? {
            0..=0x7f | 0xf0 | 0xf1 | 0xf3 | 0xf8 | 0xf9 | 0xfb => 2,
            0x80..=0xef | 0xfd => 1,
            0xf2 | 0xfc => 4,
            0xf4 => match self.data.get(at + 1)? {
                0 => 7, 1 | 2 => 2, 3 | 4 | 6 => 3, 5 => 4, _ => return None,
            },
            0xf5 | 0xfa | 0xfe | 0xff => 3,
            0xf6 | 0xf7 => 5,
        })
    }

    fn command(&self, at: usize) -> Effect {
        let op = self.data[at];
        let mut effect = Effect::identity();
        for path in &mut effect.path {
            match op {
                0xf1 => { path.retained &= !1; path.end.volume = self.data[at + 1]; }
                0xfb => path.end.volume = self.data[at + 1],
                0xff if self.data[at + 1] == 0xf3 => {
                    path.retained &= !2;
                    path.end.level = self.data[at + 2];
                    path.end.on = true;
                }
                0xff if self.data[at + 1] == 0xf5 => path.end.on = self.data[at + 2] != 0,
                _ => continue,
            }
            if path.end.on {
                path.constrain(3, Arc { first: 0, width: 2 * 28 - 1 });
            }
        }
        effect
    }

    fn close(&self, open: usize) -> usize { open + 1 + self.word(open + 1) - 2 }

    fn escape(&self, mut at: usize, end: usize) -> usize {
        while at < end {
            match self.data[at] {
                0xfe => break,
                0xf5 => at = self.close(at) + 5,
                _ => at += self.size(at).unwrap(),
            }
        }
        at
    }

    // A complete loop executes the whole body n-1 times, then its prefix.
    fn iterations(&self, start: usize, close: usize, n: u16) -> Effect {
        let slash = self.escape(start, close);
        let prefix = self.sequence(start, slash, 0);
        let tail = if slash < close { self.sequence(slash + 3, close, 0) } else { Effect::identity() };
        prefix.then(tail).times(n - 1).then(prefix).exit(self.bit(close), slash < close)
    }

    fn step(&self, at: usize, counters: u16) -> (Effect, usize) {
        match self.data[at] {
            0xf5 => {
                let close = self.close(at);
                (self.iterations(at + 3, close, self.count(close)), close + 5)
            }
            // These two cases are reached only when starting at L inside [].
            0xfe => {
                let close = at + 1 + self.word(at + 1) - 1;
                let last = counters & self.bit(close) != 0 || self.count(close) == 1;
                (Effect::identity(), if last { close + 5 } else { at + 3 })
            }
            0xf6 => {
                let bit = self.bit(at);
                let n = if counters & bit != 0 { 1 } else { self.count(at) };
                let effect = if n == 1 { Effect::identity().exit(bit, false) }
                    else { self.iterations(at + 3 - self.word(at + 3), at, n - 1) };
                (effect, at + 5)
            }
            _ => (self.command(at), at + self.size(at).unwrap()),
        }
    }

    fn sequence(&self, mut at: usize, end: usize, mut counters: u16) -> Effect {
        let mut total = Effect::identity();
        while at < end {
            let (effect, next) = self.step(at, counters);
            counters = effect.counters(counters);
            total = total.then(effect);
            at = next;
        }
        total
    }

    // Refine only the first failing loop, to report the actual source command.
    fn trace(&self, mut at: usize, end: usize, mut state: State, mut counters: u16) -> usize {
        while at < end {
            let (effect, next) = self.step(at, counters);
            let Some(after) = effect.path[usize::from(state.on)].apply(state) else {
                let (start, close, n) = match self.data[at] {
                    0xf5 => (at + 3, self.close(at), self.count(self.close(at))),
                    0xf6 => (at + 3 - self.word(at + 3), at, self.count(at) - 1),
                    _ => return at,
                };
                let slash = self.escape(start, close);
                let prefix = self.sequence(start, slash, 0);
                let tail = if slash < close { self.sequence(slash + 3, close, 0) } else { Effect::identity() };
                for i in 0..n {
                    let Some(s) = prefix.path[usize::from(state.on)].apply(state) else {
                        return self.trace(start, slash, state, counters);
                    };
                    state = s;
                    if i + 1 < n {
                        let Some(s) = tail.path[usize::from(state.on)].apply(state) else {
                            return self.trace(slash + 3, close, state, counters);
                        };
                        state = s;
                    }
                }
                return at;
            };
            state = after;
            counters = effect.counters(counters);
            at = next;
        }
        end
    }
}

pub enum Error {
    Index(usize),
    Instruction(usize),
}

// Offsets passed here are relative to this part. Validate the emitted structure
// before following offsets; historical split/tie encodings can change alignment.
pub fn invalid(data: &[u8], restart: Option<usize>) -> Option<Error> {
    let mut program = Program { data, enclosing: [usize::MAX; 16] };
    let mut openings = [0; 16];
    let mut stack = [0; 16];
    let mut depth = 0;
    let mut at = 0;
    let mut saw_restart = false;
    while at < data.len() {
        if restart == Some(at) {
            saw_restart = true;
            program.enclosing[..depth].copy_from_slice(&stack[..depth]);
        }
        let Some(size) = program.size(at) else { return Some(Error::Instruction(at)) };
        if size > data.len() - at { return Some(Error::Instruction(at)) }
        match data[at] {
            0xf5 => {
                let offset = program.word(at + 1);
                if offset < 4 || depth == stack.len() { return Some(Error::Instruction(at)) }
                let close = program.close(at);
                if data.get(close) != Some(&0xf6) { return Some(Error::Instruction(at)) }
                openings[depth] = at;
                stack[depth] = close;
                depth += 1;
            }
            0xf6 => {
                if depth == 0 || stack[depth - 1] != at { return Some(Error::Instruction(at)) }
                let back = program.word(at + 3);
                if back != at - openings[depth - 1] { return Some(Error::Instruction(at)) }
                depth -= 1;
            }
            0xfe => {
                let counter = at + 1 + program.word(at + 1);
                if depth == 0 || counter != stack[depth - 1] + 1 { return Some(Error::Instruction(at)) }
            }
            _ => {}
        }
        at += size;
    }
    if depth != 0 { return Some(Error::Instruction(openings[depth - 1])) }
    let mut state = State::default();
    let mut counters = 0;
    let mut start = 0;
    // Brent cycle detection uses constant storage even when entering an enclosing
    // repeat after its final escape. Most L cycles stabilize after one traversal.
    let mut checkpoint = None;
    let mut cached = None;
    let (mut power, mut steps) = (1u64, 0u64);
    loop {
        let effect = match cached {
            Some((position, mask, effect)) if position == start && mask == counters => effect,
            _ => {
                let effect = program.sequence(start, data.len(), counters);
                cached = Some((start, counters, effect));
                effect
            }
        };
        let Some(after) = effect.path[usize::from(state.on)].apply(state) else {
            return Some(Error::Index(program.trace(start, data.len(), state, counters)));
        };
        state = after;
        counters = effect.counters(counters);
        start = restart.filter(|_| saw_restart)?;
        if checkpoint == Some((state, counters)) { return None }
        if steps == 0 || steps == power {
            checkpoint = Some((state, counters));
            power = power.saturating_mul(2);
            steps = 0;
        }
        steps += 1;
    }
}
