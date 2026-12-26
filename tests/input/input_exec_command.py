"""Exercise builtin interruption in the resident shell and external sh."""
from pathlib import Path
import struct
import sys
import subprocess
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.input.input_shell_policy import run_shell_probe
from tests.support.media import Failure, main
from tests.support.product import recipes


def verify_serial_aliases():
    sys.path.insert(0, str(Path("tools").resolve()))
    import serialfs_host as host

    def wire_path(path):
        return bytes([len(path)]) + path

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        dest = root / "dest"
        target = root / "target"
        dest.symlink_to("target")
        fs = host.HostFS(tmp, allow_write=["/"], secure=False)
        try:
            server = host.Server(fs)

            def rpc(op, payload):
                frame = host.Frame(op, 1, 1, payload, 0)
                reply = host.try_frame(server._execute(frame), 0)[2].payload
                return struct.unpack_from("<i", reply)[0], reply[4:]

            path = wire_path(b"/dest")
            if rpc(host.T_STAT, path)[1][0] != host.KIND_OTHER:
                raise Failure("legacy dangling destination")
            if rpc(host.T_STAT, path + bytes([1]))[0] != host.ERR_NOTFOUND:
                raise Failure("dangling destination")
            if rpc(host.T_WRITE, struct.pack("<IB", 0, host.WF_TRUNC) + path + b"abc")[0] != 3:
                raise Failure("dangling destination")
            if not dest.is_symlink() or target.read_bytes() != b"abc":
                raise Failure("dangling destination")
            if rpc(host.T_SAME_FILE, wire_path(b"/target") + path) != (0, bytes([1])):
                raise Failure("serial alias identity")
            (root / "other").write_bytes(b"abc")
            if rpc(host.T_SAME_FILE, wire_path(b"/other") + path) != (0, bytes([0])):
                raise Failure("serial alias identity")
            if rpc(host.T_UNLINK_TARGET, path)[0] or target.exists() or not dest.is_symlink():
                raise Failure("dangling rollback")
            dest.unlink()
            dest.symlink_to("missing-parent/../target")
            if rpc(host.T_WRITE, struct.pack("<IB", 0, host.WF_TRUNC) + path)[0] >= 0 or target.exists():
                raise Failure("dangling parent traversal")
        finally:
            fs.close()
        fs = host.HostFS(tmp, allow_write=["/"], secure=True)
        try:
            if fs.stat(b"/dest")[1][0] != host.KIND_OTHER:
                raise Failure("dangling destination")
        finally:
            fs.close()


def verify(config):
    verify_serial_aliases()
    fixture = Path("tests/support/fixtures/input_policy")
    recipe = next(args for source, args in recipes(config)[0].values()
                  if source == "sys/kern/exec/exec.c")
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([sys.executable, "tools/gen_messages.py", "--out", tmp], check=True)
        if Path("os32-userland/Makefile").is_file():
            external = message_include(Path(tmp) / "external", external=True)
            for command in ("du", "find", "man"):
                run_shell_probe(config, ["-I.", "-Iuserland/lib", "-Iuserland/lib/filer",
                                         "-Iuserland/lib/gfx", external, "-I" + tmp + "/gen/i18n",
                                         *(["-DMAN_LIST"] if command == "man" else []),
                                         fixture / "list_failure.c", f"os32-userland/{command}.c"],
                                f"{command} list failure", app_only=True)
        else:
            print("NOT_APPLICABLE: du, find and man require os32-userland")
        objects = []
        for source in (fixture / "pc98_stop.c", Path("sys/hal/input/legacy_mode.c"), fixture / "list_scan.c",
                       Path("sys/kapi/kapi_generated.c"), Path("sys/kern/kstring.c")):
            obj = Path(tmp) / (source.stem + ".o")
            subprocess.run([recipe[0], "-I" + str(fixture), "-I.", "-Os", "-std=gnu11",
                            "-ffreestanding", "-fno-builtin", "-fno-pie", "-ffunction-sections",
                            "-fdata-sections", *(arg for arg in recipe if arg.startswith(("-I", "-D"))),
                            "-c", source, "-o", obj], check=True)
            objects.append(obj)
        run_shell_probe(config, ["-I.", "-Isys/platform/pc98", fixture / "command.c",
                                 "-I" + tmp + "/gen/i18n", "userland/lib/msg/os32_msg.c",
                                 fixture / "stop_prompt.c", fixture / "transfer.c", "-Iuserland/lib", *objects,
                                 "userland/lib/rt/ls.c", "userland/shell/cmd_fs_shared.c", "-Wl,--wrap=ring3_call_from_user",
                                 "-Wl,--wrap=ring3_fault_kill", "-Wl,--wrap=fs_path_kind", "-Wl,--wrap=fs_join_path",
                                 *sorted(Path("userland/shell").glob("hwb_*.c"))],
                        "builtin interrupt mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
