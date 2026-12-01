#include "v86_sound.h"
#include "pgalloc.h"
#include "paging.h"
#include "kstring.h"
#include "os32_opna/opna_kernel.h"

enum {
    STATE_PAGES = (OPNA_STATE_BYTES + FM_FRAMES * 4 + PAGE_SIZE - 1) / PAGE_SIZE,
    RAM_PAGES = OPNA_ADPCM_BYTES / PAGE_SIZE
};

int v86_sound_open(struct boot_fm *fm)
{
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
    fm->psg[7] = fm->psg[14] = fm->psg[15] = 255;
    fm->stride = fmt.rate == 22050 ? 2 : 1;
    rc = OS32_ERR_NOSYS;
    for (int i = 0; i < devices; ++i) {
        if (snd2_dev_info(i, &info) || info.kind != SND2_KIND_PCM_OUT) continue;
        SND2_StreamDesc desc = {.size = sizeof desc, .dev = info.dev, .fmt = fmt,
                                .period_frames = FM_FRAMES, .lead_periods = 3};
        rc = snd2_stream_open(&desc, &fm->stream);
        if (!rc) { fm->opened = 1; break; }
    }
    return rc;
}

void v86_sound_release(struct boot_fm *fm)
{
    if (fm->opened) snd2_stream_close(fm->stream, SND2_CLOSE_ABORT);
    fm->opened = 0;
    if (fm->ram_phys)
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, fm->ram_phys / PAGE_SIZE, RAM_PAGES);
    fm->ram_phys = 0;
    if (fm->state_phys)
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, fm->state_phys / PAGE_SIZE, STATE_PAGES);
    fm->state_phys = 0;
}

int v86_sound_io(struct boot_fm *fm, u16 port, int writing, u8 data, u32 *value)
{
    if (!fm || !fm->state || !value || port < 0x188 || port > 0x18f) return OS32_ERR_INVAL;
    unsigned bank = (port >> 2) & 1;
    unsigned reg = bank * 256 + fm->index[bank];
    if (port & 1) {
        *value = 255;
        return 0;
    }
    if (!writing) {
        unsigned result;
        int edge = opna_kernel_read(fm->state, reg, !(port & 2), &result, &fm->irq_level);
        *value = result;
        if (port & 2) {
            if (reg == 14) *value = 255; /* Joystick A disconnected. */
            else if (reg < 16) *value = fm->psg[reg];
            else if (reg != 0xff && reg != 0x108)
                *value = fm->index[bank];
        }
        return edge;
    }
    if (!(port & 2)) {
        fm->index[bank] = data;
        if (bank || data < 0x2d || data > 0x2f) return 0;
        reg = data;
        data = 0;
    } else if (reg >= 0x2d && reg <= 0x2f) return 0;
    if (reg < 16) fm->psg[reg] = data;
    return opna_kernel_write(fm->state, reg, data, &fm->irq_level);
}

int v86_sound_render(struct boot_fm *fm, u8 *pcm, u32 room, u32 *samples, u32 *frames)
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
