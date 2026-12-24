"""Build phases shared by the media and reproducibility checks."""
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import zlib

PPC = {
    "core": (["KBOOT_LINK=0"], "ppc-kboot"),
    "link": (["KBOOT_LINK=1"], "ppc-kboot/link"),
    "sh": (["KBOOT_SH=1", "KBOOT_LINK=0"], "ppc-kboot/link-sh"),
    "link-sh": (["KBOOT_SH=1"], "ppc-kboot/link-sh"),
    "powermac": (["IMAGE=powermac"], "ppc-powermac"),
    "neg1": (["NEGATIVE=1", "KBOOT_LINK=0"], "ppc-kboot/neg1"),
}
PPC_MAKE = ["ARCH=ppc", "PLATFORM=powermac"]
OUT = Path("build/out")
FD = Path("images")


class Failure(Exception):
    """Product violated the declared contract."""


def require(path):
    try:
        info = path.stat()
    except FileNotFoundError:
        raise Failure(f"missing {path.name}") from None
    if not stat.S_ISREG(info.st_mode) or info.st_size == 0:
        raise Failure(f"invalid {path}")


def run(*args):
    subprocess.run(args, check=True)


def make(*args):
    run("make", "-j" + os.environ.get("OS32_BUILD_JOBS", "8"), *args)


def product_directory(config):
    directory = os.environ.get("OS32_PRODUCT_DIR")
    if config == "pc98" and not directory and os.getenv("OS32_CI_BUNDLE") == "1":
        raise Failure("missing PC-98 distribution in CI bundle")
    return directory


def distributed(config):
    directory = product_directory(config)
    if not directory:
        return None
    name = "pc98" if config == "pc98" else (
        f"ppc-{config}-{os.environ['GITHUB_SHA']}-a{os.environ['GITHUB_RUN_ATTEMPT']}")
    product = Path(directory) / name
    subprocess.run(["sha256sum", "--quiet", "-c", "SHA256SUMS"], cwd=product, check=True)
    return product


def ppc_pkg_series(folder, base):
    from mkpkg import read_pkg
    entries = []
    path = folder / f"{base}.PKG"
    index = 1
    while True:
        header, part = read_pkg(path)
        if header["flags"] or len(part) > 128:
            raise Failure(f"invalid flags or entry count in {path}")
        entries.extend(part)
        index += 1
        path = folder / f"{base}{index}.PKG"
        if not path.exists():
            return entries


def ppc_hdd_additions(product):
    commands = ("less grep hexdump cfg cal diff du find hclip hdate head lpr more "
                "sleep sort stat tail tar tee touch wc wget")
    return {
        **{f"/bin/{name}.bin": product / "user/cmds" / f"{name}.bin" for name in commands.split()},
        "/bin/lz4.bin": product / "user/system/lz4.bin",
        "/bin/sh.bin": product / "user/sh.bin",
        "/sbin/fdisk.bin": product / "user/cmds/fdisk.bin",
        "/sys/sfloat.txt": Path("lib/softfloat/COPYING.txt"),
        "/sys/licenses/THIRD_PARTY.md": Path("THIRD_PARTY.md"),
        "/sys/licenses/powermac-bsd.lz4": Path("build/out/licenses/powermac-bsd.lz4"),
        "/sys/licenses/rust.lz4": Path("build/out/licenses/rust.lz4"),
        "/sys/licenses/newlib.lz4": Path("build/out/licenses/newlib.lz4"),
        "/sys/licenses/corejson.txt": Path("lib/corejson/LICENSE"),
        "/sys/licenses/microtar.txt": Path("lib/microtar/LICENSE"),
        "/sys/licenses/fdisk.txt": Path("LICENSES/fdisk.txt"),
        "/etc/filetypes": Path("assets/filetypes"),
        "/etc/settings.tsv": Path("assets/settings/defaults.tsv"),
        "/etc/settings.db": product / "hdd/settings.db",
    }


def ppc_output(config):
    return OUT / PPC[config][1]


def ppc_build(config):
    build_ppc_media(config, distributed(config))


def build_ppc_media(config, product):
    if product:
        folder = ppc_output(config)
        folder.mkdir(parents=True, exist_ok=True)
        for name in ("PPCKERN.ELF", "boot.iso"):
            shutil.copy2(product / name, folder / name)
        return
    make(*PPC_MAKE, *PPC[config][0], "all", "private-iso")


def ppc_verify(config):
    for name in ("PPCKERN.ELF", "boot.iso"):
        require(ppc_output(config) / name)


def x86_build(config):
    product = distributed("pc98")
    if product:
        OUT.mkdir(parents=True, exist_ok=True)
        FD.mkdir(exist_ok=True)
        for name in ("vmkernel.lz4", "kernel.map", "kernel.elf", "deploy-set.json"):
            shutil.copy2(product / name, OUT / name)
        for name in ("os32_boot.d88", "os32_boot.img", "os32_boot144.img", "os32_install.iso"):
            shutil.copy2(product / name, FD / name)
        shutil.copytree(product / "packages", "packages", dirs_exist_ok=True)
        stage = Path(".check-stage")
        stage.mkdir()
        shutil.copy2(product / "hostdrv.tar.gz", stage)
        with tarfile.open(stage / "hostdrv.tar.gz") as packed:
            packed.extractall(stage, filter="data")
        return
    np21w = Path(".check-stage/np21w").absolute()
    hostdrv = Path(".check-stage/hostdrv").absolute()
    np21w.mkdir(parents=True, exist_ok=True)
    hostdrv.mkdir(parents=True, exist_ok=True)
    paths = [f"NP21W_DIR={np21w}", f"HOSTDRV_DIR={hostdrv}"]
    make(*paths, "all", "kernel-r1")
    make(*paths, "NO_PRUNE=1", "deploy-u3", "pc98-dev-iso")
    run(sys.executable, "tools/gen_generation_manifest.py")
    run(sys.executable, "tools/gen_deploy_set.py")
    with tarfile.open(hostdrv.parent / "hostdrv.tar.gz", "w:gz") as archive:
        archive.add(hostdrv, arcname="hostdrv")


