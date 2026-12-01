extern const u8 clock_start[], clock_busy[], clock_poll[], clock_poll_resume[], clock_isr[];
extern const u8 clock_wait_mask[], clock_unmasked[], clock_pitch_write[];
extern int clock_boot(unsigned rate, int kernel);
static int clock_mode, clock_polling, clock_irets, compare_trace;
static u32 bus_trace[200000], trace_count, reference_count;

static void record_bus(u32 event)
{
    if (fault_location) return;
    require(trace_count < sizeof bus_trace / sizeof *bus_trace, "guest trace capacity");
    if (compare_trace) require(bus_trace[trace_count] == event, "guest IN and IRQ order");
    else bus_trace[trace_count] = event;
    ++trace_count;
}
int clock_demand;
extern unsigned clock_samples;
static unsigned irq_sample;
unsigned clock_ms;
static unsigned clock_traps, start_ms, start_samples, start_underruns;
extern unsigned clock_underruns;
extern void clock_millisecond(void);

void clock_foreground_ms(void)
{
    ++clock_ms;
    clock_millisecond();
    if (!(clock_ms % 10)) ++tick_count;
}
extern void clock_measure_start(void);
extern void clock_report(unsigned, unsigned, unsigned, unsigned);
enum { WARMUP_IRQ = 100, END_IRQ = 1550 };

static void clock_vm_prepare(struct v86_context *c)
{
    *c = (struct v86_context){.cs = (u32)clock_start >> 4,
        .eip = (u32)clock_start & 15, .eflags = EFLAGS_VM | EFLAGS_IF,
        .ss = (u32)guest_stack >> 4, .esp = sizeof guest_stack,
        .ebx = clock_polling << 8};
    guest_ivt[0x14*2] = (u32)clock_isr & 15;
    guest_ivt[0x14*2+1] = (u32)clock_isr >> 4;
    v86_pic_set_imr(0, 0x7f);
    v86_pic_set_imr(1, 0xef);
}

