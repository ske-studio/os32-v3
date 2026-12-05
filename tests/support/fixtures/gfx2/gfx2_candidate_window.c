#include "packed_window.h"

static int trial(int fail)
{
    u8 old_bytes[8] = {1,2,3,4,5,6,7,8};
    u8 next_bytes[16] = {0};
    next_bytes[11] = 0x39;
    GfxSyncCtx old = window(old_bytes, sizeof(old_bytes), 4);
    GfxSyncCtx next = window(next_bytes, sizeof(next_bytes), 8);
    GfxSyncCtx *published = &old;
    u8 old_client = 0xa6, next_client = 0, lease = 3;
    if (gfxsync_read_rows(&next, 3, 1, 1, 1, &next_client, 1)) return 1;
    if (published != &old || next_client != 0x39) return 2;
    if (fail) {
        /* The transient binding uses candidate CLIENT; rollback must recover
         * the old lease and its uncommitted value as well as the raw scan. */
        u8 *active_client=&next_client;
        lease=0;
        u8 restored = 0;
        if (gfxsync_read_rows(&old, 3, 1, 1, 1, &restored, 1)) return 1;
        active_client=&old_client;
        lease=3;
        if (restored != 8 || published != &old || *active_client != 0xa6 || lease != 3) return 3;
    } else {
        published = &next;
        lease++;
        if (published->t.va != next_bytes || lease != 4) return 4;
    }
    return 0;
}
void _start(void)
{
    int rc = trial(0);
    if (!rc) rc = trial(1);
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
