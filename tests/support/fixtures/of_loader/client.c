/* Run the real BE32 loader against a seekable, short-reading OF client. */
#include "ofw.h"
#include "kstring.h"
#include "product_boot.h"
#include "endian_le.h"
#include "bootinfo.h"
#include "lib/crc32_core.inc"

extern int pm_validate_product(ppc_ci);
static struct boot_common captured;
void boot_common_set(const struct boot_common *info, u8 source)
{
    if (source == BOOTINFO_SRC_HDD) captured = *info;
}
char pm_distribution_pair[1];

extern const volatile struct pm_boot_plan pm_loader_plan;
enum scenario { CD, HDD, OVERLAP, HUGE, EOF_ROOT, CLAIM_FAIL, BAD_MAPPING, NETWORK, SHORT_ENTRY, WRONG_CLAIM, DUPLICATE_VA, HEADER_ENTRY, EXT, BAD_EXT, IO_EXT, NO_WHOLE };
static enum scenario test;
static int hdd(void) { return test == HDD || test >= EXT; }
static int long_path(void) { return test >= EXT && test != NO_WHOLE; }
static u8 disk[300 * 1024], staging[269 * 1024];
static unsigned staged;
static void make_disk(void)
{
    kmemset(disk, 0, sizeof(disk));
    le16_wr(disk+1024+56, 0xef53);
    le32_wr(disk+1024+40, 32);
    le32_wr(disk+2048+8, 3);
    for (unsigned i = 0; i < 3; ++i) {
        u8 *inode = disk + 3072 + (i+1)*128;
        le16_wr(inode, i == 2 ? 0x8000 : 0x4000);
        le32_wr(inode+4, i == 2 ? sizeof(staging)-7 : 1024);
        if (i == 2) {
            for (unsigned j = 0; j < 12; ++j) le32_wr(inode+40+j*4, 10+j);
            le32_wr(inode+88, 6);
            le32_wr(inode+92, 7);
            for (unsigned j = 0; j < 256; ++j) le32_wr(disk+6144+j*4, 22+j);
            le32_wr(disk+7168, 8);
            le32_wr(disk+8192, 278);
            break;
        }
        le32_wr(inode+40, 4+i);
        u8 *d = disk + (4+i)*1024;
        le32_wr(d, i && test == HDD ? 0 : 3+i);
        le16_wr(d+4, 1024);
        d[6] = i ? 12 : 4;
        kstrcpy((char *)d+8, i ? "vmkernel.elf" : "boot");
    }
}
static unsigned char file[8192] __attribute__((aligned(4)));
static unsigned length, pos, claims, handles, entered, opens, wrong;
unsigned char low[4096] __attribute__((section(".low")));
unsigned char root[4096] __attribute__((section(".root")));
static const char *bootpath;
static unsigned invalid_load;

