/* The installer patches the zero plan only for HDD deployment. */
#include "apm.h"
#include "of_loader_elf.c"
#include "of_loader_ext2.c"

const volatile struct pm_boot_plan pm_loader_plan __attribute__((section(".data.plan"))) = {0};

static int string_property(int node, const char *name, char *buf, unsigned size)
{
    int n = ofw_getprop(node, name, buf, size);
    if (n <= 0 || (unsigned)n >= size) return 0;
    if (!buf[n-1]) --n;
    buf[n] = 0;
    return n && kstrlen(buf) == (unsigned)n;
}

/* NetBSD ofwboot/ofdev.c:435ff resolves aliases before testing device_type. */
static const char *select_file(char *path, unsigned size, struct pm_product_boot *h)
{
    char type[16];
    char *sep = strchr(path, ':');
    if (sep) *sep = 0;
    int device = ofw_finddevice(path);
    if (sep) *sep = ':';
    if (!device || device == -1 || !string_property(device, "device_type", type, sizeof(type)))
        return "unknown boot device";
    if (!kstrcmp(type, "network")) {
        /* <device>:<server>,<file>[,<client>...]: ask the same server for the kernel. */
        static const char target[] = "PPCKERN.ELF";
        char *first = sep ? strchr(sep, ',') : 0;
        if (!first || first[1] == 0) return "invalid network bootpath";
        char *rest = strchr(first + 1, ',');
        char tail[128];
        if (rest && kstrlen(rest) >= sizeof(tail)) return "invalid network bootpath";
        kstrcpy(tail, rest ? rest : "");
        if ((unsigned)(first + 1 - path) + sizeof(target) + kstrlen(tail) > size)
            return "filename too long";
        kstrcpy(first + 1, target);
        kstrcpy(first + 1 + sizeof(target) - 1, tail);
        return 0;
    }
    if (kstrcmp(type, "block") || !sep) return "invalid block bootpath";
    char *name = sep + 1;
    const char *target = "PPCKERN.ELF";
    struct pm_boot_plan *p = &h->plan;
    if (p->boot_partition || p->root_partition || p->root_start || p->root_sectors || p->root_type) {
        unsigned partition = 0;
        while (*name >= '0' && *name <= '9' && partition <= PM_APM_MAX_ENTRIES)
            partition = partition * 10 + *name++ - '0';
        if (*name != ',' || !partition || partition > PM_APM_MAX_ENTRIES ||
            partition != p->boot_partition || !p->root_partition ||
            p->root_partition > PM_APM_MAX_ENTRIES || p->root_partition == partition ||
            !p->root_sectors || p->root_start > ~0u - p->root_sectors || p->root_type != 3)
            return "invalid HDD plan";
        /* Apple's disk package has no "reg", so package-to-path drops "@N".
         * Keep the unit from the text the user or the alias named. */
        *sep = 0;
        if (*path == '/') kstrcpy(h->path, path);
        else if (!string_property(ofw_finddevice("/aliases"), path, h->path, sizeof(h->path)))
            h->path[0] = 0;
        *sep = ':';
        if (h->path[0] != '/') return "invalid disk path";
        h->path_bytes = kstrlen(h->path);
        h->kind = 1;
        ++name;
        target = "\\PRODUCT.ELF";
    } else {
        for (char *s = name; *s; ++s)
            if (*s == ',' || *s == '\\' || *s == '/') name = s + 1;
    }
    if (kstrlen(target) >= size - (unsigned)(name-path)) return "filename too long";
    kstrcpy(name, target);
    return 0;
}

/* MacRISC /memory available uses pairs of 32-bit address and size cells. */
static void report_range(int output, const char *tag, unsigned start, unsigned end)
{
    char line[] = "00000000 00000000\r\n";
    const char *hex = "0123456789abcdef";
    for (int i = 7; i >= 0; --i) {
        line[i] = hex[start & 15];
        line[9+i] = hex[end & 15];
        start >>= 4;
        end >>= 4;
    }
    ofw_write(output, tag, kstrlen(tag));
    ofw_write(output, line, sizeof(line)-1);
}

static void report_cd_map(int output, const struct loader_image *im)
{
    cell regions[PM_MEMORY_REGIONS * 2 + 1];
    int memory = ofw_finddevice(PM_MEMORY);
    int bytes = ofw_getprop(memory, "available", regions, sizeof(regions));
    for (unsigned i = 0; i < im->claimed; ++i)
        report_range(output, "LOADER claim ", im->load[i].va, im->claim_end[i]);
    if (bytes <= 0 || bytes >= (int)sizeof(regions) || bytes % (2*sizeof(cell))) return;
    for (unsigned i = 0; i < (unsigned)bytes / sizeof(cell); i += 2)
        report_range(output, "LOADER available ", regions[i], regions[i] + regions[i+1]);
}

/* A network package has no seek; its "load" method fetches the whole file. */
static int network_load(int ih, struct loader_source *src)
{
    enum { LIMIT = 8 << 20 };
    cell got;
    if (!claim_at(WORK_AT, LIMIT, &got)) return 0;
    cell load[5] = {ppc_ptr_cell("load"), (cell)ih, got};
    if (ofw_call("call-method", 3, 2, load) || load[3] || !load[4] || load[4] > LIMIT) {
        ofw_call("release", 2, 0, (cell[2]){got, LIMIT});
        return 0;
    }
    src->mem = (u8 *)got;
    src->size = load[4];
    u32 used = work_bytes(load[4]);
    if (used < LIMIT) ofw_call("release", 2, 0, (cell[2]){got + used, LIMIT - used});
    return 1;
}

