# 期待の出所: PC-98 の kbd_legacy_provider と同じ意味 (POLICY_DEV §10、今の PC-98 の振る舞い)
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "park"
        (Path(tmp) / "io.h").write_text(
            "static inline unsigned irq_save(void) { return 0; }\n"
            "static inline void irq_restore(unsigned flags) { (void)flags; }\n"
            "static inline int _irq_enabled(void) { return 1; }\n")
        subprocess.run(["gcc", "-std=gnu11", "-D__cdecl=", "-I.", "-I" + tmp, "-Isys/include",
                        "-Isdk/include/os32", "-Isys/platform/powermac",
                        "-Isys/hal/input", "-Isys/hal/time", "-Isys/kern", "-Isys/kern/exec",
                        "-DOS32_HOOK_IME=1", "-ffunction-sections", "-Wl,--gc-sections",
                        "sys/hal/input/kbd_merge.c", "sys/hal/input/keymap_eval.c",
                        "sys/input/keymaps/hid_jp.c", "sys/input/input_ime_gate.c",
                        "sys/platform/powermac/input_boot.c", "sys/hal/input/input_service.c",
                        "sys/kern/input_wait.c", "sys/kern/input_legacy.c",
                        "tests/support/input_powermac_park.c", "-o", exe], check=True)
        status = subprocess.run([exe], timeout=5).returncode
        if status:
            raise Failure(f"PowerMac legacy park probe {status}")


if __name__ == "__main__":
    main(lambda config: None, verify)
