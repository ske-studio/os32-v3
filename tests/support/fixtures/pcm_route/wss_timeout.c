static void model_halt(void);

/* The resident and the loadable codec have separate symbol tables on PC-98. */
#define pcm_state resident_pcm_state
#define pcm_present resident_pcm_present
#define pcm_tick resident_pcm_tick
#define _halt model_halt
#include "sys/dev/sound/cs4231/pcm_module.c"
#undef _halt
#undef pcm_tick
#undef pcm_present
#undef pcm_state

#include "sys/hal/sound/snd2_int.h"
#include "sys/kern/time/tick_probe.h"

int pcm_module_init(PcmModuleApi *out);

unsigned model_if = 1;
volatile u32 tick_count, kctx_irq_depth;
static struct module_record record;
static unsigned route = 0x20, pic_mask, index_reg;
static u8 regs[32];
static u16 count_port;
static unsigned high_byte, dma_masked, ring_allocated, ring_retained;
static u8 ring[PCM_RING_BYTES], staging[SND2_STG_FRAMES * PCM_FRAME_BYTES];

static void require(int ok, const char *message)
{
    if (ok) return;
    __asm__ volatile("int $0x80" : : "a"(4), "b"(2), "c"(message),
                     "d"(kstrlen(message)) : "memory");
    __asm__ volatile("int $0x80" : : "a"(1), "b"(1));
    __builtin_unreachable();
}

unsigned inp(unsigned port)
{
    if (port == PIC2_DATA) return pic_mask;
    if (port == PCM_PORT_ROUTE) return route;
    if (port == PCM_PORT_WSSID) return PCM_WSSID_VALUE;
    if (port == PCM_PORT_R0) return index_reg;
    if (port == PCM_PORT_R1) {
        unsigned reg = index_reg & 31;
        if (reg == PCM_I_MODEID) return regs[reg] | PCM_ID_VALUE;
        if (reg == PCM_I_VERSION) return PCM_VER_CS4231;
        return regs[reg];
    }
    if (port == count_port) {
        unsigned value = ((PCM_RING_BYTES - 1) >> (8 * high_byte)) & 0xff;
        high_byte ^= 1;
        return value;
    }
    return 0;
}

void outp(unsigned port, unsigned value)
{
    if (port == PCM_PORT_ROUTE) route = value;
    if (port == PCM_PORT_R0) index_reg = value;
    if (port == PCM_PORT_R1) regs[index_reg & 31] = value;
    if (port == DMA8237_FF_CLEAR) high_byte = 0;
    if (port == DMA8237_MASK1) dma_masked = value == dma_mask_byte(PCM_DMA_CHAN, 1);
}

const struct irq_topology *platform_irq_topology(void)
{
    static const unsigned lines[] = {PCM_IRQ};
    static const struct irq_topology topology = {PLATFORM_IRQ_LINES, 1, lines};
    return &topology;
}
void platform_irq_mask(unsigned irq) { pic_mask |= 1u << (irq & PIC_IRQ_MASK); }
void platform_irq_unmask(unsigned irq) { pic_mask &= ~(1u << (irq & PIC_IRQ_MASK)); }
int res_owner_get(void) { return 1; }
const u32 *module_exports(struct module_handle handle) { return (const u32 *)&record; }
struct module_record *module_record_get(struct module_handle handle) { return &record; }

int module_ref_acquire(struct module_handle h, u32 owner, enum module_ref_kind kind, u32 fn)
{
    if (kind == MODULE_REF_IRQ) ++record.irq_refs;
    if (kind == MODULE_REF_DMA) ++record.dma_refs;
    return 1;
}

int module_ref_release(struct module_handle h, enum module_ref_kind kind)
{
    if (kind == MODULE_REF_IRQ) --record.irq_refs;
    if (kind == MODULE_REF_DMA) --record.dma_refs;
    return 1;
}

int dma_alloc(u32 size, u32 align, u32 limit, struct dma_buf *buf)
{
    require(!ring_allocated && size == sizeof(ring), "unexpected ring allocation\n");
    ring_allocated = 1;
    *buf = (struct dma_buf){0x10000, ring, sizeof(ring)};
    return 0;
}

int dma_free(const struct dma_buf *buf) { ring_allocated = 0; return 0; }

int dma_mark_leaked(const struct dma_buf *buf)
{
    require(ring_allocated && buf->va == ring && buf->size == sizeof(ring) &&
            !kctx_irq_depth, "invalid ring retention\n");
    ++ring_retained;
    return 0;
}

void *kmalloc(u32 size) { return size <= sizeof(staging) ? staging : 0; }
void kfree(void *ptr) {}
void kprintf(u8 attr, const char *fmt, ...) {}
void tick_pcm_set(tick_fn fn) {}
void tick_probe_sound_begin(unsigned metric) {}
void tick_probe_sound_end(void) {}
void tick_probe_sound_metric(unsigned metric) {}
void tick_probe_soft_close(unsigned played, unsigned written, unsigned underruns) {}
void tick_probe_soft_supply(void) {}
int pc98_tsc_read_us(u32 *lo, u32 *hi) { return -1; }
u32 ktime_ticks(void) { return tick_count; }
u32 tick_clock_ms(void) { return tick_count * PCM_MS_PER_TICK; }
void tick_clock_jiffy64(u32 *lo, u32 *hi) { *lo = tick_count; *hi = 0; }
int sys_time_now(u32 *lo, u32 *hi) { *lo = tick_count * PCM_US_PER_TICK; *hi = 0; return 0; }
i32 exec_sys_yield(void) { model_halt(); return 0; }

static void model_halt(void)
{
    require(model_if && tick_count < 2 * PIT_HZ, "WSS diagnostic did not exit\n");
    regs[PCM_I_ERRSTAT] = PCM_ERR_DRS;
    unsigned flags = irq_save();
    ++kctx_irq_depth;
    ++tick_count;
    resident_pcm_tick();
    --kctx_irq_depth;
    irq_restore(flags);
    if (resident_pcm_state() == PCM_ST_FAULTED)
        require(dma_masked && irq_lines[0].count == 1 && record.irq_refs == 1 &&
                ring_allocated && !ring_retained, "WSS release was not deferred in tick\n");
}

void _start(void)
{
    dma_port_count(PCM_DMA_CHAN, &count_port);
    dma8237_init();
    bios_route = route;
    pcm_irq_line = PCM_IRQ;
    require(!pcm_module_init(&candidate) && candidate.present(), "CS4231 module initialization failed\n");
    tick_target = candidate.tick;
    /* pcm86 registers first and leaves its priority at zero. */
    require(snd2_device(0) && snd2_device(0)->be->default_priority > 0, "CS4231 is not preferred\n");

    int rc = pcm_diag_wss_irq();
    Snd2Device *dev = snd2_device(0);
    require(rc == OS32_ERR_IO && dev && (dev->info.flags & SND2_DEV_FAULTED) &&
            !dev->stream.owner && resident_pcm_state() == PCM_ST_FAULTED &&
            dma_masked && dma_chan_acquire(PCM_DMA_CHAN, &record) == OS32_ERR_BUSY &&
            ring_allocated && ring_retained == 1 && record.dma_refs == 1 &&
            route != (unsigned)bios_route && irq_lines[0].quarantined &&
            pic_mask && !irq_lines[0].count && !irq_lines[0].slot[0].fn && !record.irq_refs,
            "WSS resync timeout left resources in the wrong state\n");
    __asm__ volatile("int $0x80" : : "a"(1), "b"(0));
    __builtin_unreachable();
}
