#include "types.h"
#include "../fm_control/check.h"
static unsigned int enabled = 1;
static unsigned int irq_save(void) { unsigned int f = enabled; enabled = 0; return f; }
static void irq_restore(unsigned int f) { enabled = f; }
static void _stop(void) { check(0, "unexpected stop"); }
#define IO_H
#include "sys/kern/mm/pgalloc.c"
#include "../gfx2/pgalloc_host_fixture.h"

/* 境界変異でも 32 bit のシフトを実行する前に止める。 */
void __ubsan_handle_shift_out_of_bounds(void *data, void *value, void *count)
{
    (void)data;
    (void)value;
    check(0, (u32)count == 32 ? "rid32 shift" : "invalid shift");
}

int paging_boot_context(void) { return 1; }
int paging_map_phys(u32 virt, u32 phys, u32 pages, u32 flags)
{
    return enabled || virt != phys || phys != MEM_SYSTEM_SPACE_BASE ||
           pages != 256 || flags != PAGE_RW;
}
int paging_verify_identity(u32 first, u32 pages, void *address)
{
    return !enabled && pages == 256 && address == P2V(first * PAGE_SIZE);
}

void kprintf(unsigned char a, const char *f, ...) { (void)a; (void)f; }

static void snapshot(int compare)
{
    static u8 saved[sizeof(host_pool_storage) + sizeof(ledger_owners) +
        sizeof(ledger_regions) + sizeof(ledger_resources) + sizeof(ledger_device_maps) + 64];
    u32 pos = 0;
#define SAVE(x) do { \
    const u8 *p = (const u8 *)&(x); \
    for (u32 j = 0; j < sizeof(x); j++, pos++) { \
        if (compare) check(saved[pos] == p[j], "atomic ledger"); \
        else saved[pos] = p[j]; \
    } \
} while (0)
    SAVE(ledger_owners);
    SAVE(ledger_regions);
    SAVE(ledger_resources);
    SAVE(ledger_device_maps);
    SAVE(ledger_region_count);
    SAVE(ledger_span_sets);
    SAVE(ledger_res_overflow);
    SAVE(total_pages);
    SAVE(used_pages);
    SAVE(host_pool_storage);
#undef SAVE
}

static void reject(u32 group, const struct ledger_resource *r, u32 n, int expected,
                   const char *message)
{
    u32 owner = 99, ids[6] = {91,92,93,94,95,96};
    snapshot(0);
    check(ledger_device_commit(group, r, n, &owner, ids) == expected, message);
    check(owner == 99, "output owner");
    for (u32 i = 0; i < 6; i++) check(ids[i] == 91 + i, "output rid");
    snapshot(1);
}

static struct ledger_resource window(u16 bdf, u8 bar, u32 first)
{
    return (struct ledger_resource){.bus=LEDGER_BUS_PCI, .bdf=bdf, .bar=bar,
        .vendor=0x1023, .device=0x9660, .revision=0xd3, .width_basis=6,
        .raw_bar=first << 12, .decode_first=first, .decode_end=first + 2};
}

static void legacy(void)
{
    u32 rid, owner;
    for (u32 w = 1; w <= 6; w++) {
        struct ledger_resource r = window(w, 0, 5000 + 4*w);
        r.width_basis = w;
        r.pad = 1;
        check(ledger_resource_add(&r, &rid) == (w <= 5), "legacy add");
        if (w == 6) break;
        check(!ledger_resources[rid].pad, "legacy provenance");
        owner = LEDGER_OWNER_GFX;
        if (w > 1) check(ledger_owner_new(LEDGER_KIND_DEVICE, w, "usb", &owner), "owner");
        struct ledger_span s = {r.decode_first, r.decode_end, LEDGER_SPAN_MMIO, rid};
        check(ledger_reserve_set(owner, &s, 1) == (w <= 3), "legacy reserve");
        if (w <= 3) {
            r = window(w, 1, 6000);
            reject(DEVRES_GROUP_PCI(w), &r, 1, DEVRES_E_STATE, "legacy BDF");
        }
    }
    struct ledger_resource r = window(4, 1, 6000);
    check(ledger_device_commit(DEVRES_GROUP_PCI(4), &r, 1, &owner, &rid) == 0 &&
          rid == 5, "skip RAW");
    struct ledger_span s = {6000, 6002, LEDGER_SPAN_MMIO, rid};
    check(!ledger_reserve_set(owner, &s, 1), "legacy upper");
    s.res = 32;
    /* 有効な候補を渡し、境界変異が表外の幅検査で隠れないようにする。 */
    r.width_basis = LEDGER_WB_SIZING;
    check(reserve_spans(owner, &s, 1, &r) == DEVRES_E_CONFLICT, "rid32 pending");
    check(!ledger_reserve_set(owner, &s, 1), "rid32");
}

