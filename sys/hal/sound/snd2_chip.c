#include "snd2_int.h"
#include "kstring.h"

extern int res_owner_get(void);

/* S1 allocates PCM devs 0..15. IS enumerates both sets of stable devs. */
#define CHIP_BASE 16U
#define CHIP_COUNT 16U
typedef struct {
    const SndChipBackend *be;
    void *ctx;
    int (*run)(void *);
    SND2_DevInfo info;
    SND2_ChipCaps caps;
    u32 gen;
    int owner;
} Chip;

static Chip snd2_chips[CHIP_COUNT];

static Chip *device(u32 dev)
{
    u32 i = dev - CHIP_BASE;
    return i < CHIP_COUNT && snd2_chips[i].be ? &snd2_chips[i] : 0;
}

int snd2_chip_register(const SndChipBackend *be, void *ctx, const SND2_DevInfo *info)
{
    if (!info || (info->kind != SND2_KIND_FM && info->kind != SND2_KIND_PSG) ||
        !be || be->abi != SND_HAL2_ABI || !be->caps || !be->open ||
        !be->close || !be->quiet || !be->write || !be->read)
        return OS32_ERR_INVAL;
    u32 i;
    for (i = 0; i < CHIP_COUNT && snd2_chips[i].be; ++i) {}
    if (i == CHIP_COUNT)
        return OS32_ERR_FULL;
    SND2_ChipCaps caps = {0};
    int rc = be->caps(ctx, &caps);
    if (rc < 0)
        return rc;
    if (!caps.banks)
        return OS32_ERR_INVAL;
    Chip *c = &snd2_chips[i];
    c->info = *info;
    c->info.size = sizeof(c->info);
    c->info.dev = caps.dev = CHIP_BASE + i;
    c->info.flags = (info->flags & (SND2_DEV_DEFAULT | SND2_DEV_SOFT_CPU)) | SND2_DEV_PRESENT | SND2_DEV_READY;
    caps.kind = info->kind;
    caps.size = sizeof(caps);
    c->caps = caps;
    c->run = 0;
    c->ctx = ctx;
    c->be = be;
    return caps.dev;
}

/* Boot only, after PCM registration and before software FM registration. */
void snd2_refresh_fm_caps(void)
{
    for (u32 i = 0; i < CHIP_COUNT; ++i) {
        Chip *c = &snd2_chips[i];
        if (c->be && c->info.kind == SND2_KIND_FM) {
            c->be->caps(c->ctx, &c->caps);
            c->caps.dev = c->info.dev;
        }
    }
}

void snd2_chip_set_run(u32 dev, int (*run)(void *))
{
    device(dev)->run = run;
}

int snd2_chip_dev_info(u32 index, SND2_DevInfo *out)
{
    for (u32 i = 0; out && i < CHIP_COUNT; ++i)
        if (snd2_chips[i].be && index-- == 0) {
            *out = snd2_chips[i].info;
            return 0;
        }
    return OS32_ERR_INVAL;
}

int snd2_chip_caps(u32 dev, SND2_ChipCaps *out, u32 size)
{
    Chip *c = device(dev);
    if (!c || !out || !size || (size & 3) || size > sizeof(*out))
        return OS32_ERR_INVAL;
    SND2_ChipCaps caps = c->caps;
    if (c->run) {
        int rc = c->be->caps(c->ctx, &caps);
        if (rc < 0) return rc;
    }
    kmemcpy(out, &caps, size);
    return 0;
}

static int fault(Chip *c)
{
    c->info.flags &= ~SND2_DEV_READY;
    c->info.flags |= SND2_DEV_FAULTED;
    return OS32_ERR_IO;
}

/* Legacy FM wrappers report the first failed checked register write. */
void snd2_chip_fault(u32 dev)
{
    Chip *c = device(dev);
    if (c)
        fault(c);
}

static int acquire(Chip *c, int owner)
{
    if (!c || !owner)
        return OS32_ERR_INVAL;
    if (c->info.flags & SND2_DEV_FAULTED)
        return OS32_ERR_IO;
    if (c->owner)
        return c->owner == owner ? 0 : OS32_ERR_BUSY;
    c->owner = owner; /* Reclaim also covers a fault during the backend's open. */
    int rc = c->be->open(c->ctx);
    if (rc < 0) {
        c->owner = 0;
        return c->run || rc == OS32_ERR_NOSPC ? rc : fault(c);
    }
    return 0;
}

int snd2_chip_open(u32 dev, u32 *h)
{
    Chip *c = device(dev);
    if (!h)
        return OS32_ERR_INVAL;
    int rc = acquire(c, res_owner_get());
    if (!rc)
        *h = (c->gen << 8) | dev;
    return rc;
}

