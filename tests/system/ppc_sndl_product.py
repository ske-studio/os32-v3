"""PowerMac product HDD package, including incremental builds (midi.md)."""
from contextlib import ExitStack
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
from tests.support.media import Failure, PPC_MAKE, main, ppc_packages, ppc_output, ppc_pkg_series

PATHS = ("/sys/lib/libos32snd.shlib", "/usr/bin/sndl_test.bin")


def build(config):
    pass  # Each verify starts with a clean product, including mutations.


def package(product, first=False):
    user = product / "user"
    proc = subprocess.run(["make", "-j4", *PPC_MAKE, "IMAGE=powermac", "install-product-packages"],
                          capture_output=True, text=True)
    if proc.returncode:
        print(proc.stdout)
        print(proc.stderr, file=sys.stderr)
        raise Failure("product build")
    if first:
        # make echoes recipes on stdout. Cargo can repeat MAKEFLAGS in stderr warnings.
        lines = proc.stdout.splitlines()
        for marker in (f"PPC_USER_OUT={user} ", f" -o {user}/crt0.o", f" -o {user}/crt0_c.o",
                       f" -o {user}/syscalls.o", f" -o {user}/help.o",
                       f" {user}/nano --crt {user}/syscalls.o"):
            hits = [line for line in lines if marker in line]
            if len(hits) != 1:
                raise Failure(f"expected one {marker}: {hits}")
        for ext in ("a", "json"):
            if not (user / f"nano/libos32nano.{ext}").stat().st_size:
                raise Failure("empty nano archive or receipt")
    expected = {dest: (name.upper().rstrip("0123456789"), Path(host))
                for name, _, _, files in ppc_packages() for dest, host in files}
    expected["/bin/grep.bin"] = ("MINIMAL", user / "cmds/grep.bin")
    expected[PATHS[0]] = ("NORMAL", user / "libos32snd.shlib")
    expected[PATHS[1]] = ("DEBUG", user / "diag/sndl_test.bin")
    series = {base: ppc_pkg_series(product / "hdd", base)
              for base in ("MINIMAL", "GUI", "NORMAL", "DEBUG")}
    for dest, (base, source) in expected.items():
        entries = series[base]
        matches = [data for name, _, data in entries if name == dest]
        if matches != [source.read_bytes()]:
            raise Failure("missing or stale " + dest)
        for parent in Path(dest).parents:
            if parent != Path("/") and (str(parent), None) not in [
                    (name, data) for name, _, data in entries]:
                raise Failure("missing directory " + str(parent))


def verify(config):
    product = ppc_output(config)
    if product.exists():
        shutil.rmtree(product)
    package(product, first=True)
    user = product / "user"
    with ExitStack() as restore:
        for dest, src, old, new in [
                (PATHS[0], "userland/lib/snd/midi.c", "Host MIDI", "Test MIDI"),
                (PATHS[1], "userland/diag/sndl_test.c", "sndl_test PASS", "sndl_test TEST")]:
            path = Path(src)
            original = path.read_text()
            before = [(user / ("diag" if p == PATHS[1] else "") / Path(p).name).read_bytes() for p in PATHS]
            restore.callback(path.write_text, original)
            path.write_text(original.replace(old, new))
            package(product)
            for p, data in zip(PATHS, before):
                if ((user / ("diag" if p == PATHS[1] else "") / Path(p).name).read_bytes() != data) != (p == dest):
                    raise Failure("unexpected input change for " + p)


if __name__ == "__main__":
    main(build, verify)
