/* The installer patches the zero plan only for HDD deployment. */
#include "apm.h"
#include "of_loader_elf.c"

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
static const char *select_file(char *path, unsigned size, struct pm_product_boot *h,
                               struct net_spec *net, int *network, int output)
{
    char type[16];
    char *sep = strchr(path, ':');
    if (sep) *sep = 0;
    int device = ofw_finddevice(path);
    if (sep) *sep = ':';
    if (!device || device == -1 || !string_property(device, "device_type", type, sizeof(type)))
        return "unknown boot device";
    if (!kstrcmp(type, "network")) {
        *network = 1;
        if (output >= 0) {
            ofw_write(output, "OS32 NET loader: ", sizeof("OS32 NET loader: ")-1);
            ofw_write(output, path, kstrlen(path));
            ofw_write(output, "\r\n", 2);
        }
        const char *err = net_spec_parse(sep ? sep+1 : "", net);
        if (err) return err;
        int n = ofw_package_to_path(device, path, size);
        path[size-1] = 0;
        if (n <= 0 || (unsigned)n >= size || path[0] != '/') return "invalid NIC path";
        path[n] = 0;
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
        int n = ofw_package_to_path(device, h->path, sizeof(h->path));
        if (n <= 0 || (unsigned)n >= sizeof(h->path) || h->path[0] != '/') return "invalid disk path";
        h->path[n] = 0;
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
    struct loader_image im = {0};
    char path[PM_PATH_CAP] = {0};
    struct net_spec spec;
    int network = 0;
    ofw_init(ci);
    int chosen = ofw_finddevice("/chosen"), output, mmu;
    int console = ofw_getprop(chosen, "stdout", &output, sizeof(output)) == sizeof(output);
    const char *error = "invalid bootpath";
    if (!string_property(chosen, "bootpath", path, sizeof(path))) { path[0] = 0; goto fail; }
    error = select_file(path, sizeof(path), &h, &spec, &network, console ? output : -1);
    if (error) goto fail;
    if (console && !network) {
        const char *prefix = h.kind ? "OS32 HDD loader: " : "OS32 CD loader: ";
        ofw_write(output, prefix, kstrlen(prefix));
        ofw_write(output, path, kstrlen(path));
        ofw_write(output, "\r\n", 2);
    }
    error = "missing MMU";
    if (ofw_getprop(chosen, "mmu", &mmu, sizeof(mmu)) != sizeof(mmu)) goto fail;
    error = "cannot open";
    int file = ofw_open(path);
    if (file == -1) goto fail;
    if (network) {
        static struct elf_stream stream;
        kmemset(&stream, 0, sizeof(stream));
        stream.im = &im;
        stream.mmu = mmu;
#if LOADER_DMA_TX
        cell dma[1] = {LOADER_FRAME_CAP};
        error = "NIC dma-alloc";
        if (!ofw_call_method("dma-alloc", file, 1, 1, dma) && dma[0]) {
            error = tftp_receive(file, console ? output : -1, &spec, &stream, (void *)dma[0]);
            cell args[2] = {dma[0], LOADER_FRAME_CAP};
            if (ofw_call_method("dma-free", file, 2, 0, args) && !error) error = "NIC dma-free";
        }
#else
        static unsigned char tx[LOADER_FRAME_CAP];
        error = tftp_receive(file, console ? output : -1, &spec, &stream, tx);
#endif
    } else error = load_image(file, mmu, h.kind, &im);
    cell close[1] = {file};
    ofw_call("close", 1, 0, close);
    if (error) goto fail;
    if (console && !h.kind) report_cd_map(output, &im);
    struct pm_product_boot *handoff = 0;
    if (h.kind) {
        handoff = (void *)(KERNEL_LOAD_ADDR + PM_HANDOFF_OFFSET);
        *handoff = h;
    }
    publish(&im);
    ((void (*)(void *, unsigned, ppc_ci))im.entry)(handoff, h.kind ? sizeof(h) : 0, ci);
    return;
fail:
    release_image(&im);
    if (console) {
        ofw_write(output, path, kstrlen(path));
        ofw_write(output, ": ", 2);
        ofw_write(output, error, kstrlen(error));
        ofw_write(output, "\r\n", 2);
    }
}
