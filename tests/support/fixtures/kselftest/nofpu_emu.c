#include "x87.h"
#include "x87_emu.h"
#include "appslot.h"
#include "paging.h"
#include "gdt.h"
#include "../fm_control/check.h"

static struct addrspace space;
static AppSlot slot = {.as = &space};
int appslot_cur(void) { return 0; }
AppSlot *appslot_get(int id) { return &slot; }
bool x87_emu_test_eligible(const struct addrspace *as) { return true; }
int as_access_page(const struct addrspace *as, u32 va, int write, u32 *pa)
{
    *pa = va;
    return 1;
}

static struct x87_emu_trap trap = {
    .segment = {[X87_CS] = USER_CS, [X87_DS] = USER_DS, [X87_SS] = USER_DS}
};

static void step(const u8 *code, unsigned size, int resume, const char *message)
{
    trap.eip = (u32)code;
    if (!resume) {
        /* The #NM wrapper maps all failures to zero. Check the cause too. */
        struct arch_fp_context saved;
        struct x87_emu_state state;
        arch_fp_save(&saved);
        arch_fp_restore(&saved);
        x87_emu_state_decode(&state, (const u8 *)&saved, false, false);
        enum x87_emu_result reason = code[0] == 0x9b ? X87_EMU_PENDING_MF : X87_EMU_UNSUPPORTED;
        check(x87_emu_dispatch(&trap, &space, &state) == reason, "nofpu: cause\n");
    }
    check(x87_emulate_nm(&trap) == resume, message);
    check(trap.eip == (u32)code + (resume ? size : 0), "nofpu: EIP\n");
}

#define STEP(ok, ...) step((const u8[]){__VA_ARGS__}, sizeof((u8[]){__VA_ARGS__}), ok, "nofpu: resume " #__VA_ARGS__ "\n")

typedef struct { u8 bytes[10]; } Ext;

static void dump(const u8 *p, unsigned n)
{
    char buf[24];
    unsigned i = 0;
    while (n) {
        unsigned v = p[--n];
        buf[i++] = "0123456789abcdef"[v >> 4];
        buf[i++] = "0123456789abcdef"[v & 15];
    }
    buf[i++] = 32;
    unsigned call = 4;
    __asm__ volatile("int $0x80" : "+a"(call) : "b"(2), "c"(buf), "d"(i) : "memory");
}

static void equal(const void *a, const void *b, unsigned size, const char *name)
{
    for (unsigned i = 0; i < size; ++i) {
        if (((const u8 *)a)[i] == ((const u8 *)b)[i]) continue;
        dump(a, size); dump(b, size);
        check(0, name);
    }
}

static void begin(u16 cw)
{
    arch_fp_init();
    trap.gpr[X87_EAX] = (u32)&cw;
    STEP(1, 0xd9, 0x28); /* fldcw [eax] */
}

static void compare(unsigned long long value, u16 cw)
{
    const u32 three = 0x40400000;
    Ext ref, out;
    begin(cw);

    trap.gpr[X87_EAX] = (u32)&value - 8;
    trap.gpr[X87_EDX] = (u32)&three - 12;
    trap.gpr[X87_ECX] = 2;
    trap.gpr[X87_EDI] = (u32)&out - 256;
    /* QEMU can round FLDL at PC=24. Load at full precision before FLDCW.
     * [eax+8], [edx+ecx*4+4], [edi+256] */
#define LOAD() STEP(1, 0xdd, 0x40, 8)
#define STORE() STEP(1, 0xdb, 0xbf, 0, 1, 0, 0)
#define ARITH(op, modrm) do { \
    __asm__ volatile("fninit; fldl %2; fldcw %1; " op " %3; fstpt %0" \
                     : "=m"(ref) : "m"(cw), "m"(value), "m"(three)); \
    LOAD(); STEP(1, 0xd8, modrm, 0x8a, 4); STORE(); \
    equal(&ref, &out, 10, "nofpu: " op "\n"); \
} while (0)
    ARITH("fadds", 0x44);
    ARITH("fsubs", 0x64);
    ARITH("fmuls", 0x4c);
    ARITH("fdivs", 0x74);

    __asm__ volatile("fninit; fldl %2; fldcw %1; fsqrt; fstpt %0"
                     : "=m"(ref) : "m"(cw), "m"(value));
    LOAD(); STEP(1, 0xd9, 0xfa); STORE();
    equal(&ref, &out, 10, "nofpu: sqrt\n");

    u16 sw;
    __asm__ volatile("fninit; fldl %1; fcomps %2; fnstsw %%ax"
                     : "=a"(sw) : "m"(value), "m"(three));
    LOAD(); STEP(1, 0xd8, 0x5c, 0x8a, 4); STEP(1, 0xdf, 0xe0);
    check(!((sw ^ trap.gpr[X87_EAX]) & 0x7d00), "nofpu: compare/TOP\n");
    trap.gpr[X87_EAX] = (u32)&value - 8;

