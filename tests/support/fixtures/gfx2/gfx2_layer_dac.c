#include "trident_sync.c"
#include "expected_red.h"

static const u8 key_regs[] = {0x50, 0x51, 0x52, 0x54, 0x55, 0x56};
static struct { u8 index, value; } attempts[16];
static unsigned key_writes, faults;
static bool inject_reset, fail_restore;

static int trace_dac(void *ctx, enum trident_space space, u32 off, u8 val)
{
    if (space == TRI_SPACE_REGS && off == TRI_EXT_DAC_DATA) {
        for (unsigned i = 0; i < sizeof(key_regs); i++) {
            if (f.ext_index != key_regs[i]) continue;
            if (key_writes < sizeof(attempts) / sizeof(attempts[0])) {
                attempts[key_writes].index = f.ext_index;
                attempts[key_writes].value = val;
            }
            key_writes++;
            if (inject_reset && ((!faults && f.ext_index == 0x51) ||
                                 (fail_restore && faults == 1))) {
                faults++;
                return TRI_E_ACCESS;
            }
            break;
        }
    }
    return trident_fake_io.write8(ctx, space, off, val);
}

static int reset_fault(bool fail_again)
{
    struct trident_io io = trident_fake_io;
    io.read8 = video_read8;
    d.io = &io;
    d.cur_vga_base = TRI_CR_COLOR;
    f.regs[TRI_MISC_WRITE] = 1;
    f.resources.ram_fallback = false;
    f.pc98_initialized = true;
    f.cr_color[0x21] = 0x20;
    d.mode.valid = true;
    d.mode.selected = (struct tri_mode){.depth = 8, .hd = 8, .vd = 8};
    if (trident_video_reset(&d) || tri_video_set_key(&d, 0x59)) return 1;
    u8 old[sizeof(key_regs)];
    for (unsigned i = 0; i < sizeof(key_regs); i++) old[i] = f.ext_dac[key_regs[i]];
    d.mode.selected.depth = 16;
    d.mode.display.cpp = 2;
    d.video.fix_frame = 7;
    d.video.clip = (struct tri_rect){1, 2, 3, 4};
    d.video.clip_valid = true;
    key_writes = faults = 0;
    inject_reset = true;
    fail_restore = fail_again;
    io.write8 = trace_dac;
    if (trident_video_reset(&d) != TRI_E_ACCESS || !faults || key_writes < 2 ||
        attempts[0].index != 0x50 || attempts[0].value != 0x3e ||
        attempts[1].index != 0x51 || attempts[1].value != 8 ||
        d.video.color_key != 0x59 || d.video.fix_frame != 7) return 2;
    const bool no_restore = key_writes == 2 && faults == 1;
    if ((no_restore || !fail_again) &&
        (!d.video.clip_valid || d.video.clip.x1 != 1 || d.video.clip.y1 != 2 ||
         d.video.clip.x2 != 3 || d.video.clip.y2 != 4)) return 2;
    if (no_restore) {
        for (unsigned i = 0; i < sizeof(key_regs); i++)
            if (f.ext_dac[key_regs[i]] != (i ? old[i] : 0x3e)) return 2;
        EXPECTED_RED("5e: reset leaves the first key byte changed and attempts no restoration");
    } else if (fail_again) {
        if (faults != 2) return 2;
    } else {
        if (faults != 1 || key_writes != 2 + sizeof(key_regs)) return 2;
        for (unsigned i = 0; i < sizeof(key_regs); i++) {
            unsigned restored = 0;
            for (unsigned j = 2; j < key_writes; j++)
                restored += attempts[j].index == key_regs[i] && attempts[j].value == old[i];
            if (restored != 1 || f.ext_dac[key_regs[i]] != old[i]) return 2;
        }
    }

    inject_reset = false;
    key_writes = 0;
    const u32 key = fail_again ? 0x59 : 0x3456;
    static const u8 pixels[4];
    const struct tri_video_image img = {.width = 2, .height = 1, .format = TRI_VIDEO_RV16,
        .pitch = {4}, .bytes = 4, .data = pixels};
    const struct tri_rect box = {0, 0, 2, 1};
    if (tri_video_put(&d, &img, &box, &box, key) ||
        vram[d.mode.display.off] != (u8)key || vram[d.mode.display.off + 1] != key >> 8)
        return 3;
    if (fail_again && no_restore) {
        if (key_writes || f.ext_dac[0x50] != 0x3e || f.ext_dac[0x51] != old[1]) return 3;
        EXPECTED_RED("5e: same-key put skips DAC reprogramming after failed reset");
    } else {
        if (key_writes != 3 || f.ext_dac[0x50] != (u8)key || f.ext_dac[0x51] != key >> 8 ||
            f.ext_dac[0x52]) return 3;
        if (!fail_again) {
            /* At the old depth a reset preserves the logical key unless
             * the failed reset adopted the new depth prematurely. */
            d.mode.selected.depth = 8;
            if (trident_video_reset(&d) || d.video.color_key != key ||
                f.ext_dac[0x50] != (u8)key || f.ext_dac[0x51]) return 2;
        }
    }
    return no_restore ? 0 : 4;
}

void dac_start(void)
{
    int rc = test();
    if (!rc) rc = reset_fault(false);
    if (!rc || rc == 4) {
        int second = reset_fault(true);
        if (second) rc = second;
    }
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
