"""期待の出所: PPC_HDD_INSTALL_DESIGN §3「FD の収録差分」・§6 F1 資材。"""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.ppc_fd_media import CD_FILES, FD, extract, measure, segments
from tests.support.media import Failure, PPC_MAKE, main, make, ppc_packages, ppc_output, ppc_pkg_series

sys.path.insert(0, str(Path("tools").resolve()))
from deploy_manifests import userland_commands
from host_image import open_image
from mkmod import Elf
from mkpkg import read_pkg
from root_pair import bind_module
sys.path.insert(0, str(Path("sdk").resolve()))
from os32x_hdr import OS32X_FLAG_LAUNCHER, OS32X_FLAG_PPC32, OS32X_MAGIC, parse_header


def files(image):
    paths = subprocess.check_output(["isoinfo", "-i", image, "-f"], text=True)
    return {p[:-2].rstrip(".").lower(): p[1:-2] for p in paths.splitlines() if p.endswith(";1")}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def build_id(data):
    elf = Elf(data, "ppc-powermac")
    symbol = elf.symbol("os32_build_commit")
    section = elf.sections[symbol["shndx"]]
    start = symbol["value"] - section["addr"]
    return elf.section_data(section)[start:start + symbol["size"]].split(b"\0")[0]


def check_cpu(path, body, ppc):
    if path.endswith(".shlib") or path == "/sys/shell.bin" or (
            path.startswith(("/bin/", "/sbin/", "/usr/bin/")) and path.endswith(".bin")):
        header = parse_header(body)
        if header["magic"] != OS32X_MAGIC or bool(header["flags"] & OS32X_FLAG_PPC32) != ppc:
            raise Failure(f"wrong OS32X target: {path}")