static void publish(const struct loader_image *im)
{
    /* MPC7450UM 3.4.4. Both LOAD bases are cache-line aligned. */
    for (unsigned i = 0; i < im->count; ++i) {
        const struct loader_segment *p = &im->load[i];
        for (unsigned off = 0; off < p->memsz; off += 32)
            __asm__ volatile("dcbst 0,%0" :: "r"(p->va + off) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
    const struct loader_segment *p = im->load;
    for (unsigned off = 0; off < p->memsz; off += 32)
        __asm__ volatile("icbi 0,%0" :: "r"(p->va + off) : "memory");
    __asm__ volatile("sync; isync" ::: "memory");
}

void powermac_boot(ppc_ci ci)
{
    struct pm_product_boot h = { .magic = PM_BOOT_MAGIC, .version = 1,
        .size = sizeof(h), .plan = pm_loader_plan };
    struct pm_product_boot_v2 v2 = {0};
    struct loader_source src = {0};
    struct loader_image im = {0};
    char path[sizeof(h.path)] = {0};
    ofw_init(ci);
    refused.end = 0;
    int chosen = ofw_finddevice("/chosen"), output, mmu;
    int console = ofw_getprop(chosen, "stdout", &output, sizeof(output)) == sizeof(output);
    const char *error = "invalid bootpath";
    if (!string_property(chosen, "bootpath", path, sizeof(path))) { path[0] = 0; goto fail; }
    error = select_file(path, sizeof(path), &h);
    if (error) goto fail;
    if (console) {
        const char *prefix = h.kind ? "OS32 HDD loader: " : "OS32 CD loader: ";
        ofw_write(output, prefix, kstrlen(prefix));
        ofw_write(output, path, kstrlen(path));
        ofw_write(output, "\r\n", 2);
    }
    error = "missing MMU";
    if (ofw_getprop(chosen, "mmu", &mmu, sizeof(mmu)) != sizeof(mmu)) goto fail;
    int disk = -1, marked = 0;
    error = "cannot open";
    if (h.kind) {
        char raw[sizeof(h.path) + 2];
        kstrcpy(raw, h.path);
        kstrcpy(raw + h.path_bytes, ":0");
        disk = ofw_open(raw);
        int rc = 1;
        if (disk != -1) {
            rc = ext2_load(disk, &h.plan, "vmkernel.elf", &marked, &src, &v2.image_crc);
        } else if (console) {
            /* Firmware without a whole-disk open still boots the installed kernel. */
            static const char line[] = "OS32 HDD loader: no whole-disk open, using HFS\r\n";
            ofw_write(output, line, sizeof(line) - 1);
        }
        if (marked) { error = "the last start did not finish"; goto release; }
        if (rc < 0) { error = "cannot read ext2 kernel"; goto release; }
        if (!rc) {
            h.version = h.kind = 2;
            h.size = sizeof(v2);
            v2.image_size = src.size;
        }
    }
    if (!src.mem) {
        src.ih = ofw_open(path);
        if (src.ih == -1) { src.ih = 0; goto release; }
        char type[16];
        char *sep = strchr(path, ':');
        *sep = 0;
        int network = string_property(ofw_finddevice(path), "device_type", type, sizeof(type)) &&
            !kstrcmp(type, "network");
        *sep = ':';
        if (network) {
            if (console) ofw_write(output, "OS32 loader: fetching the kernel\r\n", 34);
            int loaded = network_load(src.ih, &src);
            cell close[1] = {src.ih};
            ofw_call("close", 1, 0, close);
            src.ih = 0;
            error = "cannot fetch the kernel";
            if (!loaded) goto release;
        }
    }
    error = load_image(&src, mmu, h.kind, &im);
release:
    if (src.mem) {
        cell args[2] = {(cell)src.mem, work_bytes(src.size)};
        ofw_call("release", 2, 0, args);
    } else if (src.ih) {
        cell close[1] = {src.ih};
        ofw_call("close", 1, 0, close);
    }
    if (error) release_image(&im);
    if (error && h.kind && disk != -1) {
        if (console) {
            static const char line[] = "OS32 HDD loader: rescue boot: ";
            ofw_write(output, line, sizeof(line) - 1);
            ofw_write(output, error, kstrlen(error));
            ofw_write(output, "\r\n", 2);
            if (refused.end) report_range(output, "LOADER refused ", refused.start, refused.end);
        }
        refused.end = 0;
        src = (struct loader_source){0};
        h.kind = 0;
        error = "cannot read rescue image";
        if (!ext2_load(disk, &h.plan, "rescue.img", 0, &src, &v2.image_crc))
            error = load_image(&src, mmu, 0, &im);
        goto release;
    }
    if (disk != -1) {
        cell close[1] = {disk};
        ofw_call("close", 1, 0, close);
    }
    if (error) goto fail;
    if (console && !h.kind && disk == -1) report_cd_map(output, &im);
    struct pm_product_boot *handoff = 0;
    if (h.kind) {
        handoff = (void *)(KERNEL_LOAD_ADDR + PM_HANDOFF_OFFSET);
        v2.v1 = h;
        kmemcpy(handoff, &v2, h.size);
    }
    publish(&im);
    ((void (*)(void *, unsigned, ppc_ci))im.entry)(handoff, h.kind ? h.size : 0, ci);
    return;
fail:
    if (console) {
        ofw_write(output, path, kstrlen(path));
        ofw_write(output, ": ", 2);
        if (refused.end) error = "claim failed";
        ofw_write(output, error, kstrlen(error));
        ofw_write(output, "\r\n", 2);
        if (refused.end) report_range(output, "LOADER refused ", refused.start, refused.end);
    }
}
