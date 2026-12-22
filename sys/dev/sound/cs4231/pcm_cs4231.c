/* CS4231 hardware backend for the snd2 PCM stream. */
#include "kernel_tick.h"   /* tick_count */
#include "pcm_cs4231.h"
#include "pcm_refill.h"
#include "pcm_hw.h"
#include "../../dma/dma8237.h"
#include "dma_pool.h"
#include "irq.h"
#include "tick_clock.h"  /* tick_clock_jiffy64 */
#include "pcm_module.h"
#ifdef OS32_PCM_MODULE
#include "ktime_contract.h"
#define tick_count ktime_ticks()
#define irq_register pcm_module_irq_register
#define irq_unregister pcm_module_irq_unregister
#define dma_alloc pcm_module_dma_alloc
#define dma_free pcm_module_dma_free
#endif
#include "io.h"
#include "kprintf.h"
#include "kstring.h"
#include "sys.h"        /* sys_time_now */

/* ======================================================================== */
/*  この driver が持つもの                                                  */
/* ======================================================================== */
static struct { u8 state, finalized; } g_pcm;             /* 観測点 (kernel.map から読む) */
/* 診断 (kernel.map から読む。E3 の切り分け): どこで FAULTED / drain_failed になったか。 */
/* 値の意味は pcm_cs4231.h の PCM_DIAG_*。 */
u8 pcm_diag_fault_site = 0;        /* PCM_DIAG_FAULT_* (最初の 1 回) */
u32 pcm_diag_drs = 0;              /* 最後に読んだ I11 */

static u8  *s_ring;                /* DMA リング 16KB (s_ring_buf.va) */
static u32  s_ring_phys;           /* s_ring_buf.pa (装置へ渡す物理) */
static struct dma_buf s_ring_buf;  /* dma_alloc の組 (返すときに渡す) */
/* HAL2 owns the same physical codec until release. Its core owns staging. */
static u32 s_hal_period;
static void (*s_hal_advance)(void);
static int  s_irq_reg;
static int dma_owned, route_attempted, codec_started, mode2_verified;
static int release_stop_requested;
static volatile int release_waiting_drs;
static u32 release_deadline;
/* advance runs from IRQ12 or the timer IRQ. Only foreground may detach. */
static volatile int s_in_advance;
static volatile int s_release_pending;
static int s_release_leak;
static int  s_present;             /* 起動時の検出 */
static u8   s_version;             /* I25 の V2-0 (シフト前) */
static volatile int s_mce_busy;    /* MCE の列の途中 */
static u32  s_deadline;            /* tick。停止の分割状態の期限 */
static unsigned long long s_last_us;  /* µs 時計の単調性 (64 ビットで比べる) */
static int  s_fault_sticky;        /* FAULTED を踏んだら再起動まで断る */
/* Release owns the codec. Only a pending DRS wait still accepts PI. */
static volatile int s_claimed;

/* ======================================================================== */
/*  1. レジスタアクセス — Index と Data は 1 つの irq_save の中             */
/* ======================================================================== */
static u8 cs_read(u8 idx)
{
    unsigned int f;
    u8 v;

    f = irq_save();
    outp(PCM_PORT_R0, idx);
    v = (u8)inp(PCM_PORT_R1);
    irq_restore(f);
    return v;
}

/* idx に **bit6 (MCE) を立てて渡せば MCE が保たれる**。素の idx なら落ちる —
 * I9 / I16 はそれだと反映されない (DS139PP2 p.34)。ハードの R0 の並びのまま。
 * _locked は**呼び手が irq_save の中**にいるとき用 (判定と複数の書きを 1 つの
 * 禁止区間に入れる)。 */
static void cs_write_locked(u8 idx, u8 val)
{
    outp(PCM_PORT_R0, idx);
    outp(PCM_PORT_R1, val);
}

static void cs_write(u8 idx, u8 val)
{
    unsigned int f;

    f = irq_save();
    cs_write_locked(idx, val);
    irq_restore(f);
}

