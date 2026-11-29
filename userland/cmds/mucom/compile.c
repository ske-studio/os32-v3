#include "../../../lib/mucom88/mucom.h"
#include <unistd.h>

extern int32_t mucom_compile_with_voices(const uint8_t *, uint32_t, uint8_t *,
                                         uint32_t, mucom_diag, uint8_t *);

_Noreturn void mucom_abort(void)
{
    _exit(1);
}

int32_t mucom_compile_input(const uint8_t *src, uint32_t len, uint8_t *out,
                            uint32_t cap, mucom_diag diag)
{
    uint8_t zero = 0;
    int32_t size = mucom_compile_with_voices(src, len, out, cap, diag, &zero);
    if (size >= 0 && zero) {
        static const char message[] = "mucom: FM voice @0 cannot be used.\n";
        write(2, message, sizeof(message) - 1);
        return MUCOM_INVALID;
    }
    return size;
}
