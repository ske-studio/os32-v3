#include "fm_module.h"
#include "fm_imports.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "os32_kapi_shared.h"
#include "kstring.h"
#include "kprintf.h"
#include "io.h"
#include "sys.h"
#include "platform_fm_probe.h"

static struct fm_probe_record boot_probe;

const struct fm_probe_record *fm_boot_probe(void)
{
    return &boot_probe;
}

#ifdef TICK_PROBE
#include "snd2_int.h"
#include "fm.h"

/* Only the exclusive window selects registers. The mixer read establishes
 * a known basic index without writing mixer data. */
int fm_diag_irq_setting(void)
{
    if (!boot_probe.contained || boot_probe.bank[0].model != OPN_PROBE_OPNA ||
        boot_probe.feature_port != OPNA_ID_PORT ||
        (boot_probe.feature_id >> 4 != 4 && boot_probe.feature_id >> 4 != 8))
        return OS32_ERR_NOTFOUND;

    SND2_DevInfo info;
    SND2_ChipCaps caps;
    for (u32 i = 0; !snd2_chip_dev_info(i, &info); ++i) {
        if (info.kind != SND2_KIND_FM || snd2_chip_caps(info.dev, &caps, sizeof(caps)) ||
            caps.base_port != OPN_ADDR || caps.chip != SND2_CHIP_OPNA)
            continue;
        if (platform_fm_probe_busy())
            return OS32_ERR_BUSY;
        u32 handle;
        int rc = snd2_chip_diag_open(info.dev, &handle);
        if (rc) return rc;
        rc = snd2_chip_read(handle, 0, 2, SSG_REG_MIXER);
        if (rc >= 0) {
            rc = snd2_chip_read(handle, 0, 2, 0x0e);
            int closed = snd2_chip_diag_close(handle, SSG_REG_MIXER);
            if (closed < 0) return closed;
            return rc < 0 ? rc : (rc >> 6) & 3;
        }
        int closed = snd2_chip_close(handle);
        return closed < 0 ? closed : rc;
    }
    return OS32_ERR_NOTFOUND;
}
#endif

static void publish_probe_irq_policy(void)
{
    if (!boot_probe.contained) {
        platform_fm_block_irq12();
    } else if (boot_probe.complete && boot_probe.bank[0].model == OPN_PROBE_ABSENT &&
               boot_probe.bank[1].model == OPN_PROBE_ABSENT) {
        platform_fm_release_irq12();
    }
}

extern const u32 fm_kexports[];
extern const struct module_symbol_contract fm_import_contracts[];
extern const struct module_symbol_contract fm_export_contracts[];

static struct module_handle fm_handle;
static FmModuleApi candidate;
static int candidate_valid;
extern int res_owner_get(void);

static int take_fm(void);
static void drop_fm(void);
static struct fm_shared board = {.take = take_fm, .drop = drop_fm};
static u8 saved_id;
static int (*fifo_service)(int no_timer);

static void drop_board(void)
{
    if (!--platform_fm_native && boot_probe.native_model == OPN_PROBE_OPNA)
        outp(OPNA_ID_PORT, saved_id);
}

static int take_board(void)
{
    if (platform_fm_guest) return OS32_ERR_BUSY;
    ++platform_fm_native;
    if (platform_fm_native == 1 && boot_probe.native_model == OPN_PROBE_OPNA) {
        /* FreeBSD pcm86.c 1852-53: enable extensions, preserve bit 1. */
        saved_id = inp(OPNA_ID_PORT);
        outp(OPNA_ID_PORT, saved_id | 1);
        if (!candidate.initialize_board(board.irq_shadow)) {
            drop_board();
            return OS32_ERR_IO;
        }
    }
    return 0;
}

static int take_fm(void)
{
    unsigned state = irq_save();
    int rc = platform_fm_native > board.pcm ? OS32_ERR_BUSY : take_board();
    irq_restore(state);
    return rc;
}

static void drop_fm(void)
{
    unsigned state = irq_save();
    drop_board();
    irq_restore(state);
}

/* Without timer flags, IRQ12 identifies the FIFO even when A468 hides bit 4. */
static int pcm86_irq(unsigned line, void *arg)
{
    (void)line;
    (void)arg;
    int timers = candidate.collect_timers();
    int rc = fifo_service(!timers);
    if (rc != IRQ_NONE) candidate.collect_timers();
    return rc == IRQ_NONE && timers ? IRQ_HANDLED : rc;
}

int fm_pcm86_open(int (*service)(int no_timer))
{
    unsigned state = irq_save();
    int rc = OS32_ERR_BUSY;
    if (!board.pcm && !platform_fm_guest && platform_fm_irq12_claim(pcm86_irq)) {
        rc = take_board();
        if (rc) platform_fm_irq12_drop(pcm86_irq);
        else {
            board.pcm = 1;
            fifo_service = service;
            candidate.collect_timers();
        }
    }
    irq_restore(state);
    return rc;
}

void fm_pcm86_ready(void)
{
    unsigned state = irq_save();
    candidate.collect_timers();
    platform_fm_irq12_ready();
    irq_restore(state);
}

