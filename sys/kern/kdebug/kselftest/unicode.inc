static void test_unicode_file(void)
{
    u32 phys = unicode_file_debug_phys();
    int owned = (phys & (PAGE_SIZE - 1)) == 0;
    /* Reserved role 4 must never expose the table, with or without the file. */
    check(!ledger_surface_find(0, LEDGER_ROLE_UNICODE), "unicode:nonpublic");
    if (phys) {
        for (u32 i = 0; i < UNICODE_FILE_PAGES; i++)
            if (!pgalloc_page_owned(phys / PAGE_SIZE + i, LEDGER_OWNER_KERNEL))
                owned = 0;
        check(owned, "unicode:kernel owns 7 pages");
    }
    check(unicode_file_lookup(0x4E00) == (phys ? 0x306C : 0),
          "unicode:table or kana-only");
}