#ifdef TICK_PROBE
/* The diagnostic will close its handle, so even its own previous open is busy. */
int snd2_chip_diag_open(u32 dev, u32 *h)
{
    Chip *c = device(dev);
    if (!c || !h || c->info.kind != SND2_KIND_FM)
        return OS32_ERR_INVAL;
    if (c->owner)
        return OS32_ERR_BUSY;
    return snd2_chip_open(dev, h);
}
#endif

int snd2_chip_implicit(int owner)
{
    for (u32 i = 0; i < CHIP_COUNT; ++i)
        if (snd2_chips[i].be && !snd2_chips[i].run && snd2_chips[i].info.kind == SND2_KIND_FM)
            return acquire(&snd2_chips[i], owner);
    return OS32_ERR_NOTFOUND;
}

static int owned(u32 h, Chip **out)
{
    Chip *c = device(h & 255);
    if (!c || !c->owner || c->gen != (h >> 8))
        return OS32_ERR_STALE;
    if (c->owner != res_owner_get())
        return OS32_ERR_BUSY;
    *out = c;
    return 0;
}

static int ready(u32 h, Chip **out)
{
    int rc = owned(h, out);
    if (!rc && ((*out)->info.flags & SND2_DEV_FAULTED))
        return OS32_ERR_IO;
    return rc;
}

int snd2_chip_write(u32 h, const SND2_RegW *w, u32 n)
{
    Chip *c;
    int rc = ready(h, &c);
    if (rc == OS32_ERR_STALE || rc == OS32_ERR_BUSY)
        return OS32_ERR_INVAL;
    if (rc)
        return rc;
    if (n > 256 || (n && !w))
        return OS32_ERR_INVAL;
    for (u32 i = 0; i < n; ++i)
        if (w[i].bank >= c->caps.banks)
            return OS32_ERR_INVAL;
    if (!n)
        return 0;
    rc = c->be->write(c->ctx, w, n);
    if (rc >= 0 && rc != (int)n)
        fault(c);
    return rc;
}

int snd2_chip_read(u32 h, u32 bank, u32 what, u32 reg)
{
    Chip *c;
    int rc = ready(h, &c);
    if (rc)
        return rc;
    if (bank >= c->caps.banks || (what != 1 && what != 2) || reg > 255)
        return OS32_ERR_INVAL;
    rc = c->be->read(c->ctx, bank, what, reg);
    return rc == OS32_ERR_IO ? fault(c) : rc;
}

int snd2_chip_run(u32 h)
{
    Chip *c;
    int rc = ready(h, &c);
    if (rc) return rc;
    return c->run ? c->run(c->ctx) : OS32_ERR_NOSYS;
}

int snd2_chip_reset(u32 h)
{
    Chip *c;
    int rc = ready(h, &c);
    if (rc)
        return rc;
    return c->be->quiet(c->ctx) < 0 ? fault(c) : 0;
}

static int finish_release(Chip *c, int status)
{
    int close = c->be->close(c->ctx);
    c->owner = 0;
    c->gen = (c->gen + 1) & 0xffffff;
    if (c->run && (status < 0 || close < 0)) /* A virtual chip has released its session. */
        return status < 0 ? status : close;
    if (status < 0 || close < 0)
        return fault(c);
    return c->info.flags & SND2_DEV_FAULTED ? OS32_ERR_IO : 0;
}

static int release(Chip *c)
{
    return finish_release(c, c->be->quiet(c->ctx));
}

#ifdef TICK_PROBE
/* quiet changes the basic index. Read it back while the bank is accessible
 * and the diagnostic still owns the chip, even if an earlier read faulted. */
int snd2_chip_diag_close(u32 h, u32 reg)
{
    Chip *c;
    int rc = owned(h, &c);
    if (rc) return rc;
    int quiet = c->be->quiet(c->ctx);
    int restore = c->be->read(c->ctx, 0, 2, reg);
    return finish_release(c, quiet < 0 ? quiet : restore);
}
#endif

int snd2_chip_close(u32 h)
{
    Chip *c;
    int rc = owned(h, &c);
    if (rc) return rc;
    return c->run ? finish_release(c, 0) : release(c);
}

int snd2_chip_owner_holds(int owner)
{
    for (u32 i = 0; owner && i < CHIP_COUNT; ++i)
        if (snd2_chips[i].owner == owner) return 1;
    return 0;
}

void snd2_chip_reclaim(int owner)
{
    for (u32 i = 0; owner && i < CHIP_COUNT; ++i)
        if (snd2_chips[i].owner == owner)
            release(&snd2_chips[i]);
}

int snd2_chip_unregister(u32 dev)
{
    Chip *c = device(dev);
    if (!c)
        return OS32_ERR_INVAL;
    if (c->info.flags & SND2_DEV_FAULTED)
        return OS32_ERR_BUSY;
    if (c->owner && release(c) < 0)
        return OS32_ERR_BUSY;
    c->be = 0;
    c->ctx = 0;
    return 0;
}
