#include "soft_opna_contract.h"
#include "vfs.h"
#include "pgalloc.h"
#include "paging.h"
#include "kstring.h"
#include "os32_opna/opna_kernel.h"

enum {
    STATE_PAGES = (OPNA_STATE_BYTES + FM_FRAMES * 4 + PAGE_SIZE - 1) / PAGE_SIZE,
    RAM_PAGES = OPNA_ADPCM_BYTES / PAGE_SIZE
};

static struct soft_opna *owner;

static void close_pack(struct soft_opna *fm)
{
    if (fm->pack_fd_plus_one) {
        vfs_close(fm->pack_fd_plus_one - 1);
        fm->pack_fd_plus_one = 0;
    }
}

static void free_pack(struct soft_opna *fm)
{
    if (fm->pack_phys)
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, fm->pack_phys / PAGE_SIZE, fm->pack_pages);
    fm->pack_phys = fm->pack_pages = 0;
}

/* Publish resources in the session before the next VFS call can fault. */
static void load_pack(struct soft_opna *fm)
{
    if (fm->stop) return;
    int fd = vfs_open("/sys/share/mucom88/rhythm.pak", O_RDONLY);
    if (fd < 0) return;
    fm->pack_fd_plus_one = fd + 1;
    OS32_Stat st;
    if (fm->stop || vfs_fstat(fd, &st) || st.st_size < 86 || st.st_size > 262144 || fm->stop)
        goto done;
    /* The pack is followed by its PCM: each byte decodes to two 16-bit samples. */
    fm->pack_pages = (5 * st.st_size + PAGE_SIZE - 1) / PAGE_SIZE;
    fm->pack_phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, fm->pack_pages);
    if (!fm->pack_phys) goto done;
    u8 *bytes = P2V(fm->pack_phys);
    for (u32 used = 0; used < st.st_size;) {
        if (fm->stop) goto discard;
        u32 count = st.st_size - used;
        if (count > PAGE_SIZE) count = PAGE_SIZE;
        int n = vfs_read_fd(fd, bytes + used, count);
        if (n <= 0 || (u32)n > count) goto discard;
        used += n;
    }
    if (!fm->stop && !opna_rhythm_pack(fm->state, bytes, st.st_size,
                                       bytes + st.st_size, 4 * st.st_size)) goto done;
discard:
    free_pack(fm);
done:
    close_pack(fm);
}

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
    load_pack(fm);
    if (fm->stop) return 0;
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
    close_pack(fm);
    free_pack(fm);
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
