#include "r128_send.h"

u32 r128_words[4097];
static const struct r128_sender *sender;

u32 r128_card_addr(const struct gfx2_surf *s)
{
    return s->gpu_off + (s->pool == GFX2_POOL_GART ? 0x02000000 : 0);
}

u32 r128_send_kind(void)
{
    return sender == &r128_ring ? 3 : sender == &r128_cce ? 2 : sender ? 1 : 0;
}

int r128_send_start(void)
{
    if (sender) return 0;
    const struct r128_sender *choices[] = {&r128_ring, &r128_cce, &r128_mmio};
    for (u32 i = 0; i < 3; i++) {
        if (3 - i > r128->step) continue;
        int rc = choices[i]->start();
        if (rc == OS32_ERR_NOSYS) continue;
        if (!rc) sender = choices[i];
        return rc;
    }
    return OS32_ERR_NOSYS;
}

static int timeout(void)
{
    r128_engine_reset();
    return OS32_ERR_IO;
}

int r128_send(const u32 *words, u32 n)
{
    if (!sender) return OS32_ERR_IO;
    int rc = sender->send(words, n);
    return rc == OS32_ERR_TIMEOUT ? timeout() : rc;
}

int r128_kick(void)
{
    if (sender && sender->kick) sender->kick();
    return 0;
}

int r128_idle(u32 dl_us)
{
    if (!sender) return 0;
    u32 limit = dl_us < R128_WAIT_US ? dl_us : R128_WAIT_US;
    int rc = sender->idle(limit);
    return rc == OS32_ERR_TIMEOUT && limit == R128_WAIT_US ? timeout() : rc;
}

int r128_send_stop(void)
{
    if (!sender) return 0;
    u32 done, failed;
    int rc = sender->idle(R128_WAIT_US);
    if (!rc) r128_fence_state(&done, &failed);
    int halt = sender->halt();
    sender = NULL;
    return rc || halt ? OS32_ERR_IO : 0;
}

void r128_sender_reset(void)
{
    if (sender == &r128_mmio) r128_engine_pulse();
    else if (sender) sender->halt();
    sender = NULL;
}

int r128_hostdata(const struct gfx2_exec *ex)
{
    if (!sender) return OS32_ERR_IO;
    int rc = sender->hostdata(ex);
    return rc == OS32_ERR_TIMEOUT ? timeout() : rc;
}
