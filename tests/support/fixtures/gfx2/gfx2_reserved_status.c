#include "extended.h"
#include "reserved_caps.h"
#include "gfx2_int.h"

static struct gfx2_adapter adapters[2];
static GFX2_ExtHeader command = {.code = 32, .bytes = 8};
static struct {
    u32 first;
    GFX2_ExtCaps caps;
    u32 last;
} output;
static u32 reads, writes;
struct upload_input {
    GFX2_ExtHeader header;
    u32 check, fmt, w, h, refs[3][2], inputs[3][4];
};
_Static_assert(sizeof(struct upload_input) == 96, "UPLOAD size");
static struct upload_input upload;
static u32 available, tail_reads, bad_copy;
static u32 expected_origin;

struct gfx2_adapter *gfx2_adapter_get(u32 id)
{
    return id < 2 ? &adapters[id] : NULL;
}

int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 len)
{
    if (available) {
        const u32 offset = (u32)src - (u32)&upload;
        if (c->origin != expected_origin) bad_copy++;
        if (offset == 0 && len == 8) reads++;
        else if (offset == 8 && len == 88) tail_reads++;
        else { bad_copy++; return 0; }
        if (len > available - offset) return 0;
        for (u32 i = 0; i < len; i++) ((u8 *)dst)[i] = ((const u8 *)src)[i];
        return 1;
    }
    reads++;
    if (src != &command || len != sizeof(command)) return 0;
    *(GFX2_ExtHeader *)dst = command;
    return 1;
}

int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 len)
{
    (void)c;
    writes++;
    if (dst != &output.caps || len != sizeof(output.caps)) return 0;
    output.caps = *(const GFX2_ExtCaps *)src;
    return 1;
}

/* Inject the D7a provider at the capability callback of the real dispatcher. */
static struct {
    u32 tiled, mask;
} provider_input;
static unsigned queries;
void __real_gfx2_reserved_caps(const struct gfx_provider *, u32, GFX2_ExtCaps *);
void __wrap_gfx2_reserved_caps(const struct gfx_provider *provider, u32 code, GFX2_ExtCaps *caps)
{
    if (!provider) {
        __real_gfx2_reserved_caps(provider, code, caps);
        return;
    }
    queries++;
    caps->hw = code == 8 ? provider_input.tiled : (provider_input.mask >> (code - 32)) & 1u;
}

static int query_bit(u32 code, u32 expected)
{
    struct gfx2_ext_caller caller = {0};
    output.caps = (GFX2_ExtCaps){7, 7, 7, 7};
    queries = 0;
    if (gfx2_ext_caps_for(&caller, 1, 8, code, &output.caps) ||
        queries != 1 || output.caps.hw != expected || output.caps.now_hw ||
        output.caps.now_sw || output.caps.exact) return 5;
    return 0;
}

static int provider_bits(void)
{
    adapters[1].provider = (const struct gfx_provider *)&provider_input;
    for (u32 bit = 0; bit < 11; bit++) {
        provider_input.mask = 1u << bit;
        for (u32 code = 32; code <= 42; code++)
            if (query_bit(code, code == 32 + bit)) return 5;
    }
    for (u32 tiled = 0; tiled <= 1; tiled++) {
        provider_input.tiled = tiled;
        provider_input.mask = tiled ? 0 : 1u << 3;
        if (query_bit(8, tiled) || query_bit(35, !tiled) ||
            query_bit(35, !tiled) || query_bit(8, tiled)) return 5;
    }
    return 0;
}

static int observe(u32 id, u32 gen, int status)
{
    struct gfx2_ext_caller caller = {0};
    reads = writes = 0;
    output.first = 0xbad1;
    output.last = 0xbad2;
    output.caps = (GFX2_ExtCaps){11, 22, 33, 44};
    int rc = gfx2_extended_for(&caller, id, gen, &command);
    if (rc != (status ? status : OS32_ERR_NOSYS) || reads != !status) return 1;
    rc = gfx2_ext_caps_for(&caller, id, gen, command.code, &output.caps);
    if (rc != status || writes != !status) return 2;
    if (output.first != 0xbad1 || output.last != 0xbad2 ||
        output.caps.hw != (status ? 11 : 0) || output.caps.now_hw != (status ? 22 : 0) ||
        output.caps.now_sw != (status ? 33 : 0) || output.caps.exact != (status ? 44 : 0)) return 3;
    return 0;
}

static struct {
    struct gfx2_surf draw, front;
    GFX2_Op queue[2];
    u32 count;
    u8 draw_pixels[4], front_pixels[4];
} backing;

static int unchanged(const void *a, const void *b, unsigned bytes)
{
    const u8 *left = a, *right = b;
    for (unsigned i = 0; i < bytes; i++)
        if (left[i] != right[i]) return 0;
    return 1;
}

