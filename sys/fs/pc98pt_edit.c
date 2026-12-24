/* FreeBSD stable/11 fdisk_pc98.c dos() and listing, g_part_pc98.c
 * pc98_align, g_part_pc98_probe, g_part_pc98_create (LICENSES/fdisk.txt).
 * OS32 keeps the loader reserve and uses the shared zero-based CHS codec. */
#include "pc98pt_edit.h"
#include <stdio.h>
#include <string.h>

int pc98pt_make_ext(PC98PartEntry *e, unsigned long start, unsigned long len,
                    unsigned long heads, unsigned long spt,
                    unsigned long bios, unsigned long limit)
{
    if (!pc98pt_geom_ok(heads, spt)) return PC98PT_ERR_GEOM;
    unsigned long cyl = heads * spt;
    if (limit > 0x10000000UL) limit = 0x10000000UL;
    if (start >= bios || start > limit || !len || len > limit - start)
        return PC98PT_ERR_RANGE;
    if (len % cyl) return PC98PT_ERR_ALIGN;
    unsigned long last = (start + len) / cyl - 1;
    if (last > 0xffffffUL) return PC98PT_ERR_CYL;
    unsigned long visible = len > bios - start ? bios - start : len;
    int rc = pc98pt_make(e, start, visible, heads, spt, 0x62, PC98PT_SID_OS32,
                         visible < len ? "OS32 END " : PC98PT_NAME_OS32);
    if (rc || visible == len) return rc;
    for (int i = 14; i >= 9; i--, last >>= 4)
        e->name[i] = "0123456789ABCDEF"[last & 15];
    return PC98PT_OK;
}

static unsigned pc98pt_align(unsigned sector, unsigned cylinder)
{
    return sector - sector % cylinder;
}

void pc98pt_type_name(FdiskPart *p, const PC98PartEntry *e)
{
    unsigned mid = e->bootable & 127, sid = e->sys_id;
    p->type = e->bootable * 256u + sid;
    p->os32 = sid == PC98PT_SID_OS32;
    if (p->os32) strcpy(p->label, "OS32");
    else if (mid == 0x14 && (sid & 127) == 0x44) strcpy(p->label, "FreeBSD");
    else if (mid >= 0x20 && mid <= 0x24 && pc98pt_is_fat(sid))
        strcpy(p->label, !memcmp(e->name, "FAT ", 4) ? "FAT" : "MS-DOS");
    else snprintf(p->label, sizeof p->label, "%02X:%02X", e->bootable, sid);
}

static void gap(FdiskTable *t, unsigned first, unsigned end)
{
    if (first >= end) return;
    if (first >= t->bios) {
        t->hidden_free = 1;
        return;
    }
    if (first < t->split && t->split < end) {
        t->runs[t->nruns++] = (FdiskRun){first, t->split - first};
        first = t->split;
    }
    t->runs[t->nruns++] = (FdiskRun){first, end - first};
}

void pc98pt_free_runs(FdiskTable *t, const unsigned char *sector, unsigned reserve)
{
    unsigned order[PC98PT_MAX_ENTRIES], n = 0, cyl = t->alignment;
    unsigned next = pc98pt_align(reserve + cyl - 1, cyl);
    t->nruns = 0;
    t->hidden_free = 0;
    t->split = t->limit > t->bios && t->bios ? t->bios - cyl : t->limit;
    t->boot = -1;
    for (int i = 0; i < t->count; i++) {
        PC98PartEntry e;
        FdiskPart *p = &t->parts[i];
        *p = (FdiskPart){0};
        pc98pt_get(sector, i, &e);
        if (pc98pt_entry_empty(&e)) continue;
        pc98pt_type_name(p, &e);
        if (p->os32 && t->boot < 0) t->boot = i;
        unsigned long start, len;
        if (pc98pt_entry_range(&e, t->heads, t->spt, 0, &start, &len)) {
            p->invalid = 1;
            /* No usable bounds. There is no provable gap on this disk. */
            next = t->limit;
            continue;
        }
        p->start = start;
        p->length = len;
        p->invalid = start + len > t->limit;
        unsigned j = n++;
        while (j && t->parts[order[j - 1]].start > start) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = i;
    }
    for (unsigned i = 0; i < n; i++) {
        FdiskPart *p = &t->parts[order[i]];
        unsigned end = p->start + p->length;
        for (unsigned j = i + 1; j < n && t->parts[order[j]].start < end; j++)
            p->invalid = t->parts[order[j]].invalid = 1;
        unsigned stop = p->start < t->limit ? p->start : t->limit;
        gap(t, next, pc98pt_align(stop, cyl));
        if (end > next) next = end;
    }
    gap(t, next, pc98pt_align(t->limit, cyl));
}
