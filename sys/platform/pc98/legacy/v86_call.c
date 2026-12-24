#include "v86_call.h"
#include "kernel_tick.h"
#include "kapi_call.h"
#include "appslot.h"
#include "redir_access.h"
#include "v86_mem.h"
#include "v86_io.h"
#include "v86_pic.h"
#include "platform_pic.h"
#include "v86.h"
#include "v86_sound.h"
#include "io.h"
#include "v86_gcap.h"
#include "os32_kapi_slots.h"
#include "con_sink.h"
#include "kmalloc.h"
#include "pgalloc.h"
#include "kstring.h"

#define V86_FM_RAM_BYTES 0x40000u
#include "vfs.h"
#include "tss.h"
#include "kprintf.h"
#include "platform_fm_probe.h"
#include "av_contract.h"
#include "sys.h"
#ifdef TICK_PROBE
#include "tick_probe.h"
#include "tsc_clock.h"
#endif

#define V86_CALL_MAX_PATHS 2

extern volatile int ring3_in_syscall, ring3_wm_depth;

/* Allocated once at boot, retained by core outside the low guest area. */
static void *mailbox;
static struct {
    struct caller_access caller;
    u32 cr3;
    int pinned;
    char *path[V86_CALL_MAX_PATHS];
    V86Gcap *capture;
} call;

static struct soft_boot {
    struct v86_context ctx;
    u32 sid;
    int finished;
    u32 fm_ram_phys;
    struct boot_fm fm;
    int foreground;
} *soft;
static u32 next_sid;

static int shared_stack(uptr sp)
{
    return sp >= MEM_CONV_END && sp < MEM_APP_BAND_BASE;
}

int v86_call_init(void)
{
    if (!mailbox) mailbox = kmalloc(MEM_AUTOPLAY_MAILBOX_SIZE);
    return mailbox != 0;
}

void *v86_call_mailbox(void) { return mailbox; }

int v86_call_pinned(void) { return call.pinned; }

int v86_call_admit(void)
{
    struct caller_access c;
    AppSlot *a = appslot_get(appslot_cur());
    if (con_sink_is_enabled() || ring3_wm_depth || !a || a->gui ||
        a->state != APP_STATE_RUNNING) return 0;
    if (call.pinned)
        return a->as == call.caller.as && appslot_cur() == call.caller.app_id;
    if (v86_session.open || v86_session.closing || v86_session.release_pending)
        return 0;
    if (!ring3_in_syscall)
        return appslot_cur() == APP_ID_SHELL && !paging_live_addrspaces();
    if (!caller_access_get_user(&c) || a->as != c.as ||
        a->parent != APP_ID_SHELL || paging_live_addrspaces() != 1) return 0;
    for (int id = APP_ID_MIN; id <= APP_ID_MAX; id++)
        if (id != c.app_id && appslot_get(id)) return 0;
    return 1;
}

/* Called after session restoration, including the normal-stack fault landing.
 * Never frees on an exception stack, never dereferences a saved caller VA. */
void v86_call_cleanup(void)
{
    if (!call.pinned) return;
    if (soft && soft->foreground) {
        paging_load_cr3(paging_kernel_pd_phys());
        if (v86_session.open) v86_session_end();
        soft_opna_release(&soft->fm.device);
        soft->foreground = 0;
    }
    paging_load_cr3(call.cr3);
    for (u32 i = 0; i < V86_CALL_MAX_PATHS; i++) {
        if (call.path[i]) kfree(call.path[i]);
        call.path[i] = 0;
    }
    if (call.capture) kfree(call.capture);
    call.capture = 0;
    if (soft) {
#ifdef TICK_PROBE
        tick_probe_soft_session(0, 0, 0);
#endif
        if (soft->fm_ram_phys)
            pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, soft->fm_ram_phys / PAGE_SIZE,
                                 V86_FM_RAM_BYTES / PAGE_SIZE);
        struct soft_boot *finished = soft;
        soft = 0;
        kfree(finished);
    }
    call.pinned = 0;
}

