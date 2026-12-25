#include "sys/dev/usb/usb_core.h"
#include "../fail.h"

static int gone, polls;
void usbp_service_now(void)
{
    FAIL_IF(++polls > 2, "wait_ends_on_gone");
    if (polls == 2) gone = 1;
}

static int finished(void *ctx) { return *(int *)ctx; }

int probe(void)
{
    usb_wait(finished, &gone);
    FAIL_IF(!gone, "wait_ends_on_gone");
    usb_wait(finished, &gone);
    return 0;
}