static void fresh_boot(void)
{
    initialized = online = 0;
    ledger_span_sets = 0;
    for (u32 i = 0; i < LEDGER_MAX_REGIONS; i++)
        ledger_regions[i] = (struct ledger_region){0};
    for (u32 i = 0; i < LEDGER_MAX_RESOURCES; i++)
        ledger_resources[i] = (struct ledger_resource){0};
    host_pool_boot(16384);
}

static void late_memory(void)
{
    enum { first = MEM_SYSTEM_SPACE_BASE / PAGE_SIZE, end = MEM_SYSTEM_SPACE_END / PAGE_SIZE };
    static u32 storage[(PGALLOC_META_BYTES(end + 1) + 3) / 4];
    struct physmem m;
    u32 pfn;
    physmem_init(&m);
    check(physmem_exclude(&m, first, end, PHYSMEM_RESERVED) &&
          physmem_add_trusted(&m, end, end + 1, PHYSMEM_SOURCE_MACHINE), "late model");
    init_core(&m, storage, end + 1);
    online = 1;
    check(!pgalloc_range_has_ram(first, end) && pgalloc_admit_late(first, end) &&
          enabled && pgalloc_total_pages() == 257 && pgalloc_free_pages() == 257 &&
          !pgalloc_admit_late(first, end), "late admission");
    check(pgalloc_range_has_ram(first, end) && pgalloc_audit_ram(end - 1), "late RAM");
    check(!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, 1, first, end, LEDGER_TOP_DOWN, &pfn) &&
          pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, 1) == MEM_SYSTEM_SPACE_BASE, "late only");
    check(pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, 1, first, end + 1, LEDGER_BOTTOM_UP, &pfn) &&
          pfn == end && pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, 255) ==
          MEM_SYSTEM_SPACE_BASE + PAGE_SIZE && !pgalloc_free_pages(), "late restore");
}