int v86_call_dispatch(u32 slot, void *target, struct kapi_arg_source *src, unsigned count,
                      u32 *result)
{
    struct kapi_values values;
    u32 *staged = values.value, output = 0;
    int paths = 0, capture = 0, handled = 1;
    switch (slot) {
    case KAPI_SLOT_V86_SELFTEST: break;
    case KAPI_SLOT_V86_DISKTEST:
    case KAPI_SLOT_V86_BOOT: paths = 1; break;
    case KAPI_SLOT_V86_BOOT2: paths = V86_CALL_MAX_PATHS; break;
    case KAPI_SLOT_V86_GDC_CAPTURE: capture = 1; break;
    default: return 0;
    }
    *result = OS32_ERR_BUSY;
    if (call.pinned) return 1;
    if (con_sink_is_enabled()) {
        v86_gui_refuse(); /* Preserve the existing CUI-only abort convention. */
        *result = capture ? (u32)OS32_ERR_INVAL : (u32)-1;
        return 1;
    }
    if ((slot == KAPI_SLOT_V86_SELFTEST || slot == KAPI_SLOT_V86_DISKTEST) &&
        platform_fm_native) return 1;
    if (!v86_call_admit()) {
        kprintf(ATTR_RED, "v86: busy; run directly from the CUI shell\n");
        return 1;
    }
    if (!mailbox) { *result = OS32_ERR_NOSPC; return 1; }
    if (!caller_access_get_user(&call.caller)) return 1;
    call.cr3 = paging_current_cr3();
    call.pinned = 1;
    *result = OS32_ERR_INVAL;
    if (count != (unsigned)(capture ? 2 : paths) ||
        !arch_kapi_read_block(src, 0, count, &values)) {
        handled = -1;
        goto out;
    }
    for (int i = 0; i < paths; i++) {
        /* NULL paths keep the existing disk/boot API error convention. */
        if (!staged[i]) continue;
        call.path[i] = kmalloc(VFS_MAX_PATH);
        if (!call.path[i]) { *result = OS32_ERR_NOSPC; goto out; }
        if (!copy_caller_cstr(&call.caller, (const char *)(uptr)staged[i],
                              call.path[i], VFS_MAX_PATH)) {
            handled = -1;
            goto out;
        }
        staged[i] = (u32)(uptr)call.path[i];
    }
    if (capture) {
        output = staged[1];
        if (!output) goto out; /* Existing capture(NULL) returns INVAL. */
        if (!check_caller_write_range(&call.caller,
                (void *)(uptr)output, sizeof(V86Gcap))) {
            handled = -1;
            goto out;
        }
        call.capture = kzalloc(sizeof(V86Gcap));
        if (!call.capture) { *result = OS32_ERR_NOSPC; goto out; }
        staged[1] = (u32)(uptr)call.capture;
    }
    /* int80 runs on the shared core stack. Its saved KAPI frame and ESP0
     * remain there while caller-private mappings are absent from master. */
    if (!shared_stack((uptr)&values) || !shared_stack(tss_get_esp0()))
        goto out;
    paging_load_cr3(paging_kernel_pd_phys());
    *result = capture ? (u32)v86_gdc_capture((int)staged[0], call.capture)
                      : arch_kapi_invoke(target, &values, count);
    paging_load_cr3(call.cr3);
    struct caller_access live;
    if (!caller_access_get_user(&live) || live.as != call.caller.as ||
        live.generation != call.caller.generation) {
        *result = OS32_ERR_STALE;
        goto out;
    }
    if (capture && (int)*result >= 0 &&
        !copy_to_caller(&call.caller, (void *)(uptr)output,
                        call.capture, sizeof(V86Gcap))) {
        *result = OS32_ERR_INVAL;
        handled = -1;
    }
out:
    v86_call_cleanup();
    return handled;
}

int v86_sound_candidate(void)
{
    if (!platform_fm_irq12_released()) return 0;
    SND2_DevInfo info;
    for (u32 i = 0; !kapi_snd2_dev_info(i, &info); ++i)
        if (info.kind == SND2_KIND_PCM_OUT &&
            (info.flags & (SND2_DEV_SOFT_CPU | SND2_DEV_READY)) ==
            (SND2_DEV_SOFT_CPU | SND2_DEV_READY)) return 1;
    return 0;
}

static int terminated_path(const char *path)
{
    for (unsigned i = 0; i < sizeof(((V86_Begin *)0)->path); ++i)
        if (!path[i]) return 1;
    return 0;
}

static int prepare_soft(const char *path, const char *second)
{
#ifdef TICK_PROBE
    u32 mult = 0, shift = 0, generation;
    (void)pc98_tsc_rate(&mult, &shift, &generation);
    tick_probe_soft_session(1, mult, shift);
#endif
    int rc = v86_boot_prepare(path, second, &soft->ctx);
    if (rc) return rc;
    for (u32 port = 0x188; port <= 0x18f; ++port) tss_iomap_deny(port);
    /* The foreground pump is kernel code only: it keeps the guest low map,
     * page zero and mailbox in place between slices. A CPL3 caller does not. */
    if (!soft->foreground && v86_mem_enable_slices()) {
        v86_session_end();
        return OS32_ERR_NOSPC;
    }
    v86_session.ticks = 0;
    v86_session.delivery_jiffy = v86_session.delivered = 0;
    v86_session.soft_jiffy = tick_count;
    v86_session.sound_refill = 0;
    v86_session.fm_batch = v86_session.fm_count = 0;
    if (!soft->foreground) {
        for (unsigned reg = 0; reg < 16; ++reg)
            v86_session.fm_psg[reg] = reg == 7 || reg >= 14 ? 255 : 0;
        v86_session.fm = (struct v86_fm_shadow){.mask = (u8)~0x1c, .irq_mask = 31, .limit = 0x3ffff};
        v86_session.fm_index[0] = v86_session.fm_index[1] = 0;
    }
    v86_session.soft_input = 1;
    if (!soft->foreground) v86_mem_suspend();
    return 0;
}

