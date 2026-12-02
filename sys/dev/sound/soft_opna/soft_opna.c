#include "soft_opna_contract.h"
#include "pgalloc.h"
#include "paging.h"
#include "kstring.h"
#include "os32_opna/opna_kernel.h"

enum {
    STATE_PAGES = (OPNA_STATE_BYTES + FM_FRAMES * 4 + PAGE_SIZE - 1) / PAGE_SIZE,
    RAM_PAGES = OPNA_ADPCM_BYTES / PAGE_SIZE
};

static struct soft_opna *owner;

int soft_opna_open(struct soft_opna *fm)
{
    if (owner) return OS32_ERR_BUSY;
    SND2_Fmt fmt = {0};
    SND2_DevInfo info;
    u32 mode = 0;
    int devices = kapi_snd2_dev_count();
    for (int i = 0; i < devices; ++i) {
        if (kapi_snd2_dev_info(i, &info)) continue;
        mode = info.flags & SND2_DEV_FM_MASK;
        if (info.kind != SND2_KIND_PCM_OUT ||
            !(info.flags & SND2_DEV_SOFT_CPU)) continue;
        SND2_Caps caps;
        if (!snd2_caps(info.dev, &caps, sizeof caps) && caps.fmt_count) fmt = caps.fmt[0];
    }
    if (mode == SND2_DEV_FM_NONE || mode == SND2_DEV_FM_HW) return OS32_ERR_NOSYS;
    if ((fmt.rate != 44100 && fmt.rate != 22050) || fmt.channels != 2 ||
        fmt.bits != 16 || fmt.enc != SND2_ENC_S16LE || fmt.flags) return OS32_ERR_NOSYS;
    fm->state_phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, STATE_PAGES);
    if (!fm->state_phys) return OS32_ERR_NOSPC;
    fm->ram_phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, RAM_PAGES);
    if (!fm->ram_phys) return OS32_ERR_NOSPC;
    fm->state = P2V(fm->state_phys);
    fm->pcm = (u8 *)fm->state + OPNA_STATE_BYTES;
    u8 *ram = P2V(fm->ram_phys);
    kmemset(ram, 0, OPNA_ADPCM_BYTES);
    int rc = opna_kernel_init(fm->state, OPNA_STATE_BYTES, ram, OPNA_ADPCM_BYTES, &fm->irq_level);
    if (rc) return rc;
    fm->stride = fmt.rate == 22050 ? 2 : 1;
    rc = OS32_ERR_NOSYS;
    for (int i = 0; i < devices; ++i) {
        if (snd2_dev_info(i, &info) || info.kind != SND2_KIND_PCM_OUT) continue;
        SND2_StreamDesc desc = {.size = sizeof desc, .dev = info.dev, .fmt = fmt,
                                .period_frames = FM_FRAMES, .lead_periods = 3};
        rc = snd2_stream_open(&desc, &fm->stream);
        if (!rc) { owner = fm; fm->opened = 1; break; }
    }
    return rc;
}

void soft_opna_release(struct soft_opna *fm)
{
    if (fm->opened) snd2_stream_close(fm->stream, SND2_CLOSE_ABORT);
    fm->opened = 0;
    if (fm->ram_phys)
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, fm->ram_phys / PAGE_SIZE, RAM_PAGES);
    fm->ram_phys = 0;
    if (fm->state_phys)
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, fm->state_phys / PAGE_SIZE, STATE_PAGES);
    fm->state_phys = 0;
    fm->state = 0;
    if (owner == fm) owner = 0;
}

int soft_opna_render(struct soft_opna *fm, u8 *pcm, u32 room, u32 *samples, u32 *frames)
{
    if (!fm || !fm->state || !fm->stride || !pcm || !room || room > FM_FRAMES || !samples || !frames) return OS32_ERR_INVAL;
    unsigned edge;
    unsigned used = opna_kernel_render(fm->state, pcm, room * fm->stride + fm->phase,
                                      fm->stride, fm->phase, &edge, &fm->irq_level);
    *samples = used;
    *frames = (used + fm->stride - 1 - fm->phase) / fm->stride;
    fm->phase = (fm->phase + used) % fm->stride;
    return edge;
}

int soft_opna_read(struct soft_opna *fm, unsigned reg, int status, unsigned *result)
{
    return opna_kernel_read(fm->state, reg, status, result, &fm->irq_level);
}

int soft_opna_write(struct soft_opna *fm, unsigned reg, unsigned data)
{
    return opna_kernel_write(fm->state, reg, data, &fm->irq_level);
}
