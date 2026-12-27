static void model_halt(void);
#define _halt model_halt
#include "sys/dev/sound/cs4231/pcm_module.c"
#include "os32_generations.h"
#include "os32_kapi_shared.h"
#include "sys/dev/sound/fm/opn_probe.h"

static int available, reserved, route, id, family, fm_called, pcm_called, accepted;
static int route_reads, mask, opens, state, fail_stop, handled, r2, early_pi;
static unsigned written;

struct irq_line irq_lines[IRQ_DYN_COUNT];
int irq_dyn_index(unsigned irq) { return irq == PCM_IRQ && !reserved ? 0 : -1; }
void platform_irq_mask(unsigned irq) { mask |= 16; }
void platform_irq_unmask(unsigned irq) { mask &= ~16; }
int irq_quarantine_line(unsigned irq)
{
    irq_lines[0].quarantined = 1;
    platform_irq_mask(irq);
    return 0;
}
static irq_handler_fn installed;
static int model_handler(unsigned irq, void *arg) { return handled; }
int res_owner_get(void) { return 1; }
struct module_record *module_record_get(struct module_handle handle)
{
    static struct module_record record;
    return &record;
}
int module_ref_acquire(struct module_handle h, u32 owner, enum module_ref_kind kind, u32 fn)
{
    return 1;
}
int module_ref_release(struct module_handle h, enum module_ref_kind kind) { return 1; }
int irq_register(unsigned irq, irq_handler_fn fn, void *arg, unsigned flags)
{
    if (irq != PCM_IRQ || installed) return IRQ_ERR_BUSY;
    installed = fn;
    ++irq_lines[0].count;
    platform_irq_unmask(irq);
    return 0;
}
int irq_unregister(unsigned irq, irq_handler_fn fn, void *arg)
{
    if (irq != PCM_IRQ || installed != fn) return IRQ_ERR_INVAL;
    installed = 0;
    --irq_lines[0].count;
    platform_irq_mask(irq);
    return 0;
}
static int model_state(void) { return state; }
int pcm_open(u32 rate)
{
    ++opens;
    state = PCM_ST_OPEN;
    written = 0;
    int rc = pcm_module_irq_register(PCM_IRQ, model_handler, 0, IRQ_F_SHARED);
    if (!rc && early_pi) {
        handled = IRQ_HANDLED;
        installed(PCM_IRQ, 0);
        handled = IRQ_NONE;
    }
    return rc;
}
int pcm_write(const void *buf, u32 bytes)
{
    written += bytes;
    if (written >= PCM_RING_FRAMES * PCM_FRAME_BYTES) state = PCM_ST_RUNNING;
    return bytes;
}
volatile u32 tick_count;
static void model_halt(void)
{
    ++tick_count;
    installed(PCM_IRQ, 0);
}
int pcm_close(void)
{
    if (pcm_module_irq_unregister(PCM_IRQ, model_handler, 0)) return OS32_ERR_IO;
    state = fail_stop ? PCM_ST_FAULTED : PCM_ST_CLOSED;
    return fail_stop ? OS32_ERR_IO : 0;
}
static int window(void)
{
    reserved = pcm_quarantined = 0;
    pcm_irq_line = PCM_IRQ;
    route = bios_route = 0x20;
    candidate.state = model_state;
    irq_lines[0].count = 1;
    if (pcm_diag_wss_irq() != OS32_ERR_BUSY || opens) return 0;
    irq_lines[0].count = 0;
    handled = IRQ_HANDLED;
    if (pcm_diag_wss_irq() || mask || irq_lines[0].count) return 0;
    mask = 0xff;
    if (pcm_diag_wss_irq() || mask != 0xff) return 0;
    r2 = 1;
    if (pcm_diag_wss_irq() != OS32_ERR_IO) return 0;
    r2 = 0;
    handled = IRQ_NONE;
    early_pi = 1;
    if (pcm_diag_wss_irq() != OS32_ERR_IO) return 0;
    mask = 0;
    fail_stop = 1;
    if (pcm_diag_wss_irq() != OS32_ERR_IO || mask != 16 || !irq_lines[0].quarantined)
        return 0;
    return pcm_diag_wss_irq() == OS32_ERR_BUSY && opens == 5;
}

unsigned inp(unsigned port)
{
    if (port == PIC2_DATA) return mask;
    if (port == PCM_PORT_R2) return r2;
    if (port == PCM_PORT_ROUTE) { ++route_reads; return route; }
    if (port == PCM_PORT_WSSID) return id;
    return family;
}

int platform_irq_reserved(unsigned irq) { return irq != 12 || reserved; }
static int memory_boot_dma_available(void) { return available; }
static int soft_registered;
void snd2_refresh_fm_caps(void) {}
static void soft_opna_register(void) { ++soft_registered; }
static struct fm_probe_record probe;
static int fm_result, fifo_calls;
static int fm_module_load(void) { fm_called = 1; return fm_result; }
static const struct fm_probe_record *fm_boot_probe(void) { return &probe; }
static int pcm86_module_load(void)
{
    fifo_calls += fm_called && !soft_registered && !pcm_called ? 1 : 2;
    return 0;
}
void kprintf(u8 attr, const char *fmt, ...) {}
int tick_register(unsigned slot, tick_fn callback) { return 0; }
int platform_module_pair(u32 *out) { *out = 1; return 1; }
/* A minimal valid container header for each private facade version. */
static int previous_pcm, header_rc;
const u32 pcm_kexports[PCM_IMPORT_COUNT];
const struct module_symbol_contract pcm_import_contracts[PCM_IMPORT_COUNT];
const struct module_symbol_contract pcm_export_contracts[1];
const struct module_request pcm_request = {
    .path = "/boot/pcm.mod", .name = "pcm",
    .policy = { .kapi_abi_gen = KAPI_VERSION, .layout_gen = OS32_MEMORY_LAYOUT_GENERATION,
        .module_abi_gen = PCM_MODULE_ABI_GEN, .ops_version = PCM_MODULE_OPS_VERSION,
        .import_count = PCM_IMPORT_COUNT, .imports = pcm_import_contracts,
        .exports = pcm_export_contracts, .module_id = MODULE_ID_PCM },
    .imports = pcm_kexports
};
void tick_pcm_set(tick_fn fn) {}
void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}

