#include "kprintf.h"
#include "gfx2_int.h"
#include "extended.h"
#include "os32_kapi_shared.h"
#ifdef __PPC__
#include "exec_arch.h"
#include "kapi_call.h"
#include "ppc_frame.h"
#endif

_Static_assert(__builtin_offsetof(KernelAPI, gfx2_submit) == 8 + 4 * 274, "submit slot");
_Static_assert(__builtin_types_compatible_p(__typeof__(((KernelAPI *)0)->gfx2_submit),
               int (*)(u32, const GFX2_Op *, u32, u32, u32 *, u32 *)), "submit type");

static u32 words[2] = {0xcafebabe, 0x1234abcd};
static GFX2_ExtCaps caps;
static GFX2_ExtHeader cmd;
static struct gfx2_adapter adapter = {.gen = 17, .flags = GFX2_AF_ACTIVE};

int ring3_user_range_ok(u32 p, u32 n) { return p == (u32)&cmd && n == sizeof(cmd); }
int ring3_user_ranges_writable(u32 va, u32 la, u32 vb, u32 lb)
{
    if (va == (u32)&caps) return la == sizeof(caps) && !vb && !lb;
    return va == (u32)words && la == 4 &&
           ((!vb && !lb) || (vb == (u32)(words + 1) && lb == 4));
}
void ring3_fault_kill(void) { __builtin_trap(); }
struct gfx2_adapter *gfx2_adapter_get(u32 a) { return a == 3 ? &adapter : 0; }
int caller_access_get_user(struct caller_access *out) { out->origin = CALLER_USER; return 1; }
int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 len)
{
    if (c->origin != CALLER_USER || src != &cmd || len != sizeof(cmd)) return 0;
    *(GFX2_ExtHeader *)dst = cmd;
    return 1;
}
int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 len)
{
    if (c->origin != CALLER_USER || dst != &caps || len != sizeof(caps)) return 0;
    caps = *(const GFX2_ExtCaps *)src;
    return 1;
}
int kapi_osri_show(const char *path, u32 duration) { return path ? (int)duration : OS32_ERR_INVAL; }

static KernelAPI table;
static int initialize(KernelAPI *kapi)
{

#include "exec_kapi_init.inc"
#include "slot_addresses.inc"
    return 0;
}

static int extended(int query, u32 code)
{
#ifdef __PPC__
    struct ppc_frame frame = {0};
    struct arch_syscall call = {.native = &frame};
    struct kapi_arg_source src;
    struct kapi_values values;
    frame.gpr[0] = query ? 360 : 359;
    frame.gpr[3] = 3;
    frame.gpr[4] = 17;
    frame.gpr[5] = query ? code : (u32)&cmd;
    frame.gpr[6] = (u32)&caps;
    arch_kapi_source(&src, &call);
    unsigned count = query ? 4 : 3;
    if (!arch_kapi_read_block(&src, 0, count, &values)) return 99;
    return arch_kapi_invoke(query ? (void *)table.gfx2_ext_caps : (void *)table.gfx2_extended,
                            &values, count);
#else
    return query ? table.gfx2_ext_caps(3, 17, code, &caps) : table.gfx2_extended(3, 17, &cmd);
#endif
}

int probe(void)
{
    if (initialize(&table)) return 7;
    if (table.gfx2_surface_free_ref(1, 2, 3, 4, words) != OS32_ERR_NOSYS ||
        words[0] != 0xcafebabe) return 1;
    if (table.gfx2_display_enter(0, words, words + 1) != OS32_ERR_NOSYS ||
        words[0] != 0xcafebabe || words[1] != 0x1234abcd) return 2;
    if (table.gfx2_display_enter(0, words, words) != OS32_ERR_INVAL) return 3;
    const u32 lengths[] = {0, 7, 8, 9, U32_MAX};
    for (u32 code = 1; code <= 43; code++) {
        int reserved = code <= 7 || (code >= 32 && code <= 42);
        for (u32 i = 0; i < 5; i++) {
            cmd = (GFX2_ExtHeader){code, lengths[i]};
            int want = reserved && lengths[i] == 8 ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
            if (extended(0, code) != want) return 4;
        }
        caps = (GFX2_ExtCaps){11, 22, 33, 44};
        if (reserved || code == 8) {
            if (extended(1, code) || caps.hw || caps.now_hw || caps.now_sw || caps.exact) return 5;
        } else if (extended(1, code) != OS32_ERR_INVAL || caps.hw != 11 ||
                   caps.now_hw != 22 || caps.now_sw != 33 || caps.exact != 44) return 6;
    }
    return 0;
}