int v86s_begin(const V86_Begin *input, u32 *sid)
{
    if (!input || !sid || input->size != sizeof *input || input->flags != V86S_FM_SOFT)
        return OS32_ERR_INVAL;
    if (!v86_sound_candidate()) return OS32_ERR_NOSYS;
    if (call.pinned || !v86_call_admit()) return OS32_ERR_BUSY;
    V86_Begin b = *input;
    if (!b.path[0] || !terminated_path(b.path) || !terminated_path(b.second))
        return OS32_ERR_INVAL;
    if (!caller_access_get_user(&call.caller) || !shared_stack((uptr)&b) ||
        !shared_stack(tss_get_esp0())) return OS32_ERR_BUSY;
    soft = kzalloc(sizeof *soft);
    if (!soft) return OS32_ERR_NOSPC;
    call.cr3 = paging_current_cr3();
    call.pinned = 1;
    paging_load_cr3(paging_kernel_pd_phys());
    int rc = prepare_soft(b.path, b.second[0] ? b.second : 0);
    if (rc) {
        v86_call_cleanup();
        return rc;
    }
    paging_load_cr3(call.cr3);
    soft->sid = ++next_sid;
    *sid = soft->sid;
    return 0;
}

static int soft_owner(u32 sid)
{
    struct caller_access live;
    return soft && !soft->foreground && sid == soft->sid && caller_access_get_user(&live) &&
           live.as == call.caller.as && live.generation == call.caller.generation;
}

static void retire_fm_byte(u8 value)
{
    struct v86_context *c = &soft->ctx;
    if (c->io_string) {
        u32 *index = c->io_write ? &c->esi : &c->edi;
        if (!c->io_write) *(u8 *)c->io_address = value;
        int delta = c->eflags & (1u << 10) ? -1 : 1;
        *index = (*index & ~c->io_mask) | ((*index + delta) & c->io_mask);
        if (c->io_repeat) {
            c->ecx = (c->ecx & ~c->io_mask) | ((c->ecx - 1) & c->io_mask);
            if (c->ecx & c->io_mask) return;
        }
    } else if (!c->io_write) c->eax = (c->eax & ~255u) | value;
    c->eip = (c->eip + c->io_length) & U16_MAX;
}

static int valid_soft_run(u32 sid, const V86_RunIn *in)
{
    return soft_owner(sid) && in && in->size == sizeof *in &&
           in->reply_valid == !!soft->ctx.io_length && !soft->finished;
}

static void run_soft_slice(const V86_RunIn *in, V86_Exit *out)
{
    int reason = V86_EXIT_SLICE;
    if (v86_session.soft_stop || soft->fm.device.stop) reason = V86_EXIT_HOTKEY;
    else if (tick_count - v86_session.soft_jiffy >= V86_TICK_LIMIT) reason = V86_EXIT_TIMEOUT;
    else {
        u8 value = in->value;
        u32 edge = in->irq_edge;
#ifdef TICK_PROBE
        tick_probe_soft_begin(TP_SOFT_ENTER);
#endif
        if (!soft->foreground) {
            paging_load_cr3(paging_kernel_pd_phys());
            v86_mem_resume();
        }
        if (soft->ctx.io_length) {
            retire_fm_byte(value);
            soft->ctx.io_length = 0;
        }
        u32 vector;
        if (edge) v86_pic_soft_sound(1);
        /* A masked edge stays in IRR while the producer fills the output. */
        if (!edge || ((soft->ctx.eflags & EFLAGS_IF) && v86_pic_candidate(&vector) >= 0)) {
            if (edge) v86_session.sound_refill = 1;
            reason = v86_run_slice(&soft->ctx);
        }
        if (reason == V86_EXIT_SLICE) v86_session.sound_refill = 0;
        if (!soft->foreground) {
            v86_mem_suspend();
            paging_load_cr3(call.cr3);
        }
#ifdef TICK_PROBE
        tick_probe_soft_end(TP_SOFT_LEAVE);
#endif
    }
    /* CTRL+STOP may arrive while the caller mapping is being restored. */
    if (v86_session.soft_stop || soft->fm.device.stop) reason = V86_EXIT_HOTKEY;
    *out = (V86_Exit){.size = sizeof *out, .code = reason};
    if (reason == V86_EXIT_SLICE) out->reason = V86S_SLICE;
    else if (reason == V86_EXIT_FM_FULL) out->reason = V86S_BATCH_FULL;
    else if (reason == V86_EXIT_FM_IO) {
        out->reason = V86S_IO;
        out->port = soft->ctx.io_port;
        out->value = soft->ctx.io_value;
        out->write = soft->ctx.io_write;
    } else {
        soft->finished = 1;
        out->reason = reason == V86_EXIT_HLT || reason == V86_EXIT_HOTKEY ||
                      reason == V86_EXIT_TRAP_PORT ? V86S_END : V86S_FAULT;
    }
}

