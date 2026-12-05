/* Keep the same real exec, appslot and emulated paging environment as the loader probe. */
#define probe shell_loader_probe
#include "../input_policy/loader.c"
#undef probe

static unsigned unmaps, releases, foreign_unmaps, foreign_releases;
static int bad_order;
int lease_revoke_all(struct addrspace *as)
{
    if (as != &child_as) __builtin_trap();
    if (unmaps != releases) bad_order = 1;
    unmaps++;
    foreign_unmaps += active_pd != paging_kernel_pd_phys();
    return 0;
}
void kfree(void *p)
{
    if (p != &child_as) __builtin_trap();
    if (unmaps != releases + 1) bad_order = 1;
    releases++;
    foreign_releases += active_pd != paging_kernel_pd_phys();
}

static int start_child(void)
{
    int id = appslot_start_reserve(1);
    if (id < APP_ID_MIN) return -1;
    appslot_start_commit(id, 1, 0);
    AppSlot *slot = appslot_get(id);
    slot->cpl3 = 1;
    slot->as = &child_as;
    child_as.owner = 2;
    child_as.pd_phys = 2;
    exec_restore_context(id);
    return id;
}

int probe(void)
{
    kapi = &probe_api;
    ring3_tramp_page = (u32)trampoline;
    appslot_init();
    int id = start_child();
    if (id < 0 || active_pd != 2) return 1;
    exec_finish(id, 0, EXEC_KIND_EXITED);
    if (active_pd != 1 || unmaps != 1 || releases != 1 || foreign_unmaps || foreign_releases || bad_order)
        return 2;
    id = start_child();
    if (id < 0) return 1;
    appslot_park_stop_commit();
    paging_load_cr3(3); /* The running caller has a different address space. */
    if (exec_kill(id)) return 1;
    exec_drain_parked();
    AppSlot *slot = appslot_get(id);
    if (active_pd != 3 || !slot || slot->state != APP_STATE_ABORT_PENDING ||
        slot->as || slot->cpl3 || unmaps != 1 || releases != 1 || bad_order)
        return 3;
    exec_restore_context(APP_ID_SHELL);
    if (active_pd != 1 || appslot_get(id) || unmaps != 2 || releases != 2 ||
        foreign_unmaps || foreign_releases || bad_order) return 3;
    exec_restore_context(APP_ID_SHELL);
    return active_pd == 1 && !appslot_get(id) && unmaps == 2 && releases == 2 &&
           !bad_order ? 0 : 3;
}
