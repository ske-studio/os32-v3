/* RAGE128_DRV_DESIGN §8.7, FreeBSD IRQ and X.Org R128WaitForVerticalSync. */
#include "r128_disp.h"
#include "r128_reg.h"
#include "sys/kern/irq/irq.h"
#include "idle_work.h"
#include "kprintf.h"

static bool active, disabled;
static volatile bool pending;
static volatile u32 count, offset;
static u32 armed;

bool r128_irq_active(void)
{
    return active;
}

static void finish_flip(void)
{
    if (pending) {
        pending = false;
        reg_write(CRTC_OFFSET, offset);
    }
}

static int irq_handler(unsigned int irq, void *arg)
{
    (void)irq;
    (void)arg;
    if (!(mmio_rd32_le(r128->mmio + 0x0044) & 1)) return IRQ_NONE;
    reg_write(0x0044, 1);
    (void)mmio_rd32_le(r128->mmio + 0x0044);
    finish_flip();
    count++;
    return IRQ_HANDLED;
}

int r128_irq_start(void)
{
    if (active) return 0;
    if (disabled || r128->step < 4) return OS32_ERR_NOSYS;
    if (r128->irq == 0xff) {
        disabled = true;
        kprintf(KLOG_ATTR, "[rage128] vblank irq no line\n");
        return OS32_ERR_NOSYS;
    }
    reg_update(0x0040, 1, 0);
    reg_write(0x0044, 1);
    int rc = irq_register(r128->irq, irq_handler, NULL, IRQ_F_SHARED);
    if (rc) {
        disabled = true;
        kprintf(KLOG_ATTR, "[rage128] vblank irq=%u register rc=%d\n", r128->irq, rc);
        return OS32_ERR_NOSYS;
    }
    active = true;
    u32 before = count;
    reg_update(0x0040, 0, 1);
    u32 start = r128->now_us();
    while (count == before) {
        if (r128->now_us() - start >= 100000) {
            r128_irq_stop();
            disabled = true;
            kprintf(KLOG_ATTR, "[rage128] vblank irq none\n");
            return OS32_ERR_NOSYS;
        }
        idle_wait_step();
    }
    kprintf(KLOG_ATTR, "[rage128] vblank irq=%u ok\n", r128->irq);
    return 0;
}

void r128_irq_stop(void)
{
    if (!active) return;
    reg_update(0x0040, 1, 0);
    irq_unregister(r128->irq, irq_handler, NULL);
    active = false;
    finish_flip();
}

int r128_flip_arm(u32 next, u32 wait)
{
    pending = false;
    if (!wait || !active) return OS32_ERR_NOSYS;
    offset = next;
    armed = r128->now_us();
    pending = true;
    return 0;
}

int r128_flip_done(void *ctx, u32 head, u32 *retired_sid)
{
    (void)ctx;
    if (head) return OS32_ERR_INVAL;
    if (pending && r128->now_us() - armed >= 50000) finish_flip();
    *retired_sid = !pending;
    return 0;
}

int r128_vblank_wait(void *ctx, u32 head, u32 after, u32 dl_us, u32 *seen)
{
    (void)ctx;
    if (head) return OS32_ERR_INVAL;
    if (dl_us > 50000) dl_us = 50000;
    if (count == after) {
        u32 start = r128->now_us();
        if (!active) reg_write(0x0044, 4);
        while (count == after) {
            if (!active && (mmio_rd32_le(r128->mmio + 0x0044) & 4)) {
                count++;
                break;
            }
            if (r128->now_us() - start >= dl_us) return OS32_ERR_TIMEOUT;
            if (active) idle_wait_step();
        }
    }
    *seen = count;
    return 0;
}

/* OV0 unlock 後の次の垂直帰線。割り込みが無ければ走査行の折り返し。 */
void r128_overlay_wait(void)
{
    if (active) {
        u32 seen;
        r128_vblank_wait(NULL, 0, count, 20000, &seen);
        return;
    }
    u32 start = r128->now_us();
    u32 prev = (mmio_rd32_le(r128->mmio + CRTC_VLINE) >> 16) & 0x7ff;
    while (r128->now_us() - start < 20000) {
        u32 line = (mmio_rd32_le(r128->mmio + CRTC_VLINE) >> 16) & 0x7ff;
        if (line < prev) break;
        prev = line;
    }
}
