#include "pdisk_media.h"
#include "file_media.h"
#include <string.h>

/* TN1189. Keep the original bytes independently of pdisk's mutable lists. */
static KernelAPI *kernel;
static unsigned char ddr[512], raw[MAX_PARTS][512];
static int entries;
int pdisk_error, pdisk_blank, pdisk_ibm;

static unsigned half(const unsigned char *p)
{
    return p[0] * 256u + p[1];
}

static unsigned word(const unsigned char *p)
{
    return half(p) << 16 | half(p + 2);
}

static void put(unsigned char *p, unsigned v)
{
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

struct partition_map *pdisk_open(KernelAPI *api, int unit, unsigned sectors)
{
    kernel = api;
    return open_partition_map(unit, "hd", sectors, 512);
}

int read_block0(int unit, struct partition_map *m)
{
    if (kernel->ide_read_sector(unit, 0, ddr)) {
        pdisk_error = 1;
        return 0;
    }
    pdisk_blank = !memcmp(ddr, (unsigned char[512]){0}, 512);
    pdisk_ibm = half(ddr + 510) == 0x55aa;
    m->sbSig = half(ddr);
    m->sbBlkSize = half(ddr + 2);
    m->sbBlkCount = word(ddr + 4);
    /* Use the full descriptor list below, not pdisk's eight slots. */
    m->sbDrvrCount = 0;
    return half(ddr + 16) <= (512 - 18) / 8 && m->sbBlkCount == m->media_size;
}

int pdisk_driver(unsigned start, unsigned length)
{
    for (unsigned i = 0; i < half(ddr + 16); ++i) {
        unsigned char *d = ddr + 18 + 8 * i;
        unsigned base = word(d);
        if (base < (uint64_t)start + length && start < (uint64_t)base + half(d + 4))
            return 1;
    }
    return 0;
}

int read_dpme(int unit, uint64_t n, struct entry *e)
{
    if (n > MAX_PARTS) return 0;
    unsigned char *s = raw[n - 1];
    if (kernel->ide_read_sector(unit, n, s)) {
        pdisk_error = 1;
        return 0;
    }
    memset(e, 0, sizeof *e);
    e->dpme_signature = half(s);
    e->dpme_map_entries = word(s + 4);
    e->dpme_pblock_start = word(s + 8);
    e->dpme_pblocks = word(s + 12);
    memcpy(e->dpme_name, s + 16, 32);
    memcpy(e->dpme_type, s + 48, 32);
    e->dpme_lblock_start = word(s + 80);
    e->dpme_lblocks = word(s + 84);
    e->dpme_flags = word(s + 88);
    entries = n;
    return s[48] && e->dpme_map_entries <= MAX_PARTS &&
        (n == 1) == !strcmp(e->dpme_type, kMapType) &&
        (n != 1 || e->dpme_pblock_start == 1);
}

int write_block0(int unit, struct partition_map *m)
{
    return 1; /* No block zero changes. */
}

int write_dpme(int unit, uint64_t n, struct entry *e)
{
    unsigned char buf[512] = {'P', 'M'};
    if (pdisk_error) return 0;
    put(buf + 8, e->dpme_pblock_start);
    put(buf + 12, e->dpme_pblocks);
    memcpy(buf + 16, e->dpme_name, 32);
    memcpy(buf + 48, e->dpme_type, 32);
    put(buf + 84, e->dpme_lblocks);
    put(buf + 88, e->dpme_flags);
    for (int i = 0; i < entries; ++i) {
        if (!memcmp(raw[i] + 8, buf + 8, 72)) {
            memcpy(buf, raw[i], 512);
            break;
        }
    }
    put(buf + 4, e->dpme_map_entries);
    pdisk_error = kernel->ide_write_sector(unit, n, buf);
    return !pdisk_error;
}
