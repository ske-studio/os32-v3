"""Exercise resident publication, actual demux and link timers on a model clock."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def segment(path, begin, end):
    source = Path(path).read_text()
    start = source.index(begin)
    return source[start:source.index(end, start)]


def verify(config):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    # Compile the resident blocks in place of emulating module loading and PHY setup.
    pc = segment("sys/dev/net/e82557/lan_module.c", "if (!rc && candidate.adapter &&",
                 'kprintf(KLOG_ATTR, "[lan] module rc=')
    pm = segment("sys/platform/powermac/lan_service.c", "if (!link_bound) {",
                 "if (link_hello_ok) pm_rh_stage")
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        (out / "pc.inc").write_text(pc)
        (out / "pm.inc").write_text(pm)
        for path, name in [("sys/platform/pc98/kdebug/kdebug_main.c", "recovery_call"),
                           ("sys/platform/powermac/module_diag.c", "diag_call")]:
            # Keep the entry through PERF_QUERY, replace unrelated operations by NOSYS.
            entry = segment(path, "static i32 " + name + "(", "#ifdef USB_STAT_DIAG")
            slot = segment(path, ".dbg_call =", "}")
            if slot.split(",")[0].strip() != ".dbg_call = " + name:
                raise Failure("perf selection mismatch in " + name)
            (out / (name + ".inc")).write_text(entry + "return OS32_ERR_NOSYS;\n}\n")
        source = Path("sys/net/nic.c").read_text()
        build = [cc, "-nostdlib", "-static", "-std=gnu11", "-ffreestanding",
                 "-ffunction-sections", "-fdata-sections", "-O2", "-D__cdecl=", "-I" + tmp,
                 f"-I{ROOT}/tests/support/fixtures/sfs_stale_peer", f"-I{ROOT}/sys/platform/powermac",
                 f"-I{ROOT}", *include_flags(ROOT)]
        common = ["sys/net/link_notify.c", "sys/net/bulk_rx.c", "sys/net/bulk_tx.c", "sys/net/nic_rx.c", "sys/net/rx_work.c",
                  "sys/kern/kstring_c.c", "sys/kern/machcfg.c", "sys/kern/machcfg_root.c",
                  "sys/dev/net/e82557/nic_e82557.c", "sys/platform/powermac/nic_gem.c"]
        subprocess.run([*build, "-c", *(ROOT / path for path in common)], cwd=out, check=True)
        objects = [out / (Path(path).stem + ".o") for path in common]
        for alternate in (0, 1):
            if alternate:
                source = source.replace("{ NET_RX_SCAN_MAX, { PERF_TICKS, LINK_RTO_TICKS } }, /* standard */",
                                        "{ 6, { PERF_TICKS, 7 } }, /* standard */")
            (out / "nic.c").write_text(source)
            subprocess.run([*build, "-c", out / "nic.c", "-o", out / "nic.o"], check=True)
            exe = out / "perf"
            pm_flags = (["-DPM_KDEBUG", "-DPM_LOAD_KDEBUG=1", "-DKBOOT_LINK=1"],
                        ["-DPM_KDEBUG", "-DPM_LOAD_KDEBUG=0", "-DKBOOT_LINK=1"],
                        ["-DPM_KDEBUG", "-DPM_LOAD_KDEBUG=1", "-DKBOOT_LINK=0"])
            for flags in pm_flags if config == "powermac" else ([],):
                subprocess.run([*build, *flags, f"-DALTERNATE={alternate}", "-Wl,--gc-sections",
                                "tests/support/fixtures/perf_select/model.c", "sys/kern/module/kdebug_call.c",
                                out / "nic.o", *objects, "-lgcc", "-o", exe], check=True)
                rc = subprocess.run(["qemu-i386", exe], timeout=10).returncode
                if rc:
                    raise Failure(f"perf selection mismatch at {rc}, alternate={alternate}, flags={flags}")


if __name__ == "__main__":
    main(lambda config: None, verify)
