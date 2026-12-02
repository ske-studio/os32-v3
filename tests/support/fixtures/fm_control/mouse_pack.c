#include "v86_module.c"
#include "pgalloc.h"
#include "pc98.h"
#include "check.h"

extern u32 pack[];
extern u8 pack_end[], arena[];
extern const u32 mouse_offsets[];
static unsigned position;
static V86ModuleApi good;
static unsigned bad_slot;
static int short_table;

int vfs_open(const char *path, int mode) { position = 0; return 1; }
void vfs_close(int fd) {}
int vfs_fstat(int fd, OS32_Stat *st)
{
    st->st_size = pack_end - (u8 *)pack;
    return 0;
}
int vfs_read_fd(int fd, void *buf, u32 size)
{
    if (size > (unsigned)(pack_end - (u8 *)pack) - position) return -1;
    kmemcpy(buf, (u8 *)pack + position, size);
    position += size;
    return size;
}
int ledger_owner_new(u32 kind, u32 id, const char *name, u32 *owner)
{
    *owner = 1;
    return 1;
}
int ledger_owner_retire(u32 owner) { return 1; }
int ledger_reclaim_owner(u32 owner, u32 *pages) { *pages = 0; return 1; }
u32 pgalloc_alloc_phys(u32 owner, int n) { return n <= 20 ? (u32)arena : 0; }
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n) { return 1; }
int v86_call_init(void) { return 1; }
int platform_module_pair(u32 *out) { *out = pack[MI_PAIR_CRC]; return 1; }
void kprintf(u8 attr, const char *fmt, ...) {}
struct kdebug kdebug;
u32 v86_last_gp_cs(void) { return 0; }
u32 v86_last_gp_ip(void) { return 0; }

static int bad_init(V86ModuleApi *out)
{
    if (short_table) {
        kmemcpy(out, &good, 23 * sizeof(u32));
    } else {
        *out = good;
        u32 invalid = 1;
        kmemcpy((u8 *)out + bad_slot * sizeof(u32), &invalid, sizeof(invalid));
    }
    return 0;
}

void _start(void)
{
    v86_mouse_move(1, 2);
    v86_mouse_buttons(3);
    v86_mouse_tick();
    check(sizeof(candidate) == 26 * sizeof(u32), "mouse API length");
    check(pack[MI_OPS_VERSION] == 3 && pack[MI_EXPORT_COUNT] == 1, "outer V86 ops");
    pack[MI_OPS_VERSION] = 2;
    check(v86_module_load() == MODULE_ABI_MISMATCH, "reject V86 version 2");
    v86_handle = (struct module_handle){0};
    pack[MI_OPS_VERSION] = 3;
    check(v86_module_load() == 0, "load real V86 pack");
    struct module_record *r = module_record_get(v86_handle);
    check(r && r->exports[1] == r->init, "packed initialize");
    v86_mouse_move(5, 7);
    v86_mouse_buttons(1);
    check(v86_io_in(MOUSE_DATA, 1) == 0x75, "packed mouse input");
    v86_io_out(MOUSE_CTRL, 1, 0);
    v86_pic_set_imr(0, 0);
    v86_pic_set_imr(1, 0);
    v86_mouse_tick();
    u32 vector;
    check(v86_pic_candidate(&vector) == 13, "packed mouse clock");
    good = candidate;
    u32 entries[26];
    kmemcpy(entries, &candidate, sizeof(entries));
    for (unsigned i = 0; i < 3; i++)
        check(entries[23 + i] == r->base + mouse_offsets[i], "mouse API order");
    for (bad_slot = 0; bad_slot < 26; bad_slot++) {
        check(v86_start(r, (u32)bad_init, 0) == MODULE_INIT_FAILED, "reject invalid API slot");
    }
    candidate = good;
    short_table = 1;
    check(v86_start(r, (u32)bad_init, 0) == MODULE_INIT_FAILED, "reject short API");
    passed();
}
