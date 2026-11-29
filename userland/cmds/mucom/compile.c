#include "../../../lib/mucom88/mucom.h"
#include <unistd.h>

_Noreturn void mucom_abort(void)
{
    _exit(1);
}

int32_t mucom_compile_input(const uint8_t *src, uint32_t len, mucom_diag diag)
{
    return mucom_compile(src, len, NULL, 0, diag);
}
