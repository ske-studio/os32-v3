/* Native ELF32 big-endian wire structures, read by the PowerPC OF client. */
#include "ofw.h"
#include "product_boot.h"
#include "memmap.h"
#include "kstring.h"

struct loader_segment {
    unsigned type, offset, va, pa, filesz, memsz, flags, align;
};
struct loader_image {
    struct loader_segment load[2];
    unsigned entry, count, claimed, claim_end[2];
};

struct loader_source {
    int ih;
    unsigned char *mem;
    unsigned size;
};

/* The kernel file waits here, above both kernel LOAD ranges and the hash table.
 * A firmware load-base of 0x2000000 would put the received file here as well.
 * Whole pages: firmware maps pages, so a partial one may be left unmapped. */
enum { WORK_AT = 32 << 20 };
static unsigned work_bytes(unsigned size)
{
    return (size + MEM_PAGE_SIZE - 1) & ~(MEM_PAGE_SIZE - 1);
}

/* The range firmware would not give, for the failure report. */
static struct { unsigned start, end; } refused;
static int claim_at(unsigned va, unsigned bytes, cell *got)
{
    cell a[4] = {va, bytes, 0};
    if (ofw_call("claim", 3, 1, a) || a[3] == (cell)-1) {
        refused.start = va;
        refused.end = va + bytes;
        return 0;
    }
    *got = a[3];
    return 1;
}

static int disk_read(int file, unsigned long long offset, void *data, unsigned bytes)
{
    cell pos[4] = {file, offset >> 32, (unsigned)offset};
    if (ofw_call("seek", 3, 1, pos) || pos[3]) return 0;
    while (bytes) {
        cell read[4] = {file, (cell)data, bytes};
        if (ofw_call("read", 3, 1, read) || !read[3] || read[3] > bytes) return 0;
        bytes -= read[3];
        data = (char *)data + read[3];
    }
    return 1;
}

static int read_at(const struct loader_source *s, unsigned offset, void *data, unsigned bytes)
{
    if (!s->mem) return disk_read(s->ih, offset, data, bytes);
    if (offset > s->size || bytes > s->size - offset) return 0;
    kmemcpy(data, s->mem + offset, bytes);
    return 1;
}

static const char *load_image(const struct loader_source *file, int mmu, int hdd, struct loader_image *im)
{
    struct {
        unsigned char ident[16];
        unsigned short type, machine;
        unsigned version, entry, phoff, shoff, flags;
        unsigned short ehsize, phsize, phnum, shsize, shnum, shstr;
    } eh;
    struct loader_segment ph[3];
    unsigned required = hdd ? 1 : 2;
    if (!read_at(file, 0, &eh, sizeof(eh))) return "short ELF header";
    if (memcmp(eh.ident, "\177ELF\1\2\1", 7) || eh.type != 2 || eh.machine != 20 ||
        eh.version != 1 || eh.flags || eh.ehsize != sizeof(eh) || eh.phsize != sizeof(*ph) ||
        eh.phnum != required + 1 || eh.phoff < sizeof(eh) ||
        eh.phoff > 4096 - eh.phnum * sizeof(*ph) || eh.entry != KERNEL_LOAD_ADDR)
        return "invalid ELF header";
    if (!read_at(file, eh.phoff, ph, eh.phnum * sizeof(*ph))) return "short program headers";

    unsigned seen = 0, notes = 0;
    for (unsigned i = 0; i < eh.phnum; ++i) {
        struct loader_segment p = ph[i];
        if (p.type == 4) { ++notes; continue; }
        unsigned root = p.va == MEM_BOOT_STAGING_BASE;
        if (p.type != 1 || (!root && p.va != KERNEL_LOAD_ADDR) || (root && hdd) ||
            (seen & (1u << root)) || p.pa != p.va || p.filesz < (root ? 1u : 4u) || p.filesz > p.memsz ||
            p.memsz > (root ? MEM_BOOT_STAGING_SIZE : MEM_KERNEL_IMAGE_MAX) ||
            (!root && p.offset < eh.phoff + eh.phnum * sizeof(*ph)) ||
            p.offset > ~0u - p.filesz || p.flags != (root ? 4u : 7u) ||
            !p.align || (p.align & (p.align-1)) || ((p.va-p.offset) & (p.align-1)) ||
            (root && p.filesz != p.memsz) ||
            (hdd && p.filesz < PM_HANDOFF_OFFSET +
             (file->mem ? PM_HANDOFF_BYTES_V2 : PM_HANDOFF_BYTES)))
            return "invalid LOAD";
        im->load[root] = p;
        seen |= 1u << root;
    }
    if (notes != 1 || seen != (1u << required)-1) return "missing LOAD or NOTE";
    struct loader_segment *low = im->load, *root = low + 1;
    if (!hdd && low->offset < root->offset + root->filesz &&
        root->offset < low->offset + low->filesz) return "overlapping LOADs";
    im->count = required;
    im->entry = eh.entry;
    for (unsigned i = 0; i < required; ++i) {
        struct loader_segment *p = &im->load[i];
        cell got;
        if (!claim_at(p->va, p->memsz, &got)) return "claim failed";
        im->claim_end[i] = got + p->memsz;
        ++im->claimed;
        if (got != p->va) {
            p->va = got; /* release the actual claim after close */
            return "claim address mismatch";
        }
        for (unsigned off = 0; off < p->memsz; off += MEM_PAGE_SIZE) {
            cell translation[3] = {p->va + off};
            if (ofw_call_method("translate", mmu, 1, 3, translation) ||
                !translation[2] || translation[0] != p->pa + off) return "mapping mismatch";
        }
    }
    for (unsigned i = 0; i < required; ++i) {
        struct loader_segment *p = &im->load[i];
        if (!read_at(file, p->offset, (void *)p->va, p->filesz)) return "short LOAD";
        kmemset((void *)(p->va + p->filesz), 0, p->memsz - p->filesz);
    }
    return 0;
}

static void release_image(struct loader_image *im)
{
    while (im->claimed) {
        struct loader_segment *p = &im->load[--im->claimed];
        cell args[2] = {p->va, p->memsz};
        ofw_call("release", 2, 0, args);
    }
}
