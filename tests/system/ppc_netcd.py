"""Read distinguishable physical and host CDs through the PowerMac shell."""
from pathlib import Path
import json
import re
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, make
from tests.support.ppc_fixture import edit, shell_root
from tests.support.ppc_peer import network, peer
from tests.support.ppc_vm import guest, whole_lines
from tests.system.ext2_format_shell import screen, wait_shell
from tools.ppc.boot_media import package

# Two checks run this script and may run at the same time.
OUT = Path("build/out/netcd" if sys.argv[2:3] == ["verify"] else "build/out/netcd-host")
PHYSICAL = "physical medium"
HOST = "current host medium"


def media(case):
    OUT.mkdir(parents=True, exist_ok=True)
    manifest = shell_root()
    if case != "unset":
        cfg = OUT / "netcd.cfg"
        cfg.write_text("NETCD=install\n")
        manifest["/etc/netcd.cfg"] = str(cfg)
    if case != "connected":
        profile = OUT / "profile"
        unit = 1 if case == "configured" else 0
        commands = ["mount /cd0 cd0 iso9660"] if case in ("configured", "unset") else []
        commands.append(f"cat /cd{unit}/marker.txt")
        profile.write_text("\n".join(commands) + "\n")
        manifest["/etc/profile"] = str(profile)
    template = OUT / "template.json"
    template.write_text(json.dumps(manifest))
    args = [*PPC_MAKE, "IMAGE=kboot-link-sh", f"KB_OUT={OUT}", f"ROOT_MANIFEST={template}"]
    if case == "unset":
        # Without the ATAPI module and NETCD there is no CD; the shell still runs.
        args.append("KB_ROOT_ATAPI=")
    if case == "connected":
        # Probe the advertisement in the guest using the same Link exchange as READY.
        source = Path("userland/shell/rshell_lan.c")
        modified = OUT / "rshell_lan.c"
        site = "    if (have_id) snprintf(id,"
        probe = r'''    static int listed;
    if (!listed) {
        char listing[2048];
        if (exchange("LIST", 0, 0, listing, sizeof(listing))) return OS32_ERR_AGAIN;
        const char *line = listing;
        while (*line && strncmp(line, "os32.iso9660 ", 13)) {
            while (*line && *line != '\n') ++line;
            if (*line) ++line;
        }
        if (!*line) return OS32_ERR_NOTFOUND;
        listed = 1;
    }
'''
        modified.write_text(edit(source.read_text(), site, probe + site))
        args += [f"PPC_USER_OUT={OUT}/user", f"PPC_RES_MUT_SRC={source}", f"PPC_RES_MUT_FILE={modified}"]
    if case in ("sfs", "register"):
        source = Path("sys/platform/powermac/hostfs_boot.c")
        old = "rc = sfs_persistent_start(&cfg)" if case == "sfs" else "netcd_register(alias)"
        new = "cfg.lan_enabled = 0, rc = sfs_persistent_start(&cfg)" if case == "sfs" else 'netcd_register("")'
        modified = OUT / "hostfs_boot.c"
        modified.write_text(edit(source.read_text(), old, new))
        args += [f"KB_MUT_SRC={source}", f"KB_MUT_FILE={modified}"]
    (OUT / "sys/platform/powermac/hostfs_boot.o").unlink(missing_ok=True)
    (OUT / "sys/platform/powermac/ppc_kernel.o").unlink(missing_ok=True)
    make(*args, "all")
    marker = OUT / "marker.txt"
    marker.write_text(PHYSICAL + "\n")
    iso = OUT / "boot.iso"
    package(OUT / "PPCKERN.ELF", iso, marker)
    return iso


def offline(case, iso):
    with guest(iso, "7450", Path("evidence/7450") / case, devices=[
            "-icount", "shift=auto", "-nic", "none", "-netdev", "hubport,id=lan,hubid=0",
            "-device", "sungem,netdev=lan", "-usb", "-device", "usb-kbd"], deadline=time.monotonic()+150) as vm:
        wait_shell(vm)
        display = screen(vm, vm.deadline)
        print(case, display, flush=True)
        if (PHYSICAL in display) != (case != "unset"):
            raise Failure("missing physical medium or unexpected CD")
        if case in ("configured", "unset") and "mount: failed" not in display:
            raise Failure("missing offline mount failure")
        log = whole_lines((vm.directory / "boot-serial.log").read_text())
        # USB_PARTS_DESIGN §5. The profile reads cd0 (cd1 with NETCD) after shell load.
        lines = [line for line in log.splitlines() if "[atapi]" in line]
        rc = 2 if case == "unset" else 0
        if (len(lines) != 1 or f"[atapi] module rc={rc} pair=" not in lines[0]
                or not 0 <= log.find(lines[0]) < log.find("Loading shell...")):
            raise Failure(f"unexpected ATAPI startup: {lines}")
        if ("[hostfs] init rc=" in log) != (case == "sfs"):
            raise Failure("unexpected SFS start result")
        if case == "register" and "[netcd] register rc=-" not in log:
            raise Failure("missing registration failure")


def connected(iso):
    root = OUT / "host"
    root.mkdir(exist_ok=True)
    (root / "marker.txt").write_text(HOST + "\n")
    host_iso = OUT / "install.iso"
    subprocess.run(["genisoimage", "-quiet", "-o", host_iso, root], check=True)
    with network() as (io, devices), guest(iso, "7450", Path("evidence/connected"),
            devices=devices, deadline=time.monotonic()+150) as vm:
        vm.network = io
        with peer(vm, root, host_iso) as op:
            op.wait(lambda: op.operator.ready, vm.deadline, "missing READY after guest LIST of ISO service")
            for line, expected in (("mount /cd0 cd0 iso9660", b""),
                                   ("cat /cd0/marker.txt", (HOST+"\n").encode()),
                                   ("cat /host/marker.txt", (HOST+"\n").encode()),
                                   ("cat /cd0/marker.txt", (HOST+"\n").encode()),
                                   ("cat /cd1/marker.txt", (PHYSICAL+"\n").encode())):
                rid, gen = op.submit(line, vm.deadline)
                result = op.expect_once(rid, gen, None, vm.deadline)
                # The USB keyboard may be found while a command runs.
                body = re.sub(rb"USB DEV [^\n]*\n", b"", result["body"])
                if body != b"> "+line.encode()+b"\n"+expected+b"\x04":
                    raise Failure("wrong mounted medium: %s: %r" % (line, result["body"]))


if __name__ == "__main__":
    if sys.argv[2] == "verify":
        try:
            for case in ("unset", "sfs", "register", "configured"):
                iso = media(case)
                offline(case, iso)
        except Failure as exc:
            print(exc)
            sys.exit(1)
