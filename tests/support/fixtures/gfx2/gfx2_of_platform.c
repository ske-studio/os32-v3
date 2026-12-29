struct of_io_log of_io;
#include "sys/platform/powermac/display_provider.c"
#include "of_geforce.inc"
void fixture_firmware(struct of_fb_desc *d)
{
    saved = *d;
    reserved_kind = LEDGER_SF_OF_FB;
    gfx_backend_of_fb.prepare = prepare;
    gfx_backend_of_fb.init = init;
    gfx_backend_of_fb.enter = enter;
    gfx_backend_of_fb.leave = leave;
    gfx_backend_of_fb.shutdown = shutdown;
}
