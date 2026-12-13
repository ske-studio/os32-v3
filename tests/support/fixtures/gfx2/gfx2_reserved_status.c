#include "extended.h"
#include "reserved_caps.h"
#include "gfx2_int.h"
#include "display_provider.h"
#include "expected_red.h"
#include "wm_endpoint.h"

struct gfx2_adapter *gfx2_active(void) { __builtin_trap(); }

static GfxBackend backend;
static struct gfx2_adapter adapters[2];
static GFX2_ExtHeader command = {.code = 32, .bytes = 8};
static struct {
    u32 first;
    GFX2_ExtCaps caps;
    u32 last;
} output;
static u32 reads, writes, dispatched;
int gfx2_ext_2d(const struct gfx2_ext_caller *c, struct gfx2_adapter *a, const GFX2_ExtHeader *cmd)
{
    if (cmd != &command || a != &adapters[1]) __builtin_trap();
    dispatched++;
    return 0;
}
struct upload_input {
    GFX2_ExtHeader header;
    u32 check, fmt, w, h, refs[3][2], inputs[3][4];
};
_Static_assert(sizeof(struct upload_input) == 96, "UPLOAD size");
static struct upload_input upload;
static struct {
    GFX2_ExtHeader header;
    u32 check, body[19];
} overlay;
_Static_assert(sizeof(overlay) == 88, "SET size");

static const u8 *wire;
static u32 available, residual, tail_reads, input_reads, bad_copy, expected_origin;
static u32 waits, transfers, issues;
static const u8 pixels[] = {17, 37, 59, 83};
static u8 planes[3][4] = {{1,2,3,4}, {5,6,7,8}, {9,10,11,12}};
static const u8 initial_planes[3][4] = {{1,2,3,4}, {5,6,7,8}, {9,10,11,12}};

int ring3_call_from_user(void) { return 0; }

int caller_access_get_user(struct caller_access *out)
{
    *out = (struct caller_access){.origin = CALLER_USER, .owner = 11, .app_id = 1};
    return 1;
}

static int wait_fence(void *ctx, u32 f, u32 dl) { waits++; return OS32_ERR_IO; }
static int transfer(void *ctx, const struct gfx2_exec *ex, u32 f) { transfers++; return OS32_ERR_IO; }
static int issue(void *ctx, u32 f, u32 dl) { issues++; return OS32_ERR_IO; }
static const GfxBackendV2 device = {.fence_wait = wait_fence, .emit = transfer, .fence_emit = issue};

struct gfx2_adapter *gfx2_adapter_get(u32 id)
{
    return id < 2 ? &adapters[id] : NULL;
}

int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 len)
{
    if (wire) {
        const u32 offset = (uptr)src - (uptr)wire;
        if (c->origin != expected_origin ||
            (expected_origin == CALLER_USER ? c->owner != 11 : !wm_identity(c))) bad_copy++;
        if (offset == 0 && len == sizeof(GFX2_ExtHeader)) reads++;
        else if (offset == sizeof(GFX2_ExtHeader) && len == residual) tail_reads++;
        else if (src == pixels && len == sizeof(pixels)) {
            input_reads++;
            for (u32 i = 0; i < len; i++) ((u8 *)dst)[i] = pixels[i];
            return 1;
        } else {
            bad_copy++;
            return 0;
        }
        if (offset > available || len > available - offset) return 0;
        for (u32 i = 0; i < len; i++) ((u8 *)dst)[i] = wire[offset + i];
        return 1;
    }
    reads++;
    if (src != &command || len != sizeof(command)) return 0;
    *(GFX2_ExtHeader *)dst = command;
    return 1;
}

int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 len)
{
    if (dst == &fixture_wm) return wm_table_copy(c, dst, src, len);
    writes++;
    if (dst != &output.caps || len != sizeof(output.caps)) return 0;
    output.caps = *(const GFX2_ExtCaps *)src;
    return 1;
}

static const struct gfx_provider provider;
static unsigned queries;
static const struct gfx_provider *seen_provider;
static u32 seen_code;
static int inject_caps;