/* Return -1 when I24 cannot establish the state of the playback latch. */
static int pcm_read_pi(void)
{
    unsigned int flags = irq_save();
    u8 status = 0xff;

    if (!(inp(PCM_PORT_R0) & PCM_R0_INIT)) {
        outp(PCM_PORT_R0, PCM_I_ALTSTAT);
        status = (u8)inp(PCM_PORT_R1);
    }
    irq_restore(flags);
    if (status == 0xff) return -1;
    return (status & PCM_ALT_PI) != 0;
}

static int pcm_clear_release_pi(void)
{
    int pi = pcm_read_pi();
    if (pi != 1) return pi == 0;
    cs_write(PCM_I_ALTSTAT, 0);
    return pcm_read_pi() == 0;
}

/* 期限の比較。符号付きの差で見るので tick_count の巻き戻りに強い。 */
static int pcm_past(u32 deadline)
{
    return (int)(tick_count - deadline) > 0;
}

/* ------------------------------------------------------------------------ */
/*  待ちの 1 回ぶんの判定。**0x80 を「ACI=0」と読まない** (往復 2 R3):      */
/*  INIT 中と MCE 後の再同期中は全読みが 0x80 になる (DS139PP2 p.19-21)。   */
/* ------------------------------------------------------------------------ */
static int pcm_ready(int kind)
{
    u8 v;

    if ((inp(PCM_PORT_R0) & PCM_R0_INIT) != 0) return 0;
    if (kind == PCM_OP_WAIT_INIT) return 1;
    v = cs_read(PCM_I_ERRSTAT);
    pcm_diag_drs = v;
    if (v == PCM_R0_INIT || v == 0xff) return 0;
    if (kind == PCM_OP_WAIT_ACI) return (v & PCM_ERR_ACI) == 0;
    return (v & PCM_ERR_DRS) == 0;
}

/* foreground の待ち。**IF=1 で tick の期限つき** (IF=0 のロックに入れない)。 */
static int pcm_poll(int kind)
{
    u32 start = tick_count;

    for (;;) {
        if (pcm_ready(kind)) return 0;
        if ((u32)(tick_count - start) > PCM_WAIT_TICKS) return OS32_ERR_IO;
    }
}

/* ======================================================================== */
/* 起動からの µs を 64 ビットで。取れなければ tick から (同じ起点)。 */
static unsigned long long pcm_clock_us(void)
{
    u32 lo = 0, hi = 0;

    if (sys_time_now(&lo, &hi) != 0) {
        unsigned int flags = irq_save();
        tick_clock_jiffy64(&lo, &hi);
        irq_restore(flags);
        return (((unsigned long long)hi << BITS_PER_U32) | lo) * PCM_US_PER_TICK;
    }
    return ((unsigned long long)hi << BITS_PER_U32) | (unsigned long long)lo;
}

/* 単調性の基準を今に置く (open と TIMEBASE)。 */
static void pcm_clock_rebase(void)
{
    s_last_us = pcm_clock_us();
}

#ifdef SND2_REFILL_DIAG
/* µs 時計。**64 ビットで**前回値と比べ、戻った分だけ抑える (sys_time_now が
 * 取れず tick の代用に落ちた回の端数ぶん)。下位 32 ビットの差で「巻き戻り」
 * を推し量ると、起動 35 分 48 秒後からの初回再生で正しい時刻を巻き戻りと
 * 読んで時計が止まり、番犬が死んでいた (Codex 実装レビュー blocker 4)。
 * 返すのは下位 32 ビット — pcm_obs は u32 の差で見るので 71 分まで正しい。 */
static u32 pcm_now(void)
{
    unsigned long long t = pcm_clock_us();

    if (t < s_last_us) t = s_last_us;
    s_last_us = t;
    return (u32)t;
}

#endif

