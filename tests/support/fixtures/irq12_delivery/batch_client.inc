/* Reference client for the original public batch API. */
enum { FM_FRAMES = 256 };

struct boot_fm {
    u8 pcm[FM_FRAMES * 4], index[2];
    u32 filled, sent;
};

static int fm_io(struct boot_fm *fm, u32 chip, const V86_Exit *ex, u32 *value)
{
    unsigned bank = (ex->port >> 2) & 1;
    unsigned reg = bank * 256 + fm->index[bank];
    if (ex->port & 1) {
        *value = 255;
        return 0;
    }
    if (!ex->write) {
        int edge = sndl_sync_read(chip, reg, !(ex->port & 2), value);
        if (ex->port & 2) {
            if (reg == 14) *value = 255; /* Joystick A disconnected. */
            else if (reg >= 16 && reg != 0xff && reg != 0x108)
                *value = fm->index[bank];
        }
        return edge;
    }
    if (!(ex->port & 2)) {
        fm->index[bank] = ex->value;
        if (!bank && ex->value >= 0x2d && ex->value <= 0x2f)
            return sndl_sync_write(chip, ex->value, 0);
        return 0;
    }
    if (reg >= 0x2d && reg <= 0x2f) return 0;
    return sndl_sync_write(chip, reg, ex->value);
}

static int fm_supply(struct boot_fm *fm, u32 chip)
{
    /* Take one demand snapshot per turn, after publishing any retained suffix. */
    int room = -1;
    for (;;) {
        if (fm->filled == FM_FRAMES) {
            int n = sndl_clock_submit(chip, fm->pcm + 4 * fm->sent,
                                      FM_FRAMES - fm->sent);
            if (n <= 0) return n;
            fm->sent += n;
            if (fm->sent < FM_FRAMES) return 0;
            fm->sent = fm->filled = 0;
            if (room >= 0) room -= n;
        }
        if (room < 0) {
            room = sndl_clock_room(chip);
            if (room < 0) return room;
        }
        if (room <= (int)fm->filled) return 0;
        u32 limit = room < FM_FRAMES ? (u32)room : FM_FRAMES;
        u32 samples, frames;
        int edge = sndl_clock_render(chip, fm->pcm + 4 * fm->filled,
                                     limit - fm->filled, &samples, &frames);
        if (edge < 0) return edge;
        if (!samples || frames > limit - fm->filled) return OS32_ERR_IO;
        fm->filled += frames;
        if (edge) return edge;
    }
}

/* After normal termination, silence fills the unused end of the last
 * device buffer. Only its unaccepted suffix is retried. */
static int fm_drain(struct boot_fm *fm, u32 chip)
{
    if (!fm->filled) return 0;
    memset(fm->pcm + 4 * fm->filled, 0, 4 * (FM_FRAMES - fm->filled));
    while (fm->sent < FM_FRAMES) {
        int n = sndl_clock_submit(chip, fm->pcm + 4 * fm->sent, FM_FRAMES - fm->sent);
        if (n < 0) return n;
        fm->sent += n;
        if (!n) api->sys_yield();
    }
    return 0;
}

static int run_guest(const char *path, const char *second, int *guest_reason)
{
    V86_Begin b = {.size = sizeof b, .flags = V86S_FM_SOFT};
    if (strlen(path) >= sizeof b.path || (second && strlen(second) >= sizeof b.second))
        return boot_result("v86_boot2", api->v86_boot2(path, second));
    strcpy(b.path, path);
    if (second) strcpy(b.second, second);
    u32 sid, chip;
    int rc = api->v86s_begin(&b, &sid);
    if (rc == OS32_ERR_NOSYS) return boot_result("v86_boot2", api->v86_boot2(path, second));
    if (rc) return boot_result("v86s_begin", rc);
    SNDL_ChipReq req = {.size = sizeof req, .chip = SND2_CHIP_OPNA,
        .flags = SNDL_REQ_PREFER_SOFT, .pol = {SNDL_POL_SOFT, SNDL_POL_FAIL}};
    SNDL_ChipGot got;
    rc = boot_result("sndl_init", sndl_init(api));
    if (!rc) rc = boot_result("sndl_chip_open", sndl_chip_open(&req, &chip, &got));
    int opened = !rc;
    if (opened && got.backend != SNDL_SOFT) rc = boot_result("soft backend", OS32_ERR_NOSYS);
    u32 rate;
    if (!rc) rc = boot_result("sndl_clock_begin", sndl_clock_begin(chip, &rate));
    int clocked = !rc;
    struct boot_fm fm = {0};
    V86_BatchIn input = {.run = {.size = sizeof(V86_RunIn)}};
    V86_RunIn *in = &input.run;
    V86_Exit ex = {0};
    while (!rc) {
        V86_Batch batch;
        rc = boot_result("FM snapshot", sndl_clock_snapshot(chip, &input.chip));
        if (rc) break;
        rc = boot_result("v86s_run", api->v86s_run_batch(sid, &input, &batch));
        if (rc) break;
        ex = batch.exit;
        for (unsigned i = 0; i < batch.count; ++i) {
            unsigned port = batch.writes[i].port;
            V86_Exit write = {.port = 0x188u + (port & 7), .write = !(port & V86S_PORT_READ),
                              .value = batch.writes[i].value};
            u32 ignored;
            int result = fm_io(&fm, chip, &write, &ignored);
            if (result < 0) { rc = boot_result("FM write", result); break; }
            /* The monitor has already delivered any bus-induced edge. */
        }
        if (rc) break;
        in->reply_valid = ex.reason == V86S_IO;
        if (ex.reason == V86S_END || ex.reason == V86S_FAULT) {
            *guest_reason = ex.code;
            break;
        }
        int result = 0;
        if (in->reply_valid) result = fm_io(&fm, chip, &ex, &in->value);
        else if (ex.reason == V86S_SLICE) result = fm_supply(&fm, chip);
        if (result < 0) { rc = boot_result("FM sound", result); break; }
        in->irq_edge = result;
        input.refill = 0;
        if (!result && ex.reason == V86S_SLICE) {
            /* The sink kept playing while the chip rendered the demand snapshot. */
            int room = sndl_clock_room(chip);
            if (room < 0) { rc = boot_result("FM room", room); break; }
            input.refill = room >= FM_FRAMES;
        }
    }
    int end_rc = api->v86s_end(sid);
    if (!rc) rc = boot_result("v86s_end", end_rc);
    if (clocked) {
        int normal = !rc && ex.reason == V86S_END && ex.code != 5; /* CTRL+STOP */
        if (normal) rc = boot_result("sndl_clock_submit", fm_drain(&fm, chip));
        u32 how = normal && !rc ? SND2_CLOSE_DRAIN : SND2_CLOSE_ABORT;
        int closed = sndl_frame_close(chip, how);
        if (!rc) rc = boot_result("sndl_frame_close", closed);
    } else if (opened) sndl_chip_close(chip);
    return rc ? rc : boot_result("v86s_run exit", (int)ex.code);
}
