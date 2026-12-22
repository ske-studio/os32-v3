/* Convert one newly fetched CUI key; readers retain wait/filter/owner policy. */
static int ime_cui_process(int keydata)
{
    /* Shift+Space is recognized both ON and OFF. */
    if (((keydata >> 8) & SCANCODE_KEY) == KEY_SPACE &&
        (input_shift_state() & SHIFT_SHIFT)) {
        ime_toggle();
        return ime_commit_take();
    }
    if (g_ime.mode == IME_MODE_OFF) return keydata;
    int scan = (keydata >> 8) & SCANCODE_KEY;
    g_ime.key_shift = (scan == KEY_LEFT || scan == KEY_RIGHT) &&
                      (SHIFT_SHIFT & input_shift_state());
    return ime_delivery_process(keydata);
}
