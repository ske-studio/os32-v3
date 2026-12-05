#include "packed_window.h"

/* All three hardware endpoints require the entire raw front as recovery input. */
static int present(GfxSyncCtx *scan, const u8 *draw, u8 *dirty,
                   u8 *backup, int *issued)
{
    if (!backup) return OS32_ERR_NOSPC;
    int rc = gfxsync_read_rows(scan, 0, 0, 4, 2, backup, 4);
    if (rc) return rc;
    for (int row = 0; row < 2; row++) {
        ++*issued;
        rc = gfxsync_write_rows(scan, 1, row, 2, 1, draw + 2 * row, 2);
        if (rc) {
            scan->cfg.method = GFXSYNC_M_PLAIN; /* stopped and restarted */
            if (gfxsync_write_rows(scan, 0, 0, 4, 2, backup, 4)) return 1;
            return rc;
        }
        backup[4 * row + 1] = draw[2 * row];
        backup[4 * row + 2] = draw[2 * row + 1];
        *dirty &= ~(1u << row);
    }
    return 0;
}
static int stores;
static int fail_second_row(void *p) { (void)p; return ++stores == 3; }

static int matches(const u8 *raw, u32 bytes, const u8 *pixels, u32 pitch)
{
    for (u32 i = 0; i < bytes; ++i) {
        u8 expected = i < 2 * pitch && i % pitch < 4 ?
                      pixels[i / pitch * 4 + i % pitch] : 0xd6;
        if (raw[i] != expected) return 0;
    }
    return 1;
}

static int trial(u32 pitch)
{
    u8 raw[32], backup[8], draw[] = {11,12,13,14}, dirty=3;
    const u8 initial[]={9,1,2,8,7,3,4,6};
    for (u32 i=0;i<sizeof(raw);i++) raw[i]=0xd6;
    for (u32 i=0;i<8;i++) raw[i/4*pitch+i%4]=initial[i];
    stores=0;
    GfxSyncCtx scan = window(raw, 2*pitch, pitch);
    scan.cfg.method = GFXSYNC_M_SYNC_READ;
    scan.t.sync_read = fail_second_row;
    int issued = 0;
    if (present(&scan,draw,&dirty,0,&issued) != OS32_ERR_NOSPC ||
        issued || stores || dirty != 3 || !matches(raw, sizeof(raw), initial, pitch)) return 2;
    if (present(&scan,draw,&dirty,backup,&issued) != OS32_ERR_IO ||
        issued != 2 || stores != 3 || dirty != 2) return 3;
    const u8 expected[] = {9,11,12,8,7,3,4,6};
    return matches(raw, sizeof(raw), expected, pitch) ? 0 : 4;
}
void _start(void)
{
    /* Independent mock apertures for the three full-backup providers. */
    const u32 pitches[]={4,8,16}; /* Cirrus, Trident, GF */
    int rc=0;
    for (u32 i=0; !rc && i<3; i++) rc=trial(pitches[i]);
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