int v86s_run(u32 sid, const V86_RunIn *in, V86_Exit *out)
{
    if (!out || !valid_soft_run(sid, in)) return OS32_ERR_INVAL;
    run_soft_slice(in, out);
    return 0;
}

int v86s_run_batch(u32 sid, const void *input, void *buffer)
{
    const V86_BatchIn *in = input;
    V86_Batch *batch = buffer;
    if (!batch || !in || !valid_soft_run(sid, &in->run)) return OS32_ERR_INVAL;
    if (!soft->fm_ram_phys) {
        soft->fm_ram_phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, V86_FM_RAM_BYTES / PAGE_SIZE);
        if (!soft->fm_ram_phys) return OS32_ERR_NOSPC;
        v86_session.fm.ram = P2V(soft->fm_ram_phys);
        kmemset(v86_session.fm.ram, 0, V86_FM_RAM_BYTES);
    }
    v86_session.fm_batch = 1;
    v86_session.fm.chip = in->chip;
    if (in->refill) v86_session.sound_refill = 1;
    v86_session.fm_count = 0;
    run_soft_slice(&in->run, &batch->exit);
    v86_session.fm_batch = 0;
    batch->count = 0;
    if (batch->exit.reason == V86S_FAULT || batch->exit.code == V86_EXIT_HOTKEY) return 0;
    batch->count = v86_session.fm_count;
    for (unsigned i = 0; i < batch->count; ++i) batch->writes[i] = v86_session.fm_writes[i];
    return 0;
}

int v86s_end(u32 sid)
{
    if (!soft_owner(sid)) return OS32_ERR_INVAL;
    paging_load_cr3(paging_kernel_pd_phys());
    v86_session_end();
    v86_call_cleanup();
    return 0;
}

struct boot_fm *v86_sound_current(void)
{
    return soft && soft->foreground ? &soft->fm : 0;
}

int v86_sound_stop(void)
{
    struct boot_fm *fm = v86_sound_current();
    if (!fm) return 0;
    fm->device.stop = 1;
    return 1;
}

int v86_sound_boot(const char *path, const char *second)
{
    soft = kzalloc(sizeof *soft);
    if (!soft) return OS32_ERR_NOSPC;
    soft->foreground = 1;
    soft->fm.psg[7] = soft->fm.psg[14] = soft->fm.psg[15] = 255;
    struct soft_opna *fm = &soft->fm.device;
    unsigned flags = irq_save();
    irq_restore(flags | EFLAGS_IF);
    int rc = prepare_soft(path, second);
    if (!rc && !fm->stop) rc = soft_opna_open(fm);
    V86_RunIn in = {0};
    V86_Exit ex = {0};
    int late = 0;
    while (!rc && !fm->stop) {
        run_soft_slice(&in, &ex);
        if (ex.reason != V86S_SLICE || fm->stop) break;
        int hold = 0;
        if (!fm->irq_level) late = 0;
        else if (!late && !(v86_pic_state(1) & (1u << (V86_IRQ_SOUND & PIC_IRQ_MASK))) &&
                 !(v86_pic_state(0) & (1u << ICU_SLAVEID))) {
            int room = soft_opna_room(fm);
            if (room < 0) { rc = room; break; }
            late = room >= 3 * FM_FRAMES;
            hold = !late;
        }
        int edge = hold ? 0 : soft_opna_supply(fm);
        if (edge < 0) { rc = edge; break; }
        in.irq_edge = edge;
        if (!edge && !fm->stop) {
            int room = soft_opna_room(fm);
            if (room < 0) { rc = room; break; }
            if (room >= FM_FRAMES) v86_session.sound_refill = 1;
            if (hold) v86_session.sound_refill = 1;
        }
    }
    if (v86_session.open) v86_session_end();
    int closed = soft_opna_finish(fm, !rc && ex.reason == V86S_END && ex.code != V86_EXIT_HOTKEY);
    if (!rc) rc = closed;
    soft_opna_release(fm);
    irq_save();
    int stopped = fm->stop;
#ifdef TICK_PROBE
    tick_probe_soft_session(0, 0, 0);
#endif
    struct soft_boot *finished = soft;
    soft = 0;
    irq_restore(flags);
    kfree(finished);
    if (rc) return rc;
    return stopped ? V86_EXIT_HOTKEY : (int)ex.code;
}
