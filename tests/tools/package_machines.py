"""配布計画の機種境界を、生成物のない作業木でも確かめる。"""
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
from tests.support.media import Failure, main
from mkpkg import load_plan, plan_packages


def verify(config):
    plan = load_plan("build/packages.yaml")
    with tempfile.TemporaryDirectory() as tmp:
        # 実際の一覧の glob に、機種ごとに違う入力を与える。
        for path in ("docs/manpages/ver.1", "userland/cmds/pc98/v86.bin",
                     "userland/diag/hw/gf_regs.hwb", "userland/diag/data/test.txt",
                     "build/out/ppc-powermac/user/cmds/cat.bin"):
            host = Path(tmp) / path
            host.parent.mkdir(parents=True)
            host.touch()
        packages, problems = plan_packages(plan, tmp, machine="powermac")
        if any("PowerMac に PC-98 の成果物" in problem for problem in problems):
            raise Failure("PowerMac plan: x86 user directory")
        if problems:
            raise Failure("PowerMac plan: " + problems[0])
        files = {g: h for _, _, pairs in packages for g, h in pairs}
        if "/boot/v86.mod" in files:
            raise Failure("PowerMac includes v86.mod")
        if "/bin/v86.bin" in files or "/boot/vmkernel.lz4" in files or "/bin/cat.bin" not in files:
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


if __name__ == "__main__":
    main(lambda config: None, verify)
