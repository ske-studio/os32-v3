static void test_appmem(void)
{
    struct addrspace as;
    u32 owner = 0, base = 0;
    int created = 0, mapped = 0;
    int ok = ledger_owner_new(LEDGER_KIND_AS, 0, "appmem", &owner);
    if (ok) created = paging_addrspace_create_lease(&as, owner) == 0;
    check(ok && created && _irq_enabled() && !kctx_irq_depth && !kctx_exc_depth,
          "appmem:owner lease AS context");
    if (created) {
        appmem_init(&as, MEM_EXEC_LOAD_ADDR + 1, MEM_EXEC_LOAD_ADDR + PAGE_SIZE,
                    MEM_EXEC_HEAP_BASE, MEM_APP_STACK_TOP - MEM_EXEC_STACK_SIZE - MEM_GUARD_SIZE);
        mapped = appmem_map(&as, &as.appmem, &as.appmem_layout, PAGE_SIZE, 0,
                            0, APPMEM_ANON, 0, &base) == 0;
    }
    check(mapped && base && as.appmem.e[0].base == base, "appmem:map extent");
    {
        MemStat stat;
        int id = appslot_alloc_id();
        AppSlot *slot = appslot_at(id);
        int valid = 0;
        if (mapped && slot) {
            AppSlot saved = *slot;
            slot->state = APP_STATE_PARKED;
            slot->as = &as;
            ring3_wm_enter();
            valid = kapi_mem_stat(id, &stat, sizeof(stat)) == sizeof(stat) &&
                    stat.app_id == id && stat.flags == MEMSTAT_HAS_AS &&
                    stat.extents_total == 1 && stat.extents[APPMEM_ANON - 1] == 1 &&
                    stat.extents_free == APPMEM_EXTENT_MAX - 1 && stat.arenas == 1;
            ring3_wm_leave();
            *slot = saved;
        }
        check(valid, "mem_stat:TRUSTED AS extents");
    }
    ok = mapped && appmem_unmap(&as, &as.appmem, base, PAGE_SIZE) == 0;
    check(ok && !as.appmem.e[0].base, "appmem:unmap extent");
    if (created) paging_addrspace_destroy(&as);
    check(owner && ledger_owner_pages(owner) == 0, "appmem:owner pages 0");
    check(owner && ledger_owner_retire(owner), "appmem:owner retire");
}
