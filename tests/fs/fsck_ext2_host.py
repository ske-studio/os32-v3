"""Exercise both newlib builds against sparse ext2 files under qemu."""
import errno
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def digest(path):
    # Read-ahead can change SEEK_HOLE boundaries. Hash nonzero pages with
    # their offsets so allocated zero pages and holes compare equally.
    size = path.stat().st_size
    with path.open("rb", buffering=0) as f:
        if size < 1 << 30:
            return hashlib.file_digest(f, "sha256").digest()
        result = hashlib.sha256(struct.pack("<Q", size))
        end = 0
        while end < size:
            try:
                start = f.seek(end, os.SEEK_DATA)
            except OSError as exc:
                if exc.errno == errno.ENXIO:
                    break
                if exc.errno == errno.EINVAL:
                    f.seek(0)
                    return hashlib.file_digest(f, "sha256").digest()
                raise
            offset = start & ~4095
            f.seek(offset)
            page = f.read(4096)
            if page.strip(b"\0"):
                result.update(struct.pack("<Q", offset))
                result.update(page)
            end = offset + len(page)
        return result.digest()


def field(path, offset, fmt="I", value=None):
    with path.open("r+b") as f:
        f.seek(offset)
        if value is not None:
            f.write(struct.pack("<" + fmt, value))
        else:
            return struct.unpack("<" + fmt, f.read(struct.calcsize("<" + fmt)))[0]


def create(name, groups=1, extra="", inode_size=128):
    path = Path(name)
    subprocess.run(["mke2fs", "-qFt", "ext2", "-b", "1024", "-I", str(inode_size),
                    "-N", str(groups * 256), "-O", "none,filetype,sparse_super" + extra,
                    path, str(groups * 8192)], check=True)
    return path


def edit(path, command):
    subprocess.run(["debugfs", "-w", "-R", command, path], check=True)


def batch_edit(path, commands):
    subprocess.run(["debugfs", "-w", "-f", "-", path], input="\n".join(commands) + "\n",
                   text=True, check=True, stdout=subprocess.DEVNULL)


def inspect(path, command):
    return subprocess.check_output(["debugfs", "-R", command, path])


def inode(path, name):
    match = re.search(rb"Inode: (\d+)", inspect(path, f"stat {name}"))
    if not match:
        raise Failure(f"FAIL {path} missing inode for {name}")
    return int(match[1])


def recovered(path, ino):
    match = re.search(rb"^/" + str(ino).encode() + rb"/[^/]*/[^/]*/[^/]*/(#\d+)/",
                      inspect(path, "ls -p /lost+found"), re.M)
    if not match:
        raise Failure(f"FAIL {path} missing recovered inode {ino}")
    return f"/lost+found/{match[1].decode()}"


def content(path, name, expected=b"sample"):
    if inspect(path, f"cat {name}") != expected:
        raise Failure(f"FAIL {path} lost contents of {name}")


def damage_bitmap(path, bitmap, free):
    field(path, bitmap * 1024 + 900, "B", 1)
    field(path, 1024 + 12, "I", free - 1)


