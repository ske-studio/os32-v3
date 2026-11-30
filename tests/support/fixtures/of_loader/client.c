/* Run the real BE32 loader against a seekable, short-reading OF client. */
#include "ofw.h"
#include "kstring.h"
#include "product_boot.h"

extern const volatile struct pm_boot_plan pm_loader_plan;
enum scenario { CD, HDD, OVERLAP, HUGE, EOF_ROOT, CLAIM_FAIL, BAD_MAPPING, NETWORK, SHORT_ENTRY, WRONG_CLAIM, DUPLICATE_VA, HEADER_ENTRY, LATE_PHDR };
static enum scenario test;
static unsigned char file[8192] __attribute__((aligned(4)));
static unsigned length, pos, claims, handles, entered, opens, wrong;
unsigned char low[4096] __attribute__((section(".low")));
unsigned char root[4096] __attribute__((section(".root")));
static const char *bootpath;
static unsigned invalid_load;

#include "net_peer.c"

struct elf_stream;
const char *__real_elf_feed(struct elf_stream *, const unsigned char *, unsigned);
const char *__wrap_elf_feed(struct elf_stream *s, const unsigned char *p, unsigned n)
{
    feed_bytes += n;
    return __real_elf_feed(s,p,n);
}
const char *__real_elf_finish(struct elf_stream *);
const char *__wrap_elf_finish(struct elf_stream *s)
{
    ++finish_count;
    return __real_elf_finish(s);
}

void *__real_kmemcpy(void *, const void *, u32);
void *__wrap_kmemcpy(void *dst, const void *src, u32 n)
{
    if (active_net && handles) {
        unsigned offset = (unsigned)dst - (unsigned)low;
        if (offset >= 4096) {
            offset = (unsigned)dst - (unsigned)root;
            if (offset >= 4096) return __real_kmemcpy(dst,src,n);
            offset += 1024;
        }
        if (offset > sizeof(written) || n > sizeof(written)-offset) wrong=1;
        else for (unsigned i=0; i<n; ++i) wrong |= written[offset+i]++ != 0;
        data_copies += n;
    }
    return __real_kmemcpy(dst, src, n);
}