void __real_gfx2_reserved_caps(const struct gfx_provider *, u32, GFX2_ExtCaps *);
void __wrap_gfx2_reserved_caps(const struct gfx_provider *p, u32 code, GFX2_ExtCaps *caps)
{
    queries++;
    seen_provider = p;
    seen_code = code;
    __real_gfx2_reserved_caps(p, code, caps);
    if (inject_caps) *caps = (GFX2_ExtCaps){3, 5, 7, 9};
}

static int provider_routing(void)
{
    struct gfx2_ext_caller caller = {0};
    for (u32 code = GFX2_EXT_TILED_SURFACE; code <= GFX2_EXT_3D_QUERY;
         code = code == GFX2_EXT_TILED_SURFACE ? GFX2_EXT_3D_DRAW : code + 1) {
        for (inject_caps = 0; inject_caps <= 1; inject_caps++) {
            queries = writes = 0;
            output.caps = (GFX2_ExtCaps){11, 22, 33, 44};
            if (gfx2_ext_caps_for(&caller, 1, 8, code, &output.caps) ||
                queries != 1 || writes != 1 || seen_provider != &provider || seen_code != code ||
                output.caps.hw != (inject_caps ? 3u : 0u) ||
                output.caps.now_hw != (inject_caps ? 5u : 0u) ||
                output.caps.now_sw != (inject_caps ? 7u : 0u) ||
                output.caps.exact != (inject_caps ? 9u : 0u)) return 5;
        }
    }
    inject_caps = 0;
    queries = writes = 0;
    if (gfx2_ext_caps_for(&caller, 1, 8, 31, &output.caps) != OS32_ERR_INVAL ||
        queries || writes) return 5;
    EXPECTED_RED("D7a: reserved provider returns zero; wire routing and output copy verified");
    return 0;
}

static int observe(u32 id, u32 gen, int status)
{
    struct gfx2_ext_caller caller = {0};
    reads = writes = queries = 0;
    output.first = 0xbad1;
    output.last = 0xbad2;
    output.caps = (GFX2_ExtCaps){11, 22, 33, 44};
    int rc = gfx2_extended_for(&caller, id, gen, &command);
    if (rc != (status ? status : OS32_ERR_NOSYS) || reads != !status) return 1;
    rc = gfx2_ext_caps_for(&caller, id, gen, command.code, &output.caps);
    if (rc != status || writes != !status || queries != !status) return 2;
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
    adapters[1].be = &device;
    adapters[1].ctx = &backing;
    adapters[1].fence = (struct gfx2_fence_st){.issued=15, .reserved=16,
        .completed=9, .failed_upto=4, .last_sweep=2};
    static struct gfx2_adapter old_adapter;
    static __typeof__(backing) old_backing;
    __builtin_memcpy(&old_adapter, &adapters[1], sizeof(old_adapter));
    __builtin_memcpy(&old_backing, &backing, sizeof(old_backing));
    for (u32 code = 1; code <= 2; code++) {
        command = (GFX2_ExtHeader){code, 8};
        if (gfx2_extended_for(&caller, 1, 8, &command) != OS32_ERR_INVAL) return 1;
        command.bytes = code == 1 ? 92 : 68;
        if (gfx2_extended_for(&caller, 1, 8, &command) || dispatched != code) return 1;
        if (gfx2_ext_caps_for(&caller, 1, 8, code, &output.caps) || output.caps.hw ||
            output.caps.now_hw || output.caps.now_sw != 1 || output.caps.exact != 1) return 2;
    }
    const u32 lengths[] = {8, 412};
    for (u32 i = 0; i < 2; i++) {
        command = (GFX2_ExtHeader){GFX2_EXT_MPEG_BLOCK, lengths[i]};
        GFX2_ExtHeader saved = command;
        reads = 0;
        int want = i ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
        if (gfx2_extended_for(&caller, 1, 8, &command) != want || reads != 1 ||
            dispatched != 2 || transfers || issues || waits ||
            !unchanged(&old_adapter, &adapters[1], sizeof(old_adapter)) ||
            !unchanged(&old_backing, &backing, sizeof(old_backing)) ||
            !unchanged(&saved, &command, sizeof(saved))) return 4;
    }
    for (u32 code = 3; code <= 42; code = code == 3 ? 7 : code == 7 ? 32 : code + 1) {
        command = (GFX2_ExtHeader){code, 8};
        if (code == 3 || code == 7) {
            if (gfx2_extended_for(&caller, 1, 8, &command) != OS32_ERR_INVAL) return 1;
            command.bytes = code == 3 ? 96 : 148;
        }
        GFX2_ExtHeader saved = command;
        if (gfx2_extended_for(&caller, 1, 8, &command) != OS32_ERR_NOSYS ||
            transfers || issues || waits ||
            !unchanged(&old_adapter, &adapters[1], sizeof(old_adapter)) ||
            !unchanged(&old_backing, &backing, sizeof(old_backing)) ||
            !unchanged(&saved, &command, sizeof(saved))) return 4;
    }
    return 0;
}

