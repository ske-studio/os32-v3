"""Exercise the two floppy Device transfer paths with recorded controller calls."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, require

FIXTURE = Path("tests/support/fixtures/fdc_device/media.c")


def verify(config):
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "fdc-device"
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    includes = [".", "sys/arch/x86", "sys/platform/pc98", "sys/include", "sys/hal/block",
                "sys/kern", "sys/kern/irq", "sys/dev/block", "sys/fs", "sdk/include/os32"]
    sources = [FIXTURE, "sys/dev/block/fdc_device.c", "sys/dev/block/fdc_track.c",
               "sys/dev/block/fat_diskio.c", "sys/hal/block/dev.c", "sys/kern/kstring.c",
               "sys/kern/kstring_c.c", "tests/support/fixtures/input_policy/entry.S"]
    common = [cc, "-O2", "-ffreestanding", "-ffunction-sections", "-fdata-sections",
              "-nostdlib", "-D__cdecl="]
    probe_includes = ["-I" + path for path in includes]
    driver = exe.with_name("fdc-driver.o")
    subprocess.run([*common, "-Werror=implicit-function-declaration", "-I" + str(FIXTURE.parent), *probe_includes,
                    "-c", "sys/dev/block/fdc.c", "-o", driver], check=True)
    dev = exe.with_name("dev.o")
    subprocess.run([*common, "-iquote", "tests/support/fixtures/cs4231_tick_ack", *probe_includes,
                    "-c", "sys/hal/block/dev.c", "-o", dev], check=True)
    sources[sources.index("sys/hal/block/dev.c")] = dev
    wraps = ["-Wl,--wrap=fdc_" + name for name in (
        "media_gen", "track_slot", "sector_slot", "read_sector",
        "read_sector_geom", "read_sectors", "write_sectors")]
    wraps.append("-Wl,--wrap=dev_blk_write_lba")
    subprocess.run([sys.executable, "tools/mkfat12.py", "-g", "2hd", "-o", exe.parent / "fat.img"], check=True)
    subprocess.run([sys.executable, "tools/mkfat12.py", "-g", "144", "-o", exe.parent / "fat144.img"], check=True)
    subprocess.run([*common, *probe_includes, "-DFAT12_PROBE", "-iquote", "tests/support/fixtures/cs4231_tick_ack",
                    "-Ilib", "-Isys/hal/time", "-Isys/kern/time", "-Isys/kern/mm",
                    "-Isys/kern/init", "-Isys/kern/exec", f"-Wa,-I{exe.parent}",
                    *sources, "sys/fs/pc98pt.c", "sys/fs/fat/fatfs/ff.c", "sys/dev/block/fdc_decide.c", driver, *wraps,
                    "-Wl,--gc-sections", "-lgcc", "-o", exe], check=True)
    rc = subprocess.run(["qemu-i386", exe]).returncode
    if rc:
        raise Failure({1: "registration rollback", 2: "ordinary CHS", 3: "geometry or selection",
                       4: "read-ahead contents or count", 5: "media generation",
                       6: "write protection", 7: "media change capacity or sector size",
                       8: "media change read-ahead", 9: "media change CHS write"}.get(rc, f"unexpected exit {rc}"))

    subprocess.run([*common, *probe_includes,
                    FIXTURE.with_name("file_cache.c"), *sources[4:],
                    "-Wl,--gc-sections", "-lgcc", "-o", exe], check=True)
    if subprocess.run(["qemu-i386", exe]).returncode:
        raise Failure("FAT file cache generation")

    # The boot callback uses the product include paths. Link only its retained sections.
    rule = "fdc-probe-includes: ; @echo $(INC_KERNEL)"
    boot_includes = subprocess.check_output(["make", "-s", "--no-print-directory",
                                             "--eval", rule, "fdc-probe-includes"], text=True).split()
    model = exe.with_suffix(".o")
    subprocess.run([*common, *boot_includes, "-Dprobe=media_probe", "-c", FIXTURE, "-o", model], check=True)
    subprocess.run([*common, *boot_includes, FIXTURE.with_name("boot.c"), model, *sources[1:], "sys/dev/block/fdc_decide.c", driver, *wraps,
                    "-Wl,--wrap=dev_register,--gc-sections", "-lgcc", "-o", exe], check=True)
    if subprocess.run(["qemu-i386", exe]).returncode:
        raise Failure("registration failure boot status")


if __name__ == "__main__":
    main(lambda config: require(FIXTURE), verify)
