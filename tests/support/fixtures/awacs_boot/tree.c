/* PPC_SOUND_DESIGN §2. Root / PCI / mac-io@7 / davbus@14000 / sound.
 * mac-io values are the PowerMac3,3 record; node 6 is davbus's elder sibling. */
#include "kboot_info.h"
#include "memmap.h"
#include "platform_ppc_memmap.h"
#include <string.h>
#include <stdio.h>

static int variant;
int ofw_parent(int node) { return node == 6 ? 3 : node - 1; }
int ofw_child(int node) { return node == 3 ? 6 : node < 5 ? node + 1 : 0; }
int ofw_peer(int node) { return node == 6 ? 4 : 0; }

static int property(int node, const char *key, void *dst)
{
    const char *names[] = {"", "", "pci", "mac-io", "davbus", "sound", "escc"};
    u32 words[8];
    int n = 0;
    if (!strcmp(key, "name")) return strcpy(dst, names[node]), strlen(dst) + 1;
    if (!strcmp(key, "compatible") && node == 5) {
        const char *list = variant == 1 ? "screamxx\0awacs" : "screamer\0awacs";
        memcpy(dst, list, 15);
        return 15;
    }
#define CELLS(...) do { u32 a[] = {__VA_ARGS__}; n = sizeof(a)/4; memcpy(words, a, sizeof(a)); } while (0)
    if (!strcmp(key, "#address-cells")) CELLS(node == 2 ? 3 : 1);
    if (!strcmp(key, "#size-cells")) CELLS(node == 2 ? 2 : 1);
    if (!strcmp(key, "assigned-addresses") && node == 3)
        CELLS(0x82013810, 0, 0x80000000, 0, 0x80000);
    if (!strcmp(key, "ranges") && node == 2)
        CELLS(0x02000000, 0, 0x80000000, 0x80000000, 0, 0x10000000);
    if (!strcmp(key, "ranges") && node == 3)
        CELLS(0, 0x82013810, 0, 0x80000000, 0x80000);
    if (!strcmp(key, "reg") && node == 4) {
        CELLS(0x14000, 0x1000, 0x8800, 0x100, 0x8900, 0x100);
        if (variant == 2) n = 4;
    }
    if (!strcmp(key, "device-id") && node == 5) CELLS(variant == 3 ? 6 : 5);
    for (int i = 0; i < n; ++i) words[i] = __builtin_bswap32(words[i]);
    memcpy(dst, words, n * 4);
    return n ? n * 4 : -1;
}

int ofw_call(const char *name, unsigned ni, unsigned no, cell *a)
{
    char buf[512];
    a[2] = property(a[0], ppc_cell_ptr(a[1]), buf);
    return strcmp(name, "getproplen");
}

int ofw_getprop(int node, const char *key, void *dst, unsigned cap)
{
    char buf[512];
    int n = property(node, key, buf);
    if (n > 0 && (unsigned)n <= cap) memcpy(dst, buf, n);
    return n;
}

int main(void)
{
    if (strcmp(PM_SND_MODULE_PATH, "/boot/awacs.mod") ||
        PM_SND_REG_VA != 0xfe3c9000 || PM_SND_ODMA_VA != 0xfe3ca000 ||
        PM_SND_POOL_BASE != 0x7e0000 || PM_SND_PAGES * MEM_PAGE_SIZE != 0x5000)
        return puts("sound mapping"), 1;
    for (variant = 0; variant < 4; ++variant) {
        struct pm_snd_boot s;
        pm_snd_capture(1, &s);
        if (variant ? s.found || s.reg_pa || s.odma_pa :
            !s.found || s.reg_pa != 0x80014000 || s.odma_pa != 0x80008800)
            return printf("sound capture case %d\n", variant), 1;
    }
    return 0;
}
