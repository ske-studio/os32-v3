#include "opn_chip.h"
#include "os32_opna/opna_kernel.h"
#include "pgalloc.h"
#include "paging.h"
#include "kstring.h"

int fm_adpcm_output(void)
{
    SND2_DevInfo info;
    int fallback = -1;
    for (u32 i = 0; !snd2_dev_info(i, &info); ++i) {
        SND2_Caps caps;
        if (snd2_caps(info.dev, &caps, sizeof(caps))) continue;
        for (u32 j = 0; j < caps.fmt_count; ++j) {
            SND2_Fmt *f = &caps.fmt[j];
            if (f->rate != 22050 || f->bits != 16 || f->channels != 2 ||
                f->enc != SND2_ENC_S16LE || f->flags) continue;
            if (!kstrcmp(info.driver, "pcm86")) return info.dev;
            if (!kstrcmp(info.driver, "cs4231")) fallback = info.dev;
        }
    }
    return fallback;
}

static u32 state_pages(void)
{
    u32 bytes = opna_b_size();
    return (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
}

int fm_adpcm_open(struct opn_chip *c)
{
    u32 pages = state_pages();
    c->state_phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, pages);
    if (!c->state_phys) return OS32_ERR_NOSPC;
    c->ram_phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, OPNA_ADPCM_BYTES / PAGE_SIZE);
    if (!c->ram_phys) return OS32_ERR_NOSPC;
    c->state = P2V(c->state_phys);
    kmemset(c->state, 0, pages * PAGE_SIZE);
    u8 *ram = P2V(c->ram_phys);
    kmemset(ram, 0, OPNA_ADPCM_BYTES);
    opna_b_init(c->state, ram);
    return 0;
}

void fm_adpcm_close(struct opn_chip *c)
{
    if (c->ram_phys)
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, c->ram_phys / PAGE_SIZE, OPNA_ADPCM_BYTES / PAGE_SIZE);
    if (c->state_phys)
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, c->state_phys / PAGE_SIZE, state_pages());
    c->state_phys = c->ram_phys = 0;
    c->state = 0;
}

int fm_adpcm_prepare(struct opn_chip *c)
{
    int rc = snd2_source_open(fm_adpcm_output(), opna_b_render, c->state, &c->stream);
    if (!rc) c->streaming = 1;
    return rc;
}

void fm_adpcm_quiet(struct opn_chip *c)
{
    if (c->streaming) {
        snd2_source_abort(c->stream);
        c->streaming = 0;
    }
    opna_b_reset(c->state);
}
