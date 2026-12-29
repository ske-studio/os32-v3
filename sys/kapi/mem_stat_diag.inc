    snap.kselftest_pass = kselftest_pass;
    snap.kselftest_fail = kselftest_fail;
    snap.kdebug_state = kdebug.state;
    if (kdebug.state == KDEBUG_RUNNING) {
        snap.audit_runs = audit_runs;
        snap.audit_fail = audit_fail;
        if (!app_id) snap.flags |= MEMSTAT_AUDIT_VALID;
    }
    snap.kdebug_pair_crc = kdebug.pair_crc;
    snap.kdebug_pages = kdebug.pages;
    /* A rejected module keeps its retired owner number for diagnostics; an
     * app may already have reused that number. Only RUNNING owns these pages. */
    snap.kdebug_owner_pages = kdebug.state == KDEBUG_RUNNING && kdebug.owner ?
        ledger_owner_pages(kdebug.owner) : 0;
    snap.kdebug_open_count = kdebug.open_count;