static int ci(void *unused) { (void)unused; return 0; }
void ofw_init(ppc_ci c) { wrong |= c != ci; }
int ofw_finddevice(const char *path)
{
    if (!kstrcmp(path, "/chosen")) return 1;
    return !kstrcmp(path, "cd") || !kstrcmp(path, "hd") || !kstrcmp(path, "enet") ? 2 : -1;
}
int ofw_getprop(int ph, const char *key, void *buf, unsigned size)
{
    const char *value;
    if (active_net && ph==6 && !kstrcmp(key,"local-mac-address")) {
        if (nc==GATEWAY) return -1;
        kmemcpy(buf,mac,6); return 6;
    }
    if (active_net && ph==6 && !kstrcmp(key,"mac-address")) {
        kmemcpy(buf,nc==GATEWAY ? mac : router,6); return 6;
    }
    if (ph == 1 && !kstrcmp(key, "mmu")) { *(int *)buf = 3; return 4; }
    if (ph == 1 && !kstrcmp(key, "stdout")) { *(int *)buf = 5; return 4; }
    if (ph == 1 && !kstrcmp(key, "bootpath")) value = bootpath;
    else if (ph == 2 && !kstrcmp(key, "device_type")) value = (active_net || test == NETWORK) ? "network" : "block";
    else return -1;
    unsigned bytes = kstrlen(value); /* OF properties may omit the NUL. */
    if (bytes > size) return -1;
    kmemcpy(buf, value, bytes);
    return bytes;
}
int ofw_package_to_path(int ph, char *buf, unsigned size)
{
    if (ph != 2 || size < 6) return -1;
    if (active_net) { kstrcpy(buf,"/nic"); return 4; }
    kstrcpy(buf, "/disk");
    return 5;
}
int ofw_open(const char *path)
{
    ++opens;
    if (active_net) { if (kstrcmp(path,"/nic")) return -1; ++handles; return 4; }
    if (kstrcmp(path, test == HDD ? "hd:2,\\PRODUCT.ELF" : "cd:3,\\BOOT\\PPCKERN.ELF")) return -1;
    ++handles;
    return 4;
}
int ofw_write(int h, const void *p, unsigned n) {
    if (active_net && h==4) return server_write(p,n);
    wrong |= h != 5;
    if (n == sizeof("invalid LOAD")-1 && !memcmp(p, "invalid LOAD", n)) invalid_load = 1;
    return n;
}
int ofw_call_method(const char *name, int mmu, unsigned ni, unsigned no, cell *a)
{
    if (active_net && !kstrcmp(name,"dma-alloc")) {
        wrong |= dma_live || mmu!=4 || ni!=1 || no!=1 || a[0]!=1536;
        dma_live=1; a[0]=(cell)dma_buf; return 0;
    }
    if (active_net && !kstrcmp(name,"dma-free")) {
        wrong |= !dma_live || !handles || mmu!=4 || ni!=2 || no!=0 ||
            a[0]!=(cell)dma_buf || a[1]!=1536;
        dma_live=0; return 0;
    }
    wrong |= kstrcmp(name, "translate") || mmu != 3 || ni != 1 || no != 3;
    a[2] = 1;
    if ((test == BAD_MAPPING || (active_net && nc==TRANSLATE_TWO)) && a[0] == (unsigned)root) ++a[0];
    return 0;
}
int ofw_call(const char *name, unsigned ni, unsigned no, cell *a)
{
    (void)ni; (void)no;
    if (active_net) {
        if (!kstrcmp(name,"read")) {
            a[3]=server_read((void *)a[1]);
            return nc==DALLY_CALL_ERROR && finished ? -1 : 0;
        }
        if (!kstrcmp(name,"milliseconds")) { a[0]=clock_ms; return 0; }
        if (!kstrcmp(name,"instance-to-package")) { wrong |= a[0]!=4; a[1]=6; return 0; }
        if (!kstrcmp(name,"seek")) { wrong=1; return -1; }
        if (!kstrcmp(name,"close")) {
            wrong |= dma_live;
            ++nic_closed;
        }
    }
    if (!kstrcmp(name, "seek")) { pos = a[2]; a[3] = 0; }
    else if (!kstrcmp(name, "read")) {
        unsigned n = pos < length ? length-pos : 0;
        if (n > a[2]) n = a[2];
        if (n > 97) n = 97;
        if (n) kmemcpy((void *)a[1], file+pos, n);
        pos += n;
        a[3] = n;
    } else if (!kstrcmp(name, "claim")) {
        wrong |= test == HEADER_ENTRY || test == SHORT_ENTRY || test == DUPLICATE_VA;
        if ((test == CLAIM_FAIL || (active_net && nc==CLAIM_TWO)) && claims) { a[3] = -1; return 0; }
        wrong |= a[0] != (claims ? (unsigned)root : (unsigned)low) || a[1] > 4096;
        if (wrong) return -1;
        ++claims;
        a[3] = a[0] + ((test == WRONG_CLAIM || (active_net && nc==WRONG_TWO)) && claims == 2 ? 4096 : 0);
    } else if (!kstrcmp(name, "close")) --handles;
    else if (!kstrcmp(name, "release")) {
        wrong |= handles || !claims || a[0] != (claims == 2 ? (unsigned)root + ((test == WRONG_CLAIM || (active_net && nc==WRONG_TWO)) ? 4096 : 0) : (unsigned)low);
        --claims;
    } else return -1;
    return 0;
}

static void entry(struct pm_product_boot *h, unsigned bytes, ppc_ci c)
{
    ++entered;
    wrong |= handles || c != ci || claims != (test == HDD ? 1u : 2u);
    if (test == HDD) {
        wrong |= (void *)h != low+PM_HANDOFF_OFFSET || bytes != sizeof(*h) ||
            !h || h->magic != PM_BOOT_MAGIC || h->plan.root_partition != 3 ||
            h->path_bytes != 5 || kstrcmp(h->path, "/disk");
    } else wrong |= h || bytes || root[63] != 0x71;
    for (unsigned i = 1024; i < 4096; ++i) wrong |= low[i] != 0;
}

