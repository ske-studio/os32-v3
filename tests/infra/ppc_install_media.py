"""期待の出所: PPC_HDD_INSTALL_DESIGN §3「FD の収録差分」・§6 F1 資材。"""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.ppc_fd_media import FD, extract, measure, segments
from tests.support.media import Failure, PPC_MAKE, main, make, ppc_hdd_additions, ppc_output, ppc_pkg_series

sys.path.insert(0, str(Path("tools").resolve()))
from host_image import open_image
from mkmod import Elf
from mkpkg import read_pkg
from root_pair import bind_module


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
    expected_files = files(FD / "root.iso").keys() - {"/etc/netcd.cfg"}
    if files(physical / "root.iso").keys() != expected_files:
        raise Failure("incorrect physical rescue root inventory")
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
    for path in originals:
        data = extract(disc, "PPC/" + path.name)
        if data != path.read_bytes():
            raise Failure(f"install alias differs at {path.name}")
    kernel_id = build_id((product / "PPCKERN.ELF").read_bytes())
    if not kernel_id or build_id((hdd / "PRODUCT.ELF").read_bytes()) != kernel_id:
        raise Failure("product build ID mismatch")
    print("product build ID", kernel_id.decode())
    expected = {name: digest(extract(root, iso_name)) for name, iso_name in files(root).items()}
    pair = Elf((hdd / "PRODUCT.ELF").read_bytes(), "ppc-powermac").symbol("pm_distribution_pair")["value"]
    for name in ("sqlite.mod", "fep.mod"):
        expected["/boot/" + name] = digest(bind_module((product / name).read_bytes(), pair))
    expected["/db/messages.db"] = digest(Path("build/out/messages.db").read_bytes())
    expected["/boot/splash.osri"] = digest(Path("assets/splash/splash.osri").read_bytes())
    expected["/db/fep_m.db"] = digest((hdd / "FEP.DB").read_bytes())
    _, normal2 = read_pkg(Path("packages/NORMAL2.PKG"))
    pc98 = {path: data for path, _, data in normal2}
    for name in ("kkc.dic", "kkc.con"):
        data = (hdd / name.upper()).read_bytes()
        if pc98.get("/db/" + name) != data or data != (Path("build/out") / name).read_bytes():
            raise Failure(f"dictionary differs between distributions: {name}")
        expected["/db/" + name] = digest(data)
    for path in ("/sys/lib/libos32snd.shlib", "/usr/bin/sndl_test.bin", "/usr/bin/fep_meta_test.bin"):
        expected[path] = digest((product / "user" / Path(path).name).read_bytes())
    for name in ("gfxdiag", "lanbench", "pcm_test", "pcm_play"):
        path = f"/bin/{name}.bin"
        if path in expected:
            raise Failure(f"unexpected product RAM root file: {path}")
        expected[path] = digest((product / "user" / (name + ".bin")).read_bytes())
    make_lines = Path("build/utils-list.mk").read_text().splitlines()
    utilities = [word for line in make_lines for word in line.split(":=")[1].split() if word[0] != "$"]
    for name in utilities + ["man"]:
        expected[f"/bin/{name}.bin"] = digest((product / "user" / (name + ".bin")).read_bytes())
    expected["/sys/licenses/utils.lz4"] = digest(Path("build/out/licenses/utils.lz4").read_bytes())
    for dest, source in ppc_hdd_additions(product).items():
        expected[dest] = digest(source.read_bytes())
    manuals = {}
    for page in sorted(Path("docs/manpages").glob("*.1")):
        path = "/usr/man/" + page.name
        if path in expected:
            expected[path] = digest(page.read_bytes())
        else:
            manuals[path] = digest(page.read_bytes())
    boot = {"/boot/plan.bin": digest((hdd / "PLAN.BIN").read_bytes()),
            "/boot/boot.hfs": digest((hdd / "BOOT.HFS").read_bytes())}
    header, boot_entries = read_pkg(hdd / "BOOT.PKG")
    if header["flags"] or len(boot_entries) > 128:
        raise Failure("invalid BOOT.PKG flags or entry count")
    for name, entries, inventory in [("BOOT", boot_entries, boot),
                                     ("MINIMAL", ppc_pkg_series(hdd, "MINIMAL"), expected | manuals)]:
        if name == "MINIMAL" and any(path == "/etc/system.cfg" and body == diagnostic.read_bytes()
                                     for path, _, body in entries):
            raise Failure("diagnostic system.cfg in public MINIMAL.PKG")
        hashes = [(path, digest(body)) for path, _, body in entries if body is not None]
        if name == "MINIMAL" and [path for path, _ in hashes[len(expected):]] != list(manuals):
            raise Failure("MINIMAL series manual list mismatch")
        if len(hashes) != len(inventory) or dict(hashes) != inventory:
            raise Failure(f"{name}.PKG inventory mismatch")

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