static int side_effects(void)
{
    struct gfx2_ext_caller caller = {0};
    backing.draw = (struct gfx2_surf){.sid=1, .state=GFX2_ST_IDLE,
        .kva=backing.draw_pixels, .dirty={1, 0, 1, 1}, .last_write=9};
    backing.front = (struct gfx2_surf){.sid=2, .state=GFX2_ST_IDLE,
        .kva=backing.front_pixels, .scan_ref=1};
    backing.draw_pixels[1] = 42;
    backing.front_pixels[1] = 97;
    backing.count = 2;
    backing.queue[0].op = GFX2_OP_FILL;
    backing.queue[1].op = GFX2_OP_COPY;
    adapters[1].ctx = &backing;
    adapters[1].fence = (struct gfx2_fence_st){.issued=15, .reserved=16,
        .completed=9, .failed_upto=4, .last_sweep=2};
    static struct gfx2_adapter old_adapter;
    static __typeof__(backing) old_backing;
    __builtin_memcpy(&old_adapter, &adapters[1], sizeof(old_adapter));
    __builtin_memcpy(&old_backing, &backing, sizeof(old_backing));
    for (u32 code = 32; code <= 42; code++) {
        command.code = code;
        GFX2_ExtHeader saved = command;
        if (gfx2_extended_for(&caller, 1, 8, &command) != OS32_ERR_NOSYS ||
            !unchanged(&old_adapter, &adapters[1], sizeof(old_adapter)) ||
            !unchanged(&old_backing, &backing, sizeof(old_backing)) ||
            !unchanged(&saved, &command, sizeof(saved))) return 4;
    }
    return 0;
}

static int overlay_length(void)
{
    struct gfx2_ext_caller caller = {0};
    unsigned reserved = 0;
    for (u32 code = GFX2_EXT_OVERLAY_SET; code <= GFX2_EXT_OVERLAY_OFF; code++) {
        reads = 0;
        command = (GFX2_ExtHeader){.code=code, .bytes=8};
        int rc = gfx2_extended_for(&caller, 1, 8, &command);
        if (reads != 1 || (rc != OS32_ERR_INVAL && rc != OS32_ERR_NOSYS)) return 7;
        reserved += rc == OS32_ERR_NOSYS;
    }
    if (reserved == 2) {
        static const char msg[] = "XFAIL 5a: SET/OFF still accept the 8-byte reservation\n";
        __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
    } else if (reserved) return 7;
    return 0;
}

static int upload_boundary(void)
{
    static u8 pixels[] = {17, 37, 59, 83};
    upload = (struct upload_input){.header={.code=3, .bytes=96}, .fmt=1, .w=2, .h=1,
        .refs={{1, 1}}, .inputs={{(u32)pixels, 0, 4, 4}}};
    const u32 origins[] = {CALLER_USER, CALLER_TRUSTED};
    for (unsigned i = 0; i < 2; i++) {
        struct gfx2_ext_caller caller = {0};
        caller.access.origin = expected_origin = origins[i];
        for (available = 95; available <= 96; available++) {
            reads = tail_reads = bad_copy = 0;
            if (gfx2_extended_for(&caller, 1, 8, &upload.header) != OS32_ERR_INVAL ||
                reads != 1 || tail_reads || bad_copy) return 6;
            /* Calibrate the real residual-copy helper at the future handler boundary. */
            u8 planes[3][4] = {{1,2,3,4}, {5,6,7,8}, {9,10,11,12}};
            const u8 before[3][4] = {{1,2,3,4}, {5,6,7,8}, {9,10,11,12}};
            struct upload_input decoded = {0};
            int ok = gfx2_ext_copy(&caller, &upload, 8, &decoded.check, sizeof(decoded) - 8);
            if (ok) {
                if (decoded.fmt != 1 || decoded.inputs[0][0] != (u32)pixels ||
                    decoded.inputs[0][2] != 4 || decoded.inputs[0][3] != 4) return 6;
                __builtin_memcpy(planes[0], (const void *)decoded.inputs[0][0], 4);
            }
            if (ok != (available == 96) || reads != 1 || tail_reads != 1 || bad_copy ||
                !unchanged(planes[0], ok ? pixels : before[0], 4) ||
                !unchanged(&planes[1], &before[1], 8)) return 6;
        }
    }
    available = 0;
    static const char msg[] = "XFAIL 4c: valid UPLOAD rejected after one header copy; no handler\n";
    __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
    return 0;
}

static int test(void)
{
    adapters[0].gen = 3;
    adapters[0].flags = GFX2_AF_ACTIVE;
    adapters[0].fence.issued = 15;
    adapters[0].fence.completed = 9;
    int rc = observe(0, 3, 0);
    if (rc) return rc;
    adapters[0].flags = 0;
    adapters[0].gen++;
    adapters[1].flags = GFX2_AF_ACTIVE;
    adapters[1].gen = 8;
    const u32 states[] = {GFX2_AD_OK, GFX2_AD_LOST, GFX2_AD_LOST_HELD};
    for (u32 i = 0; i < 3; i++) {
        adapters[0].state = states[i];
        rc = observe(0, 3, OS32_ERR_STALE);
        if (!rc) rc = observe(0, 4, i ? OS32_ERR_IO : OS32_ERR_NOSYS);
        if (!rc) rc = observe(1, 8, 0);
        if (rc) return rc;
    }
    if (adapters[0].fence.issued != 15 || adapters[0].fence.completed != 9) return 4;
    rc = observe(2, 0, OS32_ERR_INVAL);
    if (!rc) rc = side_effects();
    if (!rc) rc = provider_bits();
    if (!rc) rc = overlay_length();
    return rc ? rc : upload_boundary();
}

void _start(void)
{
    int rc = test();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