/*  3. 列の実行                                                             */
/*                                                                          */
/*  blocking != 0 : foreground (IF=1、期限つき poll)                        */
/*  blocking == 0 : tick / IRQ — 待ちは 1 回だけ見て、まだなら index を返す  */
/*  戻り: 進んだ位置 (n = 完了) / 負 = 失敗                                 */
/* ======================================================================== */
static int pcm_run(const struct pcm_op *ops, int n, int at, int blocking)
{
    const struct pcm_op *o;
    int rc;

    for (; at < n; at++) {
        o = &ops[at];
        switch (o->kind) {
        case PCM_OP_REG:
            if (o->a & PCM_R0_MCE) s_mce_busy = 1;
            if (o->a == PCM_I_BASE_LO)
                cs_write(o->a, (u8)(s_hal_period - 1));
            else if (o->a == PCM_I_BASE_HI)
                cs_write(o->a, (u8)((s_hal_period - 1) >> 8));
            else if (o->a == PCM_I_ALTSTAT && g_pcm.state != PCM_ST_OPENING)
                pcm_codec_ack();
            else
                cs_write(o->a, o->b);
            break;
        case PCM_OP_PORT:      outp(PCM_PORT_ROUTE + o->a, o->b); break;
        case PCM_OP_WAIT_INIT:
        case PCM_OP_WAIT_ACI:
        case PCM_OP_WAIT_DRS:
            if (blocking) {
                rc = pcm_poll(o->kind);
                if (rc != 0) return rc;
            } else if (!pcm_ready(o->kind)) {
                return at;
            }
            if (o->kind == PCM_OP_WAIT_ACI) s_mce_busy = 0;
            break;
        case PCM_OP_CHK_MODE2:
            if ((cs_read(PCM_I_MODEID) & PCM_MODE2) == 0) return OS32_ERR_IO;
            break;
        case PCM_OP_DMA_MASK:   dma_chan_mask(PCM_DMA_CHAN, &dma_owned); break;
        case PCM_OP_DMA_UNMASK: dma_chan_unmask(PCM_DMA_CHAN, &dma_owned); break;
        case PCM_OP_DMA_SETUP:
            if (dma_chan_setup(PCM_DMA_CHAN, &dma_owned, s_ring_phys, PCM_RING_BYTES,
                               DMA_DIR_FROM_MEM, DMA_MODE_CYCLIC) != 0)
                return OS32_ERR_IO;
            break;
        case PCM_OP_ACK_TC:     dma_chan_ack_tc(PCM_DMA_CHAN, &dma_owned); break;
        default: break;
        }
    }
    return n;
}

static void pcm_enter_faulted(u8 site)
{
    if (pcm_diag_fault_site == 0) pcm_diag_fault_site = site;
    g_pcm.state = PCM_ST_FAULTED;
    s_fault_sticky = 1;
}

/* ======================================================================== */
/*  4. advance — IRQ と tick はこれだけを呼ぶ                               */
/* ======================================================================== */

enum pcm_advance_origin { PCM_FROM_IRQ, PCM_FROM_TICK };

static int hal_from_pi;
int pcm_codec_from_pi(void)
{
    return hal_from_pi;
}

#ifdef SND2_REFILL_DIAG
static u32 hal_pi, hal_ticks, hal_max_us, hal_last_us;

void pcm_codec_counters(u32 *pi, u32 *ticks, u32 *max_us)
{
    *pi = hal_pi;
    *ticks = hal_ticks;
    *max_us = hal_max_us;
}
#endif

static void pcm_hal_advance(enum pcm_advance_origin origin)
{
    ++s_in_advance;
    hal_from_pi = origin == PCM_FROM_IRQ;
#ifdef SND2_REFILL_DIAG
    if (g_pcm.state == PCM_ST_RUNNING) {
        u32 now = pcm_now();
        if ((hal_ticks || hal_pi) && now - hal_last_us > hal_max_us)
            hal_max_us = now - hal_last_us;
        hal_last_us = now;
        if (origin == PCM_FROM_TICK) ++hal_ticks;
        else ++hal_pi;
    }
#endif
    s_hal_advance();
    --s_in_advance;
}

static int pcm_hal_can_ack(void)
{
    return dma_owned && mode2_verified && (!s_claimed || release_waiting_drs) && !s_mce_busy &&
           g_pcm.state != PCM_ST_CLOSED && g_pcm.state != PCM_ST_OPENING &&
           g_pcm.state != PCM_ST_FAULTED;
}

static int pcm_irq(unsigned int irq, void *arg)
{
    (void)irq; (void)arg;
    if (!pcm_hal_can_ack()) return IRQ_NONE;
    if (!(inp(PCM_PORT_R2) & 1) || !pcm_codec_ack()) return IRQ_NONE;
    if (!s_claimed) {
        pcm_hal_advance(PCM_FROM_IRQ);
    }
    return IRQ_HANDLED;
}

