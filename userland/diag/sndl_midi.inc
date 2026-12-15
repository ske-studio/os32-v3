static int midi_play(u32 h)
{
    static const unsigned char phrase[] = {
        0xb0, 0, 0, 32, 0,       /* bank MSB, LSB */
        0xc0, 16,
        0x90, 69, 100,           /* A4 */
        60, 90, 64, 90, 67, 90,  /* chord under running status */
        0xb0, 64, 127,           /* sustain, leave all notes on */
        0xe0, 0, 80              /* bend */
    };
    return sndl_midi_long(h, phrase, sizeof(phrase));
}

static int midi_test(int argc, char **argv, KernelAPI *api)
{
    const char *mode = argc == 4 ? argv[3] : "close";
    u32 h;
    int rc;

    if ((argc != 3 && argc != 4) || strcmp(argv[1], "midi") || strcmp(argv[2], "0") ||
        (strcmp(mode, "close") && strcmp(mode, "reset") && strcmp(mode, "exit") &&
         strcmp(mode, "stop") && strcmp(mode, "fault"))) {
        api->kprintf(7, "usage: sndl_test midi 0 [close|reset|exit|stop|fault]\n");
        return 1;
    }

    rc = sndl_midi_open(0, &h);
    if (rc == OS32_ERR_NOSYS) {
        api->kprintf(7, "MIDI 0 unavailable (Host MIDI)\n");
        return 1;
    }
    if (rc < 0) goto fail;
    api->kprintf(7, "MIDI 0 OPEN\n");

    for (;;) {
        rc = midi_play(h);
        if (rc < 0) goto fail;
        if (!strcmp(mode, "stop")) {
            api->sys_yield();
            api->kprintf(7, "MIDI 0 WAIT\n");
            for (;;) api->sys_yield();
        }

        /* Keep the notes sounding for Pulse inspection (100 Hz). */
        u32 start = api->get_tick();
        while ((u32)(api->get_tick() - start) < 300) api->sys_yield();
        if (strcmp(mode, "reset")) break;
        rc = sndl_midi_reset(h);
        if (rc < 0) goto fail;
        mode = "close";
    }

    if (!strcmp(mode, "fault")) {
        api->kprintf(7, "MIDI 0 raising #DE\n");
        __asm__ __volatile__(
            "movl $1, %%eax\n\t"
            "xorl %%edx, %%edx\n\t"
            "xorl %%ecx, %%ecx\n\t"
            "divl %%ecx"
            : : : "eax", "ecx", "edx", "cc", "memory");
        return 1;
    }
    if (strcmp(mode, "exit")) {
        rc = sndl_midi_close(h);
        if (rc < 0) goto fail;
    }
    api->kprintf(7, "MIDI 0 PASS\n");
    return 0;

fail:
    api->kprintf(7, "MIDI 0 FAIL %d\n", rc);
    return 1;
}