def verify_archive(archive_path, manifest):
    name = "hostdrv/.deploy/manifest.txt"
    try:
        with tarfile.open(archive_path, "r:gz") as archive:
            try:
                member = archive.getmember(name)
            except KeyError:
                raise Failure(f"missing {name}") from None
            if not member.isfile():
                raise Failure(f"invalid {name}")
            with archive.extractfile(member) as packed:
                if packed.read() != manifest.read_bytes():
                    raise Failure("HostDrv archive manifest mismatch")
    except (tarfile.TarError, EOFError, OSError, zlib.error) as exc:
        raise OSError(f"cannot read {archive_path}: {exc}") from exc


def x86_verify(config):
    public = bool(product_directory("pc98"))
    sys.path.insert(0, str(Path("tools").resolve()))
    from fd_reader import d88_to_raw, fat12_files
    from mkpkg import expand_plan, load_plan, read_pkg
    host = Path(".check-stage/hostdrv")
    for path in [OUT / n for n in ("vmkernel.lz4", "kernel.map", "kernel.elf", "deploy-set.json")]:
        require(path)
    iso = "os32_install.iso" if public else "os32_install_pc98dev.iso"
    require(FD / iso)
    for name in ("os32_boot.d88", "os32_boot.img", "os32_boot144.img"):
        require(FD / name)
    manifest = host / ".deploy/manifest.txt"
    require(manifest)
    archive_path = host.parent / "hostdrv.tar.gz"
    require(archive_path)
    verify_archive(archive_path, manifest)
    packages, problems = expand_plan(load_plan("build/packages.yaml"), ".")
    if problems or not packages:
        raise Failure(f"invalid package plan: {problems}")
    for name, _, _, _ in packages:
        require(Path("packages") / f"{name.upper()}.PKG")
    with tempfile.TemporaryDirectory() as temp:
        disc = Path(temp) / "disc"
        run("xorriso", "-osirrox", "on", "-indev", FD / iso, "-extract", "/", disc)
        expected_dirs = {"PC98", "PPC"} if public else {"PC98"}
        if {p.name for p in disc.iterdir()} != expected_dirs:
            raise Failure(f"{iso} root directory mismatch")
        if public:
            ppc = disc / "PPC"
            members = {"LOADER.ELF", "PPCKERN.ELF", "BOOT.PKG", "MINIMAL.PKG"}
            actual = {p.name for p in ppc.iterdir()}
            index = 2
            while f"MINIMAL{index}.PKG" in actual:
                members.add(f"MINIMAL{index}.PKG")
                index += 1
            if actual != members:
                raise Failure("PPC ISO files differ")
            for name in members:
                require(ppc / name)
        folder = disc / "PC98"
        expected = {p.name: p.read_bytes() for p in Path("packages").glob("*.PKG")}
        if {p.name: p.read_bytes() for p in folder.iterdir()} != expected:
            raise Failure("PC98 ISO packages differ")
        minimal = {}
        for name, _, _, _ in packages:
            if name.upper().startswith("MINIMAL"):
                pkg = folder / (name.upper() + ".PKG")
                minimal.update((dest, data) for dest, _, data in read_pkg(pkg)[1])
    license_names = {
        "README.OS32": "OS32.TXT", "fmgen_readme.txt": "FMGEN.TXT",
        "fmgen_readme_kai.txt": "KAI.TXT", "fmgen_readme_np2.txt": "NP2.TXT",
        "fmgen_readme_np21w.txt": "NP21W.TXT",
    }
    originals = {name: (Path("lib/os32_opna") / name).read_bytes() for name in license_names}
    for name, data in originals.items():
        if minimal.get("/sys/licenses/fmgen/" + name) != data:
            raise Failure(f"MINIMAL fmgen document mismatch: {name}")
    kernel = (OUT / "vmkernel.lz4").read_bytes()
    require(host / "boot/vmkernel.lz4")
    if (host / "boot/vmkernel.lz4").read_bytes() != kernel:
        raise Failure("HostDrv kernel mismatch")
    for name in ("os32_boot.img", "os32_boot144.img"):
        files, _, _ = fat12_files(FD / name)
        for original, alias in license_names.items():
            if files.get("/SYS/LICENSES/FMGEN/" + alias) != originals[original]:
                raise Failure(f"{name} fmgen document mismatch: {original}")
        if files.get("/VMKRNL.LZ4") != kernel:
            raise Failure(f"{name} kernel mismatch")
    if d88_to_raw((FD / "os32_boot.d88").read_bytes()) != (FD / "os32_boot.img").read_bytes():
        raise Failure("D88 mismatch")
    run(sys.executable, "tools/deploy_source_check.py", "--root", host, "--deploy-set", OUT / "deploy-set.json")


def main(build, verify):
    config, phase = sys.argv[1:]
    try:
        {"build": build, "verify": verify}[phase](config)
    except (Failure, subprocess.CalledProcessError) as exc:
        print(f"{config}: {exc}")
        sys.exit(1)
    except OSError as exc:
        print(f"{config}: {exc}")
        sys.exit(2)
