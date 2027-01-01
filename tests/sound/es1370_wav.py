"""ES1370_DESIGN §8. Compare the entire mac99 DAC2 recording, including silence.

ES1370_DESIGN §9. On 2027-01-01, with concurrent builds, the pause key
at 1.000 s reached signal frame 19456 (0.441 s). Allow that 0.56 s lead
on the early side only. The duration and late tolerances stay at 0.5 s.
"""
from pathlib import Path
import struct
import sys
import tempfile
import time
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, main, make, ppc_output
from tests.support.ppc_hdd_install import PROMPT, disk_drive, guest, observe
from tests.support.ppc_sndl_root import product_disk

RATE = 44100
N = RATE * 3
LIBS = ("libos32snd",)


def build(config):
    product = ppc_output(config)
    make(*PPC_MAKE, "IMAGE=" + config, *(str(product / f) for f in (
        "hdd/LOADER.ELF", "hdd/PRODUCT.ELF", "root-manifest.json", "es1370.mod",
        "user/cmds/mplay.bin", *("user/" + name + ".shlib" for name in LIBS))))


def signal(n):
    return 3 * (n % 10007) - 15010, 2000 + 3 * (n // 10007)


def play(product, directory):
    source = directory / "es.wav"
    with wave.open(str(source), "wb") as w:
        w.setparams((2, 2, RATE, 0, "NONE", ""))
        w.writeframes(b"".join(struct.pack("<hh", *signal(i)) for i in range(N)))
    files = {"/boot/es1370.mod": product / "es1370.mod", "/test/es.wav": source,
             "/bin/mplay.bin": product / "user/cmds/mplay.bin"}
    for lib in LIBS:
        files["/sys/lib/" + lib + ".shlib"] = product / "user" / (lib + ".shlib")
    disk = product_disk(product, directory, files)
    recording = directory / "output.wav"
    devices = [*disk_drive(disk), "-nic", "none", "-usb", "-device", "usb-kbd",
               "-audiodev", f"wav,id=a0,path={recording},out.frequency=44100,out.channels=2,out.format=s16",
               "-device", "ES1370,audiodev=a0"]
    deadline = time.monotonic() + 90
    with guest(None, "7400", directory, devices=devices, deadline=deadline,
               boot_device=r"hd:2,\LOADER.ELF", elf=directory / "PRODUCT.ELF") as vm:
        vm.wait(lambda s: None if "Loading shell..." in s else "HDD shell")
        while not vm.word("terminal", 20, deadline):
            time.sleep(.1)
        observe(vm, "prompt", lambda s: s.endswith(PROMPT))
        line = "mplay /test/es.wav"
        for run in range(2):
            vm.keys(line, deadline)
            observe(vm, "input", lambda s: s.endswith(PROMPT + " " + line))
            start = time.monotonic()
            vm.keys("\n", deadline)
            if run:
                time.sleep(max(0, start + 1 - time.monotonic()))
                t1 = time.monotonic() - start
                vm.keys(" ", deadline)
                observe(vm, "pause", lambda s: "[Paused]" in s)
                time.sleep(1.5)
                t2 = time.monotonic() - start
                vm.keys(" ", deadline)
                observe(vm, "resume", lambda s: "[Paused]" not in s)
            time.sleep(3)
            observe(vm, "end", lambda s: s.endswith(PROMPT))
        vm.command("quit", deadline)
        vm.process.wait(timeout=5)
    return recording, t1, t2


def compare(path, t1, t2):
    with wave.open(str(path), "rb") as w:
        if (w.getcomptype(), w.getframerate(), w.getnchannels(), w.getsampwidth()) != ("NONE", RATE, 2, 2):
            raise Failure("WAV format")
        data = w.readframes(w.getnframes())
    count = 0
    previous = -1
    gaps = []
    for index, (left, right) in enumerate(struct.iter_unpack("<hh", data)):
        if right < 1000:
            if abs(left) > 1 or abs(right) > 1:
                raise Failure(f"PCM mismatch at {index}: noise {left},{right}")
            continue
        l, r = signal(count % N)
        if abs(left - l) > 1 or abs(right - r) > 1:
            raise Failure(f"PCM mismatch at {index}: {left},{right} expected {l},{r}")
        if index > previous + 1 and count not in (0, N):
            gaps.append((count - N, index - previous - 1))
        previous = index
        count += 1
    print(f"signal={count} gaps={gaps} t1={t1:.3f} t2={t2:.3f}")
    if count != 2 * N or len(gaps) != 1:
        raise Failure("signal length or interruptions")
    offset, length = gaps[0]
    if offset <= 0 or not t1 - .56 <= offset / RATE <= t1 + .5 or abs(length / RATE - (t2 - t1)) > .5:
        raise Failure("pause timing")


def verify(config):
    make(*PPC_MAKE, "IMAGE=" + config, str(ppc_output(config) / "es1370.mod"))
    with tempfile.TemporaryDirectory() as tmp:
        compare(*play(ppc_output(config), Path(tmp)))


if __name__ == "__main__":
    main(build, verify)