void fm_pcm86_close(void)
{
    unsigned state = irq_save();
    platform_fm_irq12_drop(pcm86_irq);
    fifo_service = 0;
    board.pcm = 0;
    drop_board();
    irq_restore(state);
}

static int legacy_ready(void)
{
    return module_exports(fm_handle) && snd2_chip_implicit(res_owner_get()) == 0;
}

void opn_write(uchar reg, uchar val)
{
    if (legacy_ready()) candidate.opn_write(reg, val);
}
void opn_init(void)
{
    if (legacy_ready()) candidate.opn_init();
}
void fm_set_tone(int ch, const uchar *tone_data)
{
    if (module_exports(fm_handle)) candidate.fm_set_tone(ch, tone_data);
}
void fm_set_tone_num(int ch, int tone_num)
{
    if (legacy_ready()) candidate.fm_set_tone_num(ch, tone_num);
}
void fm_note_on(int ch, int note)
{
    if (legacy_ready()) candidate.fm_note_on(ch, note);
}
void fm_note_off(int ch)
{
    if (legacy_ready()) candidate.fm_note_off(ch);
}
void fm_all_off(void)
{
    if (module_exports(fm_handle)) candidate.fm_all_off();
}
void ssg_tone(int ch, u16 period)
{
    if (legacy_ready()) candidate.ssg_tone(ch, period);
}
void ssg_volume(int ch, uchar vol)
{
    if (legacy_ready()) candidate.ssg_volume(ch, vol);
}
void ssg_noise(uchar period)
{
    if (module_exports(fm_handle)) candidate.ssg_noise(period);
}
void ssg_mixer(uchar mask)
{
    if (module_exports(fm_handle)) candidate.ssg_mixer(mask);
}
void ssg_all_off(void)
{
    if (legacy_ready()) candidate.ssg_all_off();
}
/* V86 owns the board during both transitions. Never acquire a native handle. */
void ssg_v86_all_off(void)
{
    if (module_exports(fm_handle)) candidate.ssg_all_off();
}
static int fm_start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)exports;
    int (*init)(FmModuleApi *) = (int (*)(FmModuleApi *))(uptr)entry;
    candidate_valid = 0;
    int rc = init(&candidate);
    if (rc) return rc;
    u32 entries[FM_MODULE_API_SLOTS];
    STATIC_ASSERT(sizeof(candidate) == sizeof(entries), fm_facade_size);
    kmemcpy(entries, &candidate, sizeof(entries));
    for (u32 i = 0; i < FM_MODULE_API_SLOTS; i++)
        if (!module_text_contains(r, entries[i]))
            return MODULE_INIT_FAILED;
    candidate_valid = 1;
    unsigned flags = irq_save();
    int first = !boot_probe.complete;
    int busy = platform_fm_probe_busy();
    candidate.probe(&boot_probe, busy, 0, sys_time_now);
    publish_probe_irq_policy();
    irq_restore(flags);
    if (first && !busy && boot_probe.contained &&
        boot_probe.bank[0].model == OPN_PROBE_OPNA &&
        boot_probe.native_model == OPN_PROBE_OPNA &&
        boot_probe.feature_port == OPNA_ID_PORT && boot_probe.feature_id >> 4 == 4)
        candidate.probe_ram(&boot_probe);
    kprintf(KLOG_ATTR, "[fm] 0188=%u 0288=%u (0=? 1=absent 2=OPN 3=OPNA 4=present)\n",
            boot_probe.bank[0].model, boot_probe.bank[1].model);
    return candidate.attach(snd2_chip_fault, &boot_probe, &board);
}

static int fm_quiesce(struct module_record *r)
{
    (void)r;
    return candidate_valid && candidate.quiet();
}

static int fm_detach(struct module_record *r)
{
    (void)r;
    return !candidate_valid || candidate.detach();
}

static void forget_absent_module(void)
{
    struct module_record *r = module_record_get(fm_handle);
    if (!r || r->state == MODULE_ABSENT) {
        candidate_valid = 0;
        fm_handle = (struct module_handle){0};
    }
}

int fm_module_load(void)
{
    if (fm_handle.generation) return MODULE_BUSY;
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_FM_MOD, .name = "fm",
        .policy = {
            KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, FM_MODULE_ABI_GEN,
            pair, FM_MODULE_OPS_VERSION, pair_valid,
            FM_IMPORT_COUNT, fm_import_contracts, fm_export_contracts,
            MODULE_ID_FM
        },
        .imports = fm_kexports,
        .lifecycle = {.start = fm_start, .quiesce = fm_quiesce, .detach = fm_detach}
    };
    int rc = module_load(&request, &fm_handle);
    if (!rc) rc = module_start(fm_handle);
    if (!rc && !module_exports(fm_handle)) rc = MODULE_INIT_FAILED;
    if (rc) forget_absent_module();
    kprintf(KLOG_ATTR, "[fm] module rc=%d pair=%08x\n", rc, pair);
    return rc;
}

int fm_module_abort(void)
{
    int rc = module_abort(fm_handle);
    if (!rc) forget_absent_module();
    return rc;
}