void pcm_tick(void)
{
    if (!pcm_hal_can_ack()) return;
    /* Release a latched PI even when its interrupt edge was missed. */
    (void)pcm_codec_ack();
    if (!s_claimed) pcm_hal_advance(PCM_FROM_TICK);
}

/* ======================================================================== */
/*  5. 検出 (票 §1 の一続きの手順)                                          */
/*                                                                          */
/*  MODE1 のまま I25 を選ぶと IA4 が無視されて I9 に化けるので、             */
/*  **MODE2 を書いて読み戻してから** I25 を読む (往復 2 R1)。                */
/* ======================================================================== */

static int pcm_detect(void)
{
    u8 v;

    if (((u8)inp(PCM_PORT_WSSID) & PCM_WSSID_MASK) != PCM_WSSID_VALUE)
        return 0;
    if (pcm_poll(PCM_OP_WAIT_INIT) != 0) return 0;
    if ((cs_read(PCM_I_MODEID) & PCM_ID_MASK) != PCM_ID_VALUE) return 0;
    cs_write(PCM_I_MODEID, PCM_MODE2);
    if ((cs_read(PCM_I_MODEID) & PCM_MODE2) == 0) return 0;
    mode2_verified = 1;
    v = (u8)(cs_read(PCM_I_VERSION) & PCM_VER_MASK);
    if (v != PCM_VER_CS4231 && v != PCM_VER_CS4231A) return 0;
    s_version = v;
    return 1;
}

void pcm_init(void)
{
    g_pcm.state = PCM_ST_CLOSED;
    s_present = pcm_module_bios_route() >= 0;
}

int pcm_state(void)   { return (int)g_pcm.state; }
int pcm_present(void) { return s_present; }

/* ======================================================================== */
/*  6. 資源の解放 — **1 度だけ** (契約として finalized で固定する)          */
/* ======================================================================== */
/* Caller holds IF=0. Reclaim and HAL teardown publish the stop request
 * before releasing their lock. Deferred release uses this same deadline. */
static void pcm_request_release_stop(void)
{
    s_claimed = 1;
    if (codec_started && !release_stop_requested) {
        cs_write_locked(PCM_I_PINCTL, 0);
        cs_write_locked(PCM_I_IFACE, PCM_IFACE_CAL1);
        release_deadline = tick_count + PCM_STOP_TICKS;
        release_stop_requested = 1;
    }
}

static void pcm_release(int leak)
{
    if (g_pcm.finalized) return;
    s_claimed = 1;              /* 以後 advance は装置にもリングにも触らない */

    if (dma_owned) {
        if (codec_started) {
            unsigned int flags = irq_save();
            pcm_request_release_stop();
            irq_restore(flags);
        }
        if (codec_started && !leak) {
            release_waiting_drs = 1;
            while (!pcm_ready(PCM_OP_WAIT_DRS)) {
                if (!_irq_enabled() || (int)(tick_count - release_deadline) >= 0) {
                    leak = 1;
                    break;
                }
            }
            release_waiting_drs = 0;
        }
        dma_chan_mask(PCM_DMA_CHAN, &dma_owned);
        if (route_attempted && !leak) {
            /* A mismatched route gives no verified codec access. A codec
             * returning INIT (all registers read 80h) cannot prove stop. */
            u8 iface = 0xff, pin = 0xff;
            if (codec_started && !(inp(PCM_PORT_R0) & PCM_R0_INIT)) {
                iface = cs_read(PCM_I_IFACE);
                pin = cs_read(PCM_I_PINCTL);
            }
            if (iface == PCM_R0_INIT || pin == PCM_R0_INIT ||
                (iface & PCM_IFACE_PEN) || (pin & PCM_PINCTL_IEN) ||
                !pcm_ready(PCM_OP_WAIT_DRS) ||
                (mode2_verified && !pcm_clear_release_pi())) {
                leak = 1;
            } else {
                outp(PCM_PORT_ROUTE, pcm_module_bios_route());
                leak = (u8)inp(PCM_PORT_ROUTE) != pcm_module_bios_route();
            }
        }
        if (leak) kprintf(KLOG_ATTR, "[pcm] DMA #1 quarantined, ring retained\n");
        pcm_module_dma_release(&dma_owned, leak);
        dma_owned = route_attempted = codec_started = mode2_verified = 0;
        release_stop_requested = 0;
    }
    if (s_irq_reg) {
        if (irq_unregister(pcm_module_irq_line(), pcm_irq, 0) != 0) {
            s_release_leak = leak;
            s_release_pending = 1;
            return;
        }
        s_irq_reg = 0;
    }
    g_pcm.finalized = 1;
    s_release_pending = 0;
    if (leak) {
        if (s_ring) dma_mark_leaked(&s_ring_buf);
        pcm_enter_faulted(PCM_DIAG_FAULT_RECLAIM);
    } else {
        if (s_ring) dma_free(&s_ring_buf);
        g_pcm.state = PCM_ST_CLOSED;
    }
    s_ring = 0;
    s_ring_phys = 0;
    kmemset(&s_ring_buf, 0, sizeof(s_ring_buf));
    s_hal_advance = 0;
    s_mce_busy = 0;
}

