"""期待の出所は ppc_gui_accept.md「候補の ISO と pc98emu への受け渡し」参照。"""
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.ppc_fd_media import extract
from tests.support.media import Failure, PPC_MAKE, main, make

GUI = Path("build/out/ppc-gui")
FILES = {"BIN/GSHELL.BIN": "gshell.bin", "BIN/GUIPROB.BIN": "c-gui/guiprob.bin"}


def build(config):
    make(*PPC_MAKE, "IMAGE=powermac", f"KB_OUT={GUI}", f"PPC_USER_OUT={GUI}/user", "PPC_C_GUI=1",
         "PPC_GUI_TRIAL=m2", f"KB_ROOT_BINS={GUI}/user/c-gui/guiprob.bin", str(GUI / "boot.iso"))


def verify(config):
    # The build stops when the root exceeds the 1 MiB staging frame.
    (GUI / "root.iso").unlink(missing_ok=True)
    build(config)
    for image in ("boot.iso", "root.iso"):
        names = subprocess.check_output(["isoinfo", "-i", GUI / image, "-f"], text=True)
        for line in names.splitlines():
            path = line.partition(";")[0].upper()
            if path.endswith(".PKG") or path in (
                    "/BIN/SH.BIN", "/BIN/TERM.BIN", "/USR/BIN/T5A_DISPLAY.BIN", "/BOOT/USBSTOR.MOD"):
                raise Failure(f"unexpected C-GUI file {path}")
    for name, source in FILES.items():
        if extract(GUI / "root.iso", name) != (GUI / "user" / source).read_bytes():
            raise Failure(f"missing C-GUI file {name}")


if __name__ == "__main__":
    main(build, verify)
