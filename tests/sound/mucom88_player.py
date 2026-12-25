"""Exercise the shared player with a short-write sndl sink and reference ticks."""
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.support.media import Failure, main, run


def verify(config):
    sys.path.insert(0, str(Path("tools").resolve()))
    from mkpkg import load_plan, plan_packages
    paths = ["/bin/mucom.bin", "/sys/lib/libos32snd.shlib"]
    paths += ["/sys/share/mucom88/"+n for n in ("voice.dat","mucompcm.bin","rhythm.pak","sampl1.muc","sampl2.muc","sampl3.muc")]
    paths += ["/sys/licenses/mucom88/"+n for n in ("license.txt","readme.txt","README.OS32")]
    for machine in ("pc98", "powermac"):
        packages, _ = plan_packages(load_plan("build/packages.yaml"), ".", machine=machine)
        normal = next(dict(files) for name, _, files in packages if name == "normal")
        installed = {guest for _, _, files in packages for guest, _ in files}
        if set(paths) - normal.keys() or "/boot/opna.mod" not in installed or "/bin/mucomplay.bin" in installed:
            raise Failure(f"package contents {machine}")
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        run("cargo", "rustc", "--release", "--locked", "--features", "guest",
            "--manifest-path", "lib/mucom88/Cargo.toml", "--target-dir", out, "--crate-type", "staticlib")
        flags = ["cc", message_include(tmp), "-Itests/support/fixtures/i18n", "-Wno-attributes", "-Isdk/include", "-Isdk/include/os32"]
        cli = Path("userland/cmds/mucom")
        fixtures = Path("tests/support/fixtures/mucom88")
        run(*flags, "-DMUCOM_PLAYER", "-DMUCOM_COMMAND", "-c", cli/"compile.c", "-o", out/"input.o")
        run(*flags, "-DMUCOM_PLAYER", "-c", cli/"play.c", "-o", out/"play.o")
        player = out/"player"
        run(*flags, "-Wl,--wrap=mucom_next,--wrap=mucom_finished,--wrap=mucom_stop,--wrap=mucom_play_step", "-I.",
            fixtures/"player_host.c", out/"input.o", out/"play.o", out/"release/libmucom88.a", "-o", player)
        command = out/"mucom"
        run(*flags, "-DMUCOM_COMMAND", "-Dmain=command_main",
            "-c", cli/"compile.c", "-o", out/"command.o")
        run(*flags, "-Wl,--gc-sections", fixtures/"host_command.c", out/"command.o",
            out/"release/libmucom88.a", "-o", command)
        path = 'my "song".mub'
        result = subprocess.run([command, "play", path], text=True, capture_output=True)
        if (result.returncode, result.stdout, result.stderr) != (7, path + "\n", ""):
            raise Failure("play result or path")
        result = subprocess.run([command, "bad", path], text=True, capture_output=True)
        if result.returncode != 1 or "mucom play file.muc|file.mub" not in result.stderr:
            raise Failure("command usage")
        broken = out/"short.mub"
        broken.write_bytes(b"MUB8")
        result = subprocess.run([player, broken, "0"], text=True, capture_output=True)
        if (result.returncode, result.stdout) != (1, "mucom: playback failed (file)\n"):
            raise Failure("file diagnostic")
        result = subprocess.run([player, fixtures/"reference/timing.mub", "0"], text=True,
                                capture_output=True, env={**os.environ, "START_IO":"1", "DRAIN_IO":"1"})
        if result.returncode != 1 or result.stdout.splitlines()[-2:] != [
                "drain io", "mucom: playback failed (play -4)"]:
            raise Failure("failure reason")
        for song in [Path("lib/mucom88/sampl3.muc"), fixtures/"reference/sampl3.mub"]:
            lines = subprocess.check_output([player, song, "20"], text=True, timeout=15).splitlines()
            if lines[-1] != "abort" or "sampl3.muc / Copyright(C) by Yuzo Koshiro" not in lines:
                raise Failure("Esc or sample credit")
        env = os.environ.copy()
        song = Path("lib/mucom88/sampl1.muc")
        for rhythm_song in (song, fixtures/"reference/sampl1.mub"):
            disabled = subprocess.run([player, rhythm_song, "20"], env={**env, "FM_NONE":"1"},
                                      capture_output=True, text=True, timeout=15)
            if (disabled.returncode, disabled.stdout, disabled.stderr) != (
                    1, "", "mucom: sound component unavailable\n"):
                raise Failure("disabled FM diagnostic")
        hw = subprocess.run([player, song, "20"], env={**env, "HW_CLOCK":"1"}, capture_output=True, text=True)
        if hw.returncode != 1 or "mucom: hardware lacks ADPCM RAM" not in hw.stdout or "playback failed" in hw.stdout:
            raise Failure("HW capability diagnostic")
        for fault in ("NO_TIMER",):
            proc = subprocess.run([player, song, "20"], env={**env, fault:"1", "EXPECT_PREFER":"1"},
                                  capture_output=True, text=True)
            if proc.returncode != 1 or "sound backend lacks required capabilities" not in proc.stdout:
                raise Failure("acquired capabilities")
        cancelled = subprocess.check_output([player, song, "2"], env=env, text=True).splitlines()
        if "abort" not in cancelled or any(line.startswith(("row ", "commit ")) for line in cancelled):
            raise Failure("Esc during ADPCM upload")
        eos = subprocess.check_output([player, fixtures/"reference/sampl3.mub", "100"],
            text=True, env={**env, "EOS_ONLY":"1"})
        if " 0 39 56\n" in eos or "abort" not in eos:
            raise Failure("EOS-only IRQ advanced driver")
        for number in range(1, 4):
            song = fixtures / f"reference/sampl{number}.mub"
            reference = list(struct.iter_unpack("<IBBB", (fixtures/f"reference/sampl{number}.rows").read_bytes()))
            result = subprocess.check_output([player, song, "0"], text=True, timeout=90,
                env={**env, "ROW_LIMIT": str(len(reference))}).splitlines()
            rows = [tuple(map(int, line.split()[1:])) for line in result if line.startswith("row ")]
            if [r[1:] for r in rows[:len(reference)]] != [r[1:] for r in reference]:
                i = next((i for i,(r,e) in enumerate(zip(rows, reference)) if r[1:] != e[1:]), min(len(rows), len(reference)))
                raise Failure(f"sampl1 rhythm and PCM rows song={number} i={i} got={rows[i:i+1]} expected={reference[i:i+1]}")
        timing = fixtures / "reference/timing.mub"
        for fault in ("RUN_IO", "FULL"):
            proc = subprocess.run([player, timing, "10" if fault == "FULL" else "0"], text=True,
                capture_output=True, timeout=10, env={**env, fault:"1"})
            if "abort" not in proc.stdout.splitlines() or proc.returncode != (0 if fault == "FULL" else 1):
                raise Failure("frame I/O abort")
            if fault == "FULL" and "yields 0" in proc.stdout:
                raise Failure("FULL did not yield")
        for mode, last in (("stop", 1), ("end", 1), ("restart", 2)):
            proc = subprocess.run([player, timing, "400"], text=True, capture_output=True,
                timeout=10, env={**env, "HW_CLOCK":"1", "TIMER_CASE":mode})
            result = proc.stdout.splitlines()
            stops = [line for line in result if line.endswith(" 0 39 0")]
            if proc.returncode or len(stops) != last or "unexpected tick" in result or result[-2:] != ["stop", "hw close"]:
                raise Failure("HW Timer B stop sequence")
        hw_lines = subprocess.check_output([player, timing, "800000"], text=True,
            env={**env, "HW_CLOCK":"1","FINE_CLOCK":"1"}).splitlines()
        beats = [int(line.split()[1]) for line in hw_lines if line.endswith(" 0 39 56")]
        clocks = 0
        for tick in range(1, 40):
            clocks += 2304 * (256 - (180 if 3 <= tick <= 32 else 210))
            due = clocks * 1000000 // 7987200
            if beats[tick-1] != due:
                raise Failure("HW Timer B deadline")
        finite = out/"finite.muc"
        finite.write_text("A @1 v12 o4 l4 cde\n")
        (out/"voice.dat").write_bytes(Path("lib/mucom88/voice.dat").read_bytes())
        direct = out/"direct.muc"
        direct.write_text("A @1 v12 o4 l4 c y16,1 d\n")
        lines = subprocess.check_output([player, direct, "0"], env=env, text=True).splitlines()
        if not any(line.endswith(" 0 16 1") for line in lines):
            raise Failure("direct rhythm capability")
        result = subprocess.check_output([player, finite, "0"], text=True, timeout=15).splitlines()
        rows = [tuple(map(int,r.split()[1:])) for r in result if r.startswith("row ")]
        silence = [(0,40,ch) for ch in range(7)] + [(0,reg,0) for reg in range(8,11)]
        if [r[1:] for r in rows[-10:]] != silence or result[-1] != "drain":
            raise Failure("natural end")
        failed = subprocess.run([player, finite, "0"], text=True, capture_output=True,
                                timeout=15, env={**os.environ, "DRAIN_IO":"1"})
        if failed.returncode != 1 or failed.stdout.splitlines()[-2:] != [
                "drain io", "mucom: playback failed (play -1)"]:
            raise Failure("drain I/O abort")


if __name__ == "__main__":
    main(lambda config: None, verify)
