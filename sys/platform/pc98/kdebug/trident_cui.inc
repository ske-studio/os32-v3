/* Keep the P0 image intact for P1. display_text_hide clears both planes. */
void trident_cui_stop(void)
{
    outp(GDC_TEXT_CMD, GDC_CMD_STOP);
    io_wait();
}

void trident_cui_restore(int x, int y)
{
    display_restore_98();
    console_set_cursor(x, y); /* Also enables the text cursor. */
}