static int run(enum scenario which)
{
    test = which;
    invalid_load = wrong = claims = handles = opens = entered = 0;
    unsigned char ident[] = {127,'E','L','F',1,2,1};
    kmemset(file, 0, sizeof(file));
    kmemcpy(file, ident, sizeof(ident));
    unsigned *eh = (unsigned *)file;
    eh[4] = 0x00020014; eh[5] = 1; eh[6] = (unsigned)low; eh[7] = 52;
    eh[10] = 52u << 16 | 32; eh[11] = (test == HDD ? 2u : 3u) << 16;
    unsigned ph[][8] = {
        {1, 1024, (unsigned)low, (unsigned)low, 1024, 4096, 7, 4},
        {1, 2048, (unsigned)root, (unsigned)root, 64, 64, 4, 4},
        {4, 0, 0, 0, 0, 0, 4, 4}
    };
    if (test == HDD) ph[1][0] = 4;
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
    if (test == LATE_PHDR) {
        eh[7] = 4300;
        ph[0][1] = 5120; ph[1][1] = 6500;
        kmemcpy(file+4300,ph,sizeof(ph));
        kmemcpy(file+5120,file+1024,1024); kmemcpy(file+6500,file+2048,64);
        length = 6564;
    }
    kmemset(low, 0xa5, 4096);
    kmemset(root, 0xa5, 4096);
    struct pm_boot_plan plan = {0};
    if (test == HDD) plan = (struct pm_boot_plan){2,3,100,200,3};
    kmemcpy((void *)&pm_loader_plan, &plan, sizeof(plan));
    bootpath = test == HDD ? "hd:2,\\LOADER.ELF" :
        test == NETWORK ? "enet:server,LOADER.ELF" : "cd:3,\\BOOT\\LOADER.ELF";
    if (active_net) setup_net();
    powermac_boot(ci);
    if (active_net) {
        unsigned boundary=dally_read_boundary();
        unsigned end_age=boundary ? dally_age : nc==FINAL_ERROR ? 5001 : 5000;
        unsigned ok=nc!=FINAL_SHORT_WRITE && nc!=NO_ARP && nc!=NO_RRQ && nc!=SHORT_ROOT && nc!=NO_ZERO &&
            (!boundary || dally_age>=5000) &&
            nc!=NO_PROGRESS && nc!=OVER_LIMIT && nc!=CLAIM_TWO && nc!=TRANSLATE_TWO &&
            nc!=WRONG_TWO && nc!=SHORT_TABLE && nc!=RAW_ERROR && nc!=OVER_READ && nc!=SHORT_WRITE && nc!=FIRST_ERROR && nc!=DATA_ERROR && nc!=NAME_OVER;
        if (ok) wrong |= !finished || clock_ms-final_time!=end_age ||
            data_copies!=1088 || claims!=2 || finish_count!=1 || feed_bytes!=eof ||
            memcmp(low,file+1024,1024) || memcmp(root,file+2048,64);
        if (boundary)
            wrong |= !finished || finish_count!=1 || clock_ms-final_time!=dally_age;
        if (nc==ERROR_SHORT_WRITE) wrong |= errors!=1;
        if (nc==REACK_SHORT_WRITE) wrong |= retries!=2;
        if (nc==FINAL_SHORT_WRITE) wrong |= finish_count!=1;
        if (nc==DALLY_ARP_SHORT_WRITE) wrong |= arp_responses!=1 || retries!=1 || last_time-final_time!=4999;
        if (nc==LOST_FINAL) wrong |= retries!=1;
        if (nc==FOREIGN) wrong |= errors!=2;
        if (nc==NO_ARP) wrong |= arps!=6 || clock_ms!=6042;
        if (nc==NO_RRQ) wrong |= rrqs!=6 || clock_ms!=6042;
        if (nc==LOST_DATA || nc==DUP_DATA) wrong |= retries!=1;
        if (nc==NO_PROGRESS || nc==NO_ZERO) wrong |= clock_ms!=6000;
        if (nc==OVER_LIMIT) wrong |= last_ack!=65534 || feed_bytes!=65534u*512;
        if (nc==ARP_REQUEST) wrong |= arp_responses!=1;
        if (nc==CHANGED_FINAL) wrong |= retries!=0;
        return wrong || handles || nic_closed!=(nc!=NAME_OVER) || opens!=nic_closed ||
            entered!=ok || (!ok && claims);
    }
    unsigned success = test == CD || test == HDD || test == LATE_PHDR;
    return ((test == HEADER_ENTRY || test == DUPLICATE_VA || test == SHORT_ENTRY) && !invalid_load) || wrong || handles || opens != (test != NETWORK) || entered != success ||
        (!success && claims);
}

void _start(void)
{
    unsigned result = 0;
#ifdef NET_TEST
    active_net=1;
    for (nc=DIRECT; nc<NET_CASES && !result; ++nc) {
        if (dally_read_boundary()) {
            for (dally_age=4999; dally_age<=5001; ++dally_age)
                if (run(CD)) { result=nc+1; break; }
        } else if (run(CD)) result=nc+1;
    }
#else
    for (unsigned i = CD; i <= LATE_PHDR; ++i)
        if (run(i)) { result = i+1; break; }
#endif
    __asm__ volatile("mr 3,%0; li 0,1; sc" :: "r"(result) : "r0","r3","memory");
    __builtin_unreachable();
}
