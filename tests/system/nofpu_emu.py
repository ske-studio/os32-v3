"""Run x87 and the #NM software path in the same i386 process."""
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    sf = Path("lib/softfloat")
    kernel = Path("sys/arch/x86/kernel")
    selected = json.loads((sf / "UPSTREAM.json").read_text())["selected_sources"]
    # Compile the selected SoftFloat subset in one pass per mutation.
    with tempfile.TemporaryDirectory() as temp:
        unit = Path(temp) / "softfloat.c"
        unit.write_text("".join(f'#include "{sf / name}"\n' for name in selected))
        host_check(
            "nofpu_emu",
            [kernel / "x87.c", *sorted(kernel.glob("x87_emu_*.c")), "lib/divdi3.c", unit],
            cflags=(f"-I{kernel}", "-Os", "-DX87_EMU_HOST_TEST", "-DOS32_X87_EMU_LINKED"),
        )
