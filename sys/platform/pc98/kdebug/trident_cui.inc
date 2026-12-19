/* Keep the P0 image intact for P1. display_text_hide clears both planes. */
void trident_cui_stop(void)
{
    outp(GDC_TEXT_CMD, GDC_CMD_STOP);
    io_wait();
}

void trident_cui_restore(int x, int y, const u16 saved[2][PROBE_CELLS])
{
    /* Route already returned to 98. Restore before display_restore_98 starts text. */
    for (unsigned plane = 0; plane < 2; ++plane) {
        volatile u16 *v = trident_cui_plane(plane);
        for (unsigned i = 0; i < PROBE_CELLS; ++i)
            v[i] = saved[plane][i];
    }
    display_restore_98();
    console_set_cursor(x, y); /* Also enables the text cursor. */
}
