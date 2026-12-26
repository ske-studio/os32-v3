#include "../lib/rt/diag_wait.h"

static int report(KernelAPI *api, const char *text, int status)
{
    while (*text)
        api->shell_putchar(*text++, ATTR_WHITE);
    return status;
}

int main(int argc, char **argv, KernelAPI *api)
{
    int seconds = diag_option(api, &argc, argv, DIAG_PROBE_SECONDS, DIAG_MODES);
    if (seconds <= 0) return 1;

    api->serial_init(9600);
    if (!api->serial_is_initialized())
        return report(api, "PORT initialized failed\n", 1);
    u32 mode, baud, fifo;
    /* KAPI の出力の確かめ (TASK_KAPI_OUTPUT_GUARD) は NULL の欄もアプリを止める — 全欄を渡す */
    if (api->serial_get_status(&mode, &baud, &fifo) != 0 || mode != 0 || fifo != 1)
        return report(api, "PORT status failed\n", 2);
    if (api->serial_init_vfast(38400) != -1)
        return report(api, "PORT alternate rate failed\n", 3);
    if (api->serial_init_vfast(12345) != -2)
        return report(api, "PORT rejection failed\n", 4);
    if (api->serial_trygetchar() != -1)
        return report(api, "PORT empty try failed\n", 5);
    SerialDiag diag = { 1, 1, 1, 1 };
    if (api->serial_diag(&diag) || diag.oe || diag.fe || diag.pe || diag.overflow)
        return report(api, "PORT diag failed\n", 10);
    if (argc == 1)
        return report(api, "PORT settings OK\n", 0);

    /* The host waits for '?' before sending anything on channel A. */
    api->serial_puts("ESCC string output");
    if (api->serial_putchar('?'))
        return report(api, "PORT ready TX failed\n", 6);
    const unsigned char expected[] = { 0xa5, 0x5a };
    for (unsigned i = 0; i < sizeof(expected); ++i) {
        int byte = diag_wait(api, seconds, api->serial_trygetchar, -1);
        if (byte != expected[i])
            return report(api, "PORT receive failed\n", 7);
        if (api->serial_putchar((u8)byte))
            return report(api, "PORT echo TX failed\n", 8);
    }
    if (api->serial_trygetchar() != -1)
        return report(api, "PORT trailing try failed\n", 9);
    return report(api, "PORT echo OK\n", 0);
}
