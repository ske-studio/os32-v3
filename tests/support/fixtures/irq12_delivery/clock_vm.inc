extern const u8 clock_start[], clock_busy[], clock_poll[], clock_poll_resume[], clock_isr[];
extern int clock_boot(unsigned rate);
static int clock_mode, clock_polling, clock_irets;
int clock_demand;
static unsigned clock_traps;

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
    require(++clock_traps < 100, "B ISR did not return");
    for (;;) {
        const u8 *pc = (const u8 *)((f[V86F_CS] << 4) + f[V86F_EIP]);
        if (!(f[V86F_EBX] & 255) && (pc == clock_busy || pc == clock_poll)) {
            clock_demand = 1;
            if (pc == clock_busy) {
                u32 irq[V86I_GS+1];
                for (unsigned i = 0; i < V86I_EIP; ++i) irq[i] = f[i];
                for (unsigned i = V86I_EIP; i <= V86I_GS; ++i) irq[i] = f[i+1];
                ++tick_count;
                __real_v86_reflect_irq(irq, 0);
                require(v86_tick_and_check_timeout(), "no IO slice");
                return;
            }
        }
        unsigned len = 1;
        int equal;
        switch (*pc) {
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
        case 0x74: case 0x75:
            if (!!(f[V86F_EFLAGS] & 0x40) == (*pc == 0x74))
                f[V86F_EIP] += (signed char)pc[1];
            len = 2;
            break;
        case 0xcf: {
            const u16 *sp = (const u16 *)((f[V86F_SS] << 4) + f[V86F_ESP]);
            require(!(v86_pic_state(0) >> 16) && !(v86_pic_state(1) >> 16), "both guest EOI");
            const u8 *resume = (const u8 *)(((u32)sp[1] << 4) + sp[0]);
            require(resume == (clock_polling ? clock_poll_resume : clock_busy), "IRET address");
            f[V86F_EIP] = sp[0]; f[V86F_CS] = sp[1]; f[V86F_EFLAGS] = EFLAGS_VM | sp[2];
            f[V86F_ESP] += 6;
            ++clock_irets;
            continue;
        }
        case 0xec: case 0xee: case 0xe6: case 0xf4:
            if (v86_gp_handler(f)) return;
            continue;
        default: require(0, "ISR status, pitch or ack"); return;
        }
        f[V86F_EIP] += len;
    }
}
