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
                "sys/kern", "sys/dev/block", "sys/fs", "sdk/include/os32"]
    sources = [FIXTURE, "sys/dev/block/fdc_device.c", "sys/dev/block/fdc_track.c",
               "sys/dev/block/fat_diskio.c", "sys/hal/block/dev.c", "sys/kern/kstring.c",
               "sys/kern/kstring_c.c", "tests/support/fixtures/input_policy/entry.S"]
    subprocess.run([cc, "-O2", "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                    "-nostdlib", "-D__cdecl=", *["-I" + path for path in includes],
                    *sources, "-Wl,--gc-sections", "-lgcc", "-o", exe], check=True)
    rc = subprocess.run(["qemu-i386", exe]).returncode
    if rc:
        raise Failure({1: "registration rollback", 2: "ordinary CHS", 3: "geometry or selection",
                       4: "read-ahead contents or count", 5: "media generation",
                       6: "write protection"}.get(rc, f"unexpected exit {rc}"))

    subprocess.run([cc, "-O2", "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                    "-nostdlib", "-D__cdecl=", *["-I" + path for path in includes],
                    FIXTURE.with_name("file_cache.c"), *sources[4:],
                    "-Wl,--gc-sections", "-lgcc", "-o", exe], check=True)
    if subprocess.run(["qemu-i386", exe]).returncode:
        raise Failure("FAT file cache generation")

    # The boot callback uses the product include paths. Link only its retained sections.
    rule = "fdc-probe-includes: ; @echo $(INC_KERNEL)"
    boot_includes = subprocess.check_output(["make", "-s", "--no-print-directory",
                                             "--eval", rule, "fdc-probe-includes"], text=True).split()
    model = exe.with_suffix(".o")
    common = [cc, "-O2", "-ffreestanding", "-ffunction-sections", "-fdata-sections",
              "-nostdlib", "-D__cdecl=", *boot_includes]
    subprocess.run([*common, "-Dprobe=media_probe", "-c", FIXTURE, "-o", model], check=True)
    subprocess.run([*common, FIXTURE.with_name("boot.c"), model, *sources[1:],
                    "-Wl,--wrap=dev_register,--gc-sections", "-lgcc", "-o", exe], check=True)
    if subprocess.run(["qemu-i386", exe]).returncode:
        raise Failure("registration failure boot status")


if __name__ == "__main__":
    main(lambda config: require(FIXTURE), verify)