static int ci(void *unused) { (void)unused; return 0; }
void ofw_init(ppc_ci c) { wrong |= c != ci; }
int ofw_finddevice(const char *path)
{
    if (!kstrcmp(path, "/chosen")) return 1;
    if (!kstrcmp(path, "/aliases")) return 7;
    return !kstrcmp(path, "cd") || !kstrcmp(path, "hd") || !kstrcmp(path, "enet") ? 2 : -1;
}
int ofw_getprop(int ph, const char *key, void *buf, unsigned size)
{
    const char *value;
    if (ph == 1 && !kstrcmp(key, "mmu")) { *(int *)buf = 3; return 4; }
    if (ph == 1 && !kstrcmp(key, "stdout")) { *(int *)buf = 5; return 4; }
    if (ph == 1 && !kstrcmp(key, "bootpath")) value = bootpath;
    else if (ph == 2 && !kstrcmp(key, "device_type")) value = test == NETWORK ? "network" : "block";
    else if (ph == 7 && !kstrcmp(key, "hd")) {
        static char longest[256];
        kmemset(longest, '/', 255);
        value = long_path() ? longest : "/disk@0";
    }
    else return -1;
    unsigned bytes = kstrlen(value); /* OF properties may omit the NUL. */
    if (bytes > size) return -1;
    kmemcpy(buf, value, bytes);
    return bytes;
}
int ofw_open(const char *path)
{
    ++opens;
    if (hdd() && opens == 1) {
        if (kstrcmp(path + (long_path() ? 255 : 7), ":0")) wrong = 1;
        if (test == NO_WHOLE) return -1;    /* the firmware cannot open the whole disk */
        ++handles;
        return 6;
    }
    if (kstrcmp(path, test == NETWORK ? "enet:server,PPCKERN.ELF" : hdd() ? "hd:2,\\PRODUCT.ELF" : "cd:3,\\BOOT\\PPCKERN.ELF")) return -1;
    ++handles;
    return 4;
}
int ofw_write(int h, const void *p, unsigned n) {
    wrong |= h != 5;
    if (n == sizeof("invalid LOAD")-1 && !memcmp(p, "invalid LOAD", n)) invalid_load = 1;
    return n;
}
int ofw_call_method(const char *name, int mmu, unsigned ni, unsigned no, cell *a)
{
    wrong |= kstrcmp(name, "translate") || mmu != 3 || ni != 1 || no != 3;
    a[2] = 1;
    if (test == BAD_MAPPING && a[0] == (unsigned)root) ++a[0];
    return 0;
}
int ofw_call(const char *name, unsigned ni, unsigned no, cell *a)
{
    (void)ni; (void)no;
    if (!kstrcmp(name, "seek")) { if (a[0] == 6) wrong |= a[1] != 1; pos = a[2]; a[3] = 0; }
    else if (!kstrcmp(name, "read")) {
        if (a[0] == 6) {
            if (pos > sizeof(disk) || a[2] > sizeof(disk)-pos ||
                (test == IO_EXT && pos >= 10240)) return -1;
            kmemcpy((void *)a[1], disk + pos, a[2]);
            a[3] = a[2];
            return 0;
        }
        unsigned n = pos < length ? length-pos : 0;
        if (n > a[2]) n = a[2];
        if (n > 97) n = 97;
        if (n) kmemcpy((void *)a[1], file+pos, n);
        pos += n;
        a[3] = n;
    } else if (!kstrcmp(name, "call-method")) {
        wrong |= test != NETWORK || kstrcmp((const char *)a[0], "load") || a[1] != 4 || a[2] != (cell)staging;
        kmemcpy(staging, file, length);
        a[3] = 0;
        a[4] = length;
    } else if (!kstrcmp(name, "claim")) {
        if (a[0] == 32u << 20) {
            /* The ext2 kernel takes whole pages; the network asks for its limit. */
            wrong |= staged || a[1] % 4096 || (test != NETWORK && a[1] - sizeof(staging) >= 4096);
            staged = 1;
            a[3] = (cell)staging;
            return 0;
        }
        wrong |= test == HEADER_ENTRY || test == SHORT_ENTRY || test == DUPLICATE_VA;
        if (test == CLAIM_FAIL && claims) { a[3] = -1; return 0; }
        wrong |= a[0] != (claims ? (unsigned)root : (unsigned)low) || a[1] > 4096;
        if (wrong) return -1;
        ++claims;
        a[3] = a[0] + (test == WRONG_CLAIM && claims == 2 ? 4096 : 0);
    } else if (!kstrcmp(name, "close")) --handles;
    else if (!kstrcmp(name, "release")) {
        if (test == NETWORK && a[0] == (cell)staging + 4096) return 0;
        if (test == NETWORK && a[0] == (cell)staging) { staged = 0; return 0; }
        if (a[0] == (cell)staging) {
            wrong |= !staged || a[1] % 4096 || a[1] - sizeof(staging) >= 4096;
            staged = 0;
            return 0;
        }
        wrong |= handles || !claims || a[0] != (claims == 2 ? (unsigned)root + (test == WRONG_CLAIM ? 4096 : 0) : (unsigned)low);
        --claims;
    } else return -1;
    return 0;
}