void pcm_codec_finish_release(void)
{
    if (s_release_pending) pcm_release(s_release_leak);
}

/* Unwind only resources acquired by this open. */
static int pcm_open_fail(int rc)
{
    pcm_release(0);
    return s_fault_sticky ? OS32_ERR_IO : rc;
}

int pcm_codec_open(u32 rate, u32 period, void (*advance)(void), u8 **ring)
{
    struct pcm_op ops[PCM_SEQ_MAX];
    const struct pcm_op *tbl;
    u8 fmt = 0;
    int rc;

    pcm_codec_finish_release();
    if (s_release_pending) return OS32_ERR_BUSY;
    if (s_fault_sticky) return OS32_ERR_IO;
    if (g_pcm.state != PCM_ST_CLOSED) return OS32_ERR_BUSY;
    if (pcm_fmt_for_rate(rate, &fmt) != 0) return OS32_ERR_INVAL;
    if (pcm_refill_threshold(rate) >= PCM_HALF_FRAMES) return OS32_ERR_INVAL;

    /* 巻き戻しも pcm_release を通るので、**1 度だけ**の錠を先に外す。 */
    s_hal_period = period;
#ifdef SND2_REFILL_DIAG
    hal_pi = hal_ticks = hal_max_us = 0;
#endif
    s_hal_advance = advance;
    g_pcm.finalized = 0;
    g_pcm.state = PCM_ST_OPENING;
    s_claimed = 0;
    if (!s_present) return pcm_open_fail(OS32_ERR_NOSYS);

    /* DMA リングは 82557・USB・GeForce と共有する 128KB のプールから取る。
     * 8237 はバンク 8bit なので物理の上限は 16MB (DMA_PHYS_LIMIT)。
     * 失敗時 s_ring_buf は不変 (release で 0 にしてある)。 */
    if (dma_alloc(PCM_RING_BYTES, PCM_POOL_ALIGN, DMA_PHYS_LIMIT,
                  &s_ring_buf) == 0) {
        s_ring = (u8 *)s_ring_buf.va;
        s_ring_phys = s_ring_buf.pa;
    }
    if (!s_ring) {
        kprintf(KLOG_ATTR, "[pcm] DMA pool full\n");
        return pcm_open_fail(PCM_ERR_NOMEM);
    }
    kmemset(s_ring, 0, PCM_RING_BYTES);

    if (irq_register(pcm_module_irq_line(), pcm_irq, 0, IRQ_F_SHARED) != 0) {
        kprintf(KLOG_ATTR, "[pcm] IRQ%u busy\n", pcm_module_irq_line());
        return pcm_open_fail(OS32_ERR_BUSY);
    }
    s_irq_reg = 1;
    if (pcm_module_dma_acquire(&dma_owned)) {
        kprintf(KLOG_ATTR, "[pcm] DMA #1 busy\n");
        return pcm_open_fail(OS32_ERR_BUSY);
    }
    dma_owned = 1;
    dma_chan_mask(PCM_DMA_CHAN, &dma_owned);
    u8 route = pcm_module_irq_line() == PCM_IRQ_INT41 ? PCM_ROUTE_INT41_DMA1 :
               (pcm_module_bios_route() & 0xf8) | 2;
    route_attempted = 1;
    outp(PCM_PORT_ROUTE, route);
    if ((u8)inp(PCM_PORT_ROUTE) != route) {
        kprintf(KLOG_ATTR, "[pcm] WSS route readback failed (requested %x)\n", route);
        return pcm_open_fail(OS32_ERR_IO);
    }
    codec_started = 1;
    rc = pcm_seq_prologue(&tbl);
    pcm_run(tbl, rc, 0, 1);
    if (!pcm_detect()) return pcm_open_fail(OS32_ERR_NOSYS);

    rc = pcm_run(ops, pcm_seq_init(fmt, ops), 0, 1);
    s_mce_busy = 0;
    if (rc < 0) return pcm_open_fail(OS32_ERR_IO);

    *ring = s_ring;
    g_pcm.state = PCM_ST_OPEN;
    s_deadline = 0;
    pcm_clock_rebase();
    return 0;
}