static void reset_access(u32 origin, const void *cmd, u32 size, u32 body)
{
    expected_origin = origin;
    wire = cmd;
    available = size;
    residual = body;
    reads = tail_reads = input_reads = bad_copy = waits = transfers = issues = 0;
}

static int overlay_length(void)
{
    const u32 origins[] = {CALLER_USER, CALLER_TRUSTED};
    for (u32 i = 0; i < 2; i++) {
        for (u32 code = GFX2_EXT_OVERLAY_SET; code <= GFX2_EXT_OVERLAY_OFF; code++) {
            const u32 size = code == GFX2_EXT_OVERLAY_SET ? 88 : 16;
            const u32 lengths[] = {8, size - 1, size, size};
            for (u32 check = 0; check < 2; check++) {
                for (u32 n = 0; n < 4; n++) {
                    overlay.header = (GFX2_ExtHeader){code, lengths[n]};
                    overlay.check = check;
                    reset_access(origins[i], &overlay, n == 3 ? size - 1 : size, size - 8);
                    struct gfx2_fence_st before = adapters[1].fence;
                    int rc = extension_call(origins[i], 1, 8, &overlay.header);
                    if (rc != (n == 0 ? OS32_ERR_NOSYS : OS32_ERR_INVAL) ||
                        reads != 1 || tail_reads || input_reads || bad_copy ||
                        waits || transfers || issues ||
                        !unchanged(&before, &adapters[1].fence, sizeof(before))) return 7;
                }
            }
        }
    }
    wire = NULL;
    EXPECTED_RED("5a: SET 88 B and OFF 16 B reject check=0/1 while the 8-byte reservations return NOSYS");
    return 0;
}

static int upload_boundary(void)
{
    upload = (struct upload_input){.header = {GFX2_EXT_VIDEO_UPLOAD, sizeof(upload)},
        .fmt = 1, .w = 2, .h = 1, .refs = {{1024, 1}},
        .inputs = {{(u32)pixels, 0, 4, 4}}};
    adapters[1].ctx = planes;
    adapters[1].be = &device;
    const u32 origins[] = {CALLER_USER, CALLER_TRUSTED};
    for (u32 i = 0; i < 2; i++) {
        for (u32 size = sizeof(upload) - 1; size <= sizeof(upload); size++) {
            reset_access(origins[i], &upload, size, sizeof(upload) - sizeof(upload.header));
            struct gfx2_fence_st before = adapters[1].fence;
            int rc = extension_call(origins[i], 1, 8, &upload.header);
            if (rc != OS32_ERR_NOSYS || reads != 1 || tail_reads || input_reads || bad_copy ||
                waits || transfers || issues ||
                !unchanged(&before, &adapters[1].fence, sizeof(before)) ||
                !unchanged(planes, initial_planes, sizeof(planes))) return 6;
        }
    }
    wire = NULL;
    EXPECTED_RED("4c: full and truncated UPLOAD both reject after the header; no transfer or issue");
    return 0;
}

static int test(void)
{
    if (open_wm()) return 6;
    adapters[0].provider = adapters[1].provider = &provider;
    adapters[0].v1 = adapters[1].v1 = &backend;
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
    if (!rc) rc = provider_routing();
    if (!rc) rc = overlay_length();
    return rc ? rc : upload_boundary();
}

void _start(void)
{
    int rc = test();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
