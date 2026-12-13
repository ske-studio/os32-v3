#include "device_reservation.h"
#include "pgalloc.h"
#include "../fm_control/check.h"

#define FIELD(t, f, off, bytes) check(__builtin_offsetof(struct t, f) == off && \
    sizeof(((struct t *)0)->f) == bytes, #t "." #f)
#define REGION(f, off, bytes) FIELD(ledger_region, f, off, bytes)
#define RESOURCE(f, off, bytes) FIELD(ledger_resource, f, off, bytes)
#define PROTOTYPE(f, args) check(__builtin_types_compatible_p(__typeof__(&f), int (*) args), #f)

int main(void)
{
    PROTOTYPE(ledger_device_commit, (u32, const struct ledger_resource *, u32, u32 *, u32 *));
    PROTOTYPE(ledger_reserve_set, (u32, const struct ledger_span *, u32));
    PROTOTYPE(ledger_resource_add, (const struct ledger_resource *, u32 *));
    check(LEDGER_MAX_RESOURCES == 32, "resource capacity");
    check(LEDGER_MAX_REGIONS == 64 && LEDGER_MAX_OWNERS == 64 &&
          LEDGER_MAX_DEVICE_MAPS == 64 && LEDGER_MAX_SPANS == 16 &&
          LEDGER_MAX_SURFACES == 16 && LEDGER_OWNER_GFX == 7, "ledger limits");
    check(LEDGER_WB_BARLEN_UPPER == 6, "upper basis");
    check(LEDGER_WB_SIZING == 1 && LEDGER_WB_DATASHEET == 2 &&
          LEDGER_WB_GLUE_CONST == 3 && LEDGER_WB_RAW == 4 &&
          LEDGER_WB_PROBE_UNVERIFIED == 5, "legacy basis");
    REGION(res_mask, 12, 4);
    check(sizeof(struct ledger_region) == 20 && __alignof__(struct ledger_region) == 4 &&
          sizeof(struct ledger_resource) == 32 && __alignof__(struct ledger_resource) == 4,
          "ledger layout");
    REGION(first, 0, 4);
    REGION(end, 4, 4);
    REGION(type, 8, 1);
    REGION(owner, 9, 1);
    REGION(cache, 10, 1);
    REGION(flags, 11, 1);
    REGION(span_set, 16, 1);
    REGION(pad, 17, 1);
    RESOURCE(raw_bar, 0, 4);
    RESOURCE(decode_first, 4, 4);
    RESOURCE(decode_end, 8, 4);
    RESOURCE(map_first, 12, 4);
    RESOURCE(map_end, 16, 4);
    RESOURCE(bdf, 20, 2);
    RESOURCE(vendor, 22, 2);
    RESOURCE(device, 24, 2);
    RESOURCE(bus, 26, 1);
    RESOURCE(revision, 27, 1);
    RESOURCE(bar, 28, 1);
    RESOURCE(width_basis, 29, 1);
    RESOURCE(boot_gen, 30, 1);
    RESOURCE(pad, 31, 1);
    struct ledger_region r = {.res_mask = 1UL};
    r.res_mask |= 1UL << 31;
    check(r.res_mask == 0x80000001UL, "rid endpoints");
    return 0;
}