int main(void)
{
    u32 owner, ids[6], slot;
    const u32 group = DEVRES_GROUP_PCI(0x123);
    struct ledger_resource r[2] = {window(0x123, 0, 8000), window(0x123, 1, 8002)};
    host_pool_boot(16384);
    reject(group, 0, 2, DEVRES_E_INVAL, "null");
    owner = ids[0] = 99;
    snapshot(0);
    check(ledger_device_commit(group, r, 2, 0, ids) == DEVRES_E_INVAL &&
          ledger_device_commit(group, r, 2, &owner, 0) == DEVRES_E_INVAL &&
          owner == 99 && ids[0] == 99, "null outputs");
    snapshot(1);
    reject(group, r, 0, DEVRES_E_INVAL, "empty");
    reject(group, r, 7, DEVRES_E_CAPACITY, "count");
    reject(0, r, 2, DEVRES_E_INVAL, "group");
    reject(DEVRES_GROUP_PCI(0x23), r, 2, DEVRES_E_INVAL, "BDF");
    r[1].bar = 0;
    reject(group, r, 2, DEVRES_E_STATE, "duplicate BAR");
    r[1].bar = 1;
    for (u32 w = 0; w <= 7; w++) {
        if ((w >= 1 && w <= 3) || w == 6) continue;
        r[1].width_basis = w;
        reject(group, r, 2, DEVRES_E_UNVERIFIED, w == 4 ? "RAW width" :
               w == 5 ? "PROBE width" : "unknown width");
    }
#define BAD(field, value, rc) do { \
    r[1] = window(0x123, 1, 8002); r[1].field = value; \
    reject(group, r, 2, rc, #field); \
} while (0)
    BAD(vendor, 1, DEVRES_E_UNVERIFIED);
    BAD(device, 1, DEVRES_E_UNVERIFIED);
    BAD(revision, 1, DEVRES_E_UNVERIFIED);
    BAD(bar, 3, DEVRES_E_UNVERIFIED);
    BAD(raw_bar, 8, DEVRES_E_UNVERIFIED);
    BAD(map_end, 1, DEVRES_E_INVAL);
    BAD(map_first, 1, DEVRES_E_INVAL);
    BAD(decode_end, 8002, DEVRES_E_INVAL);
    BAD(decode_end, 8001, DEVRES_E_INVAL);
    BAD(decode_end, 0x100001, DEVRES_E_INVAL);
#undef BAD
    r[1] = window(0x123, 1, 8002);
    legacy();
    fresh_boot();
    struct ledger_resource fixed[2] = {window(0, 0, 7000), window(0, 0, 7000)};
    fixed[0].bus = fixed[1].bus = LEDGER_BUS_FIXED;
    fixed[0].width_basis = fixed[1].width_basis = 2;
    reject(DEVRES_GROUP_FIXED, fixed, 2, DEVRES_E_STATE, "fixed duplicate");
    fixed[1] = window(0x23, 2, 0xffffe);
    check(!ledger_device_commit(DEVRES_GROUP_FIXED, fixed, 2, &owner, ids) &&
          owner == 7, "fixed 4GiB");
    struct ledger_resource other = window(0x23, 1, 9000);
    reject(DEVRES_GROUP_PCI(0x23), &other, 1, DEVRES_E_STATE, "other group");
    u32 pfn;
    check(pgalloc_alloc_n_owner(1, 3, MEM_POOL_BASE / PAGE_SIZE, limit_pfn, 0, &pfn),
          "allocate");
    struct ledger_resource clash[2] = {window(0x123, 0, pfn), window(0x123, 1, 7000)};
    reject(group, clash, 2, DEVRES_E_CONFLICT, "second conflict");
    reject(group, clash, 1, DEVRES_E_CONFLICT, "L2");
    check(pgalloc_free_n_owner(1, pfn, 3), "free");
    reject(group, clash, 2, DEVRES_E_CONFLICT, "second atomic");
    u32 before = total_pages;
    other = window(0x223, 0, pfn);
    check(!ledger_device_commit(DEVRES_GROUP_PCI(0x223), &other, 1, &owner, ids) &&
          total_pages == before - 2 && !bit(eligible, pfn), "accounting");
    u32 prior = owner, regions;
    check(!ledger_device_commit(group, r, 2, &owner, ids) && owner != prior, "full BDF");
    fresh_boot();
    regions = ledger_region_count;
    ledger_region_count = LEDGER_MAX_REGIONS;
    reject(group, r, 2, DEVRES_E_CAPACITY, "regions");
    ledger_region_count = regions;
    /* Model holes in the resource table, leaving only the two endpoints. */
    for (u32 i = 1; i < 31; i++) ledger_resources[i].bus = LEDGER_BUS_FIXED;
    check(!ledger_device_commit(group, r, 2, &owner, ids) &&
          ids[0] == 0 && ids[1] == 31, "endpoints");
    check(ledger_region_count == regions + 1 &&
          ledger_regions[regions].res_mask == 0x80000001UL, "mask31");
    struct ledger_resource reverse[] = {r[1], r[0]};
    snapshot(0);
    check(!ledger_device_commit(group, reverse, 2, &prior, ids) && prior == owner &&
          ids[0] == 31 && ids[1] == 0, "full retry");
    snapshot(1);
    slot = 99;
    check(ledger_device_map_prepare(owner, 32, 8002, 8004, 0, &slot) && slot == 99 &&
          !ledger_resource_set_map(32, 8002, 8004), "map rid32");
    check(!ledger_device_map_prepare(owner, 31, 8002, 8004, 0, &slot), "dynamic upper");
    struct ledger_device_map m = {owner, 31, 8002, 8004};
    ledger_device_map_commit(slot, &m);
    check(ledger_resource_page_mapped(31, 8003) &&
          ledger_device_map_prepare(owner, 31, 8001, 8004, 1, &slot) &&
          !ledger_device_map_prepare(owner, 31, 8002, 8004, 1, &slot), "unmap");
    ledger_device_map_commit(slot, 0);
    check(ledger_device_map_prepare(owner, 31, 8001, 8004, 0, &slot), "dynamic crossing");
    check(!ledger_resource_set_map(31, 8001, 8004) &&
          ledger_resource_set_map(31, 8002, 8004), "static upper");
    reject(group, reverse, 1, DEVRES_E_STATE, "partial");
    reverse[0].raw_bar += 16;
    reject(group, reverse, 2, DEVRES_E_STATE, "changed");
    reverse[0] = r[1];
    other = window(0x333, 0, 9000);
    reject(DEVRES_GROUP_PCI(0x333), &other, 1, DEVRES_E_CAPACITY, "resources");
    while (ledger_owner_new(LEDGER_KIND_DEVICE, 0, "busy", &prior)) {}
    snapshot(0);
    check(!ledger_device_commit(group, reverse, 2, &prior, ids) && prior == owner &&
          ids[0] == 31 && ids[1] == 0 && ledger_resources[31].boot_gen == 1 &&
          ledger_resources[0].boot_gen == 1 && !reverse[0].boot_gen, "retry");
    snapshot(1);
    ledger_resources[30].bus = 0;
    reject(DEVRES_GROUP_PCI(0x333), &other, 1, DEVRES_E_CAPACITY, "owners");
    late_memory();
    return 0;
}
