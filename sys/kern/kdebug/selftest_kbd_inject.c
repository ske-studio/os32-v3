#include "kselftest.h"
#include "kstring.h"
#include "console_attr.h"
#include "os32_kapi_shared.h"
#include "kbd_inject.h"
#include "appslot.h"
#include "con_sink.h"
#include "selftest_internal.h"
#include "platform_kdebug_kbd.h"

u32 kst_kbd_inject(void)
{
    u32 bad = 0;
    u32 saved_drop = kbd_inject_drop_count;
    kbd_inject_discard();

    /* (0) Boot has no fullscreen application or console reader. Keep the
     * expected rejection independent of the authorization implementation. */
    if (appslot_gfx_owner() >= APP_ID_MIN) bad = 1;
    if (con_sink_reader_get() != CON_SINK_NO_READER) bad = 1;
    if (kbd_inject((const u8 *)"A", 1) != (i32)OS32_ERR_EXIST) bad = 1;
    if (kbd_inject((const u8 *)0, 1) != (i32)OS32_ERR_INVAL)   bad = 1;
    if (kbd_inject_pending() != 0)                             bad = 1;

    /* 後始末: ブートの続きに持ち越さない */
    kbd_inject_discard();
    kdi_set_kbd_inject_drop_count(saved_drop);
    return bad;
}

#include "selftest_run.inc"
