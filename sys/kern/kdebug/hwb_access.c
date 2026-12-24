/* HW_BASIC_DESIGN §3: one access, no device policy or implicit readback. */
#include "hwb_wire.h"
#include "os32_kapi_shared.h"
#include "pci_hwb_contract.h"
#include "platform_hwb.h"

static u32 hwb_block(struct hw_block_req *block)
{
    struct hw_req *req = &block->req;
    if (req->status || req->space != HW_PHYS || req->width != HW_BLOCK_WIDTH(req->action) || req->bdf ||
        !block->count || block->count > HW_BLOCK_BYTES / req->width || block->increment > 1 ||
        (req->width < 4 && req->value >> (req->width * BITS_PER_BYTE)) ||
        (req->addr & (req->width - 1U)) || block->count * req->width - 1U > U32_MAX - req->addr)
        return HW_ARG;
    return platform_hwb_block(block);
}

static u32 hwb_time(struct hw_time_req *t)
{
    struct hw_req *r = &t->req;
    if (r->space != HW_IO || r->bdf || r->value || r->status || t->kind > HW_TIME_REP)
        return HW_ARG;
    if (t->kind == HW_TIME_PORT) {
        if (!t->arg || t->arg > HW_TIME_MAX ||
            (r->width != 1 && r->width != 2 && r->width != 4) ||
            r->addr > U16_MAX || r->width - 1U > U16_MAX - r->addr) return HW_ARG;
    } else if (r->addr > 1 || r->width != 2 || t->arg >= HW_TIME_MAX) return HW_ARG;
    return platform_hwb_iotime(t);
}

i32 hwb_access(void *buf, u32 size)
{
    struct hw_req *req = buf;
    if (!req || size < HW_REQ_BYTES || req->version != HW_VERSION) return OS32_ERR_INVAL;
    if (req->action == HW_IOTIME) {
        if (size != HW_TIME_REQ_BYTES) return OS32_ERR_INVAL;
        req->status = hwb_time(buf);
        return 0;
    }
    if (req->action == HW_PHYS_CHECK) {
        if (size != HW_RANGE_REQ_BYTES) return OS32_ERR_INVAL;
        struct hw_range_req *range = buf;
        u32 width = req->width, bytes = range->bytes;
        if (req->space != HW_PHYS || (width != 1 && width != 2 && width != 4) ||
            req->bdf || range->bar || range->offset || req->value || req->status ||
            (req->addr & (width - 1U)) || !bytes || (bytes & (width - 1U)) ||
            bytes - 1U > U32_MAX - req->addr) req->status = HW_ARG;
        else req->status = platform_hwb_phys_check(req->addr, width, bytes);
        req->value = 0;
        return 0;
    }
    if (size != (HW_IS_BLOCK(req->action) ? HW_BLOCK_REQ_BYTES : HW_REQ_BYTES))
        return OS32_ERR_INVAL;
    if (HW_IS_BLOCK(req->action)) {
        req->status = hwb_block(buf);
        return 0;
    }
    u32 status = req->status, value = req->value;
    if (req->action == HW_READ) req->value = 0;
    req->status = HW_ARG;
    if (status) return 0;
    if (req->action == HW_POINT) {
        if (req->space || req->width || req->bdf || req->addr || value) return 0;
        req->value = platform_hwb_abort_take();
        req->status = HW_OK;
        return 0;
    }
    if ((req->action != HW_READ && req->action != HW_WRITE) ||
        (req->action == HW_READ && value) ||
        (req->width != 1 && req->width != 2 && req->width != HW_BLOCK_WIDTH(req->action)) ||
        (req->space != HW_PCI && req->space != HW_IO && req->space != HW_PHYS) ||
        (req->space != HW_PCI && req->bdf) ||
        (req->action == HW_WRITE && req->width < 4 &&
         value >> (req->width * BITS_PER_BYTE))) return 0;
    if (req->space == HW_PCI) {
        if (req->bdf > HW_BDF_MASK || req->addr >= HW_PCI_CONFIG_BYTES ||
            req->width > HW_PCI_CONFIG_BYTES - req->addr ||
            (req->addr & (req->width - 1U))) return 0;
        req->status = req->action == HW_READ ?
            pci_hwb_read(req->bdf, req->addr, req->width, &req->value) :
            pci_hwb_write(req->bdf, req->addr, req->width, value);
    } else if (req->space == HW_IO) {
        if (req->addr > U16_MAX || req->width - 1U > U16_MAX - req->addr) return 0;
        req->status = platform_hwb_io(req);
    } else {
        if ((req->addr & (req->width - 1U)) ||
            req->width - 1U > U32_MAX - req->addr) return 0;
        req->status = platform_hwb_phys(req);
    }
    if (req->action == HW_READ) {
        if (req->status != HW_OK) req->value = 0;
        else if (req->width == 1) req->value &= U8_MAX;
        else if (req->width == 2) req->value &= U16_MAX;
    }
    return 0;
}