int pcm_module_quiet(void)
{
    return !s_fault_sticky && g_pcm.state == PCM_ST_CLOSED;
}

int pcm_codec_start(void)
{
    /* The core has primed the ring. Restart the 8237 at frame zero. */
    const struct pcm_op *ops;
    int n = pcm_seq_restart(&ops);
    if (pcm_run(ops, n, 0, 0) < 0) return 1; /* setup failed before unmask */
    g_pcm.state = PCM_ST_RUNNING;
    return 0;
}

int pcm_codec_pos(u32 *frame)
{
    u32 left;
    int tc;
    if (dma_chan_remaining(PCM_DMA_CHAN, &dma_owned, &left, &tc) != 0) return OS32_ERR_IO;
    if (tc) dma_chan_ack_tc(PCM_DMA_CHAN, &dma_owned);
    *frame = pcm_pos_frames(left);
    return 0;
}

int pcm_codec_ack(void)
{
    if (pcm_read_pi() != 1) return 0;
    cs_write(PCM_I_ALTSTAT, 0);
    return 1;
}

int pcm_codec_stop(int closing)
{
    if (s_release_pending) return s_release_leak ? OS32_ERR_IO : 0;
    if (!s_hal_advance) return 0;
    if (closing) {
        pcm_request_release_stop();
        return 0;
    }
    if (g_pcm.state == PCM_ST_OPEN) return 0;
    if (g_pcm.state != PCM_ST_RS_STOP) {
        cs_write_locked(PCM_I_PINCTL, 0);
        cs_write_locked(PCM_I_IFACE, PCM_IFACE_CAL1);
        s_deadline = tick_count + PCM_STOP_TICKS;
        g_pcm.state = PCM_ST_RS_STOP;
    }
    if (!pcm_past(s_deadline) && pcm_ready(PCM_OP_WAIT_DRS)) {
        dma_chan_mask(PCM_DMA_CHAN, &dma_owned);
        u8 iface = cs_read(PCM_I_IFACE);
        if (iface != PCM_R0_INIT && !(iface & PCM_IFACE_PEN) && pcm_clear_release_pi()) {
            g_pcm.state = PCM_ST_RS_RESTART;
            return 0;
        }
    } else if ((int)(tick_count - s_deadline) < 0) {
        return 1;
    }
    s_claimed = 1;
    return OS32_ERR_IO;
}

int pcm_codec_release(int leak)
{
    if (!s_hal_advance || s_release_pending) return s_fault_sticky ? OS32_ERR_IO : 0;
    if (s_in_advance) {
        s_claimed = 1;
        s_release_leak = leak;
        s_release_pending = 1;
        if (leak && dma_owned) {
            dma_chan_mask(PCM_DMA_CHAN, &dma_owned);
            pcm_module_dma_release(&dma_owned, 1);
            dma_owned = 0;
            pcm_enter_faulted(PCM_DIAG_FAULT_RECLAIM);
        }
        return leak ? OS32_ERR_IO : 0;
    }
    pcm_release(leak);
    return s_fault_sticky ? OS32_ERR_IO : 0;
}

void pcm_codec_volume(u8 left, u8 right)
{
    cs_write_locked(PCM_I_LDA, left);
    cs_write_locked(PCM_I_RDA, right);
}
