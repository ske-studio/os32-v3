#include "lib/mucom88/mucom.h"
#define OFFSET(field) offsetof(struct mucom_event, field)
__attribute__((section(".mucom_c"), used))
const uint8_t layout[] = {sizeof(struct mucom_event), _Alignof(struct mucom_event),
    OFFSET(tick), OFFSET(cursor), OFFSET(bank), OFFSET(reg), OFFSET(value), OFFSET(reserved)};

extern int32_t mucom_compile_input(const uint8_t *, uint32_t, mucom_diag);
extern int32_t mucom_play_empty(void *, uint32_t);
static int diagnosed;
static void diagnostic(int32_t code, uint32_t line, uint32_t byte)
{
    diagnosed = code == MUCOM_INVALID && line == 1 && byte == 1;
}

/* Linux qemu-user exit, only in the freestanding link fixture. */
_Noreturn void _exit(int rc)
{
#ifdef __i386__
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
#else
    register int call __asm__("r0") = 1;
    register int status __asm__("r3") = rc;
    __asm__ volatile("sc" :: "r"(call), "r"(status) : "memory");
#endif
    __builtin_unreachable();
}

/* Link the captured raw DATA into this freestanding probe on both CPUs. */
__asm__(".pushsection .rodata\n"
        "note_data: .incbin \"tests/support/fixtures/mucom88/reference/note.data\"\n"
        ".popsection");
extern const uint8_t note_data[];

void _start(void)
{
    static _Alignas(16) uint8_t state[65536 + 2048];
    if (mucom_state_size() > sizeof(state) || mucom_state_align() > 16 ||
        mucom_play_empty(state, sizeof(state)) != 0 ||
        mucom_stop(state, NULL, 0) != 0 ||
        mucom_compile_input(NULL, 0, diagnostic) != MUCOM_INVALID || !diagnosed)
        _exit(1);
    struct mucom_event row;
    if (mucom_init(state, sizeof(state), note_data, 67) != 0)
        _exit(2);
    for (unsigned i = 0; i < 37; i++)
        if (mucom_next(state, 0, &row, 1) != 1 || row.cursor != i || row.tick != 0)
            _exit(3);
    if (mucom_next(state, 1, NULL, 0) != MUCOM_PENDING ||
        mucom_stop(state, NULL, 0) != MUCOM_PENDING)
        _exit(4);
    for (unsigned i = 0; i < 10; i++)
        if (mucom_stop(state, &row, 1) != 1 || row.tick != 0 || row.cursor != 37 + i ||
            row.bank || row.reg != (i < 7 ? 0x28 : i + 1) || row.value != (i < 7 ? i : 0))
            _exit(5);
    if (mucom_stop(state, NULL, 0) != 0)
        _exit(6);
    _exit(0);
}