def verify(config):
    # Manifest mutations run after the build phase. Refresh both rescue roots.
    make(*PPC_MAKE, f"IMAGE={config}", "fd-media")
    product = ppc_output(config)
    fixture = product / "netcd/install.iso"
    fixture.unlink(missing_ok=True)
    physical = product.with_name(product.name + "-physical")
    (physical / "physical-root.json").unlink(missing_ok=True)
    diagnostic = Path("assets/ppc-fd-system.cfg")
    with patch.dict(os.environ, PPC_SYSTEM_CFG=str(diagnostic)):
        make(*PPC_MAKE, f"IMAGE={config}", "install-fixture")
    inputs = Path("build/out/install-inputs")
    hdd = product / "hdd"
    if (hdd / "LOADER.ELF").stat().st_size > 128 * 1024:
        raise Failure("HDD loader exceeds 128 KiB")
    with tempfile.TemporaryDirectory() as tmp:
        tree = Path(tmp) / "hostdrv-powermac"
        subprocess.run([sys.executable, "-B", "tools/hostdrv_deploy.py", "sync",
                        "--machine", "powermac"], check=True,
                       env=dict(os.environ, HOSTDRV_POWERMAC_DIR=str(tree)))
        if ((tree / "boot/vmkernel.elf").read_bytes() != (hdd / "PRODUCT.ELF").read_bytes()
                or not (tree / ".deploy/manifest.txt").is_file()):
            raise Failure("PowerMac host kernel or manifest missing")
        for module in (hdd / "bound").glob("*.mod"):
            if (tree / "boot" / module.name).read_bytes() != module.read_bytes():
                raise Failure(f"unpaired host module {module.name}")
    packages = [name for name in (hdd / "packages.list").read_text().splitlines()
                if name.endswith(".PKG")]
    originals = [physical / "LOADER.ELF", physical / "PPCKERN.ELF", *(hdd / name for name in packages)]
    if {p.name for p in inputs.iterdir()} != {p.name for p in originals}:
        raise Failure("incorrect install-inputs inventory")
    for original in originals:
        if (inputs / original.name).read_bytes() != original.read_bytes():
            raise Failure(f"install-inputs differs at {original.name}")
    cross = Path(os.getenv("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc"))
    if not measure(physical / "PPCKERN.ELF", cross / "bin/powerpc-elf-nm")["frame"]:
        raise Failure("missing physical rescue root")
    disc = fixture
    fd, size, mtime = open_image(disc, b"install")
    os.close(fd)
    if (size, mtime) != (disc.stat().st_size, disc.stat().st_mtime_ns):
        raise Failure("wrong install alias")
    members = files(disc)
    for name in packages:
        if "/ppc/" + name.lower() not in members:
            raise Failure(f"install alias missing {name}")
    root = product / "root.iso"
    pc98_files = {path: data for path, _, data in ppc_pkg_series(Path("packages"), "NORMAL")}
    for manual in ("format.1", "hdprep.1"):
        source = (Path("docs/manpages") / manual).read_bytes()
        if pc98_files.get("/usr/man/" + manual) != source:
            raise Failure(f"PC-98 NORMAL packages: missing or changed manual {manual}")
        for image in (root, FD / "root.iso"):
            if extract(image, "USR/MAN/" + manual.upper()) != source:
                raise Failure(f"{image}: missing or changed manual {manual}")
    if files(physical / "root.iso").keys() != CD_FILES:
        raise Failure("incorrect physical rescue root inventory")
    if files(FD / "root.iso").keys() != CD_FILES | {"/etc/netcd.cfg"}:
        raise Failure("incorrect FD rescue root inventory")
    for path in originals:
        data = extract(disc, "PPC/" + path.name)
        if data != path.read_bytes():
            raise Failure(f"install alias differs at {path.name}")
    # PPC_FB_BAND_DESIGN §2: only the burned CD draws the boot stage digits.
    fd_kernel = extract(FD / "fd.iso", "PPCKERN.ELF")
    for name, data, wanted in (("CD", extract(disc, "PPC/PPCKERN.ELF"), True), ("FD", fd_kernel, False),
                               ("HDD", (hdd / "PRODUCT.ELF").read_bytes(), False)):
        with tempfile.NamedTemporaryFile() as elf:
            elf.write(data)
            elf.flush()
            symbols = subprocess.check_output([cross / "bin/powerpc-elf-nm", elf.name], text=True)
        if (" real_stage\n" in symbols) != wanted:
            raise Failure(f"wrong boot stage digits in {name} kernel")
    kernel_id = build_id((product / "PPCKERN.ELF").read_bytes())
    if not kernel_id or build_id((hdd / "PRODUCT.ELF").read_bytes()) != kernel_id:
        raise Failure("product build ID mismatch")
    print("product build ID", kernel_id.decode())
    product_files = files(root)
    for path, iso_name in product_files.items():
        body = extract(root, iso_name)
        check_cpu(path, body, True)
        if path == "/etc/system.cfg" and body == diagnostic.read_bytes():
            raise Failure("diagnostic system.cfg in public root")
    for pkg in Path("packages").glob("*.PKG"):
        for path, _, body in read_pkg(pkg)[1]:
            if body is not None:
                check_cpu(path, body, False)
    pair = Elf((hdd / "PRODUCT.ELF").read_bytes(), "ppc-powermac").symbol("pm_distribution_pair")["value"]
    _, normal2 = read_pkg(Path("packages/NORMAL2.PKG"))
    pc98 = {path: data for path, _, data in normal2}
    for name in ("kkc.dic", "kkc.con"):
        data = (hdd / name.upper()).read_bytes()
        if pc98.get("/db/" + name) != data or data != (Path("build/out") / name).read_bytes():
            raise Failure(f"dictionary differs between distributions: {name}")
    plan = ppc_packages()
    names = {"BOOT.PKG"} | {name.upper() + ".PKG" for name, *_ in plan}
    if set(packages) != names or len(packages) != len(names):
        raise Failure("PowerMac package list mismatch")
    plan.append(("boot", 1, False, [("/boot/plan.bin", hdd / "PLAN.BIN"),
                                   ("/boot/boot.hfs", hdd / "BOOT.HFS")]))
    installed = {}
    for name, version, _, sources in plan:
        header, entries = read_pkg(hdd / (name.upper() + ".PKG"))
        if header["flags"] or header["version"] != version or len(entries) > 128:
            raise Failure(f"invalid {name} package")
        actual = []
        for path, _, body in entries:
            if body is None:
                continue
            check_cpu(path, body, True)
            if path in ("/bin/sh.bin", "/usr/bin/t5a_display.bin") and not (
                    parse_header(body)["flags"] & OS32X_FLAG_LAUNCHER):
                raise Failure(f"missing launcher {path}")
            if path in installed or path in ("/boot/vmkernel.lz4", "/boot/vmkernel.elf", "/bin/v86.bin"):
                raise Failure(f"unexpected PowerMac file {path}")
            if path == "/etc/system.cfg" and body == diagnostic.read_bytes():
                raise Failure("diagnostic system.cfg in public MINIMAL.PKG")
            installed[path] = name.rstrip("0123456789")
            actual.append((path, digest(body)))
        expected = []
        for path, source in sources:
            if path.endswith(".mod") or path == "/boot/kdebug.bin":
                data = bind_module((product / Path(path).name).read_bytes(), pair)
            else:
                data = Path(source).read_bytes()
            expected.append((path, digest(data)))
        if actual != expected:
            raise Failure(f"{name}.PKG inventory mismatch")
    required = {"minimal": ["/sys/shell.bin", "/sys/unicode.bin", "/sbin/cdinst.bin", "/bin/less.bin",
                            "/boot/usb.mod", "/boot/ohci.mod", "/boot/ehci.mod", "/boot/usbkbd.mod", "/boot/usbstor.mod", "/boot/usbmouse.mod",
                            "/boot/gem.mod", "/boot/atapi.mod"],
                "gui": ["/bin/gshell.bin", "/sys/lib/libos32gui.shlib", "/sys/lib/libos32gui2.shlib", "/usr/bin/filer.bin",
                        "/usr/bin/edit_gui.bin", "/usr/bin/about.bin", "/usr/bin/t5a_display.bin"],
                "normal": ["/boot/xgip.mod", "/sbin/hsync.bin", "/bin/sh.bin", "/sys/lib/libos32snd.shlib", "/usr/bin/in2_test.bin"],
                "debug": ["/usr/bin/sndl_test.bin"]}
    for series, paths in required.items():
        for path in paths:
            if installed.get(path) != series:
                raise Failure(f"missing {series} file {path}")
    for command in Path("userland/cmds").glob("*.c"):
        if f"/bin/{command.stem}.bin" not in installed:
            raise Failure(f"missing command {command.stem}")
    apps = set(userland_commands(".", "apps"))
    for page in Path("docs/manpages").glob("*.1"):
        expected = "apps" if page.stem in apps else "normal"
        if installed.get("/usr/man/" + page.name) != expected:
            raise Failure(f"missing {expected.upper()} manual {page.name}")
    modules = subprocess.check_output(["make", "-s", *PPC_MAKE, "IMAGE=powermac",
                                       "--eval=print-modules: ; @echo $(HD_SHIPPED)", "print-modules"], text=True)
    for module in modules.split():
        if f"/boot/{module}.mod" not in installed:
            raise Failure(f"missing built module {module}")

    from tests.support.ppc_hdd_install import hfs_root_files
    product_fork = hfs_root_files((hdd / "BOOT.HFS").read_bytes()).get(b"PRODUCT.ELF")
    if not product_fork or product_fork[1] != (hdd / "PRODUCT.ELF").read_bytes():
        raise Failure("installed HFS PRODUCT.ELF mismatch")

    rescue = FD / "root.iso"
    manifest = json.loads((FD / "root-manifest.json").read_text())
    for name in ("/sys/shell.bin", "/sbin/install.bin", "/sbin/cdinst.bin", "/etc/netcd.cfg"):
        if extract(rescue, name[1:].upper()) != Path(manifest[name]).read_bytes():
            raise Failure(f"FD manifest mismatch at {name}")
    cross = Path(os.getenv("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc"))
    nm = cross / "bin/powerpc-elf-nm"
    symbols = {line.split()[-1] for line in subprocess.check_output(
        [nm, FD / "user/shell.elf"], text=True).splitlines()}
    if {"cmd_mount", "cmd_ls", "cmd_cat", "cmd_cp"} - symbols:
        raise Failure("missing rescue shell command")
    if extract(rescue, "ETC/NETCD.CFG").splitlines() != [b"NETCD=install"]:
        raise Failure("FD root does not select install alias")
    if any(path.endswith((".pkg", ".hfs", "/kkc.dic", "/kkc.con")) for image in (rescue, FD / "fd.iso") for path in files(image)):
        raise Failure("product assets on FD")
    for name in ("LOADER.ELF", "PPCKERN.ELF"):
        data = extract(FD / "fd.iso", name)
        if data != (FD / name).read_bytes() or (name == "LOADER.ELF" and len(data) > 128 * 1024):
            raise Failure(f"FD delivery mismatch or size exceeded for {name}")
        print("FD", name, len(data), digest(data), "PHDR", segments(data))
    inventory = measure(FD / "PPCKERN.ELF", nm)
    if not inventory["frame"]:
        raise Failure("missing embedded rescue root")
    print("FD", manifest, inventory)
    for image in (rescue, FD / "fd.iso"):
        print(image, image.stat().st_size, digest(image.read_bytes()))


if __name__ == "__main__":
    main(lambda config: None, verify)
