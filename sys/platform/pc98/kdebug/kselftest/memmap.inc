static void test_memmap(void)
{
    if (paging_v86_session_open()) return;

    u32 *pt = P2V(paging_registered_pt(MEM_SHM_BASE));
    check(pt && (pt[PTE_INDEX(MEM_SHM_BASE)] &
          (PAGE_RW | PTE_USER | PTE_PCD | PTE_PWT)) == (PAGE_RW | PTE_USER),
          "paging: SHM boot USER RW WB");

    check(paging_range_reject_count == 0,
          "paging: no reversed (start > end) range was rejected");
    if (paging_range_reject_count != 0) {
        kprintf(0xC1, "[memmap] reversed ranges rejected: %d\n",
                (int)paging_range_reject_count);
    }
}
