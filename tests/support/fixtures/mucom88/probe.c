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

void _start(void)
{
    _Alignas(16) uint8_t state[64];
    if (mucom_state_size() > sizeof(state) || mucom_state_align() > 16 ||
        mucom_play_empty(state, sizeof(state)) != 0 ||
        mucom_compile_input(NULL, 0, diagnostic) != MUCOM_INVALID || !diagnosed)
        _exit(1);
    uint8_t data[67];
    if (mucom_compile((const uint8_t *)"A c", 3, data, sizeof(data), NULL) != sizeof(data) ||
        data[52] != 24 || data[53] != 0x50)
        _exit(2);
    _exit(0);
}
