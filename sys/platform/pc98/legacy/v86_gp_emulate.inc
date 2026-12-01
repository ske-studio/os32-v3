#include "v86_fm_shadow.inc"

static int v86_fm_byte(u32 *frame, const u8 *pc, unsigned len, u16 port)
{
    unsigned op = pc[len];
    int string = op == 0x6c || op == 0x6e;
    int writing = op == 0xee || op == 0x6e;
    u32 mask = U16_MAX, address = 0;
    unsigned repeat = 0;
    u8 byte = frame[V86F_EAX];
    if (string) {
        u32 segment = frame[V86F_DS];
        for (unsigned i = 0; i < len; ++i) {
            switch (pc[i]) {
            case 0x67: mask = ~0u; break;
            case 0xf2: case 0xf3: repeat = 1; break;
            case 0x26: segment = frame[V86F_ES]; break;
            case 0x2e: segment = frame[V86F_CS]; break;
            case 0x36: segment = frame[V86F_SS]; break;
            case 0x3e: segment = frame[V86F_DS]; break;
            case 0x64: segment = frame[V86F_FS]; break;
            case 0x65: segment = frame[V86F_GS]; break;
            }
        }
        if (repeat && !(frame[V86F_ECX] & mask)) {
            v86_advance_ip(frame, len + 1);
            return 0;
        }
        if (!writing) segment = frame[V86F_ES];
        u32 offset = frame[writing ? V86F_ESI : V86F_EDI] & mask;
        u32 base = (segment & U16_MAX) << X86_REAL_SEG_SHIFT;
        if (offset >= V86_GUEST_MAP_END || (!writing && !v86_guest_range_ok(base + offset, 1)) ||
            !v86_guest_read_ok(base + offset, 1)) {
            v86_exit_reason = V86_EXIT_FAULT;
            return 1;
        }
        address = base + offset;
        if (writing) byte = *(const u8 *)address;
    }
    struct boot_fm *fm = v86_sound_current();
    if (fm || v86_session.fm_batch) {
        int result = 1;
        if (fm) {
            u32 value = byte;
            int edge = v86_sound_io(fm, port, writing, byte, &value);
            if (edge < 0) {
                v86_exit_reason = V86_EXIT_FAULT;
                return 1;
            }
            if (edge) v86_pic_soft_sound(1);
            byte = value;
        } else result = v86_fm_batch_byte(port, writing, &byte);
        if (result < 0) {
            save_slice(frame, V86F_EIP);
            v86_exit_reason = V86_EXIT_FM_FULL;
            return 1;
        }
        if (result > 0) {
            if (string) {
                u32 *index = &frame[writing ? V86F_ESI : V86F_EDI];
                if (!writing) *(u8 *)address = byte;
                int delta = frame[V86F_EFLAGS] & (1u << 10) ? -1 : 1;
                *index = (*index & ~mask) | ((*index + delta) & mask);
                if (repeat) {
                    u32 count = (frame[V86F_ECX] - 1) & mask;
                    frame[V86F_ECX] = (frame[V86F_ECX] & ~mask) | count;
                    if (count) return 0;
                }
            } else if (!writing) v86_set_al(frame, byte);
            v86_advance_ip(frame, len + 1);
            return 0;
        }
    }
    save_slice(frame, V86F_EIP);
    slice_context->io_write = writing;
    slice_context->io_value = writing ? byte : 0;
    slice_context->io_port = port;
    slice_context->io_length = len + 1;
    slice_context->io_string = string;
    slice_context->io_repeat = repeat;
    slice_context->io_mask = mask;
    slice_context->io_address = address;
    v86_exit_reason = V86_EXIT_FM_IO;
    return 1;
}