static void clock_vm_enter(const struct v86_context *c)
{
    u32 f[V86F_GS+1] = {0};
    f[V86F_CS] = c->cs; f[V86F_EIP] = c->eip; f[V86F_EFLAGS] = c->eflags;
    f[V86F_SS] = c->ss; f[V86F_ESP] = c->esp;
    f[V86F_EAX] = c->eax; f[V86F_EBX] = c->ebx; f[V86F_EDX] = c->edx;
    require(++clock_traps < (clock_irets + 1u) * 100 + 1000, "B ISR did not return");
    for (;;) {
        const u8 *pc = (const u8 *)((f[V86F_CS] << 4) + f[V86F_EIP]);
        if (pc == clock_isr) {
            /* Old B deadline in 1/104 us, normalized to 44.1 kHz. */
            unsigned expected = ((clock_irets + 1ull) * (256 - 210) * 30000 * 441 +
                                 1039999) / 1040000;
            if (clock_polling != 2) require(clock_samples == expected, "Ys Timer B deadline");
            record_bus(0x80000000 | clock_samples);
            irq_sample = clock_samples;
        }
        if (pc == clock_pitch_write) record_bus(0x40000000 | clock_samples);
        /* Wait for the first Timer B period with IRQ12 masked and IF set. */
        if ((pc == clock_wait_mask && clock_samples < (46 * 30000ull * 441 + 1039999) / 1040000) ||
            (!(f[V86F_EBX] & 255) && (pc == clock_busy || pc == clock_poll_resume))) {
            clock_demand = 1;
            u32 irq[V86I_GS+1];
            for (unsigned i = 0; i < V86I_EIP; ++i) irq[i] = f[i];
            for (unsigned i = V86I_EIP; i <= V86I_GS; ++i) irq[i] = f[i+1];
            ++clock_ms;
            clock_millisecond();
            if (clock_ms % 10) {
                if (v86_refill_timer_irq(irq)) return;
                continue;
            }
            ++tick_count;
            __real_v86_reflect_irq(irq, 0);
            require(v86_tick_and_check_timeout(), "no IO slice");
            return;
        }
        unsigned len = 1;
        int equal;
        switch (*pc) {
        case 0xfa: f[V86F_EFLAGS] &= ~EFLAGS_IF; break;
        case 0xfb: f[V86F_EFLAGS] |= EFLAGS_IF; break;
        case 0x80:
            require(pc[1] == 0xff, "CMP BH");
            equal = ((f[V86F_EBX] >> 8) & 255) == pc[2];
            f[V86F_EFLAGS] = (f[V86F_EFLAGS] & ~0x40u) | (equal << 6);
            len = 3;
            break;
        case 0xba: f[V86F_EDX] = pc[1] | (pc[2] << 8); len = 3; break;
        case 0xb0: f[V86F_EAX] = pc[1]; len = 2; break;
        case 0xb3: f[V86F_EBX] = (f[V86F_EBX] & ~255u) | pc[1]; len = 2; break;
        case 0x84:
        case 0x3c:
            equal = *pc == 0x3c ? (u8)f[V86F_EAX] == pc[1] :
                    pc[1] == 0xff ? !(f[V86F_EBX] & 0xff00) : !(f[V86F_EBX] & 255);
            f[V86F_EFLAGS] = (f[V86F_EFLAGS] & ~0x40u) | (equal << 6);
            len = 2;
            break;
        case 0x0f:
            require(pc[1] != 0x0b, "ISR status, pitch or ack"); /* Guest UD2. */
            require(pc[1] == 0x85, "near JNE");
            if (!(f[V86F_EFLAGS] & 0x40)) f[V86F_EIP] += (short)(pc[2] | pc[3] << 8);
            len = 4;
            break;
        case 0x74: case 0x75:
            if (!!(f[V86F_EFLAGS] & 0x40) == (*pc == 0x74))
                f[V86F_EIP] += (signed char)pc[1];
            len = 2;
            break;
        case 0xcf: {
            const u16 *sp = (const u16 *)((f[V86F_SS] << 4) + f[V86F_ESP]);
            require(!(v86_pic_state(0) >> 16) && !(v86_pic_state(1) >> 16), "both guest EOI");
            const u8 *resume = (const u8 *)(((u32)sp[1] << 4) + sp[0]);
            require(resume == (clock_polling == 2 && !clock_irets ? clock_unmasked : clock_polling ? clock_poll_resume : clock_busy), "IRET address");
            f[V86F_EIP] = sp[0]; f[V86F_CS] = sp[1]; f[V86F_EFLAGS] = EFLAGS_VM | sp[2];
            f[V86F_ESP] += 6;
            require(clock_samples == irq_sample, "Ys ISR sample position");
            if (++clock_irets == WARMUP_IRQ) {
                clock_measure_start();
                start_ms = clock_ms;
                start_samples = clock_samples;
                start_underruns = clock_underruns;
            }
            if (clock_irets == END_IRQ) {
                unsigned ms = clock_ms - start_ms;
                unsigned hz = (clock_samples - start_samples) * 1000 / ms;
                unsigned b_hz = (END_IRQ - WARMUP_IRQ) * 1000 / ms;
                clock_report(ms, clock_samples - start_samples, END_IRQ - WARMUP_IRQ,
                             clock_underruns - start_underruns);
                require(hz >= 43600 && hz <= 44600 && b_hz >= 74 && b_hz <= 76,
                        "Ys wall clock rate");
                require(clock_underruns == start_underruns, "Ys steady PCM underrun");
            }
            if (clock_irets < (clock_polling == 2 ? 2 : END_IRQ) && resume != clock_unmasked) f[V86F_EBX] &= ~255u;
            continue;
        }
        case 0xe4: case 0xec: case 0xee: case 0xe6: case 0xf4:
            if (v86_gp_handler(f)) return;
            if (*pc == 0xe4) {
                require((u8)f[V86F_EAX] == 16, "masked Timer B held in IRR");
                record_bus((pc[1] << 8) | (u8)f[V86F_EAX]);
            }
            if (*pc == 0xec) record_bus(((f[V86F_EDX] & 65535) << 8) | (u8)f[V86F_EAX]);
            continue;
        default: require(0, "ISR status, pitch or ack"); return;
        }
        f[V86F_EIP] += len;
    }
}