int module_load(const struct module_request *request, struct module_handle *handle)
{
    if (!fm_called) return MODULE_INIT_FAILED;
    struct module_image_policy policy = request->policy;
    policy.img_valid = platform_module_pair(&policy.pair_image_crc);
    const struct module_image_policy *p = &policy;
    u32 imports = previous_pcm ? 27 : PCM_IMPORT_COUNT;
    u32 end = MODULE_HEADER_SIZE + imports * MODULE_RECORD_SIZE;
    u32 header[MI_WORDS] = {
        [MI_MAGIC] = MODULE_MAGIC, [MI_FORMAT] = MODULE_FORMAT_VERSION,
        [MI_HEADER_SIZE] = MODULE_HEADER_SIZE, [MI_IMAGE_SIZE] = MODULE_PAGE_SIZE + 4,
        [MI_ID] = MODULE_ID_PCM, [MI_PHASE] = MODULE_PHASE_POST_ROOT,
        [MI_FLAGS] = MODULE_FLAG_PAIR, [MI_PAIR_CRC] = p->pair_image_crc,
        [MI_LAYOUT] = p->layout_gen, [MI_KAPI] = p->kapi_abi_gen,
        [MI_OPS_VERSION] = previous_pcm ? 1 : 2,
        [MI_ABI] = previous_pcm ? 0xfa509e1du : PCM_MODULE_ABI_GEN,
        [MI_PAYLOAD_OFF] = MODULE_PAGE_SIZE, [MI_PAYLOAD_SIZE] = 4,
        [MI_MEM_SIZE] = MODULE_PAGE_SIZE, [MI_TEXT_SIZE] = 4, [MI_BSS_OFF] = 4,
        [MI_RELOC_OFF] = MODULE_HEADER_SIZE, [MI_IMPORT_OFF] = MODULE_HEADER_SIZE,
        [MI_IMPORT_COUNT] = imports, [MI_EXPORT_OFF] = end, [MI_NAMES_OFF] = end
    };
    header_rc = module_image_header((const u8 *)header, sizeof(header), header[MI_IMAGE_SIZE], p, 0);
    return header_rc;
}
int module_start(struct module_handle handle) { ++accepted; return 0; }
const u32 *module_exports(struct module_handle handle)
{
    static const u32 exports;
    return &exports;
}

static void observe_pcm_load(void)
{
    ++pcm_called;
    pcm_module_load();
}

#define pcm_module_load observe_pcm_load
static void boot_sound(void)
{
#include "boot_calls.inc"
    (void)snd_rc;
}

static int exercise(int dma, int fm, int value, int wss, int board, int expect)
{
    available = dma;
    reserved = fm;
    route = value;
    id = wss;
    family = board;
    bios_route = -1;
    route_sampled = fm_called = pcm_called = accepted = route_reads = 0;
    fifo_calls = soft_registered = 0;
    boot_sound();
    return fifo_calls == (!fm_result && probe.fifo_port && probe.irq12) &&
           fm_called && soft_registered == 1 && pcm_called == dma && accepted == expect &&
           (!expect || pcm_module_irq_line() == (fm ? 10u : 12u));
}

void _start(void)
{
    probe.fifo_port = 0xa468;
    probe.irq12 = 1;
    int ok = exercise(0, 0, 0x20, 4, 0xff, 0) &&
             exercise(1, 0, 0x20, 4, 0x73, 1) &&
             exercise(1, 1, 0x20, 4, 0xff, 1) &&
             exercise(1, 0, 0x20, 0xff, 0xff, 0) &&
             exercise(1, 0, 0x20, 4, 0x60, 0);
    fm_result = -1;
    ok &= exercise(1, 0, 0x20, 4, 0xff, 1);
    fm_result = 0;
    probe.irq12 = 0;
    ok &= exercise(1, 1, 0x20, 4, 0xff, 1);
    probe.irq12 = 1;
    probe.fifo_port = 0;
    ok &= exercise(1, 1, 0x20, 4, 0xff, 1);
    for (unsigned v = 0; v <= 255; ++v) {
        int valid = (v & 0x38) == 0x20 && ((v & 7) < 4 || (v & 7) == 7);
        ok &= exercise(1, 1, v, 4, 0xff, v != 0xff && ((v & 7) < 4 || (v & 7) == 7));
        ok &= exercise(1, 0, v, 4, 0xff, valid);
    }
    ok &= exercise(1, 0, 0x61, 4, 0xff, 1);
    route = 0x62;
    ok &= !pcm_boot_refusal() && pcm_module_bios_route() == 0x61 && route_reads == 1;
    pcm_quarantined = 1;
    ok &= pcm_boot_refusal() != 0;
    pcm_quarantined = 0;
    previous_pcm = 1;
    if (!exercise(1, 0, 0x20, 4, 0xff, 0) || header_rc != MODULE_ABI_MISMATCH) {
        __asm__ volatile("int $0x80" : : "a"(1), "b"(3));
    }
    if (ok && !window()) ok = -1;
    __asm__ volatile("int $0x80" : : "a"(1), "b"(ok < 0 ? 2 : !ok));
    __builtin_unreachable();
}