#define CONVERT(op, esc, modrm, bytes) do { \
    __asm__ volatile("fninit; fldl %2; fldcw %1; " op " %0" \
                     : "=m"(ref) : "m"(cw), "m"(value)); \
    LOAD(); STEP(1, esc, modrm, 0, 1, 0, 0); \
    equal(&ref, &out, bytes, "nofpu: " op "\n"); \
} while (0)
    CONVERT("fistpl", 0xdb, 0x9f, 4);
    CONVERT("fstps", 0xd9, 0x9f, 4);
    CONVERT("fstpl", 0xdd, 0x9f, 8);

    /* Load the 80-bit result, exchange with a single and pop both. */
    Ext input;
    __asm__ volatile("fninit; fldl %1; fstpt %0" : "=m"(input) : "m"(value));
    __asm__ volatile("fninit; fldt %1; flds %2; fxch; fstpt %0; fstp %%st(0)"
                     : "=m"(ref) : "m"(input), "m"(three));
    trap.gpr[X87_EAX] = (u32)&input;
    STEP(1, 0xdb, 0x28); STEP(1, 0xd9, 0x44, 0x8a, 4);
    STEP(1, 0xd9, 0xc9); STORE();
    equal(&ref, &out, 10, "nofpu: exchange\n");

    STEP(1, 0xd9, 0x9f, 0, 1, 0, 0);
    equal(&three, &out, 4, "nofpu: pop\n");

    i32 integer = (i32)(value >> 32);
    __asm__ volatile("fninit; fildl %1; fstpt %0" : "=m"(ref) : "m"(integer));
    trap.gpr[X87_EAX] = (u32)&integer;
    STEP(1, 0xdb, 0x00); STORE();
    equal(&ref, &out, 10, "nofpu: integer\n");
}

int main(void)
{
    static const unsigned long long values[] = {
        0, 0x3ff0000000000000ULL, 0xbff0000000000000ULL,
        0x7fefffffffffffffULL, 0xffefffffffffffffULL, 0x0010000000000000ULL,
        1, 0x7ff0000000000000ULL, 0x7ff8000000000123ULL, 0xbff8000080000000ULL
    };
    for (unsigned rc = 0; rc < 4; ++rc)
        for (unsigned pc = 0; pc < 4; ++pc)
            if (pc != 1)
                for (unsigned i = 0; i < sizeof(values)/sizeof(values[0]); ++i)
                    compare(values[i], 0x7f | (pc << 8) | (rc << 10));

    begin(0x37b);
    STEP(1, 0xd9, 0xe8); /* fld1 */
    STEP(1, 0xd9, 0xee); /* fldz */
    STEP(1, 0xde, 0xf9); /* fdivp */
    STEP(0, 0x9b);       /* pending #MF */
    begin(0x37f);
    STEP(1, 0xd9, 0xe8);
    STEP(0, 0xd9, 0xfe); /* fsin */
    Ext bcd = {{1}};
    trap.gpr[X87_EAX] = (u32)&bcd;
    STEP(0, 0xdf, 0x20); /* fbld */
    STEP(0, 0xdf, 0x30); /* fbstp */
    passed();
}