static int v86_gp_emulate(u32 *frame, const u8 *pc, u32 len, int opsize16)
{
    u16 port;

    port = (u16)frame[V86F_EDX];
    if (slice_context && port <= 0x18f && port + 3 >= 0x188) {
        unsigned op = pc[len];
        unsigned width = op == 0xed || op == 0xef || op == 0x6d || op == 0x6f
                         ? (opsize16 ? 2 : 4) : 1;
        if (port >= 0x188 && (op == 0xec || op == 0xee || op == 0x6c || op == 0x6e))
            return v86_fm_byte(frame, pc, len, port);
        if (port + width > 0x188 && width > 1) {
            v86_exit_reason = V86_EXIT_FAULT;
            return 1;
        }
    }

    switch (pc[len]) {
    /* ---- IN ---- */
    case 0xE4:  /* IN AL, imm8 */
        port = pc[len + 1];
        v86_set_al(frame, v86_io_in(port, 1));
        v86_advance_ip(frame, len + 2);
        return 0;

    case 0xE5:  /* IN AX, imm8 */
        port = pc[len + 1];
        v86_set_ax(frame, v86_io_in(port, 2));
        v86_advance_ip(frame, len + 2);
        return 0;

    case 0xEC:  /* IN AL, DX */
        port = (u16)(frame[V86F_EDX] & U16_MAX);
        v86_set_al(frame, v86_io_in(port, 1));
        v86_advance_ip(frame, len + 1);
        return 0;

    case 0xED:  /* IN AX, DX */
        port = (u16)(frame[V86F_EDX] & U16_MAX);
        v86_set_ax(frame, v86_io_in(port, 2));
        v86_advance_ip(frame, len + 1);
        return 0;

    /* ---- OUT ---- */
    case 0xE6:  /* OUT imm8, AL */
        port = pc[len + 1];
        v86_io_out(port, 1, frame[V86F_EAX] & U8_MAX);
        v86_advance_ip(frame, len + 2);
        return 0;

    case 0xE7:  /* OUT imm8, AX */
        port = pc[len + 1];
        v86_io_out(port, 2, frame[V86F_EAX] & U16_MAX);
        v86_advance_ip(frame, len + 2);
        return 0;

    case 0xEE:  /* OUT DX, AL */
        port = (u16)(frame[V86F_EDX] & U16_MAX);

        v86_io_out(port, 1, frame[V86F_EAX] & U8_MAX);
        v86_advance_ip(frame, len + 1);
        return 0;

    case 0xEF:  /* OUT DX, AX */
        port = (u16)(frame[V86F_EDX] & U16_MAX);
        v86_io_out(port, 2, frame[V86F_EAX] & U16_MAX);
        v86_advance_ip(frame, len + 1);
        return 0;

    case 0xCD:  /* INT imm8 */
        /* V86 の INT n は IOPL に関係なくプロテクトモードの IDT を引く。
         * DPL0 のゲートはここへ落ちる。DPL3 の 80h は v86_int80 へ行く。
         * (IOPL=3 が消してくれるのは CLI/STI/PUSHF/POPF/IRET のほう) */
        {
            u32 vec = pc[len + 1];
            v86_advance_ip(frame, len + 2);
            if (v86_bios_is_hle(vec)) {
                /* HLE 対象: レジスタと CF を直接書いて戻す。
                 * INT は配送前に落ちているのでゲストスタックは無傷。 */
                v86_bios_dispatch(frame, vec);
            } else {
                /* それ以外はゲスト自身の IVT (多くは BIOS ROM) へ流す */
                if (!v86_inject_int(frame, vec)) {
                    v86_exit_reason = V86_EXIT_FAULT;
                    return 1;
                }
            }
        }
        return 0;

    case 0xF4:  /* HLT — Phase 1 から引き続きセッション終了の合図 */
        v86_exit_reason = V86_EXIT_HLT;
        return 1;

    default:
        /* INS/OUTS (6C-6F) と 0x0F 2 バイトオペコードは未対応。
         * 1987 年のゲームが使う可能性は低いが、必要になったら足す。 */
        v86_exit_reason = V86_EXIT_UNKNOWN_OP;
        return 1;
    }
}