def exercise(command):
    def run(path, args, status, message="", failure=None, unchanged=None):
        if unchanged is None:
            unchanged = "-n" in args or status != 0
        before = digest(path) if unchanged else None
        result = subprocess.run([*command, *args.split(), path], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=60, text=True, errors="replace")
        print(path, args, result.returncode, result.stdout, flush=True)
        if result.returncode != status or message not in result.stdout:
            raise Failure("FAIL " + (failure or path.name))
        if before and before != digest(path):
            raise Failure("FAIL modified " + path.name)
        return result.stdout

    def verify_clean(path, failure=None):
        if subprocess.run(["e2fsck", "-fn", path]).returncode:
            raise Failure("FAIL " + (failure or path.name))

    def repair(path, failure=None):
        run(path, "-n", 8, failure=failure)
        run(path, "-y", 0, failure=failure)
        verify_clean(path, failure)

    Path("data").write_text("sample")
    for name in ("cache", "trial"):
        path = create(name)
        run(path, "-y", 8, "cannot allocate memory" if name == "cache" else "not enough memory")

    for name, features in (("journal", ",has_journal"), ("extent", ",extent")):
        path = create(name, extra=features)
        for mode in ("-n", "-y"):
            run(path, mode, 8, "not supported")

    path = create("state")
    field(path, 1024 + 58, "H", 3)
    run(path, "-y", 0)
    if field(path, 1024 + 58, "H") != 1:
        raise Failure("FAIL state")

    for name, change in (("orphan", "unlink /a"), ("stale", "clri /a"),
                         ("links", "sif /a links_count 3"),
                         ("xattr", "sif /a links_count 3"),
                         ("shared", "sif /a links_count 3")):
        path = create(name, extra=",ext_attr" if name in ("xattr", "shared") else "")
        edit(path, "write data /a")
        if name == "orphan":
            ino = inode(path, "/a")
        if name in ("xattr", "shared"):
            edit(path, "ea_set /a user.test value")
            table = field(path, 2048 + 8) * 1024
            acl = field(path, table + 11 * 128 + 104)
            if not acl:
                raise Failure("FAIL missing external attribute")
            if name == "shared":
                edit(path, "write data /b")
                edit(path, f"sif /b file_acl {acl}")
                edit(path, "sif /b blocks 4")
                field(path, acl * 1024 + 4, "I", 2)
            run(path, "-n", 0, failure="xattr image not clean")
        edit(path, change)
        if name == "stale":
            run(path, "-p", 8, "UNEXPECTED INCONSISTENCY")
        repair(path)
        if name == "orphan":
            content(path, recovered(path, ino))
        elif name != "stale":
            content(path, "/a")
            if name == "shared":
                content(path, "/b")

    path = create("preen")
    if "checking again" in run(path, "-p", 0, unchanged=True):
        raise Failure("FAIL clean preen recheck")
    edit(path, "write data /a")
    ino = inode(path, "/a")
    edit(path, "unlink /a")
    damage_bitmap(path, field(path, 2048), field(path, 1024 + 12))
    result = run(path, "-p", 0, "SALVAGED")
    if result.count("checking again after repairs") != 1:
        raise Failure("FAIL preen recheck")
    verify_clean(path)
    content(path, recovered(path, ino))

    for adjust in (False, True):
        path = create(f"orphan-dir-{adjust}")
        edit(path, "rmdir /lost+found")
        edit(path, "mkdir /orphan")
        edit(path, "write data /orphan/a")
        ino = inode(path, "/orphan")
        edit(path, "unlink /orphan")
        if adjust:
            # debugfs unlink leaves the parent's link count unchanged.
            edit(path, "sif / links_count 2")
        run(path, "-n", 8)
        run(path, "-y", 0, f"DIR I={ino} CONNECTED")
        verify_clean(path, "orphan directory link count")
        content(path, recovered(path, ino) + "/a")

    for parent_removed in (False, True):
        path = create(f"orphan-dir-parent-removed-{parent_removed}")
        if parent_removed:
            edit(path, "rmdir /lost+found")
        edit(path, "mkdir /parent")
        edit(path, "mkdir /parent/orphan")
        edit(path, "write data /parent/orphan/a")
        ino = inode(path, "/parent/orphan")
        edit(path, "unlink /parent/orphan")
        if parent_removed:
            edit(path, "rmdir /parent")
        run(path, "-n", 8)
        run(path, "-y", 0, f"DIR I={ino} CONNECTED")
        verify_clean(path, "orphan directory link count")
        content(path, recovered(path, ino) + "/a")

    path = create("orphan-tree")
    # Give the deepest directory a lower block than its ancestors: fsck
    # visits directories in block order.
    for step in ("mkdir /pad", "mkdir /lost", "mkdir /lost/inner", "mkdir /lost/other",
                 "rmdir /pad", "mkdir /lost/inner/deep"):
        edit(path, step)
    if int(inspect(path, "blocks /lost/inner/deep")) > int(inspect(path, "blocks /lost")):
        raise Failure("FAIL orphan-tree block order")
    edit(path, "write data /lost/other/a")
    edit(path, "write data /lost/inner/deep/a")
    ino = inode(path, "/lost")
    edit(path, "unlink /lost")
    result = run(path, "-y", 0, f"DIR I={ino} CONNECTED")
    if "CLEAR?" in result:
        raise Failure("FAIL cleared a reconnected subdirectory")
    verify_clean(path)
    for name in ("/other/a", "/inner/deep/a"):
        content(path, recovered(path, ino) + name)

    for inode_size in (128, 256):
        path = create(f"clear-neighbor-{inode_size}", inode_size=inode_size)
        names = [f"/f{i}" for i in range(9)]
        for name in names:
            edit(path, f"write data {name}")
        # Undefined file type: cleared in pass 1; its neighbor is healthy.
        # The last one ends an inode table block.
        victims = [name for name in names if inode(path, name) in (13, 16)]
        for name in victims:
            edit(path, f"sif {name} mode 030000")
        run(path, "-y", 0, "UNKNOWN FILE TYPE")
        verify_clean(path, "neighbor of a cleared inode")
        for name in names:
            if name not in victims:
                content(path, name)

    path = create("missing-dot")
    edit(path, "mkdir /d")
    edit(path, "write data /a")
    edit(path, "sif /a links_count 2")
    block = int(inspect(path, "blocks /d").split()[0])
    # Replace '.' with a second name for /a, leaving no slot to insert '.'.
    field(path, block * 1024, "I", inode(path, "/a"))
    field(path, block * 1024 + 7, "B", 1)  # regular file
    field(path, block * 1024 + 8, "B", ord("b"))
    field(path, 1024 + 58, "H", 2)
    run(path, "-y", 8, "CANNOT FIX, FIRST ENTRY", unchanged=False)
    if field(path, 1024 + 58, "H") & 1:
        raise Failure("FAIL missing-dot marked clean")

    path = create("inode-256", inode_size=256)
    run(path, "-n", 0)
    data = b"x" * (14 * 1024)
    Path("indirect").write_bytes(data)
    edit(path, "write indirect /a")
    ino = inode(path, "/a")
    retained = 13 * 1024
    edit(path, f"sif /a size {retained}")
    run(path, "-n", 8, f"PARTIALLY TRUNCATED INODE I={ino}")
    run(path, "-y", 0)
    verify_clean(path)
    content(path, "/a", data[:retained])

    # Start slightly larger so mke2fs retains group five. e2fsck rebuilds its padding.
    path = Path("blocks4")
    subprocess.run(["mke2fs", "-qFt", "ext2", "-b", "4096", "-I", "128",
                    "-N", "32960", "-O", "none,filetype,sparse_super,large_file",
                    path, "131400"], check=True)
    edit(path, "ssv blocks_count 131328")
    os.truncate(path, 513 << 20)
    if field(path, 1024 + 40) != 6592:
        raise Failure("FAIL 513 MiB inode stride")
    batch_edit(path, ["write data /second", "copy_inode /second <6593>", "unlink /second",
                      "freei <12>", "seti <6593>", "link <6593> /second"])
    if subprocess.run(["e2fsck", "-fy", path], stdout=subprocess.DEVNULL).returncode != 1:
        raise Failure("FAIL prepare last group")
    if inode(path, "/second") != 6593:
        raise Failure("FAIL second group fixture")
    batch_edit(path, ["write /dev/null /wide", "bmap -a /wide 1049612",
                      "sif /wide size 4299214848"])
    verify_clean(path)
    run(path, "-n", 0, "Phase 5")
    path = Path("backup4")
    subprocess.run(["mke2fs", "-qFt", "ext2", "-b", "4096", "-O",
                    "none,filetype,sparse_super", path, "196608"], check=True)
    edit(path, "write data /second")
    field(path, 1024 + 56, "H", 0)
    run(path, "-y -b 262144", 0, "UPDATE STANDARD SUPERBLOCKS")
    verify_clean(path)
    content(path, "/second")

    path = create("backup", groups=2)
    edit(path, "write data /a")
    field(path, 1024 + 56, "H", 0)
    run(path, "-n", 8, "MAGIC NUMBER WRONG")
    run(path, "-y -b 16386", 0, "UPDATE STANDARD SUPERBLOCKS")
    if field(path, 1024 + 58, "H") != 1:
        raise Failure("FAIL primary not marked clean")
    run(path, "-n", 0)
    verify_clean(path)
    content(path, "/a")

    path = create("lost-name")
    root = int(inspect(path, "blocks /"))
    # The 10-byte name in the last record has two padding bytes.
    field(path, root * 1024 + 24 + 8 + len("lost+found"), "B", ord("x"))
    edit(path, "write data /a")
    orphan = inode(path, "/a")
    edit(path, "unlink /a")
    run(path, "-y", 0)
    verify_clean(path)
    content(path, recovered(path, orphan))

    path = create("many-orphans")
    commands = ["rmdir /lost+found"]
    samples = []
    for i in range(100):
        sample = Path(f"sample{i}")
        sample.write_bytes(f"orphan {i}".encode())
        samples.append(sample.read_bytes())
        commands.extend([f"write {sample} /a", "unlink /a"])
    batch_edit(path, commands)
    run(path, "-y", 0)
    verify_clean(path)
    subprocess.run(["debugfs", "-R", "rdump /lost+found .", path], check=True)
    if sorted(p.read_bytes() for p in Path("lost+found").iterdir()) != sorted(samples):
        raise Failure("FAIL many-orphans contents")

    path = create("full")
    # Fill the twelve direct blocks, including the space after . and ..
    names = [str(i).ljust(245, "x") for i in range(47)] + ["y" * 221]
    commands = [f"write data /lost+found/{name}" for name in names]
    edit(path, "write data /a")
    orphan = inode(path, "/a")
    edit(path, "unlink /a")
    batch_edit(path, commands)
    run(path, "-p", 8, "NO SPACE")
    run(path, "-y", 8, "NO SPACE", unchanged=False)
    content(path, f"<{orphan}>")
    edit(path, "mkdir /child")
    edit(path, "write data /child/a")
    child = inode(path, "/child")
    inside = inode(path, "/child/a")
    edit(path, "unlink /child")
    block = int(inspect(path, f"blocks <{inside}>"))
    for mode in ("-p", "-y"):
        field(path, 1024 + 58, "H", 1)
        edit(path, f"freeb {block}")
        if mode == "-y":
            # Pass 4 clears unreferenced directories whose link count was already zero.
            edit(path, f"sif <{child}> links_count 0")
        before = digest(path)
        run(path, mode, 8, "NO SPACE" if mode == "-y" else "", unchanged=False)
        # -p may stop before its first write; once anything is written the mark must go.
        if before != digest(path) and field(path, 1024 + 58, "H") & 1:
            raise Failure("FAIL full " + mode + " marked clean")
        if mode == "-y" and b"marked in use" not in inspect(path, f"testb {block}"):
            raise Failure("FAIL full bitmap")
        if f"/{inside}/".encode() not in inspect(path, f"ls -p <{child}>"):
            raise Failure("FAIL full lost directory entry")
        content(path, f"<{inside}>")

    for directory, status in (("/d", 8), ("", 0)):
        path = create("bad-dir" if directory else "bad-root")
        if directory:
            edit(path, "mkdir /d")
        edit(path, f"write data {directory}/a")
        edit(path, f"mkdir {directory}/child")
        edit(path, f"write data {directory}/child/b")
        file_ino = inode(path, f"{directory}/a")
        child = inode(path, f"{directory}/child")
        for _ in range(2):
            edit(path, f"expand_dir {directory or '/'}")
        edit(path, f"sif {directory or '/'} block[1] 9000")
        result = run(path, "-y", status, unchanged=False)
        clean = field(path, 1024 + 58, "H") & 1
        if result.count("checking again after repairs") != 1 or clean != (status == 0):
            raise Failure("FAIL " + path.name + " recheck")
        content(path, recovered(path, file_ino))
        content(path, recovered(path, child) + "/b")
        if status:
            run(path, "-y", 0)
        verify_clean(path)

    path = create("bad-group", groups=2)
    for offset, address in ((8, 0), (0, 0xffffffff), (4, 8193), (32 + 8, 16383)):
        original = field(path, 2048 + offset)
        field(path, 2048 + offset, value=address)
        run(path, "-y", 8)
        field(path, 2048 + offset, value=original)

    path = create("no-dir-count")
    field(path, 2048 + 16, "H", 0)
    run(path, "-y", 0)
    verify_clean(path)

    path = create("unmarked")
    field(path, 1024 + 58, "H", 0)
    if "checking again" in run(path, "-y", 0) or field(path, 1024 + 58, "H") != 1:
        raise Failure("FAIL unmarked recheck")

    path = create("primary-ext-attr", groups=2)
    # Linux can set EXT_ATTR only in the primary superblock on first use.
    field(path, 1024 + 92, value=0x0008)
    run(path, "-n", 0, "Phase 5")
    # A different compat bit (DIR_INDEX) must still match the backup.
    field(path, 1024 + 92, value=0x0008 | 0x0020)
    run(path, "-n", 8, "VALUES IN SUPER BLOCK DISAGREE")

    path = create("large-file", groups=2)
    field(path, 1024 + 100, value=field(path, 1024 + 100) | 2)
    run(path, "-n", 0, "Phase 5")

    # A single allocated block at the end of a sparse 10 GiB file.
    batch_edit(path, ["write /dev/null /wide", "bmap -a /wide 10485759",
                      "sif /wide size 10737418240"])
    if b"(TIND)" not in inspect(path, "stat /wide"):
        raise Failure("FAIL missing triple indirect block")
    verify_clean(path)
    run(path, "-n", 0, "Phase 5")

    for groups in (1, 2, 17, 33, 513):
        path = create(f"groups-{groups}", groups)
        failure = "image over 4 GiB" if groups == 513 else path.name
        free = field(path, 1024 + 12)
        summary = run(path, "-n", 0, "Phase 5", failure)
        if not re.search(rf"\d+ files, \d+ used, {free} free", summary):
            raise Failure("FAIL summary " + path.name)
        if groups == 2:
            run(path, "-p -b 16386", 1)
            run(path, "-n -b 16386", 0, "Alternate super block location: 16386")
        # Mark a free block in the last group and distort the SB total.
        bitmap = field(path, 2048 + (groups - 1) * 32)
        if groups == 513 and f"seek {bitmap * 1024} sector {bitmap * 2}" not in summary:
            raise Failure("FAIL image over 4 GiB")
        print("last bitmap", bitmap, "byte offset", bitmap * 1024)
        damage_bitmap(path, bitmap, free)
        repair(path, failure)


def verify(config):
    out = Path(os.environ["OS32_VERIFY_OUT"]).resolve()
    subprocess.run(["make", "-j10", "-B", "-f", "tests/fs/fsck.mk", f"out={out}",
                    f"config={config}"], check=True)
    with tempfile.TemporaryDirectory() as tmp:
        os.chdir(tmp)
        exercise(["qemu-i386" if config == "pc98" else "qemu-ppc", out / "fsck.elf"])


if __name__ == "__main__":
    main(lambda config: None, verify)
