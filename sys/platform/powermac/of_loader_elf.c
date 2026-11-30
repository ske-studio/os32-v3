/* Native ELF32 big-endian wire structures, read by the PowerPC OF client. */
#include "of_loader_net.h"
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

static int read_at(int file, unsigned offset, void *data, unsigned bytes)
{
    cell pos[4] = {file, 0, offset};
    if (ofw_call("seek", 3, 1, pos) || pos[3]) return 0;
    while (bytes) {
        cell read[4] = {file, (cell)data, bytes};
        if (ofw_call("read", 3, 1, read) || !read[3] || read[3] > bytes) return 0;
        bytes -= read[3];
        data = (char *)data + read[3];
    }
    return 1;
}

struct elf_header {
    unsigned char ident[16];
    unsigned short type, machine;
    unsigned version, entry, phoff, shoff, flags;
    unsigned short ehsize, phsize, phnum, shsize, shnum, shstr;
};

static const char *check_header(const struct elf_header *header, unsigned required)
{
    const struct elf_header eh = *header;
    if (memcmp(eh.ident, "\177ELF\1\2\1", 7) || eh.type != 2 || eh.machine != 20 ||
        eh.version != 1 || eh.flags || eh.ehsize != sizeof(eh) || eh.phsize != sizeof(struct loader_segment) ||
        eh.phnum != required + 1 || eh.phoff < sizeof(eh) ||
        eh.phoff > ~0u - eh.phnum * sizeof(struct loader_segment) || eh.entry != KERNEL_LOAD_ADDR)
        return "invalid ELF header";
    return 0;
}

static const char *elf_plan(const struct elf_header *header, const struct loader_segment *ph,
                            int hdd, struct loader_image *im)
{
    const struct elf_header eh = *header;
    unsigned required = hdd ? 1 : 2;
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
            (hdd && p.filesz < PM_HANDOFF_OFFSET + sizeof(struct pm_product_boot)))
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
    return 0;
}

static const char *elf_claim(int mmu, struct loader_image *im)
{
    for (unsigned i = 0; i < im->count; ++i) {
        struct loader_segment *p = &im->load[i];
        cell a[4] = {p->va, p->memsz, 0};
        if (ofw_call("claim", 3, 1, a) || a[3] == (cell)-1) return "claim failed";
        im->claim_end[i] = a[3] + a[1];
        ++im->claimed;
        if (a[3] != p->va) {
            p->va = a[3]; /* release the actual claim after close */
            return "claim address mismatch";
        }
        for (unsigned off = 0; off < p->memsz; off += MEM_PAGE_SIZE) {
            cell translation[3] = {p->va + off};
            if (ofw_call_method("translate", mmu, 1, 3, translation) ||
                !translation[2] || translation[0] != p->pa + off) return "mapping mismatch";
        }
    }
    return 0;
}

static const char *load_image(int file, int mmu, int hdd, struct loader_image *im)
{
    struct elf_header eh;
    struct loader_segment ph[3];
    if (!read_at(file, 0, &eh, sizeof(eh))) return "short ELF header";
    const char *err = check_header(&eh, hdd ? 1 : 2);
    if (err) return err;
    if (!read_at(file, eh.phoff, ph, eh.phnum * sizeof(*ph))) return "short program headers";
    err = elf_plan(&eh, ph, hdd, im);
    if (!err) err = elf_claim(mmu, im);
    if (err) return err;
    for (unsigned i = 0; i < im->count; ++i) {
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

#define NET_FILE_MAX (65535u * 512 - 1)
struct elf_stream {
    struct loader_image *im;
    int mmu, planned;
    unsigned cursor, copied[2], section_end;
    unsigned char prefix[4096];
};

static void copy_extents(struct elf_stream *s, unsigned begin,
                         const unsigned char *bytes, unsigned n)
{
    for (unsigned i = 0; i < s->im->count; ++i) {
        const struct loader_segment *p = &s->im->load[i];
        unsigned lo = begin > p->offset ? begin : p->offset;
        unsigned end = p->offset + p->filesz;
        unsigned hi = begin + n < end ? begin + n : end;
        if (lo < hi) {
            kmemcpy((char *)p->va + (lo - p->offset), bytes + (lo - begin), hi - lo);
            s->copied[i] += hi - lo;
        }
    }
}

const char *elf_feed(struct elf_stream *s, const unsigned char *bytes, unsigned n)
{
    if (n > NET_FILE_MAX - s->cursor) return "file too long";
    if (!s->planned) {
        unsigned room = sizeof(s->prefix) - s->cursor;
        unsigned keep = n < room ? n : room;
        kmemcpy(s->prefix + s->cursor, bytes, keep);
        s->cursor += keep;
        bytes += keep;
        n -= keep;
        struct elf_header eh;
        struct loader_segment ph[3];
        if (s->cursor < sizeof(eh)) return 0;
        kmemcpy(&eh, s->prefix, sizeof(eh));
        const char *err = check_header(&eh, 2);
        if (err) return err;
        if (eh.phoff > sizeof(s->prefix) - sizeof(ph)) return "invalid program headers";
        if (s->cursor < eh.phoff + sizeof(ph)) return 0;
        if (eh.shnum) {
            if (!eh.shsize || eh.shoff > NET_FILE_MAX ||
                eh.shnum > (NET_FILE_MAX - eh.shoff) / eh.shsize)
                return "invalid section table";
            s->section_end = eh.shoff + eh.shnum * eh.shsize;
        }
        kmemcpy(ph, s->prefix + eh.phoff, sizeof(ph));
        err = elf_plan(&eh, ph, 0, s->im);
        if (!err) err = elf_claim(s->mmu, s->im);
        if (err) return err;
        copy_extents(s, 0, s->prefix, s->cursor);
        s->planned = 1;
    }
    copy_extents(s, s->cursor, bytes, n);
    s->cursor += n;
    return 0;
}

const char *elf_finish(struct elf_stream *s)
{
    if (!s->planned) return "short program headers";
    for (unsigned i = 0; i < s->im->count; ++i)
        if (s->copied[i] != s->im->load[i].filesz) return "short LOAD";
    if (s->cursor < s->section_end) return "short section table";
    const struct loader_segment *low = s->im->load;
    kmemset((void *)(low->va + low->filesz), 0, low->memsz - low->filesz);
    return 0;
}
