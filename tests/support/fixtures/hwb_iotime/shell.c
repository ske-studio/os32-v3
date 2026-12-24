#include "hwb.h"
#include "../fail.h"
#include "script.h"

i32 hwb_access(void *, u32);
static struct hwb_state s;
static struct hwb_program program;
static char source[sizeof script];
static int calls, nosys, ports, ids, logged, port_log, ok, mismatch;
static u32 command, bar;

u32 platform_hwb_iotime(struct hw_time_req *t)
{
    if (nosys) return HW_NOSYS;
    if (t->kind) ids++;
    else ports++;
    t->cycles = 202;
    t->base = 11;
    t->req.value = t->arg;
    t->sum = 99 + (mismatch && t->kind == HW_TIME_REP);
    return HW_OK;
}
u32 pci_hwb_read(u32 bdf, u32 offset, u32 width, u32 *v)
{
    if (bdf != HW_BDF(0,11,0)) FAIL("pci_device");
    *v = offset == 0 ? 0x12298086 : offset == 4 ? command : offset == 0x14 ? bar : 0;
    return HW_OK;
}
u32 pci_hwb_write(u32 b, u32 a, u32 w, u32 v) { FAIL("pci_write"); }
int hwb_probe_parse(const char *p, u32 a, u32 b, struct probe_wire *w) { FAIL("probe"); }
enum hwb_rc hwb_probe_execute(struct hwb_state *p, const struct hwb_instruction *i) { FAIL("execute"); }
static int access(void *ctx, struct hw_req *r)
{
    calls++;
    return hwb_access(r, r->action == HW_IOTIME ? 52 : 32);
}
static int point(void *ctx, u32 *flag) { *flag = 0; return 0; }
static int contains(const char *p, const char *word)
{
    for (; *p; p++) {
        u32 n = 0;
        while (word[n] && word[n] == p[n]) n++;
        if (!word[n]) return 1;
    }
    return 0;
}
static void line(void *ctx, const char *p)
{
    if (contains(p, "phase=end op=identtime drive=1 word=255 rep=1 val=0x00FF cyc=202 base=11 sum=0x00000063 dest=t index=1 rc=OK")) logged++;
    if (contains(p, "phase=end op=iotime8 addr=0xFFFF val=0x01 count=1 cyc=202 base=11 sum=0x00000063 dest=t index=0 rc=OK")) port_log++;
    if (contains(p, "IDE_TIME_OK")) ok = contains(p, "val=0x1 ") ? 1 : 0;
}
static int load(void *ctx, const char *path, char *buf, u32 cap, u32 *n)
{
    *n = sizeof script - 1;
    for (u32 i = 0; i < *n; i++) buf[i] = script[i];
    return 0;
}
static const struct hwb_backend backend = {.access=access, .point=point, .line=line, .read_file=load};
static void run(u32 mode, int expected)
{
    struct hwb_initial initial = {"mode", mode};
    hwb_init(&s, &backend);
    ports = ids = 0;
    ok = -1;
    if (hwb_run(&s, &program, source, sizeof source, "", &initial, 1)) FAIL("script");
    if (ports != expected || ids != (mismatch ? 2 : 24) || ok != !mismatch) FAIL("results");
}
#define CMD(text) hwb_command(&s, text, sizeof(text)-1)
void _start(void)
{
    hwb_init(&s, &backend);
    if (CMD("dim t 5")) FAIL("array");
    if (CMD("iotime8 port 1 1 -> t[2]") != HWB_ARG || calls) FAIL("dest_bounds");
    if (CMD("identtime 0 0 -> v") != HWB_ARG || calls) FAIL("scalar");
    if (CMD("iotime16 port 65534 (255+1) -> t[0]") ||
        CMD("iotime8 port 65535 1 -> t[0]") ||
        CMD("identtime 1 255 rep -> t[1]") || logged != 1 || port_log != 1) FAIL("log");
    u32 *v = s.array_values;
    if (v[1] != 202 || v[2] != 11 || v[3] != 255 || v[4] != 99) FAIL("order");
    if (CMD("iotime32 port 0 0 -> t[0]") != HWB_ARG ||
        CMD("iotime8 port 0 257 -> t[0]") != HWB_ARG ||
        CMD("identtime 2 0 -> t[0]") != HWB_ARG ||
        CMD("identtime 0 256 -> t[0]") != HWB_ARG) FAIL("args");
    struct hw_time_req good = {.req={HW_VERSION,HW_IOTIME,HW_IO,2}, .arg=1};
    if (!hwb_access(&good, 51) || !hwb_access(&good, 53)) FAIL("size");
#define BAD(field, val) do { struct hw_time_req t = good; t.field = val; \
    if (hwb_access(&t, 52) || t.req.status != HW_ARG) FAIL("wire"); } while (0)
    BAD(req.space, HW_PHYS); BAD(req.bdf, 1); BAD(req.value, 1); BAD(req.status, 2);
    BAD(kind, 3); BAD(req.width, 3); BAD(req.addr, 65535); BAD(req.addr, 65536);
    good.kind = HW_TIME_IDENT;
    BAD(req.width, 1); BAD(req.width, 4);
    nosys = 1;
    if (hwb_exit_status(CMD("identtime 0 0 -> t[0]")) != 3) FAIL("nosys");
    nosys = 0;
    run(0, 9);
    bar = 0x1001; run(1, 9);
    command = 1; run(1, 12);
    bar = 1; run(1, 9);
    bar = 0x1000; run(1, 9);
    mismatch = 1; run(0, 9);
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
