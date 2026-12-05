#include "libgfx_attach_internal.h"
#include "gfx_direct_internal.h"

extern int test_event(int event);
int gfx_direct, gfx_ready, gfx_packed;
u16 gfx_gen;
GFX_Framebuffer gfx_fb;
static struct gfx_attach_ref gfx_ref;
static struct gfx_attach_view gfx_view;

int gfx_flush(void) { return test_event(1); }
void gfx_cmd_drop(void) { test_event(3); }
static int unlease(u32 token) { return token == 7 ? test_event(2) : OS32_ERR_INVAL; }
static const struct gfx_attach_port port = {.unlease=unlease};
const struct gfx_attach_port *gfx_attach_port = &port;

void test_lease(void) { gfx_view.token = 7; }

#include GFX2_SUSPEND_BODY
