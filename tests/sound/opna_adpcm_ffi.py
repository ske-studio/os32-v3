"""Exercise the kernel ADPCM-B ABI against the complete software chip."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run

PROBE = r"""
#include <stdlib.h>
#include <string.h>
#include "opna_kernel.h"

void synth_panic(void) { abort(); }
static unsigned char ram[OPNA_ADPCM_BYTES], ref_ram[OPNA_ADPCM_BYTES];
static void *b, *ref;

static void both(unsigned reg, unsigned char data) {
    opna_b_write(b, reg, data);
    opna_sync_write(ref, reg, data);
}

int main(void) {
    b = calloc(1, opna_b_size());
    ref = calloc(1, OPNA_STATE_BYTES);
    if (opna_init(ref, OPNA_STATE_BYTES, ref_ram, sizeof ref_ram)) return 1;
    opna_b_init(b, ram);
    both(0x101, 0xc0);
    both(0x104, 63);
    both(0x100, 0x60);
    for (unsigned i = 0; i < 256; ++i) both(0x108, i ^ 0x57);
    opna_b_reset(b);
    opna_reset(ref);
    opna_b_write(b, 0x108, 0);
    opna_b_write(b, 0x100, 0x20);
    for (unsigned i = 0; i < 258; ++i)
        if (opna_b_read(b, 0x108) != (i < 2 ? 0 : ((i - 2) ^ 0x57))) return 2;
    both(0x110, 0);
    both(0x102, 0);
    both(0x10a, 0x40);
    both(0x10b, 255);
    both(0x100, 0xa0);
    if (opna_b_status(b, 3) != 0x2b) return 3;
    unsigned regs[] = {0x2e, 0x2f, 0x2e, 0x2d};
    for (unsigned i = 0; i < 4; ++i) {
        unsigned edge;
        short lr[130] = {0}, expected[130], zero[130] = {0};
        both(regs[i], 0);
        opna_b_render(b, lr, 65);
        if (opna_render_span(ref, (unsigned char *)expected, 65, &edge) != 65 ||
            memcmp(lr, expected, sizeof lr) || !memcmp(lr, zero, sizeof lr)) return 4;
    }
    return 0;
}
"""


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        probe = root / "probe.c"
        probe.write_text(PROBE)
        run("rustc", "--edition=2021", "--crate-type=staticlib", "--cfg", 'feature="kernel"',
            "-Cpanic=abort", "-O", "lib/os32_opna/src/lib.rs", "-o", root / "chip.a")
        run("cc", "-Wl,--gc-sections", "-Ilib/os32_opna", probe, root / "chip.a", "-o", root / "probe")
        result = subprocess.run([root / "probe"])
        if result.returncode:
            raise Failure(f"ADPCM-B ABI stage {result.returncode}")


if __name__ == "__main__":
    main(lambda config: None, verify)
