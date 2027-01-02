"""配布計画の機種境界を、生成物のない作業木でも確かめる。"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
from tests.support.media import Failure, main
from mkpkg import load_plan, plan_packages


def check_userland(plan, root):
    checkout = root / "os32-userland"
    checkout.mkdir()
    (root / "sdk").mkdir()
    (root / "sdk/kapi.json").write_bytes(Path("sdk/kapi.json").read_bytes())
    # Follow the delivery targets in a dry run. Stub unrelated build inputs.
    for target in ("dist-iso", "deploy", "deploy-nhd"):
        result = subprocess.run(
            ["make", "-n", "-f", str(ROOT / "build/sdk.mk"), "-f", str(ROOT / "build/image.mk"),
             "-f", str(ROOT / "build/deploy.mk"), "-f", "-", "MEDIA_MAKE=true", target],
            input=".DEFAULT:\n\t@:\n", cwd=root, capture_output=True, text=True)
        if result.returncode or "git submodule update --init os32-userland" not in result.stdout:
            raise Failure(f"{target}: missing userland gate {result.stderr}")
    for present in (False, True):
        if present:
            (root / "apps").mkdir()
            (root / "apps/Makefile").touch()
            (root / "apps/app.conf").write_text("imgview/imgview 63 0 gfx\n")
            (checkout / "Makefile").touch()
            (checkout / "apps").write_text("about filer edit_gui\n")
            (checkout / "commands").write_text("cal sleep gzip\n")
            (checkout / "usr-commands").write_text("edit\n")
        gate = subprocess.run(["make", "-f", str(ROOT / "build/sdk.mk"), "require-userland"],
                              cwd=root, capture_output=True, text=True)
        if (gate.returncode == 0) != present or (
                not present and "git submodule update --init os32-userland" not in gate.stderr):
            raise Failure("userland checkout gate")
        for machine, target in (("pc98", "x86-pc98"), ("powermac", "ppc-powermac")):
            packages, problems = plan_packages(plan, root, machine=machine)
            if problems:
                raise Failure(problems[0])
            for name in ("about", "filer", "edit_gui"):
                guest = f"/usr/bin/{name}.bin"
                host = f"build/out/os32-userland/{target}/{name}.bin"
                found = [(pkg, h) for pkg, _, pairs in packages for g, h in pairs if g == guest]
                if found != ([("gui", host)] if present else []):
                    raise Failure(f"GUI selection {machine} {guest}: {found}")
            for pkg_name, guest, host in (
                ("normal", "/usr/bin/edit.bin", f"build/out/os32-userland/{target}/edit.bin"),
                ("normal", "/usr/man/edit.1", "os32-userland/edit.1"),
                ("apps", "/usr/bin/imgview.bin", f"build/out/os32-apps/{target}/imgview/imgview.bin"),
                ("apps", "/usr/man/imgview.1", "docs/manpages/imgview.1"),
            ):
                found = [(pkg, h) for pkg, _, pairs in packages for g, h in pairs if g == guest]
                if found != ([(pkg_name, host)] if present else []):
                    raise Failure(f"{pkg_name} selection {machine} {guest}: {found}")
            for name in ("cal", "sleep", "gzip"):
                for guest, host in (
                    (f"/bin/{name}.bin", f"build/out/os32-userland/{target}/{name}.bin"),
                    (f"/usr/man/{name}.1", f"os32-userland/{name}.1"),
                ):
                    found = [(pkg, h) for pkg, _, pairs in packages for g, h in pairs if g == guest]
                    if found != ([("normal", host)] if present else []):
                        raise Failure(f"userland selection {machine} {guest}: {found}")


def verify(config):
    plan = load_plan("build/packages.yaml")
    with tempfile.TemporaryDirectory() as tmp:
        for path in ("docs/manpages/ver.1", "userland/cmds/pc98/v86.bin",
                     "userland/diag/hw/gf_regs.hwb", "userland/diag/data/test.txt"):
            host = Path(tmp) / path
            host.parent.mkdir(parents=True, exist_ok=True)
            host.touch()
        packages, problems = plan_packages(plan, tmp, machine="powermac")
        if any("PowerMac に PC-98 の成果物" in problem for problem in problems):
            raise Failure("PowerMac plan: x86 user directory")
        if problems:
            raise Failure("PowerMac plan: " + problems[0])
        files = {g: h for _, _, pairs in packages for g, h in pairs}
        if "/boot/v86.mod" in files:
            raise Failure("PowerMac includes v86.mod")
        if "/bin/v86.bin" in files or "/boot/vmkernel.lz4" in files or "/bin/grep.bin" not in files:
            raise Failure("PowerMac command or kernel selection")
        # cdinst -u は、残す /home と /data へ書く荷物を断る。
        for machine in ("pc98", "powermac"):
            packages, _ = plan_packages(plan, tmp, machine=machine)
            files = [g for _, _, pairs in packages for g, _ in pairs]
            if not any(g.endswith("/test.txt") for g in files):
                raise Failure(f"{machine}: glob entries were not planned")
            kept = [g for g in files if g.startswith(("/home/", "/data/"))]
            if kept:
                raise Failure(f"{machine}: package writes to a kept tree: {kept[0]}")
        check_userland(plan, Path(tmp))


if __name__ == "__main__":
    main(lambda config: None, verify)
