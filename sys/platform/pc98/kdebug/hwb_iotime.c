/* HW_BASIC_DESIGN: iotime / identtime. Only the two intervals mask IRQs. */
#include "hwb_contract.h"
#include "arch_cpu.h"
#include "ide_bus.h"
#include "sys/dev/ata/ide.h"
#include "sys/dev/ata/ide_addr.h"
#include "generated/kdebug_import_macros.h"
#include "hwb_time_hw.h"

static union {
    u8 bytes[HW_TIME_MAX];
    u16 words[HW_TIME_MAX];
    u32 longs[HW_TIME_MAX];
} samples;

static u32 hwb_measure(struct hw_time_req *t, u16 port, u32 count, u32 index)
{
    u32 width = t->req.width;
    int rep = t->kind == HW_TIME_REP;
    u32 flags = irq_save();
    unsigned long long base = hwb_interval(&samples, port, width, count, rep, 1);
    unsigned long long cycles = hwb_interval(&samples, port, width, count, rep, 0);
    irq_restore(flags);
    if (base > U32_MAX || cycles > U32_MAX) return HW_IO_ERROR;
    t->base = (u32)base;
    t->cycles = (u32)cycles;
    t->sum = 0;
    for (u32 n = 0; n < count; n++) {
        u32 v = width == 1 ? samples.bytes[n] : width == 2 ? samples.words[n] : samples.longs[n];
        if (n == index) t->req.value = v;
        t->sum += v;
    }
    return HW_OK;
}

static int hwb_wait(int data)
{
    u32 start = tick_count;
    do {
        u8 st = ide_bus_alt();
        if (!(st & IDE_ST_BSY) && (!data || (st & (IDE_ST_DRQ | IDE_ST_ERR)))) return st;
    } while ((u32)(tick_count - start) < IDE_PROBE_BSY_MS);
    return -1;
}

static void hwb_settle(void)
{
    for (int i = 0; i < IDE_SEL_SETTLE; i++) ide_bus_alt();
}

/* Same selection and command order as sys/dev/ata/ide.c ide_identify. */
static u32 hwb_identify(struct hw_time_req *t)
{
    ide_bus_select(0);
    ide_bus_out(IDE_REG_DRV_HEAD, IDE_DRVHEAD_BASE | (t->req.addr ? IDE_DRVHEAD_SLAVE : 0));
    hwb_settle();
    int st = hwb_wait(0);
    if (st < 0 || (st & IDE_ST_DRQ)) return HW_IO_ERROR;
    ide_bus_out(IDE_REG_STATUS, IDE_CMD_IDENTIFY);
    hwb_settle();
    st = hwb_wait(1);
    if (st < 0 || (st & IDE_ST_ERR)) {
        ide_bus_in(IDE_REG_STATUS);
        return HW_IO_ERROR;
    }
    u32 rc = hwb_measure(t, IDE_DATA, IDE_IDENTIFY_WORDS, t->arg);
    ide_bus_in(IDE_REG_STATUS);
    st = hwb_wait(0);
    if (st < 0 || (st & (IDE_ST_DRQ | IDE_ST_ERR))) return HW_IO_ERROR;
    return rc;
}

u32 platform_hwb_iotime(struct hw_time_req *t)
{
    if (!arch_cpu_has_tsc()) return HW_NOSYS;
    if (t->kind != HW_TIME_PORT) return hwb_identify(t);
    return hwb_measure(t, t->req.addr, t->arg, t->arg - 1U);
}
