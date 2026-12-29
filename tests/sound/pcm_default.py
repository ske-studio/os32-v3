"""Exercise PCM registration without a DMA pool or physical backend."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tools.ops.kernel_includes import include_flags

MODEL = r'''
#include "sys/hal/sound/snd2.h"
#include "sys/dev/sound/soft_opna/soft_opna.c"
#include "pcm_contract.h"
#include "sys/platform/pc98/ver_backend.c"
#include "sys/kern/ver_collect.c"
#include "display_provider.h"

int arch_fp_present(void) { return 0; }
void platform_boot_diag(struct boot_diag *out) { *out = (struct boot_diag){0}; }
void usb_shell_tick_counts(struct usb_tick_counts *out) {}
const struct gfx_provider *display_provider_by_kind(u32 kind) { return NULL; }
void services_ver_state(ServicesVerState *out) {}
u32 input_irq(void) { return 1; }

static int snd_line(void)
{
    static const char expected[] = "SND: OPN=configured PCM=PC-9801-86, CS4231 (default)";
    VerSnapshot snapshot = {0};
    OS32_VerInfo report = {0};
    ver_collect_media(&snapshot);
    ver_8259_devices(&snapshot, &report);
    for (u32 i = 0; i < report.count; ++i)
        if (!kstrcmp(report.lines[i].text, expected))
            return sizeof expected - 1 == OS32_VER_COLS;
    return 0;
}

u32 pgalloc_alloc_phys(u32 owner_id, int n)
{
    static u8 state[STATE_PAGES * PAGE_SIZE], ram[OPNA_ADPCM_BYTES];
    return V2P(n == STATE_PAGES ? state : ram);
}
int pgalloc_free_n_owner(u32 who, u32 pfn, int n) { return 0; }
int vfs_open(const char *path, int mode) { return -1; }
void vfs_close(int fd) {}
int opna_module_need(void) { return 0; }
int opna_kernel_init(void *state, unsigned bytes, u8 *ram, unsigned size, unsigned *level)
{
    return 0;
}
static u32 opens, opened_dev;
int snd2_stream_open(const SND2_StreamDesc *desc, u32 *id)
{
    ++opens;
    opened_dev = desc->dev;
    *id = 1;
    return 0;
}
int snd2_stream_close(u32 id, u32 how) { return 0; }
static int soft_selected(int expected, u32 dev)
{
    struct soft_opna fm = {0};
    opens = 0;
    int rc = soft_opna_open(&fm);
    soft_opna_release(&fm);
    return rc == expected && (expected ? opens == 0 : opens == 1 && opened_dev == dev);
}

static struct machcfg cfg = {.snd_flags = SND2_DEV_SOFT_CPU};
const struct machcfg *machcfg_get(void) { return &cfg; }
void snd2_teardown_device(Snd2Device *d) { d->stream.owner = 0; }
int snd2_open_mode(const SND2_StreamDesc *desc, u32 *id, int v1)
{
    *id = desc->dev;
    Snd2Stream *s = &snd2_device(*id)->stream;
    s->owner = 1;
    s->v1 = v1;
    return 0;
}
static int formats(void *ctx, SND2_Caps *c)
{
    c->ring_frames = 4096;
    c->period_min = 256;
    c->period_max = 2048;
    c->fmt_count = 1;
    c->fmt[0] = (SND2_Fmt){22050,16,2,SND2_ENC_S16LE,0};
    return 0;
}
static int start(void *c) { return 0; }
static int open_hw(void *c, const SND2_Fmt *f, u32 p, u8 **r) { return 0; }
static int pos(void *c, u32 *f) { return 0; }
static int stop(void *c, int n) { return 0; }
static int volume(void *c, u32 l, u32 r) { return 0; }
static const SndBackend be = {
    .abi = SND_HAL2_ABI, .caps = formats, .hw_open = open_hw, .hw_start = start,
    .hw_pos = pos, .hw_stop = stop, .hw_release = stop, .hw_volume = volume
};
static SND2_DevInfo fifo = {.kind=SND2_KIND_PCM_OUT, .name="PC-9801-86", .driver="pcm86"};
static SND2_DevInfo cs = {.kind=SND2_KIND_PCM_OUT, .name="CS4231", .driver="cs4231", .flags=SND2_DEV_DEFAULT};
static int selected(u32 dev)
{
    SND2_DevInfo info;
    for (u32 i = 0; !snd2_dev_info(i, &info); ++i)
        if (!!(info.flags & SND2_DEV_DEFAULT) != (info.dev == dev)) return 0;
    return soft_selected(0, dev);
}
static int test(void)
{
    if (snd2_register(&be, 0, &fifo) != 0 || !selected(0) || snd2_pcm_busy()) return 1;
    if (pcm_open(22050) || !snd2_pcm_busy()) return 2;
    snd2_teardown_device(snd2_device(0));
    SndBackend codec = be;
    codec.default_priority = 1;
    if (snd2_register(&codec, 0, &cs) != 1 || !selected(1)) return 3;
    if (!snd_line()) return 11;
    SND2_Caps *c = &snd2_device(1)->caps;
    c->fmt[0].rate = 44100;
    if (!soft_selected(OS32_ERR_NOSYS, 0)) return 5;
    c->fmt[0].rate = 22050;
    c->fmt[0].channels = 1;
    if (!soft_selected(OS32_ERR_NOSYS, 0)) return 6;
    c->fmt[0].channels = 2;
    if (pcm_open(22050) || !snd2_device(1)->stream.owner || !snd2_pcm_busy()) return 7;
    if (snd2_unregister(1) || snd2_unregister(0)) return 8;
    if (snd2_register(&codec, 0, &cs) != 0 || snd2_register(&be, 0, &fifo) != 1 ||
        !selected(0)) return 9;
    if (snd2_unregister(1) || snd2_unregister(0)) return 10;
    SND2_DevInfo awacs = {.kind=SND2_KIND_PCM_OUT, .driver="awacs"};
    SND2_DevInfo usb = {.kind=SND2_KIND_PCM_OUT, .driver="usb"};
    if (snd2_register(&be, 0, &awacs) != 0 || !selected(0) ||
        snd2_register(&be, 0, &usb) != 1 || !selected(0)) return 12;
    return 0;
}
void _start(void)
{
    int rc = test();
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
    __builtin_unreachable();
}
'''


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "pcm"
        subprocess.run(["gcc", "-m32", "-nostdlib", "-static", "-fno-pie", "-no-pie",
                        "-ffreestanding", "-fno-stack-protector", "-Os", "-D__cdecl=", "-I.",
                        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections", *include_flags(ROOT),
                        "-x", "c", "-", "sys/hal/sound/snd2_reg.c", "sys/hal/sound/snd2_v1.c",
                        "sys/hal/sound/snd2_caps.c", "sys/kern/kstring_c.c", "sys/kern/kstring.c", "sys/kern/ver_format.c", "-o", exe],
                       input=MODEL, text=True, check=True)
        rc = subprocess.run(["qemu-i386", exe]).returncode
        if rc:
            raise RuntimeError(f"PCM default selection step {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
