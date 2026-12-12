"""Count header and tail reads at the USER and fixed WM dispatcher boundary."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import run_host
from tests.support.media import main

EXTENDED = Path("sys/hal/gfx/v2/extended.c")
LENGTH_GUARD = " ||\n        header.bytes != command_bytes(header.code) || !reserved_command(header.code))"


def verify(config):
    try:
        run_host("gfx2_upload_copy", [str(EXTENDED)],
                 {1: "header read range or count", 2: "wrong length consumed",
                  3: "unexpected upload dispatch", 4: "4c upload handler missing"}, gc_sections=True)
    except SystemExit as exc:
        if str(exc) != "FAIL 4c upload handler missing":
            raise
        print("EXPECTED RED: 4c upload handler missing, 96-byte command rejected before tail copy")

    # Compile a fixture-only copy with a handoff immediately after the real
    # entry acquired the header. Keep the 8-byte rejection on its original path.
    source = EXTENDED.read_text()
    if source.count(LENGTH_GUARD) != 1:
        raise SystemExit("FAIL upload fixture handoff needs updating")
    source = source.replace('#include "extended.h"', '#include "extended.h"\n'
                            'int fixture_upload(const struct gfx2_ext_caller *,\n'
                            '                   const GFX2_ExtHeader *, const void *);', 1)
    source = source.replace(LENGTH_GUARD, ") return OS32_ERR_INVAL;\n"
                            "    if (header.code == GFX2_EXT_VIDEO_UPLOAD && header.bytes != sizeof(header))\n"
                            "        return fixture_upload(caller, &header, cmd);\n"
                            "    if (header.bytes != command_bytes(header.code) || !reserved_command(header.code))", 1)
    with tempfile.TemporaryDirectory() as tmp:
        instrumented = Path(tmp) / EXTENDED.name
        instrumented.write_text(source)
        run_host("gfx2_upload_copy", [str(instrumented)],
                 {5: "upload tail range or count", 6: "short upload reached wait or issue"},
                 gc_sections=True, cflags=["-DGFX2_UPLOAD_PEER"])

if __name__ == "__main__":
    main(lambda config: None, verify)
