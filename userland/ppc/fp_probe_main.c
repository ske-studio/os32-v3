/* PowerPC USER register contract in docs/design/arch/ppc/README.md.
 * Keep this driver soft-float so the first snapshot sees the entry state. */
#include <stdio.h>
#include "os32api.h"
#include "os32/os32_cpu.h"

struct image { unsigned words[200]; } __attribute__((aligned(16)));
extern void ppc_fp_load(const struct image *);
extern void ppc_fp_store(struct image *);
extern void ppc_fp_denormal(void);

static void pattern(struct image *p, unsigned seed)
{
    for (unsigned i = 0; i < 32; ++i) {
        p->words[2*i] = 0x3ff00000 + seed + i;
        p->words[2*i+1] = seed + i + 1;
    }
    p->words[65] = seed;
    p->words[66] = 0x12340000 + seed;
    for (unsigned i = 68; i < 196; ++i)
        p->words[i] = (seed << 24) + i;
    p->words[199] |= seed & 1;
}

static int compare(KernelAPI *api, const struct image *expected)
{
    struct image actual;
    ppc_fp_store(&actual);
    for (unsigned i = 0; i < 200; ++i) {
        if (i == 64 || i == 67) continue; /* undefined mffs high word, padding */
        if (actual.words[i] != expected->words[i]) {
            char line[32];
            snprintf(line, sizeof(line), "FP-DIFF word=%u\n", i);
            api->shell_print_utf8(line, ATTR_WHITE);
            return 1;
        }
    }
    return 0;
}

static int probe(int argc, char **argv, KernelAPI *api)
{
    struct image expected = { .words = { [199] = 0x00010000 } };
    char mode = argc > 1 ? argv[1][0] : '?';
    if (!(os32_cpu_caps() & OS32_CPU_ALTIVEC)) return 2;
    if (mode == '5' || mode == 'z') {
        if (compare(api, &expected)) return 1;
        if (mode == 'z') return 0;
    } else if (mode != '2' && mode != 'c' && mode != 'k') return 3;

    char command[256];
    if (mode == '2' || mode == '5')
        snprintf(command, sizeof(command), "%s %s", argv[0], mode == '2' ? "child" : "zero");
    pattern(&expected, mode == '2' ? 1 : 2);
    ppc_fp_load(&expected);
    if (mode == 'c') return 0;
    if (mode == 'k') {
        api->sys_yield();
        return compare(api, &expected);
    }
    if (mode == '2') {
        api->shell_putchar('.', ATTR_WHITE);
        unsigned start = api->get_tick();
        while (api->get_tick() - start < 2) {}
        if (compare(api, &expected)) return 1;
    }
    api->exec_run(command);
    if (mode == '2') {
        if (compare(api, &expected)) return 1;
        ppc_fp_denormal();
    }
    int kind = 0, code = -1;
    api->exec_last_result(&kind, &code);
    return kind == EXEC_KIND_EXITED && code == 0 ? 0 : 4;
}

int main(int argc, char **argv, KernelAPI *api)
{
    int rc = probe(argc, argv, api);
    if (argc > 1 && (argv[1][0] == 'c' || argv[1][0] == 'z')) return rc;
    char line[24];
    snprintf(line, sizeof(line), "FP-exit=%d\n", rc);
    api->shell_print_utf8(line, ATTR_WHITE);
    return rc;
}
