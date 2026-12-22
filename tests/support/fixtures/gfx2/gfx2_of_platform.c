struct of_io_log of_io;
#include "sys/platform/powermac/display_provider.c"
void fixture_firmware(struct of_fb_desc *d)
{
    saved = *d;
    gfx_backend_of_fb.prepare = prepare;
    gfx_backend_of_fb.init = init;
    gfx_backend_of_fb.enter = enter;
    gfx_backend_of_fb.shutdown = shutdown;
}