static void entry(struct pm_product_boot *h, unsigned bytes, ppc_ci c)
{
    ++entered;
    wrong |= handles || c != ci || claims != (hdd() ? 1u : 2u);
    if (test == EXT) {
        unsigned size = sizeof(staging)-7;
        kmemcpy(&pm_product_handoff, h, sizeof(pm_product_handoff));
        wrong |= bytes != PM_HANDOFF_BYTES_V2 || h->path_bytes != 255 ||
            !pm_validate_product(ci) || pm_boot_plan()->root_partition != 3 ||
            !captured.image_valid || captured.image_size != size ||
            captured.image_crc != crc32_core_final(crc32_core_update(CRC32_INIT, disk+10240, size));
    } else if (hdd()) {
        struct pm_product_boot expected = {
            .magic = PM_BOOT_MAGIC, .version = 1, .size = 296, .kind = 1,
            .plan = {2, 3, 8388608, 600, 3}, .path_bytes = 7, .path = "/disk@0"
        };
        wrong |= memcmp(h, &expected, sizeof(expected)) != 0;
        kmemcpy((void *)&pm_expected_plan, &h->plan, sizeof(h->plan));
        kmemcpy(&pm_product_handoff, h, sizeof(*h));
        wrong |= !pm_validate_product(ci) || captured.image_valid;
        kmemset((void *)&pm_expected_plan, 0, sizeof(h->plan));
        wrong |= (void *)h != low+PM_HANDOFF_OFFSET || bytes != sizeof(*h) ||
            !h || h->magic != PM_BOOT_MAGIC || h->plan.root_partition != 3 ||
            h->path_bytes != 7 || kstrcmp(h->path, "/disk@0");
    } else wrong |= h || bytes || root[63] != 0x71;
    for (unsigned i = 1024; i < 4096; ++i) wrong |= low[i] != 0;
}

static int run(enum scenario which)
{
    test = which;
    invalid_load = wrong = claims = handles = opens = entered = 0;
    kmemset(&captured, 0, sizeof(captured));
    unsigned char ident[] = {127,'E','L','F',1,2,1};
    kmemset(file, 0, sizeof(file));
    kmemcpy(file, ident, sizeof(ident));
    unsigned *eh = (unsigned *)file;
    eh[4] = 0x00020014; eh[5] = 1; eh[6] = (unsigned)low; eh[7] = 52;
    eh[10] = 52u << 16 | 32; eh[11] = (hdd() ? 2u : 3u) << 16;
    unsigned ph[][8] = {
        {1, 1024, (unsigned)low, (unsigned)low, 1024, 4096, 7, 4},
        {1, 2048, (unsigned)root, (unsigned)root, 64, 64, 4, 4},
        {4, 0, 0, 0, 0, 0, 4, 4}
    };
    if (hdd()) ph[1][0] = 4;
    if (test == OVERLAP) ph[1][1] = 1024;
    if (test == HEADER_ENTRY) ph[0][1] = 0;
    if (test == SHORT_ENTRY) ph[0][4] = 3;
    if (test == DUPLICATE_VA) {
        ph[1][2] = ph[1][3] = (unsigned)low;
        ph[1][6] = 7;
    }
    if (test == HUGE) ph[0][5] = ~0u;
    kmemcpy(file+52, ph, sizeof(ph));
    *(unsigned *)(file+1024) = 0x48000002 | (unsigned)entry; /* ba entry */
    kmemset(file+2048, 0x71, 64);
    length = 2112 - (test == EOF_ROOT);
    kmemset(low, 0xa5, 4096);
    kmemset(root, 0xa5, 4096);
    struct pm_boot_plan plan = {0};
    if (hdd()) plan = (struct pm_boot_plan){2,3,8388608,600,3};
    kmemcpy((void *)&pm_loader_plan, &plan, sizeof(plan));
    bootpath = hdd() ? "hd:2,\\LOADER.ELF" :
        test == NETWORK ? "enet:server,LOADER.ELF" : "cd:3,\\BOOT\\LOADER.ELF";
    if (hdd()) {
        make_disk();
        kmemcpy(disk+10240, file, length);
        if (test == BAD_EXT) disk[10240] = 0;
    }
    powermac_boot(ci);
    unsigned success = test == CD || test == HDD || test == NO_WHOLE || test == EXT || test == NETWORK;
    return ((test == HEADER_ENTRY || test == DUPLICATE_VA || test == SHORT_ENTRY) && !invalid_load) || wrong || handles || staged || opens != 1 + (test == HDD || test == NO_WHOLE) || entered != success ||
        (!success && claims);
}

void _start(void)
{
    unsigned result = 0;
    for (unsigned i = CD; i <= NO_WHOLE; ++i)
        if (run(i)) { result = i+1; break; }
    __asm__ volatile("mr 3,%0; li 0,1; sc" :: "r"(result) : "r0","r3","memory");
    __builtin_unreachable();
}
