#include "shlib_load.c"

extern const u8 file[], file_end[], other[], other_end[], expected[], expected_end[];
static u32 mappings[2][FRAME_COUNT];

u32 paging_current_cr3(void) { return 1; }
u32 paging_kernel_pd_phys(void) { return 1; }
static u32 *slot(u32 pd, u32 va)
{
    u32 n = (MEM_APP_STACK_TOP - va) / PAGE_SIZE;
    FAIL_IF(!n || n > FRAME_COUNT, "mapping range");
    return &mappings[pd][n - 1];
}
int as_va_to_pa_read(u32 pd, u32 va, u32 *pa)
{
    *pa = *slot(pd, va);
    return *pa ? 0 : -1;
}
int paging_addrspace_map_user(struct addrspace *as, u32 va, u32 phys, u32 flags)
{
    u32 *entry = slot(as->pd_phys, va);
    FAIL_IF(!!phys == !!*entry, "duplicate map or unmap");
    if (phys && ++attempt == fail_at) return -1;
    *entry = phys;
    return 0;
}
u32 paging_addrspace_free_user_range(struct addrspace *as, u32 begin, u32 end)
{
    u32 freed = 0;
    for (u32 va = begin; va < end; va += PAGE_SIZE) {
        u32 *entry = slot(as->pd_phys, va);
        if (!*entry) continue;
        freed += pgalloc_free_n_owner(as->owner, *entry / PAGE_SIZE, 1);
        *entry = 0;
    }
    return freed;
}

static void clean(void)
{
    shlib_release_unused();
    FAIL_IF(libraries || used || busy[0] || busy[1] || busy[2], "resources retained");
}

extern const u8 first_ref[], first_ref_end[];

static void compare(const struct shlib *lib, const u8 *reference, u32 size)
{
    FAIL_IF(shlib_bytes(lib) != size, "original size");
    for (u32 i = 0; i < shlib_bytes(lib); i++) {
        const u8 *p = P2V(lib->pages[i / PAGE_SIZE]);
        FAIL_IF(p[i % PAGE_SIZE] != reference[i], "original bytes");
    }
}

int probe(void)
{
    static struct addrspace a = {.owner = 11}, b = {.owner = 12, .pd_phys = 1};
    struct shlib *lib, *first;
    if (SOUND == 2) {
        FAIL_IF(load(other, other_end, 0, &first), "basic load");
        FAIL_IF(load(file, file_end, SOUND, &lib) != EXEC_ERR_INVALID, "nonresident import");
        first->resident = 1;
        FAIL_IF(load(file, file_end, SOUND, &lib), "extra load");
        compare(lib, expected, expected_end - expected);
        first->resident = 0;
        clean();
        return 0;
    }
    FAIL_IF(load(other, other_end, !SOUND, &first) ||
            load(file, file_end, SOUND, &lib), "shlib load");
    compare(first, first_ref, first_ref_end - first_ref);
    compare(lib, expected, expected_end - expected);
    FAIL_IF(shlib_attach(&a, lib) || shlib_attach(&b, lib) || lib->users != 2, "two spaces");
    u32 gap = first->base;
    shlib_release_unused();
    FAIL_IF(libraries != lib || load(other, other_end, !SOUND, &first) ||
            first->base != gap, "gap reuse");
    shlib_addrspace_detach(&a);
    FAIL_IF(lib->users != 1 || *slot(1, lib->base) != lib->pages[0], "detach users");
    shlib_addrspace_detach(&b);
    clean();

    for (fail_at = 1; ; fail_at++) {
        attempt = 0;
        int rc = load(file, file_end, SOUND, &lib);
        if (!rc) {
            rc = shlib_attach(&a, lib);
            shlib_addrspace_detach(&a);
            FAIL_IF(lib->users, "partial users");
        }
        clean();
        if (!rc) break;
        FAIL_IF(attempt != fail_at, "unexpected failure");
    }
    return 0;
}
