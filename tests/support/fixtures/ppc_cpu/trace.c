/* Fixed-width records keep the host probe independent of a 32-bit host libc. */
#include "kboot_detach.h"
#include "kernel_hpt.c"

struct trace_event {
    char op[20];
    u32 a, b, c;
};

static u32 version, hid;
static void *stopped[5];
static int expect_stop;

static void emit(const struct trace_event *ev)
{
    unsigned syscall = 4;
    __asm__ volatile("int $0x80" : "+a"(syscall) : "b"(1), "c"(ev), "d"(sizeof(*ev)) : "memory");
}

#define TRACE(...) emit(&(const struct trace_event){__VA_ARGS__})

static void __attribute__((noreturn)) finish(int status)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(status));
    __builtin_unreachable();
}

u32 ppc_read_pvr(void) { TRACE("mfpvr", version); return version; }
u32 ppc_read_hid0(void) { TRACE("mfhid0", hid); return hid; }
void ppc_write_hid0(u32 value) { hid = value; TRACE("mthid0", value); }
void ppc_sync(void) { TRACE("sync"); }
void ppc_isync(void) { TRACE("isync"); }
void ppc_stop(void)
{
    if (expect_stop) __builtin_longjmp(stopped, 1);
    finish(1);
}
void ppc_cpu_test_stream_stop(void) { TRACE("dssall"); }
void ppc_cpu_test_spr(u32 n, u32 value) { TRACE("mtspr", n, value); }
void ppc_cpu_test_sr(u32 n, u32 value) { TRACE("mtsr", n, value); }
void ppc_tlb_flush_all(void) { TRACE("ppc_tlb_flush_all"); }
void ppc_bat_reset(u32 count) { TRACE("ppc_bat_reset", count); }
void ppc_bat_set(u32 n, u32 lower, u32 upper) { TRACE("ppc_bat_set", n, lower, upper); }

volatile u32 kctx_irq_depth;
int ppc_irq_enabled(void) { return 1; }
void ppc_enable(void) { finish(1); }
void ppc_cpu_nap(void) { TRACE("nap"); }
void ppc_eieio(void) { TRACE("eieio"); }
void ppc_tlbsync(void) { TRACE("tlbsync"); }
void ppc_hpt_write(volatile u32 *word, u32 value) { *word = value; TRACE("pte"); }
void ppc_hpt_tlbie(u32 va) { TRACE("tlbie", va); }
unsigned ofw_detach(void) { TRACE("detach"); return 17; }
void pm_kernel_takeover(const struct pm_kboot_info *info)
{
    if (info->of_calls_at_detach != 17) finish(1);
    TRACE("takeover");
    __builtin_longjmp(stopped, 1);
}

static void check_stops(void)
{
    static struct pm_kboot_info info;
    static u32 slot;
    if (!__builtin_setjmp(stopped)) pm_kboot_detach(&info);
    hpt = &slot;
    hpt_delete(0);
    arch_cpu_idle();
}

static void old_pairs(void)
{
    const u32 versions[] = {0x80000201, 0x80010302};
    for (unsigned i = 0; i < 2; ++i) {
        u32 raw;
        version = versions[i];
        hid = PPC_HID_SLEEP | PPC_HID_STEN;
        TRACE("product");
        int old_pair = ppc_cpu_identify(&raw);
        ppc_boot_cpu_init(old_pair, raw, 0);
        ppc_cpu_load_segments();
        ppc_cpu_load_sdr1(0x0020000f);
        ppc_cpu_power_apply(raw, 0);
        ppc_cpu_power_apply(raw, 1);
        TRACE("standalone");
        hid = PPC_HID_SLEEP | PPC_HID_STEN;
        ppc_cpu_setup();
    }
}

static void new_pairs(void)
{
    const u32 versions[] = {0x000c0209, 0x000c0000, 0x800c1104, 0x800cffff};
    const u32 seeds[] = {0, ~0u, 0x12645678};
    for (unsigned i = 0; i < sizeof(versions)/sizeof(versions[0]); ++i) {
        version = versions[i];
        u32 raw;
        int old_pair = ppc_cpu_identify(&raw);
        if (old_pair || raw != version) finish(1);
        ppc_7400_setup();
        check_stops();
        for (unsigned j = 0; j < sizeof(seeds)/sizeof(seeds[0]); ++j) {
            hid = seeds[j];
            TRACE("BAT");
            ppc_boot_cpu_init(old_pair, raw, 0);
            if (hid != ((seeds[j] & ~0x00600000u) | 0x00900000u)) finish(1);
        }
    }
}

static void unknown_pairs(void)
{
    const u32 versions[] = {0x00080000, 0xffffffff};
    for (unsigned i = 0; i < 2; ++i) {
        version = versions[i];
        u32 raw;
        int old_pair = ppc_cpu_identify(&raw);
        expect_stop = 1;
        if (!__builtin_setjmp(stopped)) {
            ppc_boot_cpu_init(old_pair, raw, 0);
            finish(1);
        }
        expect_stop = 0;
    }
}

void _start(void)
{
    old_pairs();
    TRACE("new");
    new_pairs();
    unknown_pairs();
    finish(0);
}
